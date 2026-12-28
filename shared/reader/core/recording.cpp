// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <charconv>
#include <cstring>
#include <deque>
#include <format>
#include <memory>
#include <span>
#include "reader/core/recording.h"
#include "reader/core/text_codec.h"

namespace Reader {

namespace {

constexpr std::string_view FirstLine = "furoshiki-recording 1";

std::string Hex(const std::string& bytes) {
    if (bytes.empty()) {
        return "-";
    }
    static constexpr char Digits[] = "0123456789abcdef";
    // Text buffers are mostly empty after their text: the zero bytes at the end are counted
    // ("8141+250"), not written.
    std::size_t kept = bytes.size();
    while (kept > 0 && bytes[kept - 1] == '\0') {
        --kept;
    }
    const std::size_t zeros = bytes.size() - kept;
    if (zeros < 4) {
        kept = bytes.size();
    }
    std::string out;
    out.reserve(kept * 2 + 8);
    for (std::size_t i = 0; i < kept; ++i) {
        const auto byte = static_cast<unsigned char>(bytes[i]);
        out.push_back(Digits[byte >> 4]);
        out.push_back(Digits[byte & 15]);
    }
    if (kept != bytes.size()) {
        out += '+' + std::to_string(zeros);
    }
    return out;
}

template <typename T>
std::optional<T> Number(std::string_view text, int base) {
    T value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::string> Unhex(std::string_view text) {
    if (text == "-") {
        return std::string{};
    }
    std::size_t zeros = 0;
    if (const std::size_t plus = text.find('+'); plus != std::string_view::npos) {
        const auto count = Number<std::size_t>(text.substr(plus + 1), 10);
        if (!count || *count > (1U << 24)) {
            return std::nullopt;
        }
        zeros = *count;
        text = text.substr(0, plus);
    }
    if (text.size() % 2 != 0) {
        return std::nullopt;
    }
    const auto digit = [](char c) -> int {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        return -1;
    };
    std::string out;
    out.reserve(text.size() / 2);
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int high = digit(text[i]);
        const int low = digit(text[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        out.push_back(static_cast<char>(high * 16 + low));
    }
    out.append(zeros, '\0');
    return out;
}

/// The next word of `line`, which is taken off it with the space after.
std::string_view Word(std::string_view& line) {
    const std::size_t space = line.find(' ');
    const std::string_view word = line.substr(0, space);
    line = space == std::string_view::npos ? std::string_view{} : line.substr(space + 1);
    return word;
}

/// A text as its "t" line has it: what the script said, without what the session added
/// (the sequence number, the frame, the sound's position).
std::string TextLine(const TextEvent& event) {
    std::string out = "t {\"channel\":\"";
    AppendJsonString(out, event.channel);
    out += "\",\"speaker\":\"";
    AppendJsonString(out, event.speaker);
    out += "\",\"text\":\"";
    AppendJsonString(out, event.text);
    out += '"';
    if (!event.ruby.empty()) {
        out += ",\"ruby\":[";
        for (std::size_t i = 0; i < event.ruby.size(); ++i) {
            out += std::format("{}[{},{},\"", i ? "," : "", event.ruby[i].start, event.ruby[i].length);
            AppendJsonString(out, event.ruby[i].reading);
            out += "\"]";
        }
        out += ']';
    }
    out += ",\"id\":\"";
    AppendJsonString(out, event.source_id);
    out += '"';
    if (!event.window.empty()) {
        out += ",\"window\":\"";
        AppendJsonString(out, event.window);
        out += '"';
    }
    if (!event.meta_json.empty()) {
        out += ",\"meta\":" + event.meta_json;
    }
    out += '}';
    // A line of the file is one item: a line break inside meta_json would end it early.
    std::replace(out.begin(), out.end(), '\n', ' ');
    std::replace(out.begin(), out.end(), '\r', ' ');
    return out;
}

/// A layout's rectangles as one number: the same rectangles give the same one.
std::string LayoutHash(const TextLayout& layout) {
    std::string bytes;
    const auto put = [&bytes](float value) {
        // Rounded to a hundredth of a unit: two machines' arithmetic may differ below that.
        const auto rounded = static_cast<long long>(value * 100.0F + (value < 0 ? -0.5F : 0.5F));
        bytes += std::to_string(rounded);
        bytes.push_back(',');
    };
    const auto rect = [&](const std::optional<ScreenRect>& r) {
        if (!r) {
            bytes.push_back('n');
            return;
        }
        put(r->x);
        put(r->y);
        put(r->width);
        put(r->height);
    };
    bytes += std::to_string(layout.screen);
    put(layout.space_width);
    put(layout.space_height);
    rect(layout.box);
    for (const auto& glyph : layout.glyphs) {
        rect(glyph);
    }
    return HashHex(std::span<const u8>{reinterpret_cast<const u8*>(bytes.data()), bytes.size()});
}

std::string OneLine(std::string text) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::replace(text.begin(), text.end(), '\r', ' ');
    return text;
}

} // namespace

// ---- Writing ----

Recorder::Recorder(const RecordingHeader& header, Sink sink_, std::size_t limit_)
    : sink{std::move(sink_)}, limit{limit_} {
    Write(std::string{FirstLine});
    Write("game " + OneLine(header.game));
    Write("script " + OneLine(header.script));
    if (!header.game_script.empty()) {
        Write("game-script " + OneLine(header.game_script));
    }
    if (!header.cpu.empty()) {
        Write("cpu " + OneLine(header.cpu));
    }
    for (const Module& module : header.modules) {
        Write(std::format("module {:x} {:x} {} {}", module.base, module.size,
                          module.build_id.empty() ? "-" : OneLine(module.build_id), OneLine(module.name)));
    }
}

void Recorder::Write(const std::string& line) {
    if (truncated || finished) {
        return;
    }
    if (written + line.size() + 1 > limit) {
        truncated = true;
        sink("truncated\n");
        return;
    }
    written += line.size() + 1;
    sink(line);
    sink("\n");
}

void Recorder::Marker(u64 frame) {
    if (marked_frame != frame) {
        marked_frame = frame;
        Write(std::format("f {}", frame));
    }
    frame_pending = false;
}

void Recorder::FlushHooks() {
    if (hook_run > 0) {
        Write(hook_run > 1 ? std::format("h {:x} x{}", hook_pc, hook_run) : std::format("h {:x}", hook_pc));
        hook_run = 0;
    }
    hook_open = false;
}

void Recorder::Content(const std::string& line) {
    if (!loaded) {
        return; // before the script was loaded for the recording: an earlier load's state
    }
    if (hook_run > 0) {
        // The running hook is the last of the run: the ones before it had nothing to write.
        if (hook_run > 1) {
            Write(std::format("h {:x} x{}", hook_pc, hook_run - 1));
        }
        Write(std::format("h {:x}", hook_pc));
        hook_run = 0;
        hook_open = true;
    } else if (frame_pending) {
        Marker(pending_frame);
    }
    Write(line);
}

void Recorder::Finish(u64 frame) {
    FlushHooks();
    Write(std::format("end {}", frame));
    finished = true;
    sink = nullptr;
}

void Recorder::Loaded(u64 frame) {
    FlushHooks();
    loaded = true;
    frame_pending = false;
    marked_frame = ~0ULL;
    Write(std::format("load {}", frame));
    load_frame = frame;
    // The new state of the script has read nothing yet: a replay answers its reads from here.
    reads.clear();
    registers.clear();
    picture.reset();
    layouts.clear();
}

void Recorder::Frame(u64 frame) {
    if (!loaded) {
        return;
    }
    FlushHooks();
    frame_pending = true;
    pending_frame = frame;
    if (frame == load_frame) {
        // The frame the script was loaded in: written even when nothing is read in it, so
        // that a replay runs its callbacks as the session did.
        Marker(frame);
    }
}

void Recorder::Hook(u64 pc, u64 frame) {
    if (!loaded) {
        return;
    }
    if (hook_run > 0 && hook_pc == pc && marked_frame == frame) {
        ++hook_run;
        return;
    }
    FlushHooks();
    Marker(frame);
    hook_pc = pc;
    hook_run = 1;
}

void Recorder::StateLoaded(u64 frame) {
    if (!loaded) {
        return;
    }
    FlushHooks();
    Marker(frame);
    Write("s");
}

void Recorder::Read(u64 address, std::size_t size, const std::string& bytes) {
    const auto key = std::make_pair(address, size);
    const auto known = reads.find(key);
    if (known != reads.end() && known->second == bytes) {
        return;
    }
    if (!loaded) {
        return;
    }
    reads[key] = bytes;
    Content(std::format("r {:x} {} {}", address, size, Hex(bytes)));
}

void Recorder::Register(std::string_view name, bool is_float, u64 bits) {
    if (!loaded || (hook_run == 0 && !hook_open)) {
        return;
    }
    const auto key = std::make_pair(hook_pc, std::string{name});
    const auto value = std::make_pair(is_float, bits);
    const auto known = registers.find(key);
    if (known != registers.end() && known->second == value) {
        return;
    }
    registers[key] = value;
    Content(std::format("g {} {}{:x}", name, is_float ? "f " : "", bits));
}

void Recorder::Picture(u32 width, u32 height) {
    const auto value = std::make_pair(width, height);
    if (!loaded || picture == value) {
        return;
    }
    picture = value;
    Content(std::format("p {} {}", width, height));
}

void Recorder::Text(const TextEvent& event) {
    Content(TextLine(event));
    // A new text in a window makes its earlier layout obsolete: the next one is written.
    layouts.erase(event.window);
}

void Recorder::Layout(const TextLayout& layout) {
    const std::string hash = LayoutHash(layout);
    const auto known = layouts.find(layout.window);
    if (known != layouts.end() && known->second == hash) {
        return;
    }
    layouts[layout.window] = hash;
    Content(std::format("l {} {} {}", hash, layout.glyphs.size(), OneLine(layout.window)));
}

void Recorder::Closed(const std::string& window) {
    layouts.erase(window);
    Content("c " + OneLine(window));
}

// ---- Reading ----

std::optional<Recording> ParseRecording(std::string_view text, std::string& error) {
    Recording recording;
    std::size_t number = 0;
    bool ended = false;
    u64 frame = 0;
    const auto fail = [&](std::string_view what) {
        error = std::format("line {}: {}", number, what);
        return std::nullopt;
    };
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        ++number;
        if (end == std::string_view::npos && number > 1) {
            break; // cut while it was written
        }
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (number == 1) {
            if (line != FirstLine) {
                return fail("not a recording this program reads (its first line)");
            }
            continue;
        }
        if (line.empty() || ended) {
            continue;
        }
        const std::string whole{line};
        const std::string_view kind = Word(line);
        auto& segments = recording.segments;
        if (kind == "game") {
            recording.header.game = line;
        } else if (kind == "script") {
            recording.header.script = line;
        } else if (kind == "game-script") {
            recording.header.game_script = line;
        } else if (kind == "cpu") {
            recording.header.cpu = line;
        } else if (kind == "module") {
            const auto base = Number<u64>(Word(line), 16);
            const auto size = Number<u64>(Word(line), 16);
            const std::string_view build = Word(line);
            if (!base || !size || build.empty()) {
                return fail("a module's base, size and build are expected");
            }
            recording.header.modules.push_back(
                Module{std::string{line}, *base, *size, build == "-" ? std::string{} : std::string{build}});
        } else if (kind == "load" || kind == "f") {
            const auto value = Number<u64>(line, 10);
            if (!value) {
                return fail("a frame number is expected");
            }
            frame = *value;
            Recording::Segment segment;
            segment.kind = kind == "load" ? Recording::Segment::Kind::Load : Recording::Segment::Kind::Frame;
            segment.frame = frame;
            segments.push_back(std::move(segment));
        } else if (kind == "truncated") {
            recording.truncated = true;
        } else if (kind == "end") {
            const auto value = Number<u64>(line, 10);
            if (!value) {
                return fail("the last frame's number is expected");
            }
            recording.end_frame = *value;
            ended = true;
        } else if (segments.empty()) {
            return fail("something happens before the script is loaded");
        } else if (kind == "h") {
            const auto pc = Number<u64>(Word(line), 16);
            u32 count = 1;
            if (!line.empty()) {
                const auto times = line.front() == 'x' ? Number<u32>(line.substr(1), 10) : std::nullopt;
                if (!times || *times == 0) {
                    return fail("a hook's count is expected");
                }
                count = *times;
            }
            if (!pc) {
                return fail("a hook's address is expected");
            }
            Recording::Segment segment;
            segment.kind = Recording::Segment::Kind::Hook;
            segment.frame = frame;
            segment.pc = *pc;
            segment.count = count;
            segments.push_back(std::move(segment));
        } else if (kind == "s") {
            Recording::Segment segment;
            segment.kind = Recording::Segment::Kind::State;
            segment.frame = frame;
            segments.push_back(std::move(segment));
        } else if (kind == "r") {
            const auto address = Number<u64>(Word(line), 16);
            const auto size = Number<std::size_t>(Word(line), 10);
            const auto bytes = Unhex(line);
            if (!address || !size || !bytes) {
                return fail("a read's address, size and bytes are expected");
            }
            segments.back().reads.push_back({*address, *size, *bytes});
        } else if (kind == "g") {
            Recording::Segment::RegisterValue value;
            value.name = Word(line);
            if (line.starts_with("f ")) {
                value.is_float = true;
                line.remove_prefix(2);
            }
            const auto bits = Number<u64>(line, 16);
            if (value.name.empty() || !bits) {
                return fail("a register's name and value are expected");
            }
            value.bits = *bits;
            segments.back().registers.push_back(std::move(value));
        } else if (kind == "p") {
            const auto width = Number<u32>(Word(line), 10);
            const auto height = Number<u32>(line, 10);
            if (!width || !height) {
                return fail("a picture's width and height are expected");
            }
            if (!segments.back().picture) {
                segments.back().picture = std::make_pair(*width, *height);
            }
        } else if (kind == "t" || kind == "l" || kind == "c") {
            segments.back().outputs.push_back(whole);
        } else {
            return fail("an item this program does not know");
        }
    }
    if (number == 0) {
        error = "the file is empty";
        return std::nullopt;
    }
    if (recording.header.script.empty()) {
        error = "the recording names no script";
        return std::nullopt;
    }
    recording.complete = ended && !recording.truncated;
    return recording;
}

std::vector<std::string> Recording::Outputs() const {
    std::vector<std::string> lines;
    for (const Segment& segment : segments) {
        for (const std::string& output : segment.outputs) {
            lines.push_back(std::format("frame {}: {}", segment.frame, output));
        }
    }
    return lines;
}

std::size_t Recording::TextCount() const {
    std::size_t count = 0;
    for (const Segment& segment : segments) {
        for (const std::string& output : segment.outputs) {
            count += output.starts_with("t ") ? 1 : 0;
        }
    }
    return count;
}

// ---- Replaying ----

bool ReplayResult::PartlySame() const {
    // What was recorded last may be cut in the middle of what the script put out at that moment.
    return ran && !complete && recorded.size() <= replayed.size() &&
           std::equal(recorded.begin(), recorded.end(), replayed.begin());
}

ReplayResult Replay(Engine& engine, const Recording& recording, const ScriptChoice& choice,
                    Engine::DataProvider data, const ReplayDispatch& dispatch) {
    ReplayResult result;
    result.recorded = recording.Outputs();
    result.complete = recording.complete;
    const auto& segments = recording.segments;

    // Each place's recorded values in order, with the segment they were read in. A read is
    // answered with the place's value as of the running segment.
    using Key = std::pair<u64, std::size_t>;
    struct Place {
        std::deque<std::pair<std::size_t, const std::string*>> coming;
        const std::string* now{};
    };
    std::map<Key, Place> places;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        for (const auto& read : segments[i].reads) {
            places[{read.address, read.size}].coming.emplace_back(i, &read.bytes);
        }
    }
    std::size_t running = 0;
    const auto memory = [&](u64 address, std::size_t size) -> std::string {
        const auto found = places.find({address, size});
        if (found == places.end()) {
            ++result.unknown_reads;
            return {};
        }
        Place& place = found->second;
        // What earlier segments read is past (the script may have skipped those reads); of
        // the running segment's values, each read takes the next.
        while (!place.coming.empty() && place.coming.front().first < running) {
            place.now = place.coming.front().second;
            place.coming.pop_front();
        }
        if (!place.coming.empty() && place.coming.front().first == running) {
            place.now = place.coming.front().second;
            place.coming.pop_front();
        }
        if (place.now == nullptr) {
            ++result.unknown_reads; // read earlier than the recording has it
            return {};
        }
        return *place.now;
    };

    std::string replayed_text;
    const auto recorder = std::make_shared<Recorder>(
        recording.header, [&replayed_text](std::string_view text) { replayed_text += text; },
        static_cast<std::size_t>(-1));

    engine.StartDetached(memory, recording.header.game);
    for (const Module& module : recording.header.modules) {
        engine.OnModuleLoaded(module.name, module.base, module.size, module.build_id);
    }
    engine.SetDataProvider(std::move(data));
    engine.SetTrace(recorder);

    u64 frame = 0;
    bool loaded = false;
    std::map<u64, std::vector<Recording::Segment::RegisterValue>> hook_registers;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const Recording::Segment& segment = segments[i];
        if (segment.picture) {
            engine.OnPicture(segment.picture->first, segment.picture->second);
        }
        switch (segment.kind) {
        case Recording::Segment::Kind::Load:
            running = i;
            frame = segment.frame;
            engine.SetFrame(frame);
            hook_registers.clear();
            loaded = engine.LoadProfile(choice);
            if (!loaded) {
                result.error = "the script does not load: " + engine.LastError();
            }
            break;
        case Recording::Segment::Kind::Frame:
            // The frames in between ran with nothing new to read. A frame at or before the
            // counter is the one the script was loaded in: its callbacks ran after the load.
            if (frame >= segment.frame) {
                frame = segment.frame - 1;
                engine.SetFrame(frame);
            }
            while (frame + 1 < segment.frame) {
                engine.OnFrame();
                ++frame;
            }
            running = i;
            engine.OnFrame();
            ++frame;
            break;
        case Recording::Segment::Kind::Hook: {
            running = i;
            auto& values = hook_registers[segment.pc];
            for (const auto& value : segment.registers) {
                const auto same = std::find_if(values.begin(), values.end(),
                                               [&](const auto& known) { return known.name == value.name; });
                if (same != values.end()) {
                    *same = value;
                } else {
                    values.push_back(value);
                }
            }
            if (dispatch) {
                for (u32 n = 0; n < segment.count; ++n) {
                    dispatch(segment.pc, values);
                }
            }
            break;
        }
        case Recording::Segment::Kind::State:
            running = i;
            engine.OnStateLoaded();
            break;
        }
        if (!loaded) {
            break;
        }
    }
    if (loaded) {
        // The frames after the last thing read: a script may still be waiting to emit.
        running = segments.size();
        while (frame < recording.end_frame) {
            engine.OnFrame();
            ++frame;
        }
    }
    recorder->Finish(frame);
    engine.SetTrace(nullptr);
    engine.SetDataProvider(nullptr);
    engine.StopDetached();

    if (segments.empty()) {
        result.error = "the recording holds nothing";
        return result;
    }
    if (!loaded) {
        return result;
    }
    std::string error;
    const auto replayed = ParseRecording(replayed_text, error);
    if (!replayed) {
        result.error = "the replay's own record does not read: " + error;
        return result;
    }
    result.replayed = replayed->Outputs();
    result.ran = true;
    return result;
}

} // namespace Reader
