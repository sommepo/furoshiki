//! The text block a reading program reads.
//!
//! What the engine shows as text goes into one block, which the core shows as memory from `BASE`.
//! It holds the screen as it is after the newest picture: a header and a record for each string.
//! Every field is little-endian and text is UTF-8.

use siglus_scene_vm::runtime::reader_text::ReaderText;
use std::sync::{Mutex, MutexGuard, PoisonError};

pub const BASE: u64 = 0x1000_0000;
const MAGIC: u32 = 0x5454_4753; // "SGTT"
const VERSION: u32 = 1;
/// Header: magic, version, serial (one more each time the strings change), the picture's width and
/// height, how many records there are, a record's size, where the first one is.
const HEADER: usize = 64;
/// A record: kind (0 a message window, 1 an answer, 2 a row of the backlog, 3 a string that a script
/// draws, 4 a picture made of characters), the backlog's row, characters, text bytes, characters still waiting to appear, and how many
/// readings there are. From `SOURCE`, where the string comes from; then the speaker, x, y, width and
/// height (16 bits each) for each character, the text, and the readings: first character, how many
/// (16 bits each), and the reading itself.
const SOURCE: usize = 64;
const SPEAKER: usize = SOURCE + 64;
const PLACES: usize = SPEAKER + 128;
const CHARACTERS: usize = 1024;
const TEXT: usize = PLACES + CHARACTERS * 8;
const RUBY: usize = TEXT + CHARACTERS * 4;
const RUBY_SIZE: usize = 64;
const RUBIES: usize = 32;
const RECORD: usize = RUBY + RUBIES * RUBY_SIZE;
const RECORDS: usize = 96;
pub const SIZE: usize = HEADER + RECORDS * RECORD;

struct Block {
    bytes: Vec<u8>,
    serial: u32,
    texts: Vec<ReaderText>,
}

static BLOCK: Mutex<Block> = Mutex::new(Block { bytes: Vec::new(), serial: 0, texts: Vec::new() });

fn lock() -> MutexGuard<'static, Block> {
    BLOCK.lock().unwrap_or_else(PoisonError::into_inner)
}

impl Block {
    fn put(&mut self, at: usize, value: u32) {
        self.bytes[at..at + 4].copy_from_slice(&value.to_le_bytes());
    }

    /// The text cut to `size` bytes with its closing zero.
    fn put_text(&mut self, at: usize, size: usize, text: &str) {
        let mut length = text.len().min(size - 1);
        while !text.is_char_boundary(length) { length -= 1; }
        self.bytes[at..at + length].copy_from_slice(&text.as_bytes()[..length]);
        self.bytes[at + length] = 0;
    }

    fn write(&mut self, at: usize, found: &ReaderText) {
        let count = found.places.len().min(CHARACTERS);
        let bytes = found.text.char_indices().nth(count).map_or(found.text.len(), |(end, _)| end);
        for (index, value) in [
            found.kind as u32, found.row, count as u32, bytes as u32, found.waiting,
            found.ruby.len().min(RUBIES) as u32,
        ].into_iter().enumerate() {
            self.put(at + index * 4, value);
        }
        self.put_text(at + SOURCE, SPEAKER - SOURCE, &found.source);
        self.put_text(at + SPEAKER, PLACES - SPEAKER, &found.speaker);
        for (index, value) in found.places[..count].iter().flatten().enumerate() {
            let value = (*value).clamp(i16::MIN.into(), i16::MAX.into()) as i16;
            let at = at + PLACES + index * 2;
            self.bytes[at..at + 2].copy_from_slice(&value.to_le_bytes());
        }
        self.bytes[at + TEXT..at + TEXT + bytes].copy_from_slice(&found.text.as_bytes()[..bytes]);
        for (index, (first, length, reading)) in found.ruby.iter().take(RUBIES).enumerate() {
            let at = at + RUBY + index * RUBY_SIZE;
            self.put(at, (*first).min(0xffff) | (*length).min(0xffff) << 16);
            self.put_text(at + 4, RUBY_SIZE - 4, reading);
        }
    }
}

/// Empties the block for a game about to start.
pub fn reset(size: [u32; 2]) {
    let mut block = lock();
    block.bytes = vec![0; SIZE];
    block.serial = 0;
    block.texts.clear();
    for (index, value) in [
        MAGIC, VERSION, 0, size[0], size[1], 0, RECORD as u32, (BASE as usize + HEADER) as u32,
    ].into_iter().enumerate() {
        block.put(index * 4, value);
    }
}

pub fn publish(texts: &[ReaderText]) {
    let mut block = lock();
    if block.texts == *texts || block.bytes.is_empty() { return; }
    let count = texts.len().min(RECORDS);
    for (index, found) in texts[..count].iter().enumerate() {
        if block.texts.get(index) != Some(found) { block.write(HEADER + index * RECORD, found); }
    }
    block.serial = block.serial.wrapping_add(1);
    let serial = block.serial;
    block.put(8, serial);
    block.put(20, count as u32);
    block.texts = texts.to_vec();
}

/// Any thread. Returns how many bytes were read.
pub fn read(address: u64, buffer: &mut [u8]) -> usize {
    let block = lock();
    let Some(from) = address.checked_sub(BASE).map(|from| from as usize).filter(|from| *from < block.bytes.len())
    else { return 0 };
    let size = buffer.len().min(block.bytes.len() - from);
    buffer[..size].copy_from_slice(&block.bytes[from..from + size]);
    size
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_record_holds_its_string_and_the_serial_counts_changes() {
        reset([1280, 720]);
        let found = ReaderText {
            source: "window".into(), text: "本を\n読む".into(), speaker: "栞".into(),
            places: vec![[10, 20, 30, 31], [40, 20, 30, 31], [0; 4], [10, 60, 30, 31], [40, 60, 30, 31]],
            waiting: 1, ruby: vec![(0, 1, "ほん".into())], ..ReaderText::default()
        };
        publish(std::slice::from_ref(&found));
        publish(&[found]);
        let word = |at: u64| {
            let mut bytes = [0; 4];
            assert_eq!(read(BASE + at, &mut bytes), 4);
            u32::from_le_bytes(bytes)
        };
        assert_eq!([word(8), word(12), word(16), word(20)], [1, 1280, 720, 1]);
        let record = HEADER as u64;
        assert_eq!([word(record + 8), word(record + 12), word(record + 16), word(record + 20)], [5, 13, 1, 1]);
        assert_eq!(word(record + PLACES as u64 + 24), 10 | 60 << 16);
        let mut text = [0; 13];
        assert_eq!(read(BASE + record + TEXT as u64, &mut text), 13);
        assert_eq!(std::str::from_utf8(&text), Ok("本を\n読む"));
        assert_eq!(word(record + RUBY as u64), 1 << 16);
        publish(&[]);
        assert_eq!([word(8), word(20)], [2, 0]);
    }
}
