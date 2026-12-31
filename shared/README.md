# The shared reader layer

The reader layer, written once: the text engine and the Lua scripts' API, save sync, the desktop
program's reading logic and windows, and the Android app's Kotlin layer with its tests and
resources. Furoshiki on the desktop (`home/`) and on Android (`android/`), Furochibi, the harnesses
and the PS Vita apps build it from here. Its history before 2026-10-23 is in `flycast/`.

| Path | What |
| --- | --- |
| `reader/core/` | The text engine (`engine.*`), the profiles' API (`lua_api.*`), text codecs, the input filter, the next-choice logic, the audio history, the CRT picture (`crt.*`, `crt_shader.glsl` and `crt_glow.glsl` and the `.inc` files made from them) |
| `reader/save_sync/` | Save sync's engine: archives, the service, deciding which save wins; `console_host.*`, save sync as an app runs it for one console (settings, status, conflicts, the background work), with each console's naming of its games and saves in `naming_<console>.*` (PS1, PS2, PSP, Dreamcast, 3DS; `store.*` for the Android save folders a file picker gave); tests in `tests/` (`naming.cpp` holds the names the service has) |
| `reader/lookup/` | The dictionary lookup without Qt, for an app that has none (the PS Vita's): the desktop's query, ranking and compact definitions on the same `reader_dict.db`, checked against the desktop's by `tests/parity.sh`. Its deinflector is the only one: the desktop and Android call it through `reader_logic` |
| `reader/vita/` | The PS Vita apps' reading layer (PS1 Reader, Adrenaline Reader): the lookup where the word is on the screen by a front tap or the rear pad's pointer, the modal popup that scrolls with the stick (`lookup_layer.*`, tested on a computer by `tests/lookup_layer_test.sh`), its drawing with vita2d in plain C (`scene_draw.c`, which Adrenaline's C draw thread uses too), and the apps' settings file (`settings.*`) |
| `reader/desktop/` | The desktop program's reading logic (`CMakeLists.txt` builds it as `reader_desktop`): dictionaries (a game's names dictionary only while it runs: `names.*`, `docs/titles.md`), lookups, cards, statistics, the backlog, game scripts, the Steam Controller bridge; tests in `tests/` |
| `reader/qt/` | The desktop program's windows over the game, and the development channel. A reading session is begun by a source (`ReadingSource` in `reader_session.h`, since 2026-11-10): the text engine over a running game is `CoreSource`, and the program may add others (`ReaderController::Use`; Furoshiki's lines from a WebSocket or the clipboard) |
| `reader/android/reader_jni_common.cpp` | The part of the Android app's native bridge that is the same in every app |
| `android/kotlin/`, `android/test/`, `android/res/` | The Android reading layer, its JVM tests and its resources, in the package `org.readers.app.reader` |
| `popup/` | The dictionary popup as a web page, its script and themes: Furoshiki's web engines and the Android apps' WebView draw it (`popup/README.md`; `tools/popup.py` makes its desktop form) |
| `cores/` | The core manager, plain C++ (`core_manager.*`, `cores.cmake`): the installed cores, choosing a game's core when a console has several, the identified-games cache, the script interface version; the desktop's, as Android has one core for each console. In `reader_logic`, for both apps: `core_info.*` (core.json), `core_index.*` (the list of cores to download, the release to install), `ed25519.*` (its signature), `core_folder.*` (the folder of installed cores and every change in it). Tests: `tests/core_manager_test.cpp` (`reader-cores-tests` in Furoshiki's build), `tests/core_store.cpp` (`reader_logic_tests`) |
| `dict/` | The dictionary storage engine, plain C++20 and zstd (no Qt), shared by desktop, Android, and PS Vita (`dict/README.md`) |
| `saves/` | Plain C++ save-folder indexing for the Saves screen, shared by desktop and Android |
| `settings/schema.json` | The settings schema both apps are to read: one key, type and default each (`../docs/layout.md`, "One settings schema") |
| `logic.cmake` | The one list of the rules both apps share, built as the library `reader_logic`: plain C++20, no Qt. The desktop links it, Android loads it as `libreader_logic.so`, and Android's JVM tests load the same code built for the computer. A new rule is added to this list and to nothing else |
| `library/` | The library's rules: which discs are one game and which one starts (`discs.*`), which files are a console's games (`scan_rules.*`), which console a game is of (`console_rules.*`). Tests: `tests/library.cpp`, in `reader_logic_tests` |
| `popup_rules/` | What the popup's editor offers on a style and the stylesheet made of it (`popup_custom.*`): fonts, colours, and only text that can be read on its background. In `reader_logic`; the desktop's `home/src/popup_custom.*` is its Qt form, whose tests check it |
| `anki/` | Which decks a search for a word goes through (`decks.*`). Tests: `tests/anki_rules.cpp`, in `reader_logic_tests` |
| `ocr/` | The OCR engines of the desktop (`reader_ocr`, `ocr.cmake`; tests: `reader-ocr-tests`) and, in `reader_logic` for both apps, `ocr_text.*` (which of an engine's lines are read), `ocr_watch.*` (when a text area is read) and `area_pad.*` (drawing an area with a controller). Tests of these: `tests/ocr_rules.cpp`, in `reader_logic_tests` |
| `scripts/` | The game script store (`script_store.*`): a console's published list, a script's state, installing it with its data files, and what a script's header says. Tests: `tests/script_store.cpp`, in `reader_logic_tests` |
| `files/` | Reading a file, writing one whole, SHA-256, for the modules without Qt |
| `text/` | UTF-8 and UTF-16, lower case and trimming as Qt and Kotlin do them, for the rules that have neither; how a dictionary writes a pitch accent (`pitch.h`) |
| `android/native/` | Android's bridge to `reader_logic`: `logic_jni.cpp`, called from `NativeLogic.kt`. Text crosses it as UTF-16 (`jni_text.h`), because JNI's own UTF-8 breaks characters outside the first plane |
| `identify/` | A game file's console and ID without a core, with libchdr for CHD images |
| `testdata/` | Test cases that both apps' tests run, one JSON file for each piece of logic written in two languages. `deinflector.json` is read by `reader/desktop/tests/deinflector.cpp` (`TestData` in `test_util.h`) and by `android/test`'s `DeinflectorTest.kt` (`TestData.kt`); a C++ test without Qt reads them through `test_data.h`. `word_split.json` has lines and the words that Lookup mode divides them into (`dictionary.cpp`, `DictionaryTest.kt`). `reading_order.json` says which reading of a word comes first with several frequency dictionaries (`dictionary.cpp`, `DictionaryTest.kt`; the Vita's copy is compared with the desktop's by `reader/lookup/tests/parity.sh`). A new case is added here once, never typed into a test. |
| `third_party/` | Lua 5.4 for the game scripts (`lua.cmake`, built as C++), cpp-httplib, nlohmann's JSON and a SHA-256 |
| `reader/engine.cmake`, `reader/save_sync/save_sync.cmake` | The libraries `reader_engine` and `reader_save_sync`, for both apps: each has the one list of its files |
| `reader.cmake` | What a fork's CMake includes |
| `android/reader.gradle` | What an Android app's Gradle file applies |

New cross-platform logic added to `shared/` is written in plain, Qt-free C++20 (following `dict/`,
`cores/`, `identify/`, and `saves/`) so desktop, Android, and other platforms can build the same
code without pulling in Qt or platform APIs. UI shells, OS transports (HTTP, AnkiDroid, audio
encoders, file pickers), and Android multi-process plumbing remain platform-native.

## How a fork builds it

- **C++.** A fork's top `CMakeLists.txt` sets `READER_SHARED` to this folder (`../shared`, or
  `shared/` inside a published tree of the fork) and includes `reader.cmake`, which puts this
  folder on the include path. The fork's own CMake files name the shared files they build as
  `${READER_SHARED}/reader/core/engine.cpp` and so on, beside its own files.
- **What is a fork's own stays in the fork**, under the same names, in its own `reader/`
  folder (`forks.json`'s `"reader"`: `reader/` in most forks, `src/reader/` in Eden's and
  Azahar's): `core/console.h` and `core/registers.h` (what the layer must know of the console and
  its processor), `core/types.h` and `core/emulator.*` (the emulator's side; in a core
  the program answers the calls `emulator.h` names). Furoshiki's own `host.*`, `console.h` and
  look are in `home/`. Shared and own files are both found as `"reader/core/..."`;
  **no file may be in both places** (`tools/shared.py check` says when one is).
- **The Android app's native bridge** (`reader_jni_common.cpp`) names its functions by the
  app's Java package: the app's CMake calls `reader_jni_package(io.github.sommepo.furoshiki)` in
  the folder that makes the library.
- **Kotlin and resources.** Furoshiki's and Furochibi's `build.gradle.kts` apply `android/reader.gradle` after their
  `android { }` block. Before anything is compiled, the Kotlin, the tests and the resources are
  written into the app's `build/generated/reader` with `org.readers.app` replaced by the app's
  package (`android.namespace`), and added to its sources: each app is built from exactly the
  text it had when it kept a copy, with the same packages, the same JNI names and the same
  manifest. The app's own Kotlin (`Console.kt`, `ReaderGlue.kt`, `ui/ConsoleLook.kt`,
  `ui/ReaderStyle.kt`) and resources (`values/strings_console.xml`, the themes,
  `xml/reader_prefs_console.xml`) stay in the app, in the same package.
- **Furoshiki** builds the engine and the desktop windows from here too, with its own
  `console.h`, `registers.h`, `host.h` first on the include path (`home/CMakeLists.txt`).

## Changing it

A change made here is in every build at once. Run `home/tools/test.sh`, which builds and runs
the shared tests with Furoshiki's own build (the desktop logic, the engine's own, save sync),
and `android/tools/test.sh` for the Android layer. Build each core the change touches (each fork's
`tools/reader/build-core.sh`): a fork's own files may need to follow (a new value asked of `console.h`, a new
(`import org.readers.app.R`), never one app's package. A new shared source file is added to
the CMake lists of every fork that builds that part: `tools/shared.py check` names a fork that
does not build it.

`tools/crt.py inc` makes `reader/core/crt_shader.inc` and `crt_glow.inc` after a change to
the shaders; `tools/crt.py sync` also writes the shader's forms that some emulators take
(`forks.json`'s `"crt"`: PPSSPP's post-processing files, Eden's fragment shaders).

**The glass's blurred copies** (2026-11-05): a renderer that draws the steps of
`Crt::GlowPlan` first (five small textures of the picture in linear light, made with
`crt_glow.glsl`) and hands them to the picture's shader (`CRT_GLOW`, `CRT_GLOW_TEX0` to
`CRT_GLOW_TEX4`: a plain flag and five names, as AMD's OpenGL on Windows cannot test a macro
with arguments in `#ifdef`) gets light that spreads as far as a tube's glass spreads it: a haze
off what is bright, into the dark beside it, and none over text on a light box. A renderer that
does not draws the picture as before, with the short glow of one pass. They are made by the
libretro host's OpenGL (`cores/libretro`: Flycast's and PPSSPP's cores), Station's OpenGL,
Azahar's OpenGL, PCSX2's four renderers and Eden's Vulkan; ARMSX2 still
draws the one pass. Seen in Furoshiki on Linux, in software, for the
Dreamcast, PlayStation, 3DS, PS2 and Switch.

**HDR** (2026-11-05): the CRT page's *Screen* rows (`hdr`, `hdr_white`, `hdr_peak`; the
screen's, so not part of a look nor of Reset, and not on the Android page). A renderer that
draws into an HDR surface defines `CRT_HDR` and `CRT_HDR_V` (`Crt::PackHdr`): the shader then
writes scRGB or HDR10's PQ, the lit phosphor brighter than paper white. Made by the libretro
host on Windows (a DXGI swapchain in scRGB, its OpenGL drawing into a texture shared with
Direct3D 11 through WGL_NV_DX_interop2; chosen as a game starts), PCSX2's Direct3D 11 and 12
(switched while playing) and Eden's Vulkan (scRGB or HDR10, the swapchain made again on a
change). None of it has been seen on an HDR screen yet.

## Threads

Calls from an emulator's threads reach the desktop's windows only through
`ReaderUi::PostToGui` (`home/engine/reader/qt/host.h`). No Qt object is made or used on an
emulator's thread.

## Controller buttons for the reader

`reader/qt/reader_pad` reads the buttons no game uses: a Steam Controller's or a Steam Deck's four
grips and its "..." button. Without a setting of the user's, grip 1 pauses the game, 2 pauses the
statistics, 3 opens the Game menu, 4 the backlog, and "..." the reader's menu
(`DefaultBackButtonAction` in `reader/desktop/settings.cpp`). `control.py "back-button N"` presses one.

On Windows without Steam, `reader/qt/reader_steam` reads the Steam Controller's own reports
(`reader/desktop/steam_bridge` has what they mean) and gives the emulator a gamepad made inside the
program. SDL's own driver for the controller is switched off there
(`SDL_HINT_JOYSTICK_HIDAPI_STEAM`), as with it the controller appears twice.
`control.py "steam-report HEX"` feeds it a report on any system.

## Publishing

The public repositories are made from this repository (`tools/public-tree.py`, not yet used
for publishing). A published fork is to carry this folder as `shared/` inside its own tree: its
CMake already looks there when there is no `../shared`; its app's `apply(from = ...)` line
names `../shared` by its path from the app, which the export will have to write for the
folder inside (not done yet: publishing has not moved here).
