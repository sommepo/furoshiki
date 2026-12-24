//! The C interface of the engine, for the libretro front (reader/libretro/lucifen_libretro.cpp)
//! and the core's glue (reader/core_library/lucifen_core.cpp). reader/libretro/lucifen.h declares
//! it. A panic never crosses it: the call fails and the game ends.

pub use shinki_emu_lucifen::{reader, reader_text};

use reader::{Buttons, Input, Player};
use std::{
    cell::RefCell,
    ffi::{CStr, c_char, c_int},
    panic::{AssertUnwindSafe, catch_unwind},
    path::Path,
    time::Duration,
};

thread_local! {
    static ERROR: RefCell<String> = const { RefCell::new(String::new()) };
}

fn fail(message: impl Into<String>) {
    ERROR.with(|error| *error.borrow_mut() = message.into());
}

/// Runs `work`; an error or a panic is kept for `lucifen_error`.
fn guard<T>(work: impl FnOnce() -> std::io::Result<T>) -> Option<T> {
    match catch_unwind(AssertUnwindSafe(work)) {
        Ok(Ok(value)) => Some(value),
        Ok(Err(error)) => {
            fail(error.to_string());
            None
        }
        Err(panic) => {
            fail(
                panic
                    .downcast_ref::<String>()
                    .cloned()
                    .or_else(|| panic.downcast_ref::<&str>().map(|text| (*text).to_owned()))
                    .unwrap_or_else(|| "the engine stopped".to_owned()),
            );
            None
        }
    }
}

/// # Safety
/// `text` is null or a C string.
unsafe fn string(text: *const c_char) -> std::io::Result<String> {
    if text.is_null() {
        return Err(std::io::Error::other("no path"));
    }
    unsafe { CStr::from_ptr(text) }
        .to_str()
        .map(str::to_owned)
        .map_err(std::io::Error::other)
}

/// # Safety
/// `to` is null or has room for `size` bytes.
unsafe fn copy_out(text: &str, to: *mut c_char, size: usize) {
    if to.is_null() || size == 0 {
        return;
    }
    let mut length = text.len().min(size - 1);
    while !text.is_char_boundary(length) {
        length -= 1;
    }
    unsafe {
        std::ptr::copy_nonoverlapping(text.as_ptr().cast(), to, length);
        *to.add(length) = 0;
    }
}

/// Whether `program` (a path in UTF-8) starts a Lucifen game: 1, with the game's title, or 0.
///
/// # Safety
/// `program` is a C string and `title` has room for `size` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_identify(
    program: *const c_char,
    title: *mut c_char,
    size: usize,
) -> c_int {
    let found = guard(|| {
        let program = unsafe { string(program) }?;
        let program = Path::new(&program);
        let root = program
            .parent()
            .ok_or_else(|| std::io::Error::other("no folder"))?;
        let name = reader::title(root)?;
        if !reader::is_launcher(&std::fs::read(program)?) {
            return Err(std::io::Error::other("not the game's program"));
        }
        Ok(name)
    });
    match found {
        Some(name) => {
            unsafe { copy_out(&name, title, size) };
            1
        }
        None => 0,
    }
}

/// Opens the game in the folder `root`, with its saves in `saves`; null when it cannot.
///
/// # Safety
/// Both are C strings.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_open(root: *const c_char, saves: *const c_char) -> *mut Player {
    guard(|| {
        let (root, saves) = unsafe { (string(root)?, string(saves)?) };
        Player::open(Path::new(&root), Path::new(&saves))
    })
    .map_or(std::ptr::null_mut(), |player| {
        Box::into_raw(Box::new(player))
    })
}

/// # Safety
/// `player` is null or `lucifen_open`'s, and is not used again.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_close(player: *mut Player) {
    if !player.is_null() {
        guard(|| {
            drop(unsafe { Box::from_raw(player) });
            Ok(())
        });
    }
}

/// # Safety
/// `player` is `lucifen_open`'s.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_size(player: *const Player, width: &mut u32, height: &mut u32) {
    (*width, *height) = unsafe { &*player }.size();
}

/// The buttons' bits in `LucifenInput::buttons`, in the order of the header's enumeration.
const BUTTONS: [fn(&mut Buttons) -> &mut bool; 11] = [
    |buttons| &mut buttons.primary,
    |buttons| &mut buttons.secondary,
    |buttons| &mut buttons.up,
    |buttons| &mut buttons.down,
    |buttons| &mut buttons.left,
    |buttons| &mut buttons.right,
    |buttons| &mut buttons.confirm,
    |buttons| &mut buttons.cancel,
    |buttons| &mut buttons.skip,
    |buttons| &mut buttons.page_up,
    |buttons| &mut buttons.page_down,
];

#[repr(C)]
pub struct LucifenInput {
    pub x: i32,
    pub y: i32,
    pub has_pointer: i32,
    pub wheel: i32,
    pub buttons: u32,
}

/// One frame of `microseconds`: 1 while the game goes on, 0 once it has ended itself, -1 when it
/// failed (`lucifen_error`).
///
/// # Safety
/// `player` is `lucifen_open`'s.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_run(
    player: *mut Player,
    microseconds: u32,
    input: &LucifenInput,
) -> c_int {
    let mut buttons = Buttons::default();
    for (bit, button) in BUTTONS.iter().enumerate() {
        *button(&mut buttons) = input.buttons >> bit & 1 != 0;
    }
    let input = Input {
        pointer: (input.has_pointer != 0).then_some([input.x, input.y]),
        wheel: input.wheel,
        buttons,
    };
    guard(|| unsafe { &mut *player }.run(Duration::from_micros(microseconds.into()), input))
        .map_or(-1, c_int::from)
}

/// The picture as XRGB8888 (blue in the lowest byte), `width * height` pixels: 1, or 0 when there
/// is none of that size.
///
/// # Safety
/// `player` is `lucifen_open`'s and `pixels` has room for the picture.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_picture(
    player: *const Player,
    pixels: *mut u32,
    width: u32,
    height: u32,
) -> c_int {
    let Some(picture) = unsafe { &*player }.picture() else {
        return 0;
    };
    if (picture.width, picture.height) != (width, height) {
        return 0;
    }
    let pixels =
        unsafe { std::slice::from_raw_parts_mut(pixels, width as usize * height as usize) };
    for (to, from) in pixels.iter_mut().zip(picture.pixels().as_chunks::<4>().0) {
        *to = u32::from_be_bytes([255, from[0], from[1], from[2]]);
    }
    1
}

/// `frames` of interleaved 48 kHz stereo.
///
/// # Safety
/// `player` is `lucifen_open`'s and `samples` has room for `frames * 2`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_sound(player: *const Player, samples: *mut i16, frames: usize) {
    let samples = unsafe { std::slice::from_raw_parts_mut(samples, frames * 2) };
    let mut mixed = vec![0.0f32; samples.len()];
    unsafe { &*player }.sound(&mut mixed);
    for (to, from) in samples.iter_mut().zip(mixed) {
        *to = (from.clamp(-1.0, 1.0) * 32767.0) as i16;
    }
}

/// Why the last call on this thread failed.
///
/// # Safety
/// `text` has room for `size` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_error(text: *mut c_char, size: usize) {
    ERROR.with(|error| unsafe { copy_out(&error.borrow(), text, size) });
}

/// The text block (src/reader_text.rs in the engine), any thread.
///
/// # Safety
/// `buffer` has room for `size` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn lucifen_text_read(address: u64, buffer: *mut u8, size: usize) -> usize {
    if buffer.is_null() || size == 0 {
        return 0;
    }
    reader_text::read(address, unsafe { std::slice::from_raw_parts_mut(buffer, size) })
}

#[unsafe(no_mangle)]
pub extern "C" fn lucifen_text_size() -> u64 {
    reader_text::SIZE as u64
}
