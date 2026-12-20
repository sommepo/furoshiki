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
| Frame | The case of a tube around the picture: None, Charcoal, Black, Beige (the desktop). The picture lights the recess. |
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
| `reader/render/crt_gl.*`, `crt_vk.*`, `crt_dx11.*` | What ties it to this emulator's three renderers. |
| `tools/crt.py` (at the repository's top) | Makes `crt_shader.inc` from the shader, and the shader files the PPSSPP and Eden forks build theirs from. |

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

The emulator draws a frame into a picture of its own and then puts that picture on the
window as one quad. With the CRT picture on, that quad is drawn with the reader's shader:

- **OpenGL and OpenGL ES** (`reader/render/crt_gl.cpp`): `GlQuadDrawer::draw` takes the
  reader's program in place of its own when `OpenGLRenderer::renderLastFrame` asks for it
  (`core/rend/gles/quad.*`, `gldraw.cpp`). Also the renderer with per-pixel sorting, which
  shows its frame the same way.
- **Vulkan** (`reader/render/crt_vk.cpp`): a quad pipeline of its own with the reader's
  fragment shader and its 128 bytes of push constants (`QuadPipeline` with `readerCrt`;
  `core/rend/vulkan/quad.*`, `vulkan_context.*`).
- **Direct3D 11** (`reader/render/crt_dx11.cpp`): the quad's pixel shader and constants are
  the reader's (`core/rend/dx11/dx11_quad.h`, `dx11_renderer.cpp`, `dx11_shaders.h`).
- **Direct3D 9** has no such shader: the picture is shown plain there.

A card's picture and `grab` are the frame before the shader (`GetLastFrame`): plain.

## How it was checked

The checks below are of the shader before the screens (2026-12-19), tied to the emulator the same way.

- **Tests** with made-up values: `crt_test.cpp`, part of `tools/reader/test-desktop.sh`.
- **The shader by itself**, drawn off screen by Mesa's software OpenGL over still pictures at
  the console's resolution and at four times it, on a 1080-, 1440- and 2160-line screen, in
  both makes: looked at.
- **In the app on Linux, OpenGL, drawn in software** (2026-10-13): Segagaga's title screen
  with the game paused, the picture switched off and on over the development channel
  (`set picture/crt enabled=1`) and seen to change at once; the settings page opened and
  looked at.
- **In the app on Linux, Vulkan, drawn in software**: the same screen in a picture of the
  window; four places measured the same colours as under OpenGL.
- **Direct3D 11**: the Windows package was built with it (`FlycastReader-windows.zip`, 2026-10-13). The shader's HLSL was only put through glslang's HLSL reader, not
  Microsoft's compiler. **Never run.** This is what the Windows app uses unless told
  otherwise: if the picture does not change there, *Settings, Video* has OpenGL and Vulkan.
- **Android**: the APK was built with it and the 193 tests of the reading layer pass, the settings page's place among them; the page itself was drawn nowhere. On no device.
- **Not looked at**: a rotated picture, the widescreen settings, how fast it is on any real
  graphics card, and the sliders moved by hand (a slider's effect was seen through the
  development channel only).
