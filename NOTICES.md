# Furoshiki: licences and notices

Furoshiki (the program, `Furoshiki.exe`) is distributed under the **GNU General Public License,
version 3** (`COPYING`).

Since version 0.7 the packages carry no cores. Each core is a download of its own, which Furoshiki
fetches from this repository's releases when you choose it in Settings › Cores, and each is
distributed under its own licence ("The cores" below). A core's zip has that licence as
`COPYING.txt`, a `SOURCE.txt` that names the commit it was built from, and the licences of the
libraries in it under `licenses/`. Furoshiki keeps them in the core's folder.

The program's parts and their terms:

| Part | Where | Licence | Its text |
| --- | --- | --- | --- |
| Furoshiki, the reader layer, the cores' interface | `home/`, `shared/`, `cores/` | GPL-2.0-or-later files, distributed as GPL-3.0 in the program (a core that is built with them is distributed under that core's licence) | `COPYING` |
| ONNX Runtime's C interface (a header), which the built-in OCR is compiled against. ONNX Runtime itself and meikiocr's models are not in the package: Settings › OCR downloads them from their publishers (`shared/ocr/engines.json`: the runtime from its PyPI release, the models, LGPL-3.0, from rtr46's pages on Hugging Face) | `shared/ocr/third_party/onnxruntime` | MIT | `licenses/ONNXRuntime-LICENSE.txt` |
| Silero VAD v5's weights (Silero Team, `https://github.com/snakers4/silero-vad`), which tell speech from music for Condensed audio. The code that computes the network is Furoshiki's own | `shared/sound/speech_detector.bin` | MIT | `licenses/SileroVAD-LICENSE.txt` |
| The VOCR6 reader (`shared/ocr/vocr_reader.cpp`, and `VocrReader.kt` on Android), a port of vita-vn-ocr's ONNX reader (bee-san, `https://github.com/bee-san/vita-vn-ocr`). Its model is not in the package: Settings › OCR downloads it, with its attribution file, from that project's releases when VOCR6 is chosen. The model is for non-commercial use only | `shared/ocr/vocr_reader.*` | GPL-3.0-or-later (the port); non-commercial (the model) | `COPYING` |
| The Screen AI, OneOCR and Google Lens readers (`shared/ocr/screen_ai.*`, `one_ocr.*`, `google_lens.*`), Furoshiki's own code that calls them. None of their libraries is in the package. Screen AI's library and models are Google's, part of Chrome: Settings › OCR downloads them from Chrome's package server when Screen AI is chosen, under Google's own terms. OneOCR's library and model are Microsoft's, part of Windows 11's Snipping Tool: Settings › OCR copies them from the Snipping Tool installed on the same computer. Google Lens is Google's service: each text area is sent to it when it is chosen | `shared/ocr` | GPL-2.0-or-later (Furoshiki's code); the vendors' own terms (their libraries and service) | `COPYING` |
| Qt 6 (Core, Gui, Widgets, Multimedia, Network), as its own DLLs | the package's `Qt6*.dll` and plugins | LGPL-3.0 | `licenses/LGPL-3.0.txt` with `COPYING` |
| Qt's WebP picture plugin, with libwebp built into it | `imageformats/qwebp.dll` | LGPL-3.0 (Qt), BSD-3-Clause (libwebp) | `licenses/LGPL-3.0.txt`, `licenses/libwebp-COPYING.txt` |
| SDL 2, as its own DLL | `SDL2.dll` | zlib | `licenses/SDL2-LICENSE.txt` |
| SDL_GameControllerDB (controller mappings) | `gamecontrollerdb.txt` | zlib | below |
| The compiler's runtime (GCC) | `libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libssp-0.dll` | GPL-3.0 with the GCC Runtime Library Exception 3.1 | `COPYING`, `licenses/GCC-Runtime-Library-Exception-3.1.txt` |
| MinGW-w64's winpthreads | `libwinpthread-1.dll` | MIT and BSD-3-Clause | `licenses/winpthreads-COPYING.txt` |
| WebView2's loader (Microsoft's WebView2 SDK), which draws the dictionary popup | `WebView2Loader.dll` | BSD-3-Clause (Microsoft's) | `licenses/WebView2-LICENSE.txt` |
| Frida's `frida-inject`, which runs Agent's hook scripts, as Frida releases it | `hooks/frida-inject.exe` | wxWindows Library Licence 3.1 (below) | `hooks/frida-COPYING.txt` |
| Lua 5.4 | built in | MIT | below |
| SQLite | built in | public domain | |
| QuaZip | built in | LGPL-2.1 with a static linking exception | `licenses/QuaZip-COPYING.txt` |
| Opus | built in | BSD-3-Clause | `licenses/Opus-COPYING.txt` |
| zlib | built in | zlib | |
| libdeflate, which unpacks dictionaries | built in | MIT | `licenses/libdeflate-COPYING.txt` |
| UniDic 2.1.2, whose words and grammar costs divide a line into words | built in, in a shorter form | BSD-3-Clause (The UniDic Consortium's) | `licenses/UniDic-BSD.txt` |
| libchdr, which reads CHD discs to find a game's console and ID, with the zstd and LZMA SDK code it bundles | built in | BSD-3-Clause (libchdr, zstd), public domain (LZMA SDK) | `licenses/libchdr-LICENSE.txt`, `licenses/zstd-LICENSE.txt`, `licenses/LZMA-SDK-LICENSE.txt` |
| DotGothic16, Zen Kaku Gothic New, Zen Old Mincho, M PLUS Rounded 1c, IBM Plex Mono, Michroma, Chakra Petch, Space Grotesk (the program's typefaces) | built in | SIL Open Font License 1.1 | `licenses/OFL-DotGothic16.txt`, `OFL-ZenKakuGothicNew.txt`, `OFL-ZenOldMincho.txt`, `OFL-MPLUSRounded1c.txt`, `OFL-IBMPlexMono.txt`, `OFL-Michroma.txt`, `OFL-ChakraPetch.txt`, `OFL-SpaceGrotesk.txt` |
| The titles' names data, made from VNDB's (`https://vndb.org`) | `titles/`, built in | Open Database License 1.0, contents under the Database Contents License 1.0 | `titles/LICENSE`, `licenses/Names-data-ODbL-DbCL.txt` |
| Japanese game summaries, shortened from the opening of each game's Japanese Wikipedia article by Wikipedia's contributors | `titles/summaries-ja/`, built in | Creative Commons Attribution-ShareAlike 4.0 International (`https://creativecommons.org/licenses/by-sa/4.0/`) | `licenses/Japanese-summaries-CC-BY-SA-4.0.txt` (Android: `credits/japanese-summaries.txt`) |
| Controller pictures in the button mapping screens, adapted and redrawn from models by GSSA, Ilya Ostrovsky, Knighthart, Ahad4940 and Blueblaze97 | built in | Creative Commons Attribution 4.0 International (`https://creativecommons.org/licenses/by/4.0/`) | below, "Controller pictures" |

`WebView2Loader.dll` is Microsoft's, from the
WebView2 SDK, under the BSD-style terms in `licenses/WebView2-LICENSE.txt`. `frida-inject.exe` is
Frida's release build, unchanged (`https://github.com/frida/frida`, the version
`home/tools/fetch-hooks.sh` names): the wxWindows Library Licence lets its object code be given
under these terms; it contains libraries of Frida's own build (GLib and others under the LGPL 2.1
or later, and others under permissive licences), whose source is Frida's at that version.

## The cores

A core is an emulator or a game engine program with Furoshiki's reading layer, built as one
library that Furoshiki loads. None is in the program's packages: each is its own zip, a
distribution of its own under the licence in this table, with that licence's text as
`COPYING.txt`.

| Core | Where | Its project's licence | Distributed under | In its zip |
| --- | --- | --- | --- | --- |
| PlayStation: DuckStation (a 2021 version, below) | `station/` | GPL-3.0 | GPL-3.0 | `licenses/third-party/station.txt` |
| PlayStation 2 on Windows and Linux: PCSX2 | `pcsx2/` | GPL-3.0-or-later | GPL-3.0 | `licenses/PCSX2-ThirdPartyLicenses.html`; PCSX2's resources and typefaces (Roboto, Roboto Mono, Font Awesome, PromptFont) with their notices |
| PlayStation 2 on Android: ARMSX2 (PCSX2 for Android) | `armsx2/` | GPL-3.0-or-later | GPL-3.0 | `licenses/ARMSX2-ThirdPartyLicenses.html`, `licenses/FontAwesome-LICENSE.txt`, `licenses/third-party/armsx2.txt`; the same typefaces |
| PSP: PPSSPP | `ppsspp/` | GPL-2.0-or-later | GPL-3.0 | `licenses/third-party/ppsspp.txt`; PPSSPP's typefaces (Roboto Condensed and SemiCondensed, Inconsolata) with `licenses/PPSSPP-font-*.txt` |
| Dreamcast: Flycast | `flycast/` | GPLv2 text with no version stated ("Flycast under version 3" below) | GPL-3.0 | `licenses/third-party/flycast.txt` |
| Nintendo 3DS: Azahar | `azahar/` | GPL-2.0-or-later | GPL-3.0 | `licenses/third-party/azahar.txt` |
| PS Vita: Vita3K, with FFmpeg built into it (Vita3K's prebuilt libraries, `vita3k/external/ffmpeg`, from `https://github.com/Vita3K/ffmpeg-core`, LGPL-2.1-or-later) and, on Windows, OpenSSL's two DLLs (Apache-2.0) | `vita3k/` | GPL-2.0-or-later | GPL-3.0 | `licenses/FFmpeg-LGPL-2.1.txt`, `licenses/OpenSSL-LICENSE.txt`, `licenses/third-party/vita3k.txt` |
| Nintendo DS: melonDS, with its own free replacement BIOS and firmware, so no file of Nintendo's | `melonds/` | GPL-3.0-or-later | GPL-3.0 | `licenses/third-party/melonds.txt` |
| Siglus: siglus_rs (`https://github.com/xmoezzz/siglus_rs`, at `db56ecd`), with changes to its files | `siglus/` | MPL-2.0 | GPL-3.0 | `licenses/Siglus-LICENSE.txt`, `licenses/third-party/siglus.txt`, `licenses/LIBRARIES-RUST.txt`, the typeface's licence |
| NEC PC-98: Neko Project II kai (`https://github.com/libretro/NP2kai`, at `1f9d90c`), with a free replacement font, so no file of NEC's | `np2kai/` | MIT, with GPL and BSD parts | GPL-3.0 | `licenses/NP2kai-LICENSE.txt`, `licenses/third-party/pc98.txt`, the typeface's licence |
| System 4 (AliceSoft's engine): xsystem4 (`https://github.com/nunuhara/xsystem4`) | `xsystem4-upstream/` | GPL-2.0-or-later | GPL-2.0-or-later | `licenses/third-party/xsystem4.txt`, `licenses/LIBRARIES.txt`, the two typefaces and their licences |
| BGI (Ethornell): OpenBGI (`https://github.com/Cytlan/openbgi`) | `openbgi/` | GPL-2.0-only | GPL-2.0-only | `licenses/third-party/openbgi.txt`, `licenses/LIBRARIES.txt` |
| Lucifen: shinki-emu-lucifen (`https://github.com/Project-Shinkirou/shinki-emu-lucifen`, at `3f6bb57`), with the part of ShinkiEMU-CoreKit it is built on | `lucifen/` | MIT or Apache-2.0 | GPL-3.0 | `licenses/third-party/lucifen.txt`, `licenses/LIBRARIES-RUST.txt`, the two typefaces' licences |
| NScripter: OnscripterYuri (`https://github.com/YuriSizuku/OnscripterYuri`, at `c8d053c`) and Ponscripter in 07th-Mod's version (`https://github.com/07th-mod/ponscripter-fork`, at `ba457e4`) | `nscripter/` | GPL-2.0-or-later | GPL-3.0 | `licenses/third-party/nscripter.txt`, `licenses/LIBRARIES-BUILT-IN.txt`, the typeface's licence |

Each project brings third-party libraries of its own, built into its core. Their licence files
are in the project's folder of the source (`station/dep`, `pcsx2/3rdparty`, `ppsspp/ext`,
`flycast/core/deps`, `azahar/externals`, `vita3k/external`, `xsystem4-upstream/subprojects`, and
the submodules `.gitmodules` names), and each core's zip carries them:
`licenses/third-party/<core>.txt` has every library its folder bundles, with its licence files, or
the notice in its source where it has no file (`home/tools/licences.py` writes them when the zip
is made). PCSX2's own list is `licenses/PCSX2-ThirdPartyLicenses.html`. PCSX2's core for Windows
has libraries of PCSX2's own Windows dependencies (SDL 3, zstd, libpng, libjpeg, libwebp,
FreeType, HarfBuzz, shaderc and others) beside it in its zip; that list covers them.

The PlayStation core is DuckStation at its commit `9ee96b3647` of 2021-06-07 ("Android: Add quick
load/save touchscreen buttons"), when DuckStation was under the GPL version 3 (its `LICENSE`, in
`station/`). DuckStation's later code, under other terms since 2024, is not in it.

The PlayStation and PS2 cores for Windows use Direct3D's shader compiler, `d3dcompiler_47.dll`,
which is Microsoft's and part of Windows since 8.1. No package or core zip of 0.7 carries a copy.

### The System 4 core

xsystem4 is under the GPL version 2 or any later version (`xsystem4-upstream/COPYING`), and the
core is distributed under those terms. `xsystem4-upstream/reader/NOTICES` is the whole list of
what it carries and links, and it is at the head of `licenses/third-party/xsystem4.txt` in the
zip. In short:

- **Typefaces**, as files beside the core: VL Gothic (its own BSD-style licence, with the M+
  Fonts licence for the glyphs taken from M+) and Hanazono Mincho A (the Hanazono Font License,
  or the SIL Open Font License 1.1). Their licences are `licenses/xsystem4-font-VL-Gothic.txt`
  and `licenses/xsystem4-font-HanaMinA.txt`.
- **Built from source with it**: libsys4, the System 4 file formats' library
  (GPL-2.0-or-later), cglm (MIT), libco (public domain) and the libretro API's headers (MIT).
- **Libraries it links**: SDL 2 (zlib), FreeType (the FreeType License or GPL-2.0), HarfBuzz
  (MIT) and Graphite2 (LGPL-2.1-or-later, MPL-2.0 or GPL-2.0-or-later) on Windows, libpng,
  libjpeg-turbo, libwebp, zlib, libdeflate, libffi (MIT), GLEW, libsndfile (LGPL-2.1-or-later),
  libogg and libvorbis (BSD-3-Clause), FLAC, Opus, mpg123 (LGPL-2.1-only), LAME
  (LGPL-2.0-or-later), brotli, bzip2, PCRE2, and gettext's libintl and libiconv
  (LGPL-2.1-or-later). On Linux they are separate files in the zip's `lib/`; on Windows and
  Android they are linked into the core. `licenses/LIBRARIES.txt` in the zip lists them, and
  `licenses/libraries/<package>/` has their texts.

### The Lucifen core

The engine is under MIT or Apache-2.0 (`lucifen/LICENSE-MIT`, `lucifen/LICENSE-APACHE`). The reading
layer and the cores' interface built into it (`shared/`, `cores/`) are GPL-2.0-or-later files, used
here under version 3, because some of the Rust libraries are under Apache-2.0 alone. The core is
distributed under the GPL version 3.

- **Rust libraries**, linked into the core and unchanged: `licenses/LIBRARIES-RUST.txt` in the zip
  lists each with its version, its licence and where its source is, and `licenses/libraries/rust/`
  has their texts. The sound decoders (Symphonia) and `triple_buffer` are under the MPL-2.0. The
  Rust standard library is under MIT or Apache-2.0.
- **Typefaces**, built into the core: Noto Sans JP and Noto Sans SC (SIL Open Font License 1.1).
- `lucifen/THIRD_PARTY_NOTICES.md` names the works that the file formats were learned from.

### The NScripter core

Both engines are under the GPL version 2 or any later version (`nscripter/COPYING`). The core is
distributed under the GPL version 3. `nscripter/THIRD_PARTY_NOTICES.md` is the whole list of what it
has in it.

- **Libraries**, linked into the core and unchanged: SDL 2, SDL_image, SDL_ttf and SDL_mixer (zlib),
  with stb_image, stb_vorbis (MIT or public domain) and minimp3 (CC0-1.0) in them, FreeType (FreeType
  License), Lua 5.4 (MIT), bzip2 (its own BSD-style licence) and PL_MPEG (MIT).
  `licenses/LIBRARIES-BUILT-IN.txt` in the zip lists each with its version and where its source is, and
  `licenses/libraries/` has their texts.
- **Typeface**, built into the core: BIZ UDGothic (SIL Open Font License 1.1).
- Ponscripter includes the Better String Library (BSD licence or the GPL, used here under the GPL).
- `nscripter/reader/patches/` has the changes that make single games play, each with its reason.

### The Siglus core

siglus_rs is under the Mozilla Public License 2.0 (`siglus/LICENSE-MPL-2.0`), whose section 3.3 lets it be
part of a work under the GPL. The files that Furoshiki changed stay under the MPL, and their source is in
`siglus/`. The core is distributed under the GPL version 3. `siglus/THIRD_PARTY_NOTICES.md` has the details.

- **Films**: the decoder of Windows Media films (`siglus/crates/na_wmv_player`) follows FFmpeg's and has
  tables from it (LGPL-2.1-or-later). The decoder of `.omv` films is a translation of Xiph.Org's libtheora
  (BSD-3-Clause).
- **Libraries**, linked into the core and unchanged: Rust libraries under licences that go with the GPL
  version 3. `licenses/LIBRARIES-RUST.txt` in the zip lists each with its version and where its source is,
  and `licenses/libraries/rust/` has their texts.
- **Typeface**, built into the core: BIZ UDGothic (SIL Open Font License 1.1).
- Only the parts of siglus_rs that the core is built from are here. The rest is in its own repository.

### The PC-98 core

Neko Project II kai is under the MIT licence (`np2kai/LICENSE`), with parts under the GPL (version 2
or later, and version 3 or later) and BSD licences. The core is distributed under the GPL version 3.
`np2kai/THIRD_PARTY_NOTICES.md` is the whole list of what it has in it.

- **Changed from upstream:** cisc's fmgen and SoftFloat 2c were removed because of their licence
  terms (fmgen forbids commercial use). FM sound is played by ymfm (BSD-3-Clause) through
  `np2kai/sound/opna_ymfm.cpp`.
- **Font**, built into the core (`np2kai/reader/font/font.bmp`): Shinonome (public domain), the
  emulator's own glyphs (MIT) and BIZ UDGothic (SIL Open Font License 1.1).

### The BGI core

OpenBGI is under the GPL version 2, with no later version offered (`openbgi/LICENSE`; its files
say `GPL-2.0-only`). The core is distributed under the GPL version 2 only, never under version 3.
The reading layer and the cores' interface that are built into it (`shared/`, `cores/`) are
GPL-2.0-or-later files, used here under version 2. `openbgi/NOTICES` is the whole list of what
the core carries and links, with the licence texts, and it is at the head of
`licenses/third-party/openbgi.txt` in the zip. In short:

- **Typefaces**, built into the core: BIZ UDGothic, BIZ UDPGothic, BIZ UDMincho and BIZ
  UDPMincho (SIL Open Font License 1.1).
- **Shaders**, built into the core: Anime4K 4.0.1, unchanged (`https://github.com/bloc97/Anime4K`,
  MIT; its two AutoDownscalePre files are public domain under the Unlicense).
- **FFmpeg**, linked into the core, for the games' films (LGPL-2.1-or-later): release 7.1.5 on
  Windows, Vita3K's FFmpeg libraries on Linux and Android.
- stb_vorbis 1.22 (MIT or public domain), the libretro API's header (MIT), FreeType 2.13.3 (used
  under the GPL version 2), libogg 1.3.5 and libvorbis 1.3.7 (BSD-3-Clause).
- **On Windows** the core is one file, and MSYS2's static FreeType and Vorbis bring the libraries
  they are built on into it: HarfBuzz (MIT), GLib (LGPL-2.1-or-later), Graphite2
  (LGPL-2.1-or-later, MPL-2.0 or GPL-2.0-or-later), libpng, zlib, brotli (MIT), bzip2, PCRE2
  (BSD-3-Clause with the PCRE2 exception), and gettext's libintl and libiconv
  (LGPL-2.1-or-later). `licenses/LIBRARIES.txt` in the zip lists them, and `licenses/libraries/`
  has their texts.

The LGPL libraries in both cores are linked into a work under the GPL, as the LGPL allows. Their
source, and each core's, is in this repository at the commit the core's `SOURCE.txt` names.

## The Android app

Furoshiki for Android carries the same reader layer under the same terms. Since 0.7 its APK
carries no cores either: Settings › Cores downloads the Android builds of the cores above
(PPSSPP, Flycast, Azahar, DuckStation, ARMSX2 for the PS2, Vita3K, melonDS, Neko Project II kai, and the System 4,
BGI, Lucifen and NScripter cores), each a zip with its own `COPYING.txt`, `SOURCE.txt` and `licenses/`. The app's own
libraries from AndroidX, Google's Material Components, Kotlin and kotlinx.coroutines are
Apache-2.0 (`licenses/Apache-2.0.txt`); Lua, SQLite, zlib and libchdr are built in as in the
program. Its typefaces are the program's (OFL, as above). Settings › About › Open-source licences
shows these notices and every licence text the app carries.

Its OCR on the device runs **meikiocr**'s models (rtr46, `https://huggingface.co/rtr46/meiki.text.detect.v0`
and `meiki.txt.recognition.v0`, LGPL-3.0, downloaded on demand from Hugging Face under Settings › OCR,
not carried in the APK by default) through **ONNX Runtime** (Microsoft, MIT,
`https://github.com/microsoft/onnxruntime`, `libonnxruntime.so`, `licenses/ONNXRuntime-LICENSE.txt`;
the models' licence is `licenses/LGPL-3.0.txt` with `COPYING.txt`). The pipeline that runs them
(`android/app/src/main/java/io/github/sommepo/furoshiki/ocr/MeikiOcr.kt`) follows meikiocr's own
(`https://github.com/rtr46/meikiocr`, Apache-2.0).

VOCR6, a reader for horizontal lines that can be chosen in OCR, is downloaded on the device from
vita-vn-ocr's releases (bee-san, `https://github.com/bee-san/vita-vn-ocr`) with its attribution file, never
carried in the APK: its model is for non-commercial use only. The code that runs it
(`android/app/src/main/java/io/github/sommepo/furoshiki/ocr/VocrReader.kt`) is a port of that project's
reader, GPL-3.0-or-later.

## The Linux package

The Linux package (`Furoshiki-linux.tar.gz`) carries the same program, built for Linux, under
the same terms and without cores, with these differences:

- Qt 6 comes as its own libraries in `lib/` (LGPL-3.0, `licenses/LGPL-3.0.txt`), with **Qt
  WebEngine** for the dictionary popup: its helper `libexec/QtWebEngineProcess` and its
  `resources/` hold Chromium, under the BSD-3-Clause licence and the licences of Chromium's own
  third-party code, which Qt WebEngine's documentation lists.
- SDL 2 is sdl2-compat over SDL 3, both under the zlib licence (`licenses/SDL2-LICENSE.txt`,
  `licenses/SDL3-LICENSE.txt`).
- `lib/` holds the other libraries the program loads, each as its own file, taken
  from the build machine's conda-forge environments and, for NSS and NSPR (which Qt WebEngine
  loads) and libjpeg-turbo, from Ubuntu's packages. **`licenses/LIBRARIES.txt` lists every one
  with its package, version and licence**, and `licenses/libraries/<package>/` has the texts
  that package ships. They are under permissive licences (MIT, BSD, zlib, Apache-2.0 for
  OpenSSL 3 and shaderc, MPL-2.0 for NSS and NSPR, the Unicode licence for ICU), the LGPL
  (glib, libiconv, libsndfile, LAME, mpg123, keyutils, libudev) or the GPL-3.0 with the GCC
  Runtime Library Exception (libstdc++, libgcc_s, libatomic). A core for Linux that needs
  libraries of its own has them in its zip's `lib/`, listed the same way in the zip's
  `licenses/LIBRARIES.txt`. PCSX2's rapidyaml (MIT) and shaderc (Apache-2.0) are PCSX2's own
  builds: `licenses/PCSX2-ThirdPartyLicenses.html` in its zip has their texts.
- `hooks/frida-inject` is Frida's (the wxWindows Library Licence 3.1,
  `licenses/Frida-COPYING.txt`), as in the Windows package.
- The C library, the graphics drivers, X11, the sound servers' libraries, D-Bus, fontconfig and
  FreeType are the computer's own and are not in the package.

The libraries in `lib/` are separate files: you may replace any of them with a version of your
own (the same major version) and the program will use it. Their source code is that of the
package and version `LIBRARIES.txt` names (conda-forge's feedstocks, Ubuntu's source packages).

## Flycast under version 3

Flycast's `LICENSE` file is the text of the GPL version 2, with no statement of a version
number. Of Flycast's own C and C++ files (`core/` outside `core/deps`, and `shell/libretro`:
549 of them on 2026-10-24), 369 say they may be used under "version 2 of the License, or (at
your option) any later version" (or "GPLv2+"), and none says "version 2 only". 14 carry the
terms of code taken from other projects (BSD-3-Clause from MAME, MIT, zlib), all compatible
with the GPL version 3. The remaining 165 name no licence of their own and are under the
project's `LICENSE`. The GPL version 2 says, in its section 9: *"If the Program does not
specify a version number of this License, you may choose any version ever published by the
Free Software Foundation."* So all of Flycast's code may be used under the GPL version 3, and
is distributed here, with the rest, under it. One file makes it so in any case:
`core/achievements/achievements.cpp` is DuckStation's code under "GPL-3.0 OR CC-BY-NC-ND-4.0",
used here under the GPL version 3, so Flycast with that file can only be distributed under
version 3. This section is about Flycast alone: the BGI core is under version 2 only ("The BGI
core" above).

## Source code

The source code of what is free software in the packages is this repository at the release's
tag (`https://github.com/sommepo/furoshiki`, the tag `vX.Y.Z` of the release). A core's source is
this repository at the tag of the core's own release (`cores-...`), the commit its `SOURCE.txt`
names. Both come with:

- the submodules its `.gitmodules` names, at the commits that tag records, each in its own
  project's repository;
- the libraries the program's build fetches: Qt 6.9.3 (`https://download.qt.io/archive/qt/6.9/6.9.3/single/`),
  SDL 2.32.10, SQLite 3.50.4, QuaZip, Opus and zlib 1.3.1, their versions and addresses in the
  CMake files;
- the prebuilt libraries some cores are built with, each from its project at the version its
  build names: PCSX2's Windows dependencies (`pcsx2/.github/workflows/scripts/windows/build-dependencies.bat`
  lists their sources), Vita3K's FFmpeg (`vita3k/external/ffmpeg`: Vita3K's ffmpeg-core, built
  from FFmpeg's source with its `ffmpeg.patch`), OpenSSL 4.1.1 for Vita3K, the BGI core's
  FFmpeg (on Windows the FFmpeg release that OpenBGI's `make ffmpeg` names and checks by its
  SHA-256; on Linux and Android Vita3K's, as above), and the System 4 and BGI cores' linked
  libraries, which their `licenses/LIBRARIES.txt` names (conda-forge's packages on Linux, MSYS2's
  mingw64 packages and SDL 2's own release on Windows, the releases that
  `xsystem4-upstream/tools/reader/setup-android.sh` builds on Android);
- Frida's source for `frida-inject` (`https://github.com/frida/frida` at its version), and the
  GCC and MinGW-w64 sources of the compiler's runtime (Debian's `gcc-mingw-w64` and `mingw-w64`).

One file has no source: the WebView2 loader is Microsoft's, given with the program under
Microsoft's terms (above). `SOURCE.txt` in the package names the exact commit. For three years from a release, anyone who received the package
may also ask for the source by opening an issue in that repository; it will be provided there at
no charge beyond the cost of hosting.

Qt and SDL are separate DLLs: you may replace them with versions of your own (same major
version and the same compiler) and the program will use them.

## Controller pictures

The controller pictures in the button mapping screens, along with the PS Vita and Nintendo 3DS drawings in the README animation, are adapted and redrawn from these models. Each model is licensed under Creative Commons Attribution 4.0 International (CC BY 4.0): https://creativecommons.org/licenses/by/4.0/

- "Dualshock" by GSSA: `https://sketchfab.com/3d-models/dualshock-cb23c076db2a4799850f32eda807fb2c`
- "Sony PSP" by Ilya Ostrovsky: `https://sketchfab.com/3d-models/sony-psp-dca89d10ec304d0cab76837750df7761`
- "PS Vita" by Knighthart: `https://sketchfab.com/3d-models/ps-vita-82251a953fa14b6fae0f1cffc672f16b`
- "XboxOne Controller" by Ahad4940: `https://sketchfab.com/3d-models/xboxone-controller-56bc325c399e4a67a71bdba6b48348f2`
- "New Nintendo 3DS" by Blueblaze97 (used for dimensions): `https://sketchfab.com/3d-models/new-nintendo-3ds-1e820d14445d45edbda0434dff8fe037`

The other controllers were measured from photographs on Wikimedia Commons by Evan-Amos (public domain); PiaCarrot (CC BY-SA 3.0); and TaurusEmerald, PacoCity3124 and Zenphia1 (CC BY-SA 4.0). In the README animation, the 1990s PC was measured from a Wikimedia Commons photograph by MBlairMartin (CC BY-SA 4.0), and the Steam Deck from the dimensioned drawing published by Valve. The Windows, Linux, Steam and Android logos in the animation are from Simple Icons (CC0). They are trademarks of their respective owners, who do not endorse Furoshiki.

## SDL_GameControllerDB

`gamecontrollerdb.txt` is the community's list of controller mappings for SDL
(`https://github.com/mdqinc/SDL_GameControllerDB`), as PPSSPP carries it (`ppsspp/assets`), under
the zlib licence:

This software is provided 'as-is', without any express or implied warranty. In no event will
the authors be held liable for any damages arising from the use of this software.

Permission is granted to anyone to use this software for any purpose, including commercial
applications, and to alter it and redistribute it freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not claim that you wrote
   the original software. If you use this software in a product, an acknowledgment in the
   product documentation would be appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be misrepresented as
   being the original software.
3. This notice may not be removed or altered from any source distribution.

## Lua

Copyright © 1994–2025 Lua.org, PUC-Rio.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software
and associated documentation files (the "Software"), to deal in the Software without
restriction, including without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

## zlib

Copyright © 1995–2024 Jean-loup Gailly and Mark Adler. This software is provided 'as-is',
without any express or implied warranty. In no event will the authors be held liable for any
damages arising from the use of this software. Permission is granted to anyone to use this
software for any purpose, including commercial applications, and to alter it and redistribute
it freely, subject to the following restrictions: 1. The origin of this software must not be
misrepresented; you must not claim that you wrote the original software. If you use this
software in a product, an acknowledgment in the product documentation would be appreciated but
is not required. 2. Altered source versions must be plainly marked as such, and must not be
misrepresented as being the original software. 3. This notice may not be removed or altered
from any source distribution.

## Not included

No BIOS, firmware, keys, games or character tables made from games are in the packages, the
cores' zips or the repository. Eden (the Switch) is not part of Furoshiki's published builds.
