//! Reader fork: the engine as a core of Furoshiki.
//!
//! Built with the `reader` feature in the place of `native.rs`. The frontend calls `Player::run`
//! once a frame: it moves the engine's clock on by that frame, runs the script up to its next
//! yield and takes the sound of the same length. Nothing here opens a window, a GPU or a sound
//! device, and the engine's saves go where the frontend says.

use crate::{Host, Step, Surface, graphics::OutputRequest, sound::AudioControl};
use shinki_emu_sdk::runtime::{KeyCode, KeyModifiers, KeyState, PointerButton, RuntimeEvent};
use std::{
    io,
    path::{Path, PathBuf},
    sync::{
        Arc, Mutex,
        atomic::{AtomicU64, Ordering},
    },
    time::Duration,
};

/// The engine's clock in microseconds. It moves only while the frontend runs frames, so a paused
/// game's timers stand still and a slow load does not make the script skip.
static CLOCK_US: AtomicU64 = AtomicU64::new(0);
static SAVE_ROOT: Mutex<Option<PathBuf>> = Mutex::new(None);

pub(crate) fn clock() -> Duration {
    Duration::from_micros(CLOCK_US.load(Ordering::Acquire))
}

/// The folder the frontend chose for the game's saves.
pub(crate) fn save_root() -> Option<PathBuf> {
    SAVE_ROOT.lock().unwrap().clone()
}

/// The title a game folder's `LL_APP.INF` gives, when the folder holds a Lucifen game.
pub fn title(root: &Path) -> io::Result<String> {
    let mut assets = crate::GameAssets::open(root)?;
    let info = assets.read("script/ll_app.inf", 64 * 1024).unwrap_or_default();
    Ok(crate::app::application_title(&info)
        .unwrap_or_default()
        .into_owned())
}

/// Whether a program is a Lucifen game's own (its folder also has tools that are not).
pub fn is_launcher(program: &[u8]) -> bool {
    crate::app::has_app_config_marker(program)
}

/// Buttons as the frontend holds them this frame.
#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub struct Buttons {
    pub primary: bool,
    pub secondary: bool,
    pub up: bool,
    pub down: bool,
    pub left: bool,
    pub right: bool,
    pub confirm: bool,
    pub cancel: bool,
    pub skip: bool,
    pub page_up: bool,
    pub page_down: bool,
}

#[derive(Clone, Copy, Default)]
pub struct Input {
    /// The pointer in the game's own pixels.
    pub pointer: Option<[i32; 2]>,
    pub wheel: i32,
    pub buttons: Buttons,
}

pub struct Player {
    host: Host,
    audio: AudioControl,
    held: Buttons,
    pointer: [i32; 2],
    finished: bool,
}

impl Player {
    pub fn open(root: &Path, saves: &Path) -> io::Result<Self> {
        *SAVE_ROOT.lock().unwrap() = Some(saves.to_owned());
        std::fs::create_dir_all(saves)?;
        let audio = AudioControl::default();
        let mut host = Host::open(root)?;
        host.configure_audio(audio.clone());
        // The disc's marker and set-up files are looked for beside the game.
        host.configure_media(Some(root.to_owned()));
        host.configure_launcher(true, false);
        host.configure_output(OutputRequest {
            extent: Default::default(),
        })?;
        crate::reader_text::reset(host.display_size());
        Ok(Self {
            host,
            audio,
            held: Buttons::default(),
            pointer: [-1; 2],
            finished: false,
        })
    }

    pub fn size(&self) -> (u32, u32) {
        self.host.display_size()
    }

    /// A film is open: films play in real time, on a thread of their own.
    pub fn film(&self) -> bool {
        self.host.film()
    }

    pub fn finished(&self) -> bool {
        self.finished
    }

    /// One frame of `elapsed`: false once the game has ended.
    pub fn run(&mut self, elapsed: Duration, input: Input) -> io::Result<bool> {
        if self.finished {
            return Ok(false);
        }
        CLOCK_US.fetch_add(elapsed.as_micros() as u64, Ordering::AcqRel);
        let going = self.turn(input);
        self.host.read_frame();
        going
    }

    fn turn(&mut self, input: Input) -> io::Result<bool> {
        let events = self.events(input);
        if !events.is_empty() {
            self.host.receive_input(events);
        }
        // A script that never yields would hold the frontend: it goes on in the next frame.
        for _ in 0..4096 {
            match self.host.advance(2048)? {
                Step::BudgetExhausted => {}
                Step::Yield => return Ok(true),
                Step::Finished => {
                    self.host.save_settings()?;
                    self.finished = true;
                    return Ok(false);
                }
                Step::Calling(call) => {
                    return Err(io::Error::new(
                        io::ErrorKind::Unsupported,
                        format!("unsupported Lucifen native call {}", call.function),
                    ));
                }
            }
        }
        Ok(true)
    }

    pub fn picture(&self) -> Option<&Arc<Surface>> {
        self.host.graphics().presented()
    }

    /// Fills `output` with interleaved 48 kHz stereo; what the engine has not made yet is silence.
    pub fn sound(&self, output: &mut [f32]) {
        self.audio.pull(output);
    }

    fn events(&mut self, input: Input) -> Vec<RuntimeEvent> {
        let mut events = Vec::new();
        if let Some(point) = input.pointer
            && point != self.pointer
        {
            self.pointer = point;
            events.push(RuntimeEvent::PointerMove {
                x: point[0] as f32,
                y: point[1] as f32,
            });
        }
        if input.wheel != 0 {
            events.push(RuntimeEvent::Wheel {
                delta_x: 0.0,
                delta_y: input.wheel as f32,
            });
        }
        let (old, new) = (self.held, input.buttons);
        let state = |pressed| {
            if pressed {
                KeyState::Pressed
            } else {
                KeyState::Released
            }
        };
        for (button, was, is) in [
            (PointerButton::Primary, old.primary, new.primary),
            (PointerButton::Secondary, old.secondary, new.secondary),
        ] {
            if was != is {
                events.push(RuntimeEvent::PointerButton {
                    button,
                    state: state(is),
                });
            }
        }
        for (code, was, is) in [
            (KeyCode::ArrowUp, old.up, new.up),
            (KeyCode::ArrowDown, old.down, new.down),
            (KeyCode::ArrowLeft, old.left, new.left),
            (KeyCode::ArrowRight, old.right, new.right),
            (KeyCode::Enter, old.confirm, new.confirm),
            (KeyCode::Escape, old.cancel, new.cancel),
            (KeyCode::ControlLeft, old.skip, new.skip),
            (KeyCode::PageUp, old.page_up, new.page_up),
            (KeyCode::PageDown, old.page_down, new.page_down),
        ] {
            if was != is {
                events.push(RuntimeEvent::Key {
                    code,
                    state: state(is),
                    modifiers: KeyModifiers {
                        shift: false,
                        control: false,
                        alt: false,
                        super_key: false,
                    },
                });
            }
        }
        self.held = new;
        events
    }
}

impl Drop for Player {
    fn drop(&mut self) {
        let _ = self.host.save_settings();
        self.audio.cancel();
    }
}

/// `READER_LUCIFEN_TRACE=1` prints the engine's text and what becomes of it.
pub(crate) fn trace(line: impl FnOnce() -> String) {
    static ON: std::sync::LazyLock<bool> =
        std::sync::LazyLock::new(|| std::env::var_os("READER_LUCIFEN_TRACE").is_some());
    if *ON {
        println!("{:8} {}", clock().as_millis() * 60 / 1000, line());
    }
}

/// `READER_LUCIFEN_CALLS=FROM-TO` prints the script's calls into the engine in those frames.
pub(crate) fn trace_call(function: u32, arguments: impl FnOnce() -> String) {
    static RANGE: std::sync::LazyLock<Option<(u128, u128)>> = std::sync::LazyLock::new(|| {
        let range = std::env::var("READER_LUCIFEN_CALLS").ok()?;
        let (from, to) = range.split_once('-')?;
        Some((from.parse().ok()?, to.parse().ok()?))
    });
    if let Some((from, to)) = *RANGE {
        let frame = clock().as_millis() * 60 / 1000;
        if (from..to).contains(&frame) {
            println!("{frame:8} call {function} ({})", arguments());
        }
    }
}
