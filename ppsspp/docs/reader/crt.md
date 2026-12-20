# The CRT filter

Settings, Display, *CRT filter* shows the games as an old screen would have shown them. It is off
until a screen is chosen. The emulator's own filters and shaders are left as they are; the filter
is one pass more, at the end.

## What it does

One page, the same on the desktop and Android: a live preview over most of the window and a few
rows beside it. The preview is drawn by the shader the games use. A change shows in the game, the
preview and the menus at once.

| Row | What it changes |
| --- | --- |
| Settings for | All consoles, one console or the game playing (the desktop). |
| Screen | Off, Scan lines, Television, Trinitron, Arcade, Studio monitor, PC monitor, Monochrome, Handheld LCD. Each is a whole set of lines, phosphor, glass and light. |
| Strength | How much of the filter there is, all its parts together. |
| Frame | The case of a tube around the picture: None, Charcoal, Black, Beige (the desktop). Its opening covers the picture's edge, and the picture lights the recess beyond it, the more the lighter the plastic. |
| Show in menus | The filter over Furoshiki's own pages too, with finer lines and less bend so that text stays readable. Shown for all consoles. |
| Adjust | Opens Curvature, Sharpness, Glow, Warmth and Signal, where the chosen screen has them. |
| HDR | Shown only where the display has HDR on. Its brightness is read from the display. |

- **The number of lines is the console's** (272 for a PSP, 448 for a PS2), halved until the screen
  has enough of its pixels for each. Lines that are still too fine fade out, as they would
  otherwise beat against the screen's pixels.
- **A picture drawn finer than the console drew it** keeps its detail: the lines are laid over it.
- **The words stay where the text is.** The places where a click or a tap finds a word, and the
  mark on a word, are bent with the glass (`ToScreen`, `FromScreen`).
- **A phone builds the shader with fewer samples** (`CRT_QUALITY` 0).
- **The older settings** (one switch, seven presets and 25 sliders) are read once and become the
  nearest screen (`crt_old.h`, `FromOld`). They are kept as they were, so an earlier version still
  finds its own.
- **A core from before the screens** is sent the older settings that come nearest (`ForCore`,
  `SetOldCore`). A core says it knows the screens with `READER_CORE_CRT_SCREENS` as the highest
  value of its `picture.crt` setting (`cores/reader_core.h`).

The frame is drawn by the reader's layer over the game (`shared/reader/qt/reader_crt_frame.*`,
`shared/reader/core/crt_frame.h`), in the background, once for each window size and setting. Android
has none.

**In the menus** the desktop draws its page through the shader in an OpenGL context of its own
(`home/src/crt_menus.*`, `crt_painter.*`) and brings the pointer back through the bend. On Android
13 and newer the shader runs as a `RuntimeShader` over each of the app's screens
(`CrtMenus.kt`, which works out the shader's few directives itself); an older Android lays lines and
phosphor over them.

## How it is made

One shader, one pass, the same text in every reader fork and for every graphics API:
`reader/core/crt_shader.glsl`, written in what GLSL ES 1.00, GLSL 3.30, Vulkan GLSL and HLSL have
in common. It was written here; what it does follows the CRT filters of
[michadame](https://github.com/Morgawr/michadame) (its two tube filters, its glass and its
cathode interference), which were taken as the model, and its phosphor patterns
follow Timothy Lottes' public-domain CRT shader, as michadame's do.

| File | |
| --- | --- |
| `shared/reader/core/crt.h`, `crt.cpp` | The table of what can be set, each screen's own numbers, the values, and `Pack`: the eight vectors (128 bytes) a renderer hands the shader. Knows nothing of an emulator or a toolkit. |
| `shared/reader/core/crt_old.h` | The older settings' table, to read them and to speak to an older core. |
| `shared/reader/core/crt_shader.glsl`, `crt_shader.inc` | The shader, and the same as a C++ string (made by `tools/crt.py`). |
| `shared/reader/qt/reader_crt_page.*` | The way to Furoshiki's page from the reader's own settings window. The page itself is `home/src/crt_page.*`. |
| `shared/reader/qt/reader_crt_frame.*` | The tube's frame around the picture on a computer. |
| `shared/reader/core/crt_jni.h`, `shared/android/kotlin/org/readers/app/reader/ui/CrtSettings.kt` | The Android bridge, and the settings as they are kept. The page is `android/app/src/main/assets/front/crt.js`. |
| `shared/reader/desktop/tests/crt_test.cpp` | Tests of the table, the kept text, the looks, what the shader is handed, the glass's bend. |
| `assets/shaders/reader_crt.fsh`, `reader_crt_mobile.fsh` | The shader as two of this emulator's post-processing files (the second is the handheld make), made by `tools/crt.py`: do not edit. |

**These files are in the repository's `shared/`, once for every fork** (the paths above are from
the repository's top). After a change to the shader, `tools/crt.py sync` writes `crt_shader.inc`
and the shader files the PPSSPP and Eden forks build theirs from; `tools/crt.py check` says when
one of them is not as the shader would make it.

**A new screen** is a row in `crt.cpp`'s table of screens and a choice of the `screen` row; **a new
row** is one in the table of what can be set and a place in `Pack`. Then `tools/crt.py sync` where the
shader changed, and a build of each fork. Neither page names a row. The values are one line of text
(`screen=2.000;strength=0.600;...`): `picture.screen` in the layers of the desktop's
`program/settings.json`, the preference `reader_crt_screen` on Android. A key is never renamed.

## In this emulator

The emulator has a chain of post-processing shaders, written once and translated for each
graphics API. The CRT picture is one more of them, `ReaderCRT` (`ReaderCRTMobile` on
Android) in `assets/shaders/defaultshaders.ini`, not shown in the emulator's own list:

- `PresentationCommon::UpdatePostShader` puts it at the chain's end while the picture is on,
  and `FramebufferManagerCommon::CheckPostShaders` has the chain made again when it is
  switched.
- Its eight vectors travel with the post-processing shaders' own values:
  `PostShaderUniforms::crt` (`GPU/Common/PresentationCommon.h`), named `u_crt0` to `u_crt7`
  in `PresentationCommon.cpp` and in the blocks `Common/GPU/ShaderTranslation.cpp` writes
  for Vulkan and Direct3D 11. `vr` moved to directly behind `video` in that structure, which
  is where those blocks always had it.

The emulator's own post-processing shaders still run before it. Whether a card's picture
shows the CRT picture was not looked at.

**In the core** (the only build of this fork since the move to PPSSPP 2.0) the chain leaves
`ReaderCRT` out (`READER_CRT_IN_PRESENTATION`) and Furoshiki draws the shader at its window's
size. The app's checks below are of the 1.20.4 app, which is gone.

## How it was checked

**The screens** (2026-12-19), in pictures of Furoshiki's own window on Linux, drawn in software,
with small made-up programs and no game: the PlayStation core (OpenGL; Television with a frame,
Arcade, Monochrome), this core (OpenGL through the shared libretro frontend; Handheld LCD) and the
PlayStation 2 core (Vulkan; Trinitron). The menus and the settings page were seen on Linux and on
the AYN Thor. The Dreamcast, 3DS, DS, Switch, System 4 and BGI cores were only built. Nothing was
run with Direct3D or HDR, and the cores' filter was run on no Android device.

The control channel's `grab` takes the picture before the filter. To see the filter, picture the X
window: `ffmpeg -f x11grab -window_id ID -i :N -frames:v 1 FILE`, with the ID from
`xwininfo -root -tree`.

The checks below are of the shader before the screens, tied to the emulator the same way.

- **Tests** with made-up values: `shared/reader/desktop/tests/crt_test.cpp`.
- **In the app on Linux, OpenGL, drawn in software** (2026-10-13): STEINS;GATE with the
  picture switched on over the development channel, in a picture of the window: the bent
  glass, the rounded corners, the lamp at the top. The Windows app draws with OpenGL too.
- **The shader as the Vulkan path gets it**: the emulator's own conversion replayed by hand
  and the result compiled and checked as SPIR-V. **Not run**: nothing here draws this
  emulator with Vulkan, which is what the Android app uses.
- **Windows**: the package was built with it (2026-10-13). Never run.
- **Android**: the APK was built with it (both shader files are in it) and the 193 tests of the reading layer pass; the page itself was drawn nowhere. On no device.
- **Not looked at**: Direct3D 11, the picture together with another post-processing shader,
  the sliders moved by hand.
