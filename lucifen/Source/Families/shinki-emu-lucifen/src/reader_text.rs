//! Reader fork: the text block a reading frontend reads.
//!
//! What the engine lays out as text goes into one block, which the core shows to the frontend as
//! memory from `BASE`. Every field is little-endian. A reader reads the header, then each slot
//! newer than the last one it read; a slot's own serial says it was not written over meanwhile.
//!
//! Slot kinds:
//! - `MESSAGE`: a line of the story was opened in a message window. The whole line is given at
//!   once, before the window types it out. Places are in the window's own pixels: the windows on
//!   the screen and where they are is in the header, every frame. `value` is 1 for a line that is
//!   shown again: the backlog's, or the story's own after a menu or a loaded save.
//! - `CHOICES`: a list of choices is on the screen, one row a line. Places are the screen's.
//! - `CHOICES_CLOSED`: it no longer is.
//! - `SURFACE`: text drawn straight into a picture, `value`. Places are the picture's.

use crate::text::Font;
use roukaku_text::TextLayoutResult;
use std::sync::Mutex;

pub const BASE: u64 = 0x1000_0000;
const MAGIC: u32 = 0x5243_554c; // "LUCR"
const VERSION: u32 = 1;
const SLOTS: usize = 32;
const GLYPHS: usize = 1024;
const TEXT: usize = 8192;
const NAME: usize = 128;

pub(crate) const MESSAGE: u32 = 1;
pub(crate) const CHOICES: u32 = 2;
pub(crate) const CHOICES_CLOSED: u32 = 3;
pub(crate) const SURFACE: u32 = 4;

pub(crate) type Place = [i32; 4];

/// Header, `HEADER` bytes: magic, version, serial (the newest slot's; 0: none yet), slot count,
/// picture width and height, frames played, slot size, how many message windows are on the
/// screen; from `WINDOWS`, each one's handle, x and y.
const HEADER: usize = 256;
const WINDOWS: usize = 64;
const MAX_WINDOWS: usize = 16;
/// Slot n = serial % slots, at `HEADER + n * SLOT`: serial, kind, window, value, glyph count,
/// text bytes, zeros up to `SLOT_NAME`; the speaker's name; the glyphs' x, y, width, height, one
/// for each character of the text that is not a line break; the text. Text is UTF-8 that ends
/// with a zero.
const SLOT_NAME: usize = 64;
const SLOT_GLYPHS: usize = SLOT_NAME + NAME;
const SLOT_TEXT: usize = SLOT_GLYPHS + GLYPHS * 16;
const SLOT: usize = SLOT_TEXT + TEXT;
pub const SIZE: usize = HEADER + SLOTS * SLOT;

struct Block {
    bytes: Vec<u8>,
    serial: u32,
}

static BLOCK: Mutex<Block> = Mutex::new(Block {
    bytes: Vec::new(),
    serial: 0,
});

impl Block {
    fn put(&mut self, at: usize, value: u32) {
        self.bytes[at..at + 4].copy_from_slice(&value.to_le_bytes());
    }

    fn put_text(&mut self, at: usize, size: usize, text: &str) -> usize {
        let mut length = text.len().min(size - 1);
        while !text.is_char_boundary(length) {
            length -= 1;
        }
        self.bytes[at..at + length].copy_from_slice(&text.as_bytes()[..length]);
        self.bytes[at + length] = 0;
        length
    }
}

/// Empties the block for a game about to start.
pub(crate) fn reset(size: (u32, u32)) {
    let mut block = BLOCK.lock().unwrap();
    block.bytes = vec![0; SIZE];
    block.serial = 0;
    for (index, value) in [MAGIC, VERSION, 0, SLOTS as u32, size.0, size.1, 0, SLOT as u32]
        .into_iter()
        .enumerate()
    {
        block.put(index * 4, value);
    }
}

/// Once a frame: the message windows on the screen and their places.
pub(crate) fn frame(windows: &[(i32, [i32; 2])]) {
    let mut block = BLOCK.lock().unwrap();
    if block.bytes.is_empty() {
        return;
    }
    let played = u32::from_le_bytes(block.bytes[24..28].try_into().unwrap());
    block.put(24, played.wrapping_add(1));
    let windows = &windows[..windows.len().min(MAX_WINDOWS)];
    block.put(32, windows.len() as u32);
    for (index, &(handle, [x, y])) in windows.iter().enumerate() {
        for (field, value) in [handle, x, y].into_iter().enumerate() {
            block.put(WINDOWS + index * 12 + field * 4, value as u32);
        }
    }
}

pub(crate) fn publish(
    kind: u32,
    window: i32,
    value: i32,
    speaker: &str,
    text: &str,
    places: &[Place],
) {
    let mut block = BLOCK.lock().unwrap();
    if block.bytes.is_empty() {
        return;
    }
    let serial = block.serial.wrapping_add(1).max(1);
    block.serial = serial;
    let slot = HEADER + serial as usize % SLOTS * SLOT;
    let count = places.len().min(GLYPHS);
    let bytes = block.put_text(slot + SLOT_TEXT, TEXT, text);
    block.put_text(slot + SLOT_NAME, NAME, speaker);
    for (index, place) in places[..count].iter().enumerate() {
        for (side, &value) in place.iter().enumerate() {
            block.put(slot + SLOT_GLYPHS + index * 16 + side * 4, value as u32);
        }
    }
    for (index, value) in [serial, kind, window as u32, value as u32, count as u32, bytes as u32]
        .into_iter()
        .enumerate()
    {
        block.put(slot + index * 4, value);
    }
    block.put(8, serial);
}

/// Copies from the block; what is outside it is left alone. Returns the bytes copied.
pub fn read(address: u64, buffer: &mut [u8]) -> usize {
    let block = BLOCK.lock().unwrap();
    let Some(from) = address
        .checked_sub(BASE)
        .and_then(|at| usize::try_from(at).ok())
        .filter(|&at| at < block.bytes.len())
    else {
        return 0;
    };
    let count = buffer.len().min(block.bytes.len() - from);
    buffer[..count].copy_from_slice(&block.bytes[from..from + count]);
    count
}

/// Where each character of `text` is drawn, line breaks left out: `layout` is the text's, drawn
/// at `origin` with `spacing` more pixels between characters.
pub(crate) fn places(
    layout: &TextLayoutResult,
    text: &str,
    font: &Font,
    origin: [i32; 2],
    spacing: i32,
) -> Vec<Place> {
    let size = i32::from(font.size);
    let mut found = std::collections::BTreeMap::<usize, Place>::new();
    let mut line = None;
    let mut index = 0;
    for glyph in layout.shaped_runs.iter().flat_map(|run| &run.glyphs) {
        if line != Some(glyph.line) {
            line = Some(glyph.line);
            index = 0;
        }
        let row = layout.lines.iter().find(|row| row.line == glyph.line);
        let (top, height) = row.map_or((0.0, size as f32), |row| (row.top, row.height));
        let place = [
            origin[0] + glyph.x.round() as i32 + spacing * index,
            origin[1] + (top + (height - size as f32) / 2.0).round() as i32,
            (glyph.advance.round() as i32 + spacing).max(1),
            size,
        ];
        index += 1;
        found.entry(glyph.source.start as usize).or_insert(place);
    }
    // A character that shares its glyph with the one before (a ligature) has that one's place.
    let mut last = [origin[0], origin[1], 1, size];
    text.char_indices()
        .filter(|&(_, value)| value != '\n')
        .map(|(at, _)| {
            last = found.get(&at).copied().unwrap_or(last);
            last
        })
        .collect()
}
