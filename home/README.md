# Furoshiki for Windows and Linux

This folder holds the desktop app, written in C++ with Qt. It has the game library, loads
emulators and game engines as cores, and runs the reader that looks up words and makes Anki cards.

- `tools/setup.sh` downloads what you need to build on Linux.
- `tools/build-desktop.sh` builds the desktop app.
- `tools/test.sh` runs the tests for the shared reader code.

Code shared with the Android app is in `../shared`. The interface between the app and a core is in
`../cores/reader_core.h`.
