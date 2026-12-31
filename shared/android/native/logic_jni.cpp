// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The bridge from the Kotlin layer's NativeLogic to the shared rules (shared/logic.cmake). It
// only changes the form of what goes in and comes out: no rule is written here.

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <type_traits>
#include "anki/decks.h"
#include "anki/card_template.h"
#include "anki/field_style.h"
#include "anki/refusals.h"
#include "controllers/game_marks.h"
#include "cores/core_folder.h"
#include "cores/core_index.h"
#include "cores/ed25519.h"
#include "guides/vn_guide.h"
#include "jni_text.h"
#include "library/console_rules.h"
#include "library/discs.h"
#include "library/missing_games.h"
#include "library/scan_rules.h"
#include "library/spine_styles.h"
#include "logs/log_rules.h"
#include "ocr/ocr_text.h"
#include "ocr/ocr_watch.h"
#include "popup_rules/popup_custom.h"
#include "reader/desktop/steam_bridge.h"
#include "reader/lookup/deinflector.h"
#include "reader/lookup/dictionary_titles.h"
#include "reader/lookup/frequency.h"
#include "reader/lookup/function_words.h"
#include "reader/lookup/word_forms.h"
#include "reader/lookup/word_split.h"
#include "saves/psp_stick.h"
#include "scripts/script_store.h"
#include "stats/reading_history.h"
#include "stats/reading_time.h"
#include "text/pitch.h"

#define JOIN_NAME(package, name) Java_##package##_reader_NativeLogic_##name
#define JOIN(package, name) JOIN_NAME(package, name)
#define LOGIC(name) JOIN(READER_LOGIC_PACKAGE, name)

using Jni::FromJava;
using Jni::Guarded;
using Jni::ToJava;

namespace Steam = ReaderApp::SteamBridge;

namespace {

/// What a report said, as three numbers for each event: its kind, then two values. SteamPad.kt
/// reads them.
class SteamEvents final : public Steam::Sink {
public:
    void PadButton(Steam::Button button, bool down) override {
        Add(0, button, down);
    }
    void ReaderButton(int button, bool down) override {
        Add(0, Steam::ButtonCount + button - 1, down);
    }
    void PadAxis(Steam::Axis axis, int value) override {
        Add(1, axis, value);
    }
    void PadTouch(bool touching) override {
        Add(2, 0, touching);
    }
    void MouseMove(int dx, int dy) override {
        Add(3, dx, dy);
    }
    void MouseClick(Steam::MouseButton button, bool down) override {
        Add(4, button == Steam::MouseButton::Left ? 0 : 1, down);
    }
    void MouseWheel(int amount) override {
        Add(5, 0, amount);
    }
    void Add(int kind, int a, int b) {
        numbers.insert(numbers.end(), {kind, a, b});
    }
    /// Writes them to a Java array and gives how many there are.
    jint To(JNIEnv* env, jintArray out) const {
        const jsize count = std::min(static_cast<jsize>(numbers.size()), env->GetArrayLength(out)) / 3;
        env->SetIntArrayRegion(out, 0, count * 3, numbers.data());
        return count;
    }

private:
    std::vector<jint> numbers;
};

// A controller's state lives in a Java byte array, so that nothing has to be freed.
static_assert(std::is_trivially_copyable_v<Steam::Pad>);

Steam::Pad PadFrom(JNIEnv* env, jbyteArray state) {
    std::array<jbyte, sizeof(Steam::Pad)> bytes{};
    env->GetByteArrayRegion(state, 0, static_cast<jsize>(bytes.size()), bytes.data());
    return std::bit_cast<Steam::Pad>(bytes);
}

void PadTo(JNIEnv* env, const Steam::Pad& pad, jbyteArray state) {
    env->SetByteArrayRegion(state, 0, static_cast<jsize>(sizeof(pad)), reinterpret_cast<const jbyte*>(&pad));
}

jbyteArray Bytes(JNIEnv* env, const std::uint8_t* data, std::size_t size, jsize length) {
    const jbyteArray out = env->NewByteArray(std::max(length, static_cast<jsize>(size)));
    env->SetByteArrayRegion(out, 0, static_cast<jsize>(size), reinterpret_cast<const jbyte*>(data));
    return out;
}

// An entry of a script list as strings, which ScriptStore.kt reads and writes: eight of its own
// and three for each file (its name, hash and size), the names dictionary's first and empty when
// there is none, then the data files'.

std::vector<std::string> Strings(const ScriptStore::Entry& entry) {
    std::vector<std::string> out{entry.id, entry.title, entry.reads, entry.version, std::to_string(entry.api),
                                 entry.script.file, entry.script.sha256, std::to_string(entry.script.size)};
    std::vector<ScriptStore::File> files{entry.names.value_or(ScriptStore::File{})};
    files.insert(files.end(), entry.data.begin(), entry.data.end());
    for (const ScriptStore::File& file : files) {
        out.insert(out.end(), {file.file, file.sha256, std::to_string(file.size)});
    }
    return out;
}

/// Each field's name and value in turn.
Anki::NoteFields NoteFieldsFrom(JNIEnv* env, jobjectArray strings) {
    const std::vector<std::string> from = FromJava(env, strings);
    Anki::NoteFields out;
    for (std::size_t at = 0; at + 1 < from.size(); at += 2) {
        out.emplace_back(from[at], from[at + 1]);
    }
    return out;
}

ScriptStore::Entry EntryFrom(JNIEnv* env, jobjectArray strings) {
    const std::vector<std::string> from = FromJava(env, strings);
    const auto file = [&from](std::size_t at) {
        return ScriptStore::File{from.at(at), from.at(at + 1), std::stoll(from.at(at + 2))};
    };
    ScriptStore::Entry entry{from.at(0), from.at(1), from.at(2), from.at(3), std::stoi(from.at(4)), file(5), {}, {}};
    if (!from.at(8).empty()) {
        entry.names = file(8);
    }
    for (std::size_t at = 11; at < from.size(); at += 3) {
        entry.data.push_back(file(at));
    }
    return entry;
}

std::vector<std::pair<std::string, std::string>> FilesFrom(JNIEnv* env, jobjectArray names, jobjectArray bytes) {
    std::vector<std::pair<std::string, std::string>> out;
    for (std::string& name : FromJava(env, names)) {
        const auto file = static_cast<jbyteArray>(env->GetObjectArrayElement(bytes, static_cast<jsize>(out.size())));
        out.emplace_back(std::move(name), Jni::Bytes(env, file));
        env->DeleteLocalRef(file);
    }
    return out;
}

std::optional<std::string> Given(JNIEnv* env, jbyteArray bytes) {
    return bytes == nullptr ? std::nullopt : std::optional(Jni::Bytes(env, bytes));
}

jstring OrNull(JNIEnv* env, const std::optional<std::string>& text) {
    return text ? ToJava(env, *text) : nullptr;
}

ScriptStore::Folder FolderOf(JNIEnv* env, jstring dir, jstring pattern) {
    return {FromJava(env, dir), FromJava(env, pattern)};
}

/// One row of strings for each of `items`, made by `strings_of`.
template <typename Items, typename StringsOf>
jobjectArray Rows(JNIEnv* env, const Items& items, StringsOf strings_of) {
    const jobjectArray out = env->NewObjectArray(static_cast<jsize>(items.size()), env->FindClass("[Ljava/lang/String;"), nullptr);
    jsize at = 0;
    for (const auto& item : items) {
        const jobjectArray row = out == nullptr ? nullptr : ToJava(env, strings_of(item));
        if (row == nullptr) {
            return nullptr;
        }
        env->SetObjectArrayElement(out, at++, row);
        env->DeleteLocalRef(row);
    }
    return out;
}

/// A core of the list for CoreStore.kt: its ten texts, then each release's seven, the last the
/// number of its downloads, each of which follows with five.
std::vector<std::string> Strings(const Cores::IndexCore& core) {
    std::vector<std::string> out{core.id, core.console, core.kind, core.name, core.system, core.short_name,
                                 core.licence, core.source_url, core.runs_on, core.saves_note};
    for (const Cores::Release& release : core.releases) {
        out.insert(out.end(), {std::to_string(release.revision), std::to_string(release.api_version), release.min_program,
                               release.upstream_version, release.source_commit, release.notes, std::to_string(release.platforms.size())});
        for (const auto& [platform, asset] : release.platforms) {
            out.insert(out.end(), {platform, asset.url, std::to_string(asset.size), std::to_string(asset.unpacked_size), asset.sha256});
        }
    }
    return out;
}

std::vector<std::string> Strings(const Cores::PackedCore& core) {
    const Cores::CoreManifest& manifest = core.manifest;
    std::string pad;
    for (const int bit : core.android_pad) {
        pad += (pad.empty() ? "" : " ") + std::to_string(bit);
    }
    return {manifest.id, manifest.key, manifest.name, manifest.system, manifest.short_name, manifest.game_id,
            std::to_string(core.revision), std::to_string(manifest.api_version), core.upstream_version, core.min_program,
            core.licence, core.source_url, core.source_commit, core.local ? "local" : "", pad};
}

/// A look as one array for OcrWatch.kt, which only keeps it: its cells, then their spread.
Ocr::Signature SignatureOf(JNIEnv* env, jbyteArray look) {
    const std::string bytes = Jni::Bytes(env, look);
    const auto half = static_cast<std::ptrdiff_t>(bytes.size() / 2);
    Ocr::Signature out;
    out.columns = Ocr::Signature::Columns;
    out.rows = static_cast<int>(half / Ocr::Signature::Columns);
    out.cells.assign(bytes.begin(), bytes.begin() + half);
    out.spread.assign(bytes.begin() + half, bytes.end());
    return out;
}

Ocr::Watch& WatchOf(jlong handle) {
    return *std::bit_cast<Ocr::Watch*>(static_cast<std::intptr_t>(handle));
}

/// The core, or null with `error` in `problem`.
jobjectArray CoreOr(JNIEnv* env, const Cores::PackedCore& core, const std::string& error, jobjectArray problem) {
    if (error.empty()) {
        return ToJava(env, Strings(core));
    }
    env->SetObjectArrayElement(problem, 0, ToJava(env, error));
    return nullptr;
}

} // namespace

extern "C" {

// ---- controllers/game_marks.h ----

JNIEXPORT jobjectArray JNICALL LOGIC(marksInGame)(JNIEnv* env, jclass, jstring console, jobjectArray places, jobjectArray own,
                                                  jobjectArray moved) {
    const std::string key = FromJava(env, console);
    const std::vector<std::string> at = FromJava(env, places), marks = FromJava(env, own), pairs = FromJava(env, moved);
    Controllers::Moved map;
    for (std::size_t i = 0; i + 1 < pairs.size(); i += 2) {
        map.emplace_back(pairs[i], pairs[i + 1]);
    }
    std::vector<std::string> out;
    for (std::size_t i = 0; i < at.size() && i < marks.size(); ++i) {
        out.push_back(Controllers::MarkInGame(key, at[i], Controllers::App::Android, map, marks[i]));
    }
    return ToJava(env, out);
}

JNIEXPORT jstring JNICALL LOGIC(marksExample)(JNIEnv* env, jclass, jboolean playstation) {
    return ToJava(env, Controllers::ExampleConsole(playstation != JNI_FALSE));
}

// ---- saves/psp_stick.h ----

JNIEXPORT jstring JNICALL LOGIC(pspFolder)(JNIEnv* env, jclass, jstring stick) {
    return ToJava(env, Saves::PspFolder(FromJava(env, stick)).string());
}

JNIEXPORT jstring JNICALL LOGIC(pspCopyPath)(JNIEnv* env, jclass, jstring from, jstring to, jstring relative) {
    const std::optional<std::string> path = Saves::PspCopyPath(FromJava(env, from), FromJava(env, to), FromJava(env, relative));
    return path ? ToJava(env, *path) : nullptr;
}

JNIEXPORT jintArray JNICALL LOGIC(repairPspStick)(JNIEnv* env, jclass, jstring stick) {
    const Saves::PspRepair done = Guarded(env, [&] { return Saves::RepairPspStick(FromJava(env, stick)); });
    if (env->ExceptionCheck()) {
        return nullptr;
    }
    const std::array<jint, 4> counts{done.added, done.replaced, done.older, done.failed};
    const jintArray out = env->NewIntArray(static_cast<jsize>(counts.size()));
    env->SetIntArrayRegion(out, 0, static_cast<jsize>(counts.size()), counts.data());
    return out;
}

// ---- library/discs.h ----

JNIEXPORT jstring JNICALL LOGIC(guideBase)(JNIEnv* env, jclass) {
    return ToJava(env, VnGuide::Base);
}

JNIEXPORT jstring JNICALL LOGIC(guideSlug)(JNIEnv* env, jclass, jstring list, jstring vndb) {
    return ToJava(env, VnGuide::SlugOf(FromJava(env, list), FromJava(env, vndb)));
}

JNIEXPORT jstring JNICALL LOGIC(guidePath)(JNIEnv* env, jclass, jstring slug) {
    return ToJava(env, VnGuide::GuidePath(FromJava(env, slug)));
}

JNIEXPORT jstring JNICALL LOGIC(guideRoutePath)(JNIEnv* env, jclass, jstring slug, jstring route) {
    return ToJava(env, VnGuide::RoutePath(FromJava(env, slug), FromJava(env, route)));
}

JNIEXPORT jstring JNICALL LOGIC(guidePage)(JNIEnv* env, jclass, jstring slug) {
    return ToJava(env, std::string(VnGuide::Site) + VnGuide::Escaped(FromJava(env, slug)) + "/");
}

JNIEXPORT jobjectArray JNICALL LOGIC(guideRead)(JNIEnv* env, jclass, jstring guide) {
    const auto read = VnGuide::ReadGuide(FromJava(env, guide));
    if (!read) {
        return nullptr;
    }
    std::vector<std::string> out{read->title, read->edition};
    for (const VnGuide::Route& route : read->routes) {
        out.insert(out.end(), {route.id, route.title, route.after});
    }
    return ToJava(env, out);
}

JNIEXPORT jobjectArray JNICALL LOGIC(guideSteps)(JNIEnv* env, jclass, jstring route) {
    std::vector<std::string> out;
    for (const VnGuide::Step& step : VnGuide::ReadRoute(FromJava(env, route))) {
        out.insert(out.end(), {step.text, step.note});
    }
    return ToJava(env, out);
}

JNIEXPORT jstring JNICALL LOGIC(guideRouteIn)(JNIEnv* env, jclass, jstring place, jstring guide) {
    const auto read = VnGuide::ReadGuide(FromJava(env, guide));
    return ToJava(env, read ? VnGuide::RouteIn(FromJava(env, place), *read) : std::string());
}

JNIEXPORT jstring JNICALL LOGIC(guideWithRoute)(JNIEnv* env, jclass, jstring place, jstring id) {
    return ToJava(env, VnGuide::WithRoute(FromJava(env, place), FromJava(env, id)));
}

JNIEXPORT jint JNICALL LOGIC(guideDone)(JNIEnv* env, jclass, jstring place, jstring id, jstring route) {
    return VnGuide::DoneIn(FromJava(env, place), FromJava(env, id), VnGuide::ReadRoute(FromJava(env, route)));
}

JNIEXPORT jstring JNICALL LOGIC(guideWithDone)(JNIEnv* env, jclass, jstring place, jstring id, jstring route, jint done) {
    return ToJava(env, VnGuide::WithDone(FromJava(env, place), FromJava(env, id), VnGuide::ReadRoute(FromJava(env, route)), done));
}

JNIEXPORT jint JNICALL LOGIC(discNumber)(JNIEnv* env, jclass, jstring name) {
    return Library::DiscNumber(FromJava(env, name));
}

JNIEXPORT jstring JNICALL LOGIC(withoutDisc)(JNIEnv* env, jclass, jstring title) {
    return ToJava(env, Library::WithoutDisc(FromJava(env, title)));
}

JNIEXPORT jstring JNICALL LOGIC(discGroupKey)(JNIEnv* env, jclass, jstring path) {
    return ToJava(env, Library::DiscGroupKey(FromJava(env, path)));
}

JNIEXPORT jobjectArray JNICALL LOGIC(joinDiscs)(JNIEnv* env, jclass, jobjectArray paths, jobjectArray records) {
    return Guarded(env, [&]() -> jobjectArray {
        const std::vector<std::string> path = FromJava(env, paths), record = FromJava(env, records);
        std::vector<Library::FoundDisc> found;
        for (std::size_t i = 0; i < path.size(); ++i) {
            found.push_back({path[i], record.at(i)});
        }
        const auto games = Library::JoinDiscs(found);
        const jobjectArray out = env->NewObjectArray(static_cast<jsize>(games.size()), env->FindClass("[I"), nullptr);
        for (std::size_t i = 0; out != nullptr && i < games.size(); ++i) {
            const std::vector<jint> discs(games[i].begin(), games[i].end());
            const jintArray game = env->NewIntArray(static_cast<jsize>(discs.size()));
            env->SetIntArrayRegion(game, 0, static_cast<jsize>(discs.size()), discs.data());
            env->SetObjectArrayElement(out, static_cast<jsize>(i), game);
            env->DeleteLocalRef(game);
        }
        return out;
    });
}

// ---- library/console_rules.h ----

JNIEXPORT jstring JNICALL LOGIC(consoleOfId)(JNIEnv* env, jclass, jstring id) {
    return ToJava(env, Library::ConsoleOfId(FromJava(env, id)));
}

JNIEXPORT jobjectArray JNICALL LOGIC(placeOfGame)(JNIEnv* env, jclass, jstring id, jobjectArray consoles, jobjectArray ids) {
    return Guarded(env, [&]() -> jobjectArray {
        const std::vector<std::string> console = FromJava(env, consoles), game = FromJava(env, ids);
        std::vector<Library::ListedGame> listed;
        for (std::size_t i = 0; i < game.size(); ++i) {
            listed.push_back({console.at(i), game[i]});
        }
        const Library::ListedGame found = Library::PlaceOfGame(FromJava(env, id), listed);
        return ToJava(env, std::vector<std::string>{found.console, found.id});
    });
}

JNIEXPORT jstring JNICALL LOGIC(consoleName)(JNIEnv* env, jclass, jstring console) {
    return ToJava(env, Library::ConsoleName(FromJava(env, console)));
}

// ---- library/spine_styles.h ----

/// Null for a console whose games get no drawn spine. NativeLogic.kt says what the numbers are.
JNIEXPORT jintArray JNICALL LOGIC(spineStyle)(JNIEnv* env, jclass, jstring console) {
    const Library::SpineStyle* style = Library::SpineStyleOf(Library::SpinePlatformOf(FromJava(env, console)));
    if (style == nullptr) {
        return nullptr;
    }
    const auto thousandths = [](double value) { return static_cast<jint>(value * 1000 + 0.5); };
    const jint numbers[] = {thousandths(style->shape), static_cast<jint>(style->body), static_cast<jint>(style->ink),
                            static_cast<jint>(style->band), static_cast<jint>(style->band_ink), thousandths(style->band_share),
                            static_cast<jint>(style->rule), static_cast<jint>(style->foot), static_cast<jint>(style->foot_ink),
                            style->serial ? 1 : 0};
    const jintArray out = env->NewIntArray(static_cast<jsize>(std::size(numbers)));
    if (out != nullptr) {
        env->SetIntArrayRegion(out, 0, static_cast<jsize>(std::size(numbers)), numbers);
    }
    return out;
}

JNIEXPORT jstring JNICALL LOGIC(spineName)(JNIEnv* env, jclass, jstring console) {
    const Library::SpineStyle* style = Library::SpineStyleOf(Library::SpinePlatformOf(FromJava(env, console)));
    return ToJava(env, std::string(style != nullptr ? style->name : ""));
}

// ---- library/missing_games.h ----

/// The positions, in the published games given, of those to show as missing.
JNIEXPORT jintArray JNICALL LOGIC(missingGames)(JNIEnv* env, jclass, jobjectArray places, jobjectArray ids, jobjectArray titles, jobjectArray records,
                                                jobjectArray heldPlaces, jobjectArray heldIds, jobjectArray heldRecords) {
    return Guarded(env, [&]() -> jintArray {
        const std::vector<std::string> place = FromJava(env, places), id = FromJava(env, ids), title = FromJava(env, titles), record = FromJava(env, records);
        const std::vector<std::string> held_place = FromJava(env, heldPlaces), held_id = FromJava(env, heldIds), held_record = FromJava(env, heldRecords);
        std::vector<Library::PublishedGame> published;
        for (std::size_t i = 0; i < id.size(); ++i) {
            published.push_back({place.at(i), id[i], title.at(i), record.at(i)});
        }
        std::vector<Library::HeldGame> held;
        for (std::size_t i = 0; i < held_id.size(); ++i) {
            held.push_back({held_place.at(i), held_id[i], held_record.at(i)});
        }
        const std::vector<std::size_t> missing = Library::MissingGames(published, held);
        const std::vector<jint> at(missing.begin(), missing.end());
        const jintArray out = env->NewIntArray(static_cast<jsize>(at.size()));
        if (out != nullptr) {
            env->SetIntArrayRegion(out, 0, static_cast<jsize>(at.size()), at.data());
        }
        return out;
    });
}

// ---- anki/decks.h ----

JNIEXPORT jobjectArray JNICALL LOGIC(otherDecks)(JNIEnv* env, jclass, jstring usual, jobjectArray set) {
    return ToJava(env, Anki::OtherDecks(FromJava(env, usual), FromJava(env, set)));
}

// ---- anki/field_style.h ----

JNIEXPORT jboolean JNICALL LOGIC(takesStyle)(JNIEnv* env, jclass, jstring field_template) {
    return Anki::TakesStyle(FromJava(env, field_template));
}
JNIEXPORT jboolean JNICALL LOGIC(hasFieldMark)(JNIEnv* env, jclass, jstring style, jboolean word, jstring mark) {
    return Anki::HasMark(FromJava(env, style), word, FromJava(env, mark));
}
JNIEXPORT jstring JNICALL LOGIC(toggleFieldMark)(JNIEnv* env, jclass, jstring style, jboolean word, jstring mark) {
    return ToJava(env, Anki::ToggleMark(FromJava(env, style), word, FromJava(env, mark)));
}
JNIEXPORT jstring JNICALL LOGIC(highlightColour)(JNIEnv* env, jclass, jstring name) {
    return ToJava(env, std::string(Anki::HighlightColour(FromJava(env, name))));
}
JNIEXPORT jstring JNICALL LOGIC(styleWord)(JNIEnv* env, jclass, jstring sentence, jstring style) {
    return ToJava(env, Anki::StyleWord(FromJava(env, sentence), FromJava(env, style)));
}
JNIEXPORT jstring JNICALL LOGIC(styleField)(JNIEnv* env, jclass, jstring value, jstring style) {
    return ToJava(env, Anki::StyleField(FromJava(env, value), FromJava(env, style)));
}

// ---- anki/card_template.h ----

JNIEXPORT jstring JNICALL LOGIC(cardPage)(JNIEnv* env, jclass, jstring front, jstring back, jstring name, jstring css, jobjectArray fields,
                                          jboolean back_side) {
    const Anki::CardType type{FromJava(env, name), FromJava(env, front), FromJava(env, back)};
    return ToJava(env, Anki::CardPage(type, FromJava(env, css), NoteFieldsFrom(env, fields), back_side));
}
JNIEXPORT jstring JNICALL LOGIC(fieldsPage)(JNIEnv* env, jclass, jobjectArray fields) {
    return ToJava(env, Anki::FieldsPage(NoteFieldsFrom(env, fields)));
}
JNIEXPORT jboolean JNICALL LOGIC(cardHasScript)(JNIEnv* env, jclass, jstring front, jstring back) {
    return Anki::HasScript({{}, FromJava(env, front), FromJava(env, back)});
}

// ---- text/pitch.h ----

JNIEXPORT jint JNICALL LOGIC(pitchPosition)(JNIEnv* env, jclass, jstring written, jstring reading) {
    return Text::PitchPosition(FromJava(env, written), FromJava(env, reading));
}

// ---- anki/refusals.h ----

/// The kind of the refusal as a number, then the name it is about, if it is about one.
JNIEXPORT jstring JNICALL LOGIC(ankiRefusal)(JNIEnv* env, jclass, jstring said, jstring deck, jstring note_type) {
    const Anki::Advice advice = Anki::RefusalAdvice(FromJava(env, said), FromJava(env, deck), FromJava(env, note_type));
    return ToJava(env, std::to_string(static_cast<int>(advice.kind)) + advice.name);
}

// ---- reader/lookup/dictionary_titles.h ----

JNIEXPORT jint JNICALL LOGIC(namedDictionary)(JNIEnv* env, jclass, jstring wanted, jobjectArray names) {
    return ReaderLookup::NamedDictionary(FromJava(env, wanted), FromJava(env, names));
}

JNIEXPORT jstring JNICALL LOGIC(kindOfTitle)(JNIEnv* env, jclass, jstring title) {
    return ToJava(env, ReaderLookup::KindOfTitle(FromJava(env, title)));
}

JNIEXPORT jstring JNICALL LOGIC(categoryOfTitle)(JNIEnv* env, jclass, jstring title) {
    return ToJava(env, ReaderLookup::CategoryOfTitle(FromJava(env, title)));
}

// ---- library/console_rules.h ----

JNIEXPORT jboolean JNICALL LOGIC(takesCrt)(JNIEnv* env, jclass, jstring console) {
    return Library::TakesCrt(FromJava(env, console));
}

// ---- popup_rules/popup_custom.h ----

namespace {
PopupCustom::Values PopupValues(JNIEnv* env, jstring font, jstring ground, jstring text, jstring highlight) {
    const auto colour = [env](jstring of) { return PopupCustom::Colour::Of(FromJava(env, of)); };
    return {FromJava(env, font), colour(ground), colour(text), colour(highlight)};
}
} // namespace

JNIEXPORT jstring JNICALL LOGIC(popupOffered)(JNIEnv* env, jclass, jstring css, jstring font, jstring ground, jstring text, jstring highlight) {
    return Guarded(env, [&] {
        return ToJava(env, PopupCustom::OfferedJson(PopupValues(env, font, ground, text, highlight), PopupCustom::OwnOf(FromJava(env, css))));
    });
}

JNIEXPORT jstring JNICALL LOGIC(popupCustomCss)(JNIEnv* env, jclass, jstring css, jstring font, jstring ground, jstring text, jstring highlight) {
    return Guarded(env, [&] {
        return ToJava(env, PopupCustom::Css(PopupValues(env, font, ground, text, highlight), PopupCustom::OwnOf(FromJava(env, css))));
    });
}

JNIEXPORT jboolean JNICALL LOGIC(popupTextFits)(JNIEnv* env, jclass, jstring css, jstring ground, jstring text) {
    return PopupCustom::TextFits({{}, PopupCustom::Colour::Of(FromJava(env, ground)), PopupCustom::Colour::Of(FromJava(env, text)), {}},
                                 PopupCustom::OwnOf(FromJava(env, css)));
}

// ---- stats/reading_time.h ----

JNIEXPORT jlongArray JNICALL LOGIC(readingCredits)(JNIEnv* env, jclass, jlongArray times, jintArray characters, jlongArray sessions,
                                                   jlongArray lookups, jlong idle, jlong only) {
    return Guarded(env, [&]() -> jlongArray {
        const jsize count = env->GetArrayLength(times);
        std::vector<jlong> ts(static_cast<std::size_t>(count)), session(ts.size());
        std::vector<jint> chars(ts.size());
        env->GetLongArrayRegion(times, 0, count, ts.data());
        env->GetIntArrayRegion(characters, 0, count, chars.data());
        env->GetLongArrayRegion(sessions, 0, count, session.data());
        std::vector<jlong> looked(static_cast<std::size_t>(env->GetArrayLength(lookups)));
        env->GetLongArrayRegion(lookups, 0, static_cast<jsize>(looked.size()), looked.data());
        if (env->ExceptionCheck()) {
            return nullptr; // arrays of different lengths
        }
        std::vector<ReadingTime::Line> lines(ts.size());
        for (std::size_t i = 0; i < lines.size(); ++i) {
            lines[i] = {ts[i], chars[i], session[i]};
        }
        const std::vector<std::int64_t> credits = ReadingTime::CreditLines(
            lines, {looked.begin(), looked.end()}, idle, only < 0 ? std::nullopt : std::optional<std::int64_t>(only));
        const std::vector<jlong> given(credits.begin(), credits.end());
        const jlongArray out = env->NewLongArray(count);
        if (out != nullptr) {
            env->SetLongArrayRegion(out, 0, count, given.data());
        }
        return out;
    });
}

JNIEXPORT jlong JNICALL LOGIC(lineLimit)(JNIEnv*, jclass, jint characters, jlong idle) {
    return ReadingTime::LineLimit(characters, idle);
}

// ---- stats/reading_history.h ----

JNIEXPORT jlong JNICALL LOGIC(keepDeletedMs)(JNIEnv*, jclass) {
    return ReadingHistory::KeepDeletedMs;
}

JNIEXPORT jboolean JNICALL LOGIC(isTooFast)(JNIEnv*, jclass, jlong characters, jlong active_ms) {
    return ReadingHistory::IsTooFast(characters, active_ms) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jobjectArray JNICALL LOGIC(graphColumns)(JNIEnv* env, jclass, jstring first_day, jstring last_day, jstring month) {
    return Guarded(env, [&]() -> jobjectArray {
        return ToJava(env, ReadingHistory::GraphColumns(FromJava(env, first_day), FromJava(env, last_day), FromJava(env, month)));
    });
}

JNIEXPORT jlong JNICALL LOGIC(graphTop)(JNIEnv*, jclass, jlong most) {
    return ReadingHistory::GraphTop(most);
}

JNIEXPORT jint JNICALL LOGIC(graphDots)(JNIEnv*, jclass, jlong value, jlong top, jint rows) {
    return ReadingHistory::GraphDots(value, top, rows);
}

JNIEXPORT jobjectArray JNICALL LOGIC(historyRows)(JNIEnv* env, jclass, jobjectArray keys, jbooleanArray others, jboolean always_grouped) {
    return Guarded(env, [&]() -> jobjectArray {
        std::vector<ReadingHistory::Record> records;
        for (const std::string& key : FromJava(env, keys)) {
            records.push_back({key, false});
        }
        std::vector<jboolean> other(records.size());
        env->GetBooleanArrayRegion(others, 0, static_cast<jsize>(other.size()), other.data());
        for (std::size_t at = 0; at < records.size(); ++at) {
            records[at].other = other[at] != JNI_FALSE;
        }
        const auto rows = ReadingHistory::Rows(records, always_grouped != JNI_FALSE);
        const jobjectArray out = env->NewObjectArray(static_cast<jsize>(rows.size()), env->FindClass("[I"), nullptr);
        for (std::size_t at = 0; out != nullptr && at < rows.size(); ++at) {
            std::vector<jint> row{static_cast<jint>(rows[at].kind), rows[at].under ? 1 : 0};
            row.insert(row.end(), rows[at].records.begin(), rows[at].records.end());
            const jintArray one = env->NewIntArray(static_cast<jsize>(row.size()));
            if (one == nullptr) {
                return nullptr;
            }
            env->SetIntArrayRegion(one, 0, static_cast<jsize>(row.size()), row.data());
            env->SetObjectArrayElement(out, static_cast<jsize>(at), one);
            env->DeleteLocalRef(one);
        }
        return out;
    });
}

// ---- library/scan_rules.h ----

JNIEXPORT jobjectArray JNICALL LOGIC(gameTypes)(JNIEnv* env, jclass, jstring console) {
    return ToJava(env, Library::GameTypes(FromJava(env, console)));
}

JNIEXPORT jobjectArray JNICALL LOGIC(sheetsFor)(JNIEnv* env, jclass, jstring path, jobjectArray types) {
    return ToJava(env, Library::SheetsFor(FromJava(env, path), FromJava(env, types)));
}

// ---- reader/lookup/deinflector.h ----

JNIEXPORT jint JNICALL LOGIC(wordClass)(JNIEnv* env, jclass, jstring rules) {
    return ReaderLookup::WordClass::Parse(FromJava(env, rules));
}

JNIEXPORT jobjectArray JNICALL LOGIC(listedSpellings)(JNIEnv* env, jclass, jstring definition) {
    return Guarded(env, [&] { return ToJava(env, ReaderLookup::ListedSpellings(FromJava(env, definition))); });
}

JNIEXPORT jobjectArray JNICALL LOGIC(readFrequency)(JNIEnv* env, jclass, jstring json) {
    return Guarded(env, [&]() -> jobjectArray {
        const auto entry = ReaderLookup::ReadFrequency(FromJava(env, json));
        if (!entry) {
            return nullptr;
        }
        return ToJava(env, std::vector<std::string>{entry->reading, entry->number ? ReaderLookup::FrequencyNumber(*entry->number) : std::string(),
                                                    entry->display});
    });
}

JNIEXPORT jobjectArray JNICALL LOGIC(wordForms)(JNIEnv* env, jclass, jstring expression, jstring reading) {
    return Guarded(env, [&]() -> jobjectArray {
        const auto forms = ReaderLookup::WordForms(Jni::Units(env, expression), Jni::Units(env, reading));
        const jobjectArray out = env->NewObjectArray(static_cast<jsize>(forms.size()), env->FindClass("java/lang/String"), nullptr);
        for (jsize at = 0; at < static_cast<jsize>(forms.size()); ++at) {
            env->SetObjectArrayElement(out, at, ToJava(env, forms[static_cast<std::size_t>(at)]));
        }
        return out;
    });
}

JNIEXPORT jboolean JNICALL LOGIC(isFunctionWord)(JNIEnv* env, jclass, jstring expression, jstring reading) {
    return ReaderLookup::IsFunctionWord(Jni::Units(env, expression), Jni::Units(env, reading)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL LOGIC(isWorthListing)(JNIEnv* env, jclass, jstring expression, jstring reading, jboolean is_name,
                                                 jlong rank, jlong common_rank) {
    return ReaderLookup::IsWorthListing(Jni::Units(env, expression), Jni::Units(env, reading), is_name == JNI_TRUE,
                                        rank > 0 ? std::optional<std::int64_t>(rank) : std::nullopt, common_rank)
               ? JNI_TRUE
               : JNI_FALSE;
}

std::vector<ReaderLookup::Token> TokensOf(const std::u16string& text) {
    const ReaderLookup::Tokenizer* tokenizer = ReaderLookup::Tokenizer::BuiltIn();
    return tokenizer != nullptr ? tokenizer->Read(text) : std::vector<ReaderLookup::Token>{};
}

jintArray Ints(JNIEnv* env, const std::vector<jint>& numbers) {
    const jintArray out = env->NewIntArray(static_cast<jsize>(numbers.size()));
    if (out != nullptr) {
        env->SetIntArrayRegion(out, 0, static_cast<jsize>(numbers.size()), numbers.data());
    }
    return out;
}

// `numbers`: six for each match (offset, length, rank, kana rank, inflections, flags: 1 scored, 2
// scoped). `names`: the headword and reading of each, every one ended by a separator; the matches
// refer to it.
std::vector<ReaderLookup::SplitMatch> MatchesOf(JNIEnv* env, jlongArray numbers, const std::u16string& names) {
    std::vector<jlong> figures(static_cast<std::size_t>(env->GetArrayLength(numbers)));
    env->GetLongArrayRegion(numbers, 0, static_cast<jsize>(figures.size()), figures.data());
    std::size_t at = 0;
    const auto next = [&]() -> std::u16string_view {
        const std::size_t end = std::min(names.find(u'\x1F', at), names.size());
        const std::u16string_view name = std::u16string_view(names).substr(at, end - at);
        at = std::min(end + 1, names.size());
        return name;
    };
    std::vector<ReaderLookup::SplitMatch> matches;
    matches.reserve(figures.size() / 6);
    for (std::size_t i = 0; i + 5 < figures.size(); i += 6) {
        ReaderLookup::SplitMatch match;
        match.offset = static_cast<int>(figures[i]);
        match.length = static_cast<int>(figures[i + 1]);
        match.rank = figures[i + 2];
        match.kana_rank = figures[i + 3];
        match.inflections = static_cast<int>(figures[i + 4]);
        match.scored = (figures[i + 5] & 1) != 0;
        match.scoped = (figures[i + 5] & 2) != 0;
        match.expression = next();
        match.reading = next();
        matches.push_back(match);
    }
    return matches;
}

JNIEXPORT jintArray JNICALL LOGIC(placesToLookUp)(JNIEnv* env, jclass, jstring text, jint from) {
    return Guarded(env, [&]() -> jintArray {
        const std::u16string line = Jni::Units(env, text);
        const std::vector<int> places = ReaderLookup::PlacesToLookUp(TokensOf(line), static_cast<int>(line.size()), from);
        return Ints(env, {places.begin(), places.end()});
    });
}

JNIEXPORT jintArray JNICALL LOGIC(placesLeft)(JNIEnv* env, jclass, jstring text, jint from, jlongArray numbers, jstring words) {
    return Guarded(env, [&]() -> jintArray {
        const std::u16string names = Jni::Units(env, words);
        std::vector<jint> out;
        for (const ReaderLookup::SplitPlace& place :
             ReaderLookup::PlacesLeft(TokensOf(Jni::Units(env, text)), MatchesOf(env, numbers, names), from)) {
            out.insert(out.end(), {place.offset, place.length});
        }
        return Ints(env, out);
    });
}

JNIEXPORT jintArray JNICALL LOGIC(orderMatches)(JNIEnv* env, jclass, jstring text, jlongArray numbers, jstring words) {
    return Guarded(env, [&]() -> jintArray {
        const std::u16string line = Jni::Units(env, text);
        const std::u16string names = Jni::Units(env, words);
        const std::vector<int> order = ReaderLookup::OrderMatches(line, MatchesOf(env, numbers, names), TokensOf(line));
        return Ints(env, {order.begin(), order.end()});
    });
}

// Gives the first and last unit of each word.
JNIEXPORT jintArray JNICALL LOGIC(splitWords)(JNIEnv* env, jclass, jstring text, jbooleanArray readable, jint from,
                                              jlongArray numbers, jstring words, jboolean tokens) {
    return Guarded(env, [&]() -> jintArray {
        const std::u16string line = Jni::Units(env, text);
        const std::u16string names = Jni::Units(env, words);
        std::vector<jboolean> readable_units(static_cast<std::size_t>(env->GetArrayLength(readable)));
        env->GetBooleanArrayRegion(readable, 0, static_cast<jsize>(readable_units.size()), readable_units.data());
        std::vector<jint> out;
        for (const ReaderLookup::SplitSpan& span : ReaderLookup::SplitWords(
                 line, MatchesOf(env, numbers, names), std::vector<bool>(readable_units.begin(), readable_units.end()), from,
                 tokens == JNI_TRUE ? TokensOf(line) : std::vector<ReaderLookup::Token>{})) {
            out.insert(out.end(), {span.first, span.last});
        }
        return Ints(env, out);
    });
}

JNIEXPORT jint JNICALL LOGIC(movedStart)(JNIEnv* env, jclass, jstring text, jbooleanArray readable, jint first, jint last, jint by,
                                         jint longest) {
    return Guarded(env, [&]() -> jint {
        std::vector<jboolean> units(static_cast<std::size_t>(env->GetArrayLength(readable)));
        env->GetBooleanArrayRegion(readable, 0, static_cast<jsize>(units.size()), units.data());
        return ReaderLookup::MovedStart(Jni::Units(env, text), std::vector<bool>(units.begin(), units.end()), first, last, by, longest);
    });
}

// For each candidate its term, then its conditions as one character with every reason after a
// separator: far fewer calls into Java than an object for each.
JNIEXPORT jobjectArray JNICALL LOGIC(deinflect)(JNIEnv* env, jclass, jstring source, jstring following) {
    return Guarded(env, [&]() -> jobjectArray {
        static const ReaderLookup::Deinflector deinflector;
        const auto found = deinflector.Deinflect(Jni::Units(env, source), Jni::Units(env, following));
        const jobjectArray out =
            env->NewObjectArray(static_cast<jsize>(found.size() * 2), env->FindClass("java/lang/String"), nullptr);
        jsize at = 0;
        for (const ReaderLookup::Deinflection& candidate : found) {
            std::u16string how(1, static_cast<char16_t>(candidate.conditions));
            for (const std::u16string& reason : candidate.reasons) {
                (how += u'\x1F') += reason;
            }
            for (const std::u16string& text : {candidate.term, how}) {
                const jstring part = ToJava(env, text);
                env->SetObjectArrayElement(out, at++, part);
                env->DeleteLocalRef(part);
            }
        }
        return out;
    });
}

// A looked-up word's pieces in the text: for each its text, then what it says, each after a separator.
JNIEXPORT jobjectArray JNICALL LOGIC(inflectionParts)(JNIEnv* env, jclass, jstring source, jstring expression, jstring reading,
                                                      jobjectArray reasons) {
    return Guarded(env, [&]() -> jobjectArray {
        static const ReaderLookup::Deinflector deinflector;
        std::vector<std::u16string> names;
        for (jsize at = 0; at < env->GetArrayLength(reasons); ++at) {
            const auto name = static_cast<jstring>(env->GetObjectArrayElement(reasons, at));
            names.push_back(Jni::Units(env, name));
            env->DeleteLocalRef(name);
        }
        const auto parts = deinflector.PartsOf(Jni::Units(env, source), Jni::Units(env, expression), Jni::Units(env, reading), names);
        const jobjectArray out = env->NewObjectArray(static_cast<jsize>(parts.size()), env->FindClass("java/lang/String"), nullptr);
        for (jsize at = 0; at < static_cast<jsize>(parts.size()); ++at) {
            const ReaderLookup::InflectionPart& part = parts[static_cast<std::size_t>(at)];
            std::u16string text = part.text;
            for (const std::u16string& name : part.names) {
                (text += u'\x1F') += name;
            }
            const jstring one = ToJava(env, text);
            env->SetObjectArrayElement(out, at, one);
            env->DeleteLocalRef(one);
        }
        return out;
    });
}

// ---- reader/desktop/steam_bridge.h ----

JNIEXPORT jboolean JNICALL LOGIC(steamController)(JNIEnv*, jclass, jint vendor, jint product) {
    return Steam::IsSteamController(static_cast<unsigned>(vendor), static_cast<unsigned>(product));
}

// The order of these numbers is SteamPad.Tuning's, here and in steamReport.
JNIEXPORT jdoubleArray JNICALL LOGIC(steamTuning)(JNIEnv* env, jclass) {
    const Steam::Tuning usual;
    const jdouble numbers[] = {usual.swipe_pixels, usual.acceleration, usual.smoothing, usual.scroll_notches,
                               usual.trackball ? 1.0 : 0.0, usual.friction, usual.haptics ? 1.0 : 0.0,
                               usual.tick_pixels, static_cast<jdouble>(usual.tick_micros),
                               static_cast<jdouble>(usual.click_micros)};
    const jdoubleArray out = env->NewDoubleArray(static_cast<jsize>(std::size(numbers)));
    env->SetDoubleArrayRegion(out, 0, static_cast<jsize>(std::size(numbers)), numbers);
    return out;
}

JNIEXPORT jbyteArray JNICALL LOGIC(steamPad)(JNIEnv* env, jclass) {
    const jbyteArray state = env->NewByteArray(static_cast<jsize>(sizeof(Steam::Pad)));
    PadTo(env, Steam::Pad{}, state);
    return state;
}

JNIEXPORT jint JNICALL LOGIC(steamReport)(JNIEnv* env, jclass, jbyteArray state, jbyteArray data, jint size,
                                          jdoubleArray tuning, jintArray events) {
    return Guarded(env, [&]() -> jint {
        std::array<jbyte, 64> report{};
        const jsize length = std::min({size, env->GetArrayLength(data), static_cast<jsize>(report.size())});
        env->GetByteArrayRegion(data, 0, std::max(length, 0), report.data());
        std::array<jdouble, 10> n{};
        env->GetDoubleArrayRegion(tuning, 0, static_cast<jsize>(n.size()), n.data());
        Steam::Tuning feel;
        feel.swipe_pixels = n[0];
        feel.acceleration = n[1];
        feel.smoothing = n[2];
        feel.scroll_notches = n[3];
        feel.trackball = n[4] != 0;
        feel.friction = n[5];
        feel.haptics = n[6] != 0;
        feel.tick_pixels = n[7];
        feel.tick_micros = static_cast<int>(n[8]);
        feel.click_micros = static_cast<int>(n[9]);
        Steam::Pad pad = PadFrom(env, state);
        pad.SetTuning(feel);
        SteamEvents said;
        if (!pad.Report(reinterpret_cast<const std::uint8_t*>(report.data()), static_cast<std::size_t>(std::max(length, 0)), said)) {
            return -1;
        }
        Steam::Pulse pulse{};
        while (pad.TakePulse(pulse)) {
            said.Add(6, pulse.side, pulse.micros);
        }
        PadTo(env, pad, state);
        return said.To(env, events);
    });
}

JNIEXPORT jint JNICALL LOGIC(steamRelease)(JNIEnv* env, jclass, jbyteArray state, jintArray events) {
    return Guarded(env, [&]() -> jint {
        Steam::Pad pad = PadFrom(env, state);
        SteamEvents said;
        pad.Release(said);
        PadTo(env, pad, state);
        return said.To(env, events);
    });
}

JNIEXPORT jbyteArray JNICALL LOGIC(steamLizardOff)(JNIEnv* env, jclass) {
    return Bytes(env, Steam::LizardOff.data(), Steam::LizardOff.size(), static_cast<jsize>(Steam::FeatureLength));
}

JNIEXPORT jbyteArray JNICALL LOGIC(steamHaptic)(JNIEnv* env, jclass, jint side, jint micros, jint length) {
    const auto message = Steam::HapticMessage({side, micros});
    return Bytes(env, message.data(), message.size(), length);
}

// ---- scripts/script_store.h ----

JNIEXPORT jint JNICALL LOGIC(scriptApi)(JNIEnv*, jclass) {
    return ScriptStore::Api;
}

JNIEXPORT jstring JNICALL LOGIC(scriptTitleId)(JNIEnv* env, jclass, jstring file_name, jstring pattern) {
    return OrNull(env, ScriptStore::TitleIdOf(FromJava(env, file_name), FromJava(env, pattern)));
}

JNIEXPORT jobjectArray JNICALL LOGIC(scriptDescription)(JNIEnv* env, jclass, jstring source) {
    const auto said = ScriptStore::Describe(FromJava(env, source));
    return ToJava(env, std::vector{said.title, said.reads, said.version, said.audio, said.touch, said.buttons, said.console});
}

JNIEXPORT jstring JNICALL LOGIC(scriptConsoleRead)(JNIEnv* env, jclass, jstring source) {
    return ToJava(env, ScriptStore::ConsoleReadBy(FromJava(env, source)));
}

JNIEXPORT jobjectArray JNICALL LOGIC(scriptList)(JNIEnv* env, jclass, jbyteArray json, jstring pattern, jboolean engines,
                                                 jobjectArray problem) {
    return Guarded(env, [&]() -> jobjectArray {
        std::string error;
        const auto index = ScriptStore::ParseIndex(Jni::Bytes(env, json), FromJava(env, pattern), error);
        if (!index) {
            env->SetObjectArrayElement(problem, 0, ToJava(env, error));
            return nullptr;
        }
        const auto& entries = engines ? index->engines : index->entries;
        return Rows(env, entries, [](const ScriptStore::Entry& entry) { return Strings(entry); });
    });
}

JNIEXPORT jint JNICALL LOGIC(scriptState)(JNIEnv* env, jclass, jint api, jstring sha256, jbyteArray user,
                                          jbyteArray bundled, jstring recorded) {
    return static_cast<jint>(ScriptStore::StateOf(api, FromJava(env, sha256), Given(env, user), Given(env, bundled),
                                                  FromJava(env, recorded)));
}

JNIEXPORT void JNICALL LOGIC(scriptsRecover)(JNIEnv* env, jclass, jstring dir, jstring pattern) {
    Guarded(env, [&] { FolderOf(env, dir, pattern).Recover(); });
}

JNIEXPORT jstring JNICALL LOGIC(scriptsRecorded)(JNIEnv* env, jclass, jstring dir, jstring id) {
    return Guarded(env, [&] { return ToJava(env, FolderOf(env, dir, nullptr).Recorded(FromJava(env, id))); });
}

JNIEXPORT jstring JNICALL LOGIC(scriptsInstall)(JNIEnv* env, jclass, jstring dir, jstring pattern, jobjectArray entry,
                                                jobjectArray names, jobjectArray bytes) {
    return Guarded(env, [&] {
        const auto files = FilesFrom(env, names, bytes);
        return ToJava(env, FolderOf(env, dir, pattern).Install(EntryFrom(env, entry), {files.begin(), files.end()}));
    });
}

JNIEXPORT jboolean JNICALL LOGIC(scriptsNeedNames)(JNIEnv* env, jclass, jstring dir, jobjectArray entry) {
    return Guarded(env, [&]() -> jboolean { return FolderOf(env, dir, nullptr).NeedsNames(EntryFrom(env, entry)); });
}

JNIEXPORT jstring JNICALL LOGIC(scriptsInstallNames)(JNIEnv* env, jclass, jstring dir, jobjectArray entry, jbyteArray bytes) {
    return Guarded(env, [&] {
        return ToJava(env, FolderOf(env, dir, nullptr).InstallNames(EntryFrom(env, entry), Jni::Bytes(env, bytes)));
    });
}

JNIEXPORT jobjectArray JNICALL LOGIC(scriptsInstallFiles)(JNIEnv* env, jclass, jstring dir, jstring pattern,
                                                          jobjectArray names, jobjectArray bytes, jobjectArray problems) {
    return Guarded(env, [&] {
        const auto taken = FolderOf(env, dir, pattern).InstallFiles(FilesFrom(env, names, bytes));
        for (std::size_t i = 0; i < taken.problems.size(); ++i) {
            env->SetObjectArrayElement(problems, static_cast<jsize>(i), ToJava(env, taken.problems[i]));
        }
        return ToJava(env, taken.installed);
    });
}

JNIEXPORT jboolean JNICALL LOGIC(scriptsRemove)(JNIEnv* env, jclass, jstring dir, jstring pattern, jstring id) {
    return Guarded(env, [&]() -> jboolean { return FolderOf(env, dir, pattern).Remove(FromJava(env, id)); });
}

// ---- cores/core_index.h, cores/core_folder.h, cores/ed25519.h ----

JNIEXPORT jstring JNICALL LOGIC(coreListKey)(JNIEnv* env, jclass) {
    return ToJava(env, Cores::PublicIndexKeyHex);
}

JNIEXPORT jboolean JNICALL LOGIC(coreListSigned)(JNIEnv* env, jclass, jbyteArray list, jstring signature, jstring key) {
    return Cores::VerifyEd25519Hex(Jni::Bytes(env, list), FromJava(env, signature), FromJava(env, key));
}

JNIEXPORT jobjectArray JNICALL LOGIC(coreList)(JNIEnv* env, jclass, jstring json, jobjectArray problem) {
    return Guarded(env, [&]() -> jobjectArray {
        std::string error;
        const auto cores = Cores::ParseIndex(FromJava(env, json), error);
        if (!cores) {
            env->SetObjectArrayElement(problem, 0, ToJava(env, error));
            return nullptr;
        }
        return Rows(env, *cores, [](const Cores::IndexCore& core) { return Strings(core); });
    });
}

JNIEXPORT jint JNICALL LOGIC(corePick)(JNIEnv* env, jclass, jintArray api_versions, jobjectArray min_programs,
                                       jbooleanArray offered, jstring program, jobjectArray needs) {
    return Guarded(env, [&]() -> jint {
        const std::vector<std::string> programs = FromJava(env, min_programs);
        std::vector<jint> versions(programs.size());
        std::vector<jboolean> here(programs.size());
        env->GetIntArrayRegion(api_versions, 0, static_cast<jsize>(programs.size()), versions.data());
        env->GetBooleanArrayRegion(offered, 0, static_cast<jsize>(programs.size()), here.data());
        Cores::IndexCore core;
        for (std::size_t i = 0; i < programs.size(); ++i) {
            Cores::Release release;
            release.api_version = versions[i];
            release.min_program = programs[i];
            if (here[i]) {
                release.platforms.emplace("here", Cores::Asset{});
            }
            core.releases.push_back(std::move(release));
        }
        const Cores::Pick pick = Cores::PickRelease(core, "here", FromJava(env, program));
        env->SetObjectArrayElement(needs, 0, ToJava(env, pick.needs_program));
        return pick.release == nullptr ? -1 : static_cast<jint>(pick.release - core.releases.data());
    });
}

JNIEXPORT jboolean JNICALL LOGIC(coreRuns)(JNIEnv* env, jclass, jint api_version, jstring min_program, jstring program) {
    return Guarded(env, [&]() -> jboolean {
        return api_version == Cores::CoreApiVersion && Cores::SupportsCore(FromJava(env, program), FromJava(env, min_program));
    });
}

JNIEXPORT jboolean JNICALL LOGIC(newerVersion)(JNIEnv* env, jclass, jstring there, jstring here) {
    return Cores::NewerVersion(FromJava(env, there), FromJava(env, here));
}

JNIEXPORT jlong JNICALL LOGIC(coreSpaceNeeded)(JNIEnv*, jclass, jlong size, jlong unpacked) {
    return Cores::SpaceNeeded(size, unpacked);
}

JNIEXPORT jlong JNICALL LOGIC(coreUnpackedLimit)(JNIEnv*, jclass, jlong unpacked) {
    return Cores::UnpackedLimit(unpacked);
}

JNIEXPORT jobjectArray JNICALL LOGIC(coreZipPaths)(JNIEnv* env, jclass, jobjectArray names, jlongArray sizes, jlong limit,
                                                   jobjectArray problem) {
    return Guarded(env, [&]() -> jobjectArray {
        std::vector<Cores::ZipEntry> entries;
        for (std::string& name : FromJava(env, names)) {
            jlong size = 0;
            env->GetLongArrayRegion(sizes, static_cast<jsize>(entries.size()), 1, &size);
            entries.push_back({std::move(name), size});
        }
        const Cores::ZipPlan plan = Cores::PlanUnpack(entries, limit);
        if (!plan.error.empty()) {
            env->SetObjectArrayElement(problem, 0, ToJava(env, plan.error));
            return nullptr;
        }
        return ToJava(env, plan.paths);
    });
}

JNIEXPORT jint JNICALL LOGIC(coreJsonEntry)(JNIEnv* env, jclass, jobjectArray names) {
    return Cores::CoreJsonEntry(FromJava(env, names));
}

JNIEXPORT jstring JNICALL LOGIC(coreNoJson)(JNIEnv* env, jclass) {
    return ToJava(env, Cores::NoCoreJson);
}

JNIEXPORT jobjectArray JNICALL LOGIC(coreCheckJson)(JNIEnv* env, jclass, jstring json, jobjectArray problem) {
    return Guarded(env, [&] {
        Cores::PackedCore core;
        const std::string error = Cores::CheckCoreJson(FromJava(env, json), core);
        return CoreOr(env, core, error, problem);
    });
}

JNIEXPORT jobjectArray JNICALL LOGIC(coreCheck)(JNIEnv* env, jclass, jstring folder, jstring want_id, jstring program,
                                                jobjectArray problem) {
    return Guarded(env, [&] {
        Cores::PackedCore core;
        const std::string error = Cores::CheckCore(FromJava(env, folder), FromJava(env, want_id), FromJava(env, program), core);
        return CoreOr(env, core, error, problem);
    });
}

JNIEXPORT void JNICALL LOGIC(coreMarkLocal)(JNIEnv* env, jclass, jstring folder) {
    Guarded(env, [&] { Cores::MarkLocal(FromJava(env, folder)); });
}

JNIEXPORT jboolean JNICALL LOGIC(coreUsableId)(JNIEnv* env, jclass, jstring id) {
    return Cores::UsableId(FromJava(env, id));
}

JNIEXPORT jobjectArray JNICALL LOGIC(coresInstalled)(JNIEnv* env, jclass, jstring dir) {
    return Guarded(env, [&] {
        return Rows(env, Cores::CoresFolder(FromJava(env, dir)).Installed(), [](const auto& core) { return Strings(core.second); });
    });
}

JNIEXPORT jstring JNICALL LOGIC(coresPlace)(JNIEnv* env, jclass, jstring dir, jstring id) {
    return Guarded(env, [&] { return ToJava(env, Cores::CoresFolder(FromJava(env, dir)).Place(FromJava(env, id))); });
}

JNIEXPORT jstring JNICALL LOGIC(coresRemove)(JNIEnv* env, jclass, jstring dir, jstring id) {
    return Guarded(env, [&] { return ToJava(env, Cores::CoresFolder(FromJava(env, dir)).Remove(FromJava(env, id))); });
}

JNIEXPORT jstring JNICALL LOGIC(coresRollBack)(JNIEnv* env, jclass, jstring dir, jstring id) {
    return Guarded(env, [&] { return ToJava(env, Cores::CoresFolder(FromJava(env, dir)).RollBack(FromJava(env, id))); });
}

JNIEXPORT jint JNICALL LOGIC(coresPrevious)(JNIEnv* env, jclass, jstring dir, jstring id) {
    return Guarded(env, [&]() -> jint { return Cores::CoresFolder(FromJava(env, dir)).Previous(FromJava(env, id)).value_or(-1); });
}

JNIEXPORT jobjectArray JNICALL LOGIC(coresApplyPending)(JNIEnv* env, jclass, jstring dir) {
    return Guarded(env, [&] { return ToJava(env, Cores::CoresFolder(FromJava(env, dir)).ApplyPending()); });
}

JNIEXPORT void JNICALL LOGIC(coresMarkLoading)(JNIEnv* env, jclass, jstring dir, jstring id, jboolean on) {
    Guarded(env, [&] { Cores::CoresFolder(FromJava(env, dir)).MarkLoading(FromJava(env, id), on); });
}

JNIEXPORT jboolean JNICALL LOGIC(coresCrashedLoading)(JNIEnv* env, jclass, jstring dir, jstring id) {
    return Guarded(env, [&]() -> jboolean { return Cores::CoresFolder(FromJava(env, dir)).CrashedLoading(FromJava(env, id)); });
}

// ---- ocr/ocr_text.h ----

JNIEXPORT jobjectArray JNICALL LOGIC(ocrClean)(JNIEnv* env, jclass, jintArray glyphs, jintArray lengths, jbooleanArray upright,
                                               jint width, jint height, jobjectArray boxes) {
    return Guarded(env, [&]() -> jobjectArray {
        std::vector<jint> numbers(static_cast<std::size_t>(env->GetArrayLength(glyphs)));
        env->GetIntArrayRegion(glyphs, 0, static_cast<jsize>(numbers.size()), numbers.data());
        std::vector<jint> counts(static_cast<std::size_t>(env->GetArrayLength(lengths)));
        env->GetIntArrayRegion(lengths, 0, static_cast<jsize>(counts.size()), counts.data());
        std::vector<jboolean> columns(counts.size());
        env->GetBooleanArrayRegion(upright, 0, static_cast<jsize>(columns.size()), columns.data());
        std::vector<Ocr::Line> lines(counts.size());
        std::size_t at = 0;
        for (std::size_t i = 0; i < lines.size(); ++i) {
            lines[i].upright = columns[i] != JNI_FALSE;
            for (jint n = 0; n < counts[i]; ++n, at += 5) {
                lines[i].glyphs.push_back({static_cast<char32_t>(numbers.at(at)), numbers.at(at + 1), numbers.at(at + 2),
                                           numbers.at(at + 3), numbers.at(at + 4)});
            }
        }
        const Ocr::Text text = Ocr::Clean(lines, width, height);
        std::vector<std::string> texts;
        std::vector<jfloat> places;
        std::fill(columns.begin(), columns.end(), JNI_FALSE);
        for (const Ocr::TextLine& line : text.lines) {
            columns[texts.size()] = line.upright;
            texts.push_back(Ocr::Utf8(line.text));
            for (const auto& box : line.boxes) {
                places.insert(places.end(), box.begin(), box.end());
            }
        }
        env->SetBooleanArrayRegion(upright, 0, static_cast<jsize>(columns.size()), columns.data());
        const jfloatArray out = env->NewFloatArray(static_cast<jsize>(places.size()));
        if (out == nullptr) {
            return nullptr;
        }
        env->SetFloatArrayRegion(out, 0, static_cast<jsize>(places.size()), places.data());
        env->SetObjectArrayElement(boxes, 0, out);
        return ToJava(env, texts);
    });
}

JNIEXPORT jboolean JNICALL LOGIC(ocrHasJapanese)(JNIEnv* env, jclass, jstring text) {
    return Ocr::HasJapanese(Ocr::Utf32(FromJava(env, text)));
}

JNIEXPORT jboolean JNICALL LOGIC(ocrSameText)(JNIEnv* env, jclass, jstring a, jstring b) {
    return Ocr::SameText(Ocr::Utf32(FromJava(env, a)), Ocr::Utf32(FromJava(env, b)));
}

JNIEXPORT jstring JNICALL LOGIC(ocrSourceId)(JNIEnv* env, jclass, jstring text) {
    return ToJava(env, Ocr::SourceId(FromJava(env, text)));
}

// ---- logs/log_rules.h ----

JNIEXPORT jobjectArray JNICALL LOGIC(logSecrets)(JNIEnv* env, jclass, jstring text) {
    return Guarded(env, [&] {
        const std::set<std::string> found = Logs::SecretsIn(FromJava(env, text));
        return ToJava(env, std::vector<std::string>(found.begin(), found.end()));
    });
}

JNIEXPORT jstring JNICALL LOGIC(logRedact)(JNIEnv* env, jclass, jstring text, jobjectArray secrets) {
    return Guarded(env, [&] {
        const std::vector<std::string> hidden = FromJava(env, secrets);
        return ToJava(env, Logs::Redact(FromJava(env, text), {hidden.begin(), hidden.end()}));
    });
}

JNIEXPORT jstring JNICALL LOGIC(logShortened)(JNIEnv* env, jclass, jstring text, jint keep, jint lines) {
    return Guarded(env, [&] { return ToJava(env, Logs::LastLines(Logs::Folded(FromJava(env, text), keep), lines)); });
}

// ---- ocr/ocr_watch.h ----

JNIEXPORT jintArray JNICALL LOGIC(ocrGrid)(JNIEnv* env, jclass) {
    const std::array<jint, 2> grid{Ocr::Signature::Columns, Ocr::Signature::Rows};
    const jintArray out = env->NewIntArray(2);
    if (out != nullptr) {
        env->SetIntArrayRegion(out, 0, 2, grid.data());
    }
    return out;
}

JNIEXPORT jbyteArray JNICALL LOGIC(ocrLook)(JNIEnv* env, jclass, jintArray pixels, jint width, jint height, jfloatArray areas) {
    return Guarded(env, [&]() -> jbyteArray {
        std::vector<float> sides(static_cast<std::size_t>(env->GetArrayLength(areas)));
        env->GetFloatArrayRegion(areas, 0, static_cast<jsize>(sides.size()), sides.data());
        std::vector<std::uint32_t> copy(static_cast<std::size_t>(env->GetArrayLength(pixels)));
        env->GetIntArrayRegion(pixels, 0, static_cast<jsize>(copy.size()), reinterpret_cast<jint*>(copy.data()));
        std::vector<Ocr::Signature> parts;
        for (std::size_t i = 0; i + 4 <= sides.size(); i += 4) {
            parts.push_back(Ocr::Signature::Of({width, height, copy.data()}, sides[i], sides[i + 1], sides[i + 2], sides[i + 3]));
        }
        const Ocr::Signature look = Ocr::Signature::Joined(parts);
        const auto half = static_cast<jsize>(look.cells.size());
        const jbyteArray out = env->NewByteArray(half * 2);
        if (out != nullptr) {
            env->SetByteArrayRegion(out, 0, half, reinterpret_cast<const jbyte*>(look.cells.data()));
            env->SetByteArrayRegion(out, half, half, reinterpret_cast<const jbyte*>(look.spread.data()));
        }
        return out;
    });
}

JNIEXPORT jlong JNICALL LOGIC(ocrWatchOpen)(JNIEnv*, jclass) {
    return static_cast<jlong>(std::bit_cast<std::intptr_t>(new Ocr::Watch));
}

JNIEXPORT void JNICALL LOGIC(ocrWatchClose)(JNIEnv*, jclass, jlong watch) {
    delete &WatchOf(watch);
}

JNIEXPORT jint JNICALL LOGIC(ocrWatchSee)(JNIEnv* env, jclass, jlong watch, jbyteArray look, jlong now, jbooleanArray hidden) {
    return Guarded(env, [&]() -> jint {
        std::vector<jboolean> under(hidden == nullptr ? 0 : static_cast<std::size_t>(env->GetArrayLength(hidden)));
        if (!under.empty()) {
            env->GetBooleanArrayRegion(hidden, 0, static_cast<jsize>(under.size()), under.data());
        }
        return static_cast<jint>(WatchOf(watch).See(SignatureOf(env, look), now, {under.begin(), under.end()}));
    });
}

JNIEXPORT jlong JNICALL LOGIC(ocrWatchChangingSince)(JNIEnv*, jclass, jlong watch) {
    return WatchOf(watch).ChangingSince();
}

JNIEXPORT jboolean JNICALL LOGIC(ocrWatchSame)(JNIEnv* env, jclass, jlong watch, jbyteArray a, jbyteArray b) {
    return Guarded(env, [&]() -> jboolean { return WatchOf(watch).Same(SignatureOf(env, a), SignatureOf(env, b)); });
}

JNIEXPORT void JNICALL LOGIC(ocrWatchForget)(JNIEnv*, jclass, jlong watch) {
    WatchOf(watch).Forget();
}

} // extern "C"
