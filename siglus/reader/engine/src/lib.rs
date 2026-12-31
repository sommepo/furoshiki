//! The C interface of the engine, for the libretro front (reader/libretro/siglus_libretro.cpp)
//! and the core's glue (reader/core_library/siglus_core.cpp). reader/libretro/siglus.h
//! declares it. A panic never crosses it: the call fails and the game ends.

pub mod block;
pub mod player;

use anyhow::{Result, anyhow};
use player::{Input, Player};
use std::cell::RefCell;
use std::ffi::{CStr, c_char, c_int};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::path::Path;

thread_local! {
    static ERROR: RefCell<String> = const { RefCell::new(String::new()) };
}

/// Runs `work`; an error or a panic is kept for `siglus_error`.
fn guard<T>(work: impl FnOnce() -> Result<T>) -> Option<T> {
    let failure = match catch_unwind(AssertUnwindSafe(work)) {
        Ok(Ok(value)) => return Some(value),
        Ok(Err(error)) => format!("{error:#}"),
        Err(panic) => panic.downcast_ref::<String>().cloned()
            .or_else(|| panic.downcast_ref::<&str>().map(|text| (*text).to_owned()))
            .unwrap_or_else(|| "the engine stopped".to_owned()),
    };
    ERROR.with(|error| *error.borrow_mut() = failure);
    None
}

/// # Safety
/// `text` is null or a C string.
unsafe fn string(text: *const c_char) -> Result<String> {
    if text.is_null() { return Err(anyhow!("no path")); }
    Ok(unsafe { CStr::from_ptr(text) }.to_str()?.to_owned())
}

/// # Safety
/// `to` is null or has room for `size` bytes.
unsafe fn copy_out(text: &str, to: *mut c_char, size: usize) {
    if to.is_null() || size == 0 { return; }
    let mut length = text.len().min(size - 1);
    while !text.is_char_boundary(length) { length -= 1; }
    unsafe {
        std::ptr::copy_nonoverlapping(text.as_ptr().cast(), to, length);
        *to.add(length) = 0;
    }
}

/// Opens the game in the folder `root`, with its saves in `saves`; null when it cannot.
///
/// # Safety
/// Both are C strings.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn siglus_open(root: *const c_char, saves: *const c_char) -> *mut Player {
    guard(|| {
        let (root, saves) = unsafe { (string(root)?, string(saves)?) };
        Player::open(Path::new(&root), Path::new(&saves))
    })
    .map_or(std::ptr::null_mut(), |player| Box::into_raw(Box::new(player)))
}

/// # Safety
/// `player` is null or `siglus_open`'s, and is not used again.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn siglus_close(player: *mut Player) {
    if !player.is_null() {
        guard(|| {
            drop(unsafe { Box::from_raw(player) });
            Ok(())
        });
    }
}

/// # Safety
/// `player` is `siglus_open`'s.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn siglus_size(player: *const Player, width: &mut u32, height: &mut u32) {
    [*width, *height] = unsafe { &*player }.size();
}

#[repr(C)]
pub struct SiglusInput {
    pub x: i32,
    pub y: i32,
    pub has_pointer: i32,
    pub wheel: i32,
    pub buttons: u32,
}

/// One picture, `ticks` sixtieths of a second after the last one: 1 while the game goes on, 0 once it has ended itself, -1 when it
/// failed (`siglus_error`).
///
/// # Safety
/// `player` is `siglus_open`'s.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn siglus_run(player: *mut Player, input: &SiglusInput, ticks: u32) -> c_int {
    let input = Input {
        pointer: (input.has_pointer != 0).then_some([input.x, input.y]),
        wheel: input.wheel, buttons: input.buttons,
    };
    guard(|| unsafe { &mut *player }.run(input, ticks)).map_or(-1, c_int::from)
}

/// The newest picture as XRGB8888 (blue in the lowest byte), `width * height` pixels: 1 when it was
/// written, 0 when no new one is ready, -1 when there is none of that size.
///
/// # Safety
/// `player` is `siglus_open`'s and `pixels` has room for the picture.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn siglus_picture(player: *mut Player, pixels: *mut u32, width: u32, height: u32) -> c_int {
    let player = unsafe { &mut *player };
    guard(|| {
        if player.size() != [width, height] { return Err(anyhow!("the picture has another size")); }
        let bytes = unsafe { std::slice::from_raw_parts_mut(pixels.cast::<u8>(), width as usize * height as usize * 4) };
        player.picture(bytes)
    })
    .map_or(-1, c_int::from)
}

/// `frames` of interleaved 48 kHz stereo.
///
/// # Safety
/// `player` is `siglus_open`'s and `samples` has room for `frames * 2`.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn siglus_sound(player: *mut Player, samples: *mut i16, frames: usize) {
    let samples = unsafe { std::slice::from_raw_parts_mut(samples, frames * 2) };
    let mut mixed = vec![[0.0f32; 2]; frames];
    if guard(|| unsafe { &mut *player }.sound(&mut mixed)).is_none() { mixed.fill([0.0; 2]); }
    for (to, from) in samples.iter_mut().zip(mixed.as_flattened()) { *to = (from.clamp(-1.0, 1.0) * 32767.0) as i16; }
}

/// Why the last call on this thread failed.
///
/// # Safety
/// `text` has room for `size` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn siglus_error(text: *mut c_char, size: usize) {
    ERROR.with(|error| unsafe { copy_out(&error.borrow(), text, size) });
}

/// The text block (block.rs), any thread.
///
/// # Safety
/// `buffer` has room for `size` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn siglus_text_read(address: u64, buffer: *mut u8, size: usize) -> usize {
    if buffer.is_null() || size == 0 { return 0; }
    block::read(address, unsafe { std::slice::from_raw_parts_mut(buffer, size) })
}

#[unsafe(no_mangle)]
pub extern "C" fn siglus_text_size() -> u64 { block::SIZE as u64 }
