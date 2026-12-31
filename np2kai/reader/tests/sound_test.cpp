// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The FM channels and the SSG as sound/opna_ymfm.cpp plays them: the right pitch and loudness, a key struck
// again within one sample, silence, and a savestate that goes on where it was.

#include <compiler.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>

extern "C" {
#include <np2.h>
#include <commng.h>
#include <cmmidi.h>
#include <sound/opngen.h>
}
#include <sound/opna_ymfm.h>

namespace {

constexpr UINT Rate = 44100;
constexpr UINT Clock = 7987200;
int g_failed = 0;

void Check(bool passed, const char* what) {
    std::printf("%s: %s\n", passed ? "ok" : "FAILED", what);
    g_failed += passed ? 0 : 1;
}

std::vector<SINT32> Play(void* chip, UINT samples) {
    std::vector<SINT32> pcm(samples * 2);
    opnaymfm_getpcm(chip, pcm.data(), samples);
    return pcm;
}

double Loudness(const std::vector<SINT32>& pcm) {
    double sum = 0;
    for (const SINT32 value : pcm) {
        sum += double(value) * value;
    }
    return std::sqrt(sum / pcm.size());
}

/// How often the left side rises through zero, a second.
double Pitch(const std::vector<SINT32>& pcm) {
    int rises = 0;
    for (size_t i = 2; i < pcm.size(); i += 2) {
        rises += pcm[i - 2] < 0 && pcm[i] >= 0;
    }
    return rises * double(Rate) / (pcm.size() / 2);
}

/// One plain sine on an FM channel (0 to 2, 4 to 6), as registers for anything that takes them.
template <typename Write>
void Voice(Write&& write, UINT channel, UINT release) {
    const UINT base = (channel & 4 ? 0x100 : 0) + (channel & 3);
    write(0x29, 0x83);
    for (UINT slot = 0; slot < 16; slot += 4) {
        write(base + 0x30 + slot, 0x01);
        write(base + 0x40 + slot, slot == 12 ? 0x08 : 0x7f);
        write(base + 0x50 + slot, 0x1f);
        write(base + 0x60 + slot, 0x0c);
        write(base + 0x70 + slot, 0x00);
        write(base + 0x80 + slot, 0xf0 | release);
    }
    write(base + 0xb0, 0x07);
    write(base + 0xb4, 0xc0);
    write(base + 0xa4, 0x24); // block 4, F-number 0x410: 1040 * 8 * (7987200 / 144) / 2^20 = 440 Hz
    write(base + 0xa0, 0x10);
}

} // namespace

int main() {
    void* chip = opnaymfm_create(Clock, Rate);
    const auto write = [&](UINT reg, UINT value) { opnaymfm_setreg(chip, reg, static_cast<REG8>(value)); };
    const auto again = [&] {
        opnaymfm_reset(chip, Clock, Rate);
        opnaymfm_setvolfm(chip, 64);
        opnaymfm_setvolssg(chip, 64);
    };

    again();
    Check(Loudness(Play(chip, Rate / 10)) == 0, "a chip nobody plays is silent");

    for (const UINT channel : {0u, 2u, 4u, 6u}) {
        again();
        Voice(write, channel, 15);
        write(0x28, 0xf0 | channel);
        const double pitch = Pitch(Play(chip, Rate));
        std::printf("FM channel %u: %.1f Hz\n", channel, pitch);
        Check(std::abs(pitch - 440) < 3, "an FM channel plays its pitch");
    }

    again();
    Voice(write, 0, 15);
    write(0x28, 0xf0);
    const double loud = Loudness(Play(chip, Rate / 20));
    static _OPNGEN own;
    opngen_initialize(Rate);
    opngen_setvol(64);
    opngen_reset(&own);
    opngen_setcfg(&own, 6, OPN_STEREO | 0x3f);
    Voice([&](UINT reg, UINT value) {
        if (reg >= 0x30) {
            opngen_setreg(&own, 0, reg, static_cast<REG8>(value));
        }
    }, 0, 15);
    opngen_keyon(&own, 0, 0xf0);
    std::vector<SINT32> other(Rate / 10);
    opngen_getpcm(&own, other.data(), Rate / 20);
    std::printf("loudness: %.0f, np2's own generator: %.0f\n", loud, Loudness(other));
    Check(std::abs(loud / Loudness(other) - 1) < 0.15, "FM is as loud as np2's own generator");

    // The note dies away. Released and pressed with no sound between, it is struck again.
    const double faded = Loudness(Play(chip, Rate / 50));
    Play(chip, Rate);
    write(0x28, 0x00);
    write(0x28, 0xf0);
    const double struck = Loudness(Play(chip, Rate / 50));
    std::printf("struck again: %.0f, before: %.0f\n", struck, faded);
    Check(struck > loud * 0.9, "a key released and pressed at once strikes the note again");
    for (int i = 0; i < 1000; i++) {
        write(0x28, i & 1 ? 0xf0 : 0x00);
    }
    Check(Loudness(Play(chip, Rate / 50)) > 0, "a thousand presses at once do no harm");

    write(0x28, 0x00);
    Play(chip, Rate / 2);
    Check(Loudness(Play(chip, Rate / 10)) < 1, "a released note ends");

    again();
    write(0x07, 0x3e);
    write(0x00, 284 & 0xff); // 3993600 / 32 / 284 = 439.4 Hz
    write(0x01, 284 >> 8);
    write(0x08, 0x0f);
    Play(chip, Rate / 2);
    const std::vector<SINT32> tone = Play(chip, Rate);
    std::printf("SSG: %.1f Hz, loudness %.0f\n", Pitch(tone), Loudness(tone));
    Check(std::abs(Pitch(tone) - 439.4) < 3, "the SSG plays its pitch");
    double level = 0;
    for (const SINT32 value : tone) {
        level += value;
    }
    Check(std::abs(level / tone.size()) < Loudness(tone) * 0.02, "the SSG leaves no direct current");

    opnaymfm_setvolssg(chip, 0);
    Check(Loudness(Play(chip, Rate / 10)) == 0, "volume 0 is silence");

    again();
    Voice(write, 1, 15);
    write(0x28, 0xf1);
    Play(chip, Rate / 10);
    std::vector<UINT8> state(opnaymfm_statesize(chip));
    opnaymfm_savestate(chip, state.data(), static_cast<UINT>(state.size()));
    const double before = Loudness(Play(chip, Rate / 10));
    void* second = opnaymfm_create(Clock, Rate);
    opnaymfm_setvolfm(second, 64);
    Check(opnaymfm_loadstate(second, state.data(), static_cast<UINT>(state.size())) != 0, "a state loads");
    Check(std::abs(Loudness(Play(second, Rate / 10)) / before - 1) < 0.01, "a loaded state goes on with its note");
    Check(opnaymfm_loadstate(second, state.data(), 10) == 0, "a state of another size is refused");
    opnaymfm_destroy(second);
    opnaymfm_destroy(chip);

    // MIDI without a MIDI interface: what is sent is dropped, and the end closes no file of the program.
    struct stat file {};
    if (fstat(0, &file) != 0) {
        Check(open("np2kai_sound_test.tmp", O_CREAT | O_RDWR, 0600) == 0, "file number 0 is open");
    }
    np2oscfg.mpu.direct = true;
    COMMNG midi = cmmidi_create(COMCREATE_MPU98II, "", "", "");
    Check(midi != nullptr, "the MIDI port opens");
    if (midi != nullptr) {
        for (const UINT8 byte : {0x90, 60, 100}) {
            midi->write(midi, byte);
        }
        midi->release(midi);
    }
    Check(fstat(0, &file) == 0, "the end of MIDI leaves file number 0 open");

    std::printf(g_failed ? "%d failed\n" : "all passed\n", g_failed);
    return g_failed ? 1 : 0;
}
