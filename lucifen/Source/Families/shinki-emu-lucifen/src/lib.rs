//! Portable Lucifen bytecode and resource runtime.

mod animation;
mod app;
mod assets;
mod dialogue;
mod effects;
mod game;
mod graphics;
mod host;
mod input;
mod menu;
mod movie;
#[cfg(not(feature = "reader"))]
mod native;
mod random;
#[cfg(feature = "reader")]
pub mod reader;
#[cfg(feature = "reader")]
pub mod reader_text;
mod sound;
mod staff;
mod state;
mod strip;
mod text;
mod timing;
mod vm;
mod voice;

pub use assets::GameAssets;
pub use game::Game;
pub use graphics::{Graphics, Surface};
pub use host::Host;
#[cfg(not(feature = "reader"))]
pub use native::lucifen_query;
#[cfg(feature = "dynamic-plugin-export")]
pub use native::shinki_emu_query;
pub use vm::{Address, NativeCall, Step, Vm, Word};
