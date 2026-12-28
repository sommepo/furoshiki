# The controllers' models

`../pads.bin` has the model of each controller that the button mapping screens draw, on the desktop
and on Android. Each follows the shape of the real controller, without any maker's name or logo.

`pads.mjs` has every controller's shape: change one there. `make.mjs` works out how the cases are
shaded and writes `../pads.bin`; `shape.mjs` has the shapes that both use, `glb.mjs` reads the
ready-made models. The labels and glyphs on the buttons are "pads" in `../controllers.json`, in units
of each button's radius (a shoulder button's label: in units of the model).

```sh
cd shared/controllers/models
npm install --no-save meshoptimizer
node make.mjs FOLDER
```

`npm` leaves a `node_modules` folder: delete it afterwards. The apps do not use the package.

## Where the shapes come from

`FOLDER` has these four models, all under CC BY 4.0 (`https://creativecommons.org/licenses/by/4.0/`).
They are not kept in Git. The licence asks for the credit: `home/publish/NOTICES.md` and the Android
app's `credits/controller-models.txt` have it, and both change when a source does.

| File | Model | What is taken | SHA-256 |
| --- | --- | --- | --- |
| `ps2.glb` | "Dualshock" by GSSA, `https://sketchfab.com/3d-models/dualshock-cb23c076db2a4799850f32eda807fb2c` | the case, the shoulder buttons, the outlines of the small buttons | `5a3529dd66e88c9080e6035cae27543699bd050c88bd583eb294f159bc7a6d30` |
| `psp.glb` | "Sony PSP" by Ilya Ostrovsky, `https://sketchfab.com/3d-models/sony-psp-dca89d10ec304d0cab76837750df7761` | the outline, the places and outlines of the buttons | `fb2e6e8af648d4e5bc46c0fd29dbcd6dad5941044b758cc4556bbb475ec2ce03` |
| `vita.glb` | "PS Vita" by Knighthart, `https://sketchfab.com/3d-models/ps-vita-82251a953fa14b6fae0f1cffc672f16b` | the outline, the places of the buttons | `c96eba3a360f28e7b0cd8fb39612d490af9285fc12d13b8b7e1b3fd774d08993` |
| `generic.glb` | "XboxOne Controller" by Ahad4940, `https://sketchfab.com/3d-models/xboxone-controller-56bc325c399e4a67a71bdba6b48348f2` | the outline, the shoulder buttons, the places of the others | `1c147e69cd5525c3dd408feb47357feed7c2275c84c05e4a43ed5c9fc092a88a` |

The other four are built from sizes in `pads.mjs`:

- The 3DS: measured on "New Nintendo 3DS" by Blueblaze97 (CC BY 4.0,
  `https://sketchfab.com/3d-models/new-nintendo-3ds-1e820d14445d45edbda0434dff8fe037`).
- The Dreamcast, Switch Pro and Steam controllers: measured on photographs from Wikimedia Commons:
  `Sega-Dreamcast-Controller-FL.jpg` (Evan-Amos, public domain), `Dreamcast Controller.jpg`
  (PiaCarrot, CC BY-SA 3.0), `Nintendo Switch Pro Controller Zelda.jpg` (TaurusEmerald, CC BY-SA 4.0),
  `Steam Controller (2026) (cropped).jpg` (PacoCity3124, CC BY-SA 4.0) and
  `Steam Controller with Puck.jpg` (Zenphia1, CC BY-SA 4.0). No part of a photograph is in the file.

## Drawing it

Two renderers draw the file by the same rules, so a rule that changes in one changes in the other:

- `../pad_model.cpp`, for the desktop, without a GPU. `home/src/pad_picture.cpp` runs it on its own thread.
- `android/app/src/main/assets/front/pads.js`, for the Android page, with WebGL.

The rules: one line between any two parts, thicker round the whole; two tones with one hard edge
between them; the lamp follows the controller when it turns to a button, but not its slow drift; a
shoulder button makes it lean forward. The colours come from the theme.

## The file

All numbers are little-endian. `FPAD`, a version (1) and the number of controllers, then for each one:

| What | Type |
| --- | --- |
| name, as in `controllers.json` | 12 bytes |
| parts, points, corners, bytes that follow | 4 × u32 |
| each part: name (12 bytes), kind, first corner, corners, box | 3 × u32, 6 × i16 / 3000 |
| places of the points | 3 × i16 / 3000 |
| normals of the points | 3 × i8 / 127 |
| corners of the triangles | u16 |
| slope of the case's front, 184 by 120 | 2 × i8 / 127 |
| height of the case's front, 184 by 120 | i8 / 63 |
| height of the buttons, 368 by 240 | u8 / 100 |

A part's kind says how it is shaded: 0 round, 1 the case, 2 a button with a flat face, 3 a shoulder
button, 4 the case of a flat handheld.
