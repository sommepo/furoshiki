// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "sound/speech_detector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr int Rate = 16000;
// A window of 512 samples is heard with the 64 before it, and 64 more mirrored at its end.
constexpr std::size_t Window = 512, Before = 64, Mirrored = 64, Heard = Before + Window + Mirrored;
constexpr std::size_t Span = 256, Hop = 128, Bins = Span / 2 + 1, Steps = (Heard - Span) / Hop + 1;
constexpr std::size_t Memory = 128;

/// A matrix by input, then output, so that a product is a run of additions to the whole output:
/// compilers make vector code of that without being allowed to change the sums.
struct Matrix {
    std::size_t outputs{};
    std::vector<float> values;
    void AddTo(float* out, const float* in) const {
        for (const float* row = values.data(); row != values.data() + values.size(); row += outputs, ++in) {
            const float by = *in;
            for (std::size_t o = 0; o < outputs; ++o) {
                out[o] += by * row[o];
            }
        }
    }
};

/// Three steps in time to one, with a stride; silence before the first step and after the last.
struct Convolution {
    std::array<Matrix, 3> taps;
    std::vector<float> bias;
    std::size_t stride{1};
    /// `in` is step by step. The result is cut at zero.
    [[nodiscard]] std::vector<float> Of(const std::vector<float>& in, std::size_t inputs) const {
        const std::size_t steps = in.size() / inputs, outputs = bias.size();
        std::vector<float> out;
        for (std::size_t at = 0; at < steps; at += stride) {
            out.insert(out.end(), bias.begin(), bias.end());
            float* const sums = out.data() + out.size() - outputs;
            for (std::size_t tap = 0; tap < 3; ++tap) {
                if (at + tap >= 1 && at + tap - 1 < steps) {
                    taps[tap].AddTo(sums, in.data() + (at + tap - 1) * inputs);
                }
            }
        }
        for (float& value : out) {
            value = std::max(value, 0.0F);
        }
        return out;
    }
};

float Sigmoid(float x) {
    return 1.0F / (1.0F + std::exp(-x));
}

/// The recording as 16 kHz mono, 1.0 being the loudest; what the lower rate has no room for is cut first.
std::vector<float> Resampled(const std::int16_t* samples, std::int64_t frames, int channels, int rate) {
    std::vector<float> mono(static_cast<std::size_t>(frames));
    for (float& value : mono) {
        float sum = 0;
        for (int c = 0; c < channels; ++c) {
            sum += *samples++;
        }
        value = sum / static_cast<float>(channels) / 32768.0F;
    }
    if (rate == Rate) {
        return mono;
    }
    const double cut = std::min(1.0, static_cast<double>(Rate) / rate), reach = 12 / cut;
    // The filter's values at 64 places between two samples are near enough.
    constexpr int Fine = 64;
    std::vector<float> filter(static_cast<std::size_t>(reach * Fine) + 2);
    for (std::size_t i = 0; i < filter.size(); ++i) {
        const double x = static_cast<double>(i) / Fine, turn = Pi * x * cut;
        filter[i] = x >= reach ? 0.0F : static_cast<float>(cut * (i == 0 ? 1 : std::sin(turn) / turn) * (0.5 + 0.5 * std::cos(Pi * x / reach)));
    }
    std::vector<float> out(static_cast<std::size_t>(frames * Rate / rate));
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double at = static_cast<double>(i) * rate / Rate;
        const std::int64_t first = std::max<std::int64_t>(static_cast<std::int64_t>(std::ceil(at - reach)), 0);
        const std::int64_t last = std::min(static_cast<std::int64_t>(at + reach), frames - 1);
        float sum = 0;
        for (std::int64_t f = first; f <= last; ++f) {
            sum += mono[static_cast<std::size_t>(f)] * filter[static_cast<std::size_t>(std::abs(static_cast<double>(f) - at) * Fine + 0.5)];
        }
        out[i] = sum;
    }
    return out;
}

/// The tensors of the file, one after another: a scale (float), then whole numbers of 16 bits.
class Weights {
public:
    explicit Weights(std::string_view file) : rest(file) {}
    [[nodiscard]] std::vector<float> Next(std::size_t count) {
        std::vector<float> values(count);
        const std::size_t bytes = sizeof(float) + count * sizeof(std::int16_t);
        if (rest.size() < bytes) {
            whole = false;
            return values;
        }
        float scale{};
        std::memcpy(&scale, rest.data(), sizeof scale);
        for (std::size_t i = 0; i < count; ++i) {
            std::int16_t value{};
            std::memcpy(&value, rest.data() + sizeof scale + i * sizeof value, sizeof value);
            values[i] = scale * static_cast<float>(value);
        }
        rest.remove_prefix(bytes);
        return values;
    }
    [[nodiscard]] Matrix Of(std::size_t inputs, std::size_t outputs) {
        return {outputs, Next(inputs * outputs)};
    }
    [[nodiscard]] bool Whole() const {
        return whole && rest.empty();
    }

private:
    std::string_view rest;
    bool whole{true};
};

} // namespace

struct SpeechDetector::Network {
    Matrix cosines{Bins, {}}, sines{Bins, {}};
    std::array<Convolution, 4> layers;
    Matrix from_input, from_memory;
    std::vector<float> memory_bias, last, last_bias;
};

SpeechDetector::SpeechDetector(std::unique_ptr<Network> network_) : network(std::move(network_)) {}
SpeechDetector::~SpeechDetector() = default;

std::unique_ptr<SpeechDetector> SpeechDetector::Open(std::string_view file) {
    auto network = std::make_unique<Network>();
    for (std::size_t n = 0; n < Span; ++n) {
        const double shape = 0.5 - 0.5 * std::cos(2 * Pi * static_cast<double>(n) / Span);
        for (std::size_t bin = 0; bin < Bins; ++bin) {
            const double turn = 2 * Pi * static_cast<double>(n * bin % Span) / Span;
            network->cosines.values.push_back(static_cast<float>(shape * std::cos(turn)));
            network->sines.values.push_back(static_cast<float>(shape * std::sin(turn)));
        }
    }
    Weights weights(file);
    constexpr std::array<std::size_t, 5> Sizes{Bins, 128, 64, 64, 128};
    for (std::size_t i = 0; i < network->layers.size(); ++i) {
        Convolution& layer = network->layers[i];
        for (Matrix& tap : layer.taps) {
            tap = weights.Of(Sizes[i], Sizes[i + 1]);
        }
        layer.bias = weights.Next(Sizes[i + 1]);
        layer.stride = i == 1 || i == 2 ? 2 : 1;
    }
    network->from_input = weights.Of(Memory, Memory * 4);
    network->from_memory = weights.Of(Memory, Memory * 4);
    network->memory_bias = weights.Next(Memory * 4);
    network->last = weights.Next(Memory);
    network->last_bias = weights.Next(1);
    if (!weights.Whole()) {
        return nullptr;
    }
    return std::unique_ptr<SpeechDetector>(new SpeechDetector(std::move(network)));
}

std::vector<float> SpeechDetector::Listen(const std::int16_t* samples, std::int64_t frames, int channels, int rate) const {
    if (frames <= 0 || channels <= 0 || rate <= 0) {
        return {};
    }
    std::vector<float> sound = Resampled(samples, frames, channels, rate);
    sound.insert(sound.begin(), Before, 0.0F);
    std::array<float, Memory> hidden{}, cell{};
    std::vector<float> chances;
    for (std::size_t at = 0; at + Before + Window <= sound.size(); at += Window) {
        std::array<float, Heard> heard{};
        std::copy_n(sound.begin() + static_cast<std::ptrdiff_t>(at), Before + Window, heard.begin());
        for (std::size_t i = 0; i < Mirrored; ++i) {
            heard[Before + Window + i] = heard[Before + Window - 2 - i];
        }
        std::vector<float> state(Steps * Bins);
        for (std::size_t step = 0; step < Steps; ++step) {
            std::array<float, Bins> across{}, up{};
            network->cosines.AddTo(across.data(), heard.data() + step * Hop);
            network->sines.AddTo(up.data(), heard.data() + step * Hop);
            for (std::size_t bin = 0; bin < Bins; ++bin) {
                state[step * Bins + bin] = std::sqrt(across[bin] * across[bin] + up[bin] * up[bin]);
            }
        }
        std::size_t inputs = Bins;
        for (const Convolution& layer : network->layers) {
            state = layer.Of(state, inputs);
            inputs = layer.bias.size();
        }
        std::vector<float> gates = network->memory_bias;
        network->from_input.AddTo(gates.data(), state.data());
        network->from_memory.AddTo(gates.data(), hidden.data());
        float sum = network->last_bias[0];
        for (std::size_t i = 0; i < Memory; ++i) {
            cell[i] = Sigmoid(gates[Memory + i]) * cell[i] + Sigmoid(gates[i]) * std::tanh(gates[Memory * 2 + i]);
            hidden[i] = Sigmoid(gates[Memory * 3 + i]) * std::tanh(cell[i]);
            sum += std::max(hidden[i], 0.0F) * network->last[i];
        }
        chances.push_back(Sigmoid(sum));
    }
    return chances;
}
