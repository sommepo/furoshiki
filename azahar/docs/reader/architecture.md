# How the reader is built

```
game code (ARM11, JIT-compiled)
   │  hooked instruction → host call with the guest registers
   ▼
Reader::Engine (shared/reader/core/)         runs the game's Lua profile, reads guest memory
   │  TextEvent {text, ruby, speaker, channel, id, meta, frame, audio position, window}
   │  TextLayout {window, where each character and the text box are on a screen}
   ▼
who runs the engine
   ├─ Furoshiki: home/ and android/, through the core (src/reader_core_library/azahar_core.cpp)
   └─ Linux:     src/reader_harness (headless, for development and tests)
```

In Furoshiki the engine is the program's, and the core only tells it of the game, its frames, its
hooks and its memory (`cores/reader_core.h` at the top of the repository). In the harness and the
tests `src/reader/core/emulator_engine.cpp` runs the engine beside the emulator. What the program does
with the events (the text layer, the popup, cards, statistics) is in `shared/`.

## Core (C++)

`shared/reader/core/`

- **engine**: owns the Lua state of the running profile, the hook table, per-frame and
  state-loaded callbacks, and the event callback. Follows the emulation lifecycle
  through four calls added to upstream code: game loaded (`core.cpp`), shutdown
  (`core.cpp`), savestate loaded (`savestate.cpp`), every VBlank (`video_core/gpu.cpp`).
  A profile survives a savestate load; the JIT is rebuilt and picks the hooks up again.
- **lua_api**: the `reader`, `mem` and `text` tables. Lua's `io`, `os`, `package` and
  `debug` libraries are not built, and compiled chunks are not loaded. A count hook
  ends a callback that runs away, and the allocator caps what a script may hold. The
  C++ side never calls an allocating Lua function outside a protected call: at the cap
  those raise an error, and an unprotected Lua error ends the process.
- **text_codec**: CP932 and UTF-16 to UTF-8, UTF-8 repair, hashing, JSON escaping.
  Events always leave the engine as valid UTF-8.
- **audio_tap**: a ring of the most recent DSP output, off until a frontend enables it
  (`audio_core/dsp_interface.cpp` feeds it). Events carry the tap position, so a line's
  audio can be cut out later.

`src/core/arm/dynarmic/arm_dynarmic_reader.cpp` is the JIT side. Dynarmic offers two
translation callbacks; the reader uses both:

- *before an instruction is read*: when the instruction is hooked and is not the first
  of its block, the block is ended there. A hooked instruction therefore always starts
  a block and fires once per execution.
- *before an instruction is translated*: emit three host calls that pass R0–R12, SP, LR
  and the address through IR values. Passing them through the IR matters: the JIT's
  get/set elimination can keep the latest register values out of the state structure
  within a block, so reading the state from the callback would see stale registers.

A **conditional instruction cannot be hooked**, and the glue refuses it (so does
`reader.hook`, earlier and with a readable error). Dynarmic turns a condition into a
property of the whole block, and only while the block is still empty. With the hook
call already in the block it ends the block before the instruction and links it to
itself: the hook then fires forever. This was found by the JIT tests, not in a game.

Hooks cost nothing where there are none: the check happens at translation time, and
only hooked addresses get extra code. Adding or removing hooks clears the JIT caches.
Hooks need the JIT; the interpreter is not instrumented.

Lua is vendored in `externals/lua` and **compiled as C++**, so its errors are C++
exceptions and unwind cleanly through the bindings.

## Where the text is on the screen

### Tapping the game's text

The profile reports the cell of every character in pixels of the console screen it is
on. The core knows where it draws each console screen in the window (`screen_rect`, from Azahar's
framebuffer layout), so cells become rectangles of the picture. The arrangement is asked for again,
as layouts can be switched while a game runs and nothing announces it.

A touch that begins in a text box is the reader's; one that begins anywhere else is the game's. Hit
areas are the drawn cells grown to meet their neighbours, with the gap above a row (where the game
puts furigana) belonging to that row, and are never larger than the console screen the
text is on, because next to it may be the touch screen.

## Tests

- `tools/reader/test-host.sh`: C++ tests (Catch2, in upstream's `tests` target, tag
  `[reader]`): the text codec; the engine and the Lua API on fake guest memory; hooks
  through the real JIT on small ARM and Thumb programs; and the bundled SMT IV profile
  against made-up messages, with the calls the game makes in the order it makes them.
  `Engine::StartDetached` runs the engine without an emulated system for this.
- `home/tools/test.sh` and `android/tools/test.sh`: the shared reading layer's tests, on the
  computer.
- The harness runs the core against a real game: see [harness.md](harness.md).
