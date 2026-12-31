//! The strings on the screen with a box for each character, for a program that reads the game.
//!
//! They are taken from the frame that is about to be drawn: a character counts when its own sprite is
//! in it, so hidden windows, cleared text and characters still waiting to appear are left out. The box
//! is the character's cell, not its ink. A string that a menu's picture mostly covers is left out too.

use super::globals::{ObjectBackend, ObjectState};
use super::ui::UiRuntime;
use super::CommandContext;
use crate::image_manager::ImageManager;
use crate::layer::{LayerId, RenderFrame, Sprite, SpriteBlend, SpriteFit, SpriteId, SpriteSizeMode};
use std::collections::HashMap;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum ReaderTextKind {
    /// The text of a message window.
    #[default]
    Message,
    /// An answer of a message window's list.
    Choice,
    /// A row of the engine's own backlog.
    Backlog,
    /// A string that a script draws: menus, buttons, notes, a game's own backlog.
    Object,
    /// A picture that a script puts together from sheets of characters: a chat's messages.
    Picture,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct ReaderText {
    pub kind: ReaderTextKind,
    /// Where it comes from: a window's number, or an object's stage and place in its lists.
    pub source: String,
    pub text: String,
    /// x, y, width and height for each character, in the game's pixels; zeros for a line's end.
    pub places: Vec<[i32; 4]>,
    /// Characters of the message that have not appeared yet.
    pub waiting: u32,
    pub speaker: String,
    /// First character, how many, and the reading over them.
    pub ruby: Vec<(u32, u32, String)>,
    /// The place in the engine's history, counted from 1, for a row of the backlog.
    pub row: u32,
}

/// The sprites of a frame, from the back to the front.
struct Drawn<'a> {
    order: Vec<&'a Sprite>,
    index: HashMap<(LayerId, SpriteId), usize>,
    images: &'a ImageManager,
}

impl<'a> Drawn<'a> {
    fn get(&self, key: &(LayerId, SpriteId)) -> Option<(usize, &'a Sprite)> {
        self.index.get(key).map(|index| (*index, self.order[*index]))
    }

    /// Whether what is drawn in front leaves less than half of these characters to see.
    fn covered(&self, cells: &[Cell]) -> bool {
        let step = (cells.len() / 4).max(1);
        let (mut left, mut count) = (0.0, 0);
        for cell in cells.iter().step_by(step) {
            let (x, y) = (cell.x + cell.width * 0.5, cell.y + cell.height * 0.5);
            // A character's own outline and the characters beside it are no cover.
            let least = cell.height * 6.0;
            left += self.order[cell.sprite + 1..].iter()
                .map(|sprite| 1.0 - strength(self.images, sprite, x, y, least)).product::<f32>();
            count += 1;
        }
        count > 0 && left / (count as f32) < 0.5
    }
}

/// How much of what is behind it a sprite hides at a point: 0 to 1.
fn strength(images: &ImageManager, sprite: &Sprite, x: f32, y: f32, least: f32) -> f32 {
    if sprite.blend != SpriteBlend::Normal || sprite.scale_x == 0.0 || sprite.scale_y == 0.0 {
        return 0.0;
    }
    if let Some(clip) = sprite.dst_clip
        && (x < clip.left as f32 || y < clip.top as f32 || x >= clip.right as f32 || y >= clip.bottom as f32)
    {
        return 0.0;
    }
    let Some(image) = sprite.image_id.as_ref().and_then(|id| images.get(id)) else { return 0.0 };
    let (width, height) = match sprite.size_mode {
        SpriteSizeMode::Intrinsic => (image.width as f32, image.height as f32),
        SpriteSizeMode::Explicit { width, height } => (width as f32, height as f32),
    };
    if (width * sprite.scale_x).abs() < least || (height * sprite.scale_y).abs() < least { return 0.0; }
    let (mut left, mut top) = match sprite.fit {
        SpriteFit::PixelRect => (sprite.x as f32, sprite.y as f32),
        SpriteFit::FullScreen => (0.0, 0.0),
    };
    let mut center = [sprite.pivot_x, sprite.pivot_y];
    if sprite.object_anchor {
        center = [center[0] + sprite.texture_center_x, center[1] + sprite.texture_center_y];
    } else {
        left += sprite.pivot_x;
        top += sprite.pivot_y;
    }
    let (sin, cos) = (-sprite.rotate).sin_cos();
    let (dx, dy) = (x - left, y - top);
    let local = [(dx * cos - dy * sin) / sprite.scale_x + center[0], (dx * sin + dy * cos) / sprite.scale_y + center[1]];
    if local[0] < 0.0 || local[1] < 0.0 || local[0] >= width || local[1] >= height { return 0.0; }
    let (mut u, mut v) = (local[0] as i64, local[1] as i64);
    if let Some(clip) = sprite.src_clip {
        u += i64::from(clip.left);
        v += i64::from(clip.top);
    } else {
        u = (local[0] / width * image.width as f32) as i64;
        v = (local[1] / height * image.height as f32) as i64;
    }
    let at = (v * i64::from(image.width) + u) * 4 + 3;
    let ink = if sprite.alpha_blend { usize::try_from(at).ok().and_then(|at| image.rgba.get(at)).copied().unwrap_or(0) } else { 255 };
    f32::from(ink) / 255.0 * f32::from(sprite.alpha) / 255.0 * f32::from(sprite.tr) / 255.0
}

struct Cell {
    ch: char,
    x: f32,
    y: f32,
    width: f32,
    height: f32,
    /// Its sprite's place in the order of drawing.
    sprite: usize,
}

/// A cell whose top left corner is `dx`, `dy` from the sprite's, after the sprite's scale and turn.
fn cell((index, sprite): (usize, &Sprite), ch: char, dx: i32, dy: i32, size: i32) -> Cell {
    let width = if ch.is_ascii() || ('\u{ff61}'..='\u{ff9f}').contains(&ch) { (size + 1) / 2 } else { size };
    let (sin, cos) = sprite.rotate.sin_cos();
    let mut low = [f32::MAX; 2];
    let mut high = [f32::MIN; 2];
    for (x, y) in [(dx, dy), (dx + width, dy), (dx, dy + size), (dx + width, dy + size)] {
        let x = (x as f32 - sprite.pivot_x) * sprite.scale_x;
        let y = (y as f32 - sprite.pivot_y) * sprite.scale_y;
        let at = [
            sprite.x as f32 + sprite.pivot_x + x * cos - y * sin,
            sprite.y as f32 + sprite.pivot_y + x * sin + y * cos,
        ];
        for axis in 0..2 {
            low[axis] = low[axis].min(at[axis]);
            high[axis] = high[axis].max(at[axis]);
        }
    }
    Cell { ch, x: low[0], y: low[1], width: high[0] - low[0], height: high[1] - low[1], sprite: index }
}

/// The characters in order, with a line's end where the next one starts another row or column.
fn put_lines(cells: &[Cell], vertical: bool, text: &mut String, places: &mut Vec<[i32; 4]>) {
    let mut last: Option<&Cell> = None;
    for now in cells {
        if let Some(last) = last {
            let new_line = if vertical {
                (now.x - last.x).abs() > last.width * 0.5
            } else {
                (now.y - last.y).abs() > last.height * 0.5
            };
            if new_line {
                text.push('\n');
                places.push([0; 4]);
            }
        }
        text.push(now.ch);
        places.push([now.x, now.y, now.width, now.height].map(|value| value.round() as i32));
        last = Some(now);
    }
}

fn overlap(low: f32, size: f32, other: f32, other_size: f32) -> bool {
    let middle = other + other_size * 0.5;
    middle >= low && middle < low + size
}

/// Which characters each reading stands over: those under it, on the row nearest to it.
fn put_ruby(cells: &[Cell], readings: &[Cell], found: &mut ReaderText, vertical: bool) {
    let mut at = 0;
    while at < readings.len() {
        let mut end = at + 1;
        while end < readings.len() {
            let (last, next) = (&readings[end - 1], &readings[end]);
            let near = if vertical {
                (next.x - last.x).abs() < 1.0 && next.y >= last.y && next.y - last.y < last.height * 3.0
            } else {
                (next.y - last.y).abs() < 1.0 && next.x >= last.x && next.x - last.x < last.width * 3.0
            };
            if !near { break; }
            end += 1;
        }
        let (first, last) = (&readings[at], &readings[end - 1]);
        let under = |cell: &Cell| if vertical {
            cell.x < first.x && first.x - cell.x < cell.width * 1.8
                && overlap(first.y - 1.0, last.y + last.height - first.y + 2.0, cell.y, cell.height)
        } else {
            cell.y > first.y && cell.y - first.y < cell.height * 1.2
                && overlap(first.x - 1.0, last.x + last.width - first.x + 2.0, cell.x, cell.width)
        };
        let covered: Vec<usize> = cells.iter().enumerate().filter(|(_, cell)| under(cell)).map(|(index, _)| index).collect();
        if let (Some(from), Some(to)) = (covered.first(), covered.last()) {
            // `places` also has the line ends, which `cells` does not.
            let mut seen = 0;
            let (mut start, mut stop) = (0, 0);
            for (index, place) in found.places.iter().enumerate() {
                if *place == [0; 4] { continue; }
                if seen == *from { start = index; }
                if seen == *to { stop = index; }
                seen += 1;
            }
            let reading = readings[at..end].iter().map(|cell| cell.ch).collect();
            found.ruby.push((start as u32, (stop - start + 1) as u32, reading));
        }
        at = end;
    }
}

fn message(ui: &UiRuntime, drawn: &Drawn, source: String, out: &mut Vec<ReaderText>) {
    let Some(layer) = ui.mwnd.layer else { return };
    let vertical = ui.mwnd.window.vertical_writing;
    let mut found = ReaderText { source, ..ReaderText::default() };
    let (mut cells, mut readings) = (Vec::new(), Vec::new());
    for runtime in &ui.mwnd.msg.glyph_layers {
        let Some(glyph) = runtime.source_index.and_then(|index| ui.mwnd.msg.glyphs.get(index)) else { continue };
        let sprite = runtime.body_sprite.and_then(|id| drawn.get(&(layer, id)));
        let Some(sprite) = sprite else {
            found.waiting += u32::from(!glyph.ruby && !glyph.ch.is_whitespace());
            continue;
        };
        let cell = cell(sprite, glyph.ch, -runtime.body_offset.0, -runtime.body_offset.1, glyph.size.max(1));
        if glyph.ruby { readings.push(cell) } else { cells.push(cell) }
    }
    if cells.is_empty() || drawn.covered(&cells) { return; }
    put_lines(&cells, vertical, &mut found.text, &mut found.places);
    put_ruby(&cells, &readings, &mut found, vertical);
    if ui.mwnd.name.appear || !ui.mwnd.projection_active {
        found.speaker = ui.mwnd.name.text.clone().unwrap_or_default();
    }
    out.push(found);
}

/// The strings of an object and of the objects in it. Returns nothing for one that is not drawn.
fn object(obj: &ObjectState, kind: ReaderTextKind, source: &str, vertical: bool, drawn: &Drawn, out: &mut Vec<ReaderText>) {
    if let ObjectBackend::String { layer_id, glyphs, .. } = &obj.backend {
        let cells: Vec<Cell> = glyphs.iter().filter_map(|glyph| {
            let sprite = drawn.get(&(*layer_id, glyph.body_sprite_id))?;
            let (ch, dx, dy, size) = glyph.reader_cell;
            Some(cell(sprite, ch, dx, dy, size))
        }).collect();
        if !cells.is_empty() && !drawn.covered(&cells) {
            let mut found = ReaderText { kind, source: source.to_owned(), ..ReaderText::default() };
            put_lines(&cells, vertical, &mut found.text, &mut found.places);
            out.push(found);
        }
    }
    for (index, child) in obj.runtime.child_objects.iter().enumerate() {
        object(child, kind, &format!("{source}.{index}"), vertical, drawn, out);
    }
}

/// The text of the pictures that are made from sheets of characters.
fn pictures(drawn: &Drawn, out: &mut Vec<ReaderText>) {
    for (index, sprite) in drawn.order.iter().enumerate() {
        let Some(id) = &sprite.image_id else { continue };
        let Some(characters) = drawn.images.picture_characters(id) else { continue };
        // The characters stand closer together than their cells are wide.
        let step = characters.windows(2).filter(|pair| pair[0].y == pair[1].y && pair[1].x > pair[0].x)
            .map(|pair| pair[1].x - pair[0].x).min();
        let mut center = [sprite.pivot_x, sprite.pivot_y];
        let mut corner = [sprite.x as f32, sprite.y as f32];
        if sprite.object_anchor {
            center = [center[0] + sprite.texture_center_x, center[1] + sprite.texture_center_y];
        } else {
            corner = [corner[0] + sprite.pivot_x, corner[1] + sprite.pivot_y];
        }
        let cells: Vec<Cell> = characters.iter().map(|found| {
            let size = step.unwrap_or(found.size).min(found.size);
            let top = found.y + (found.size - size) / 2;
            Cell {
                ch: found.ch,
                x: corner[0] + (found.x as f32 - center[0]) * sprite.scale_x,
                y: corner[1] + (top as f32 - center[1]) * sprite.scale_y,
                width: size as f32 * sprite.scale_x,
                height: size as f32 * sprite.scale_y,
                sprite: index,
            }
        }).collect();
        // A message that is scrolled away stays in the list outside the phone's screen.
        let outside = cells.iter().filter(|cell| {
            let (x, y) = (cell.x + cell.width * 0.5, cell.y + cell.height * 0.5);
            y < 0.0 || sprite.dst_clip.is_some_and(|clip| {
                x < clip.left as f32 || y < clip.top as f32 || x >= clip.right as f32 || y >= clip.bottom as f32
            })
        }).count();
        if outside * 2 > cells.len() || drawn.covered(&cells) { continue; }
        let mut found = ReaderText { kind: ReaderTextKind::Picture, source: format!("picture{}", id.index()), ..ReaderText::default() };
        put_lines(&cells, false, &mut found.text, &mut found.places);
        out.push(found);
    }
}

impl CommandContext {
    pub fn reader_texts(&self, frame: &RenderFrame) -> Vec<ReaderText> {
        // While a picture changes into the next one, both are drawn: only the new one is read.
        let lists: Vec<&[crate::layer::RenderSprite]> = match &frame.wipe {
            Some(wipe) => vec![&wipe.under, &wipe.next, &wipe.over],
            None => vec![&frame.sprites],
        };
        let mut drawn = Drawn { order: Vec::new(), index: HashMap::new(), images: &self.images };
        for item in lists.into_iter().flatten() {
            if !item.sprite.visible || item.sprite.alpha == 0 || item.sprite.tr == 0 { continue; }
            if let (Some(layer), Some(sprite)) = (item.layer_id, item.sprite_id) {
                drawn.index.insert((layer, sprite), drawn.order.len());
            }
            drawn.order.push(&item.sprite);
        }
        let vertical = self.tables.mwnd_render.vertical_writing;
        let mut out = Vec::new();
        message(&self.ui, &drawn, "window".to_owned(), &mut out);
        let mut windows: Vec<_> = self.ui.mwnd_instances.iter().collect();
        windows.sort_by_key(|(key, _)| **key);
        for ((form, stage, index), ui) in windows {
            message(ui, &drawn, format!("window{form}.{stage}.{index}"), &mut out);
        }
        self.reader_backlog(&drawn, &mut out);
        pictures(&drawn, &mut out);

        let mut forms: Vec<_> = self.globals.stage_forms.iter().collect();
        forms.sort_by_key(|(id, _)| **id);
        for (form, stage) in forms {
            let mut each = |name: &str, number: i64, kind, list: &[ObjectState]| {
                for (index, obj) in list.iter().enumerate() {
                    object(obj, kind, &format!("{name}{form}.{number}.{index}"), vertical, &drawn, &mut out);
                }
            };
            for number in 0..3 {
                if let Some(list) = stage.object_lists.get(&number) {
                    each("object", number, ReaderTextKind::Object, list);
                }
                for (index, item) in stage.btnselitem_lists.get(&number).into_iter().flatten().enumerate() {
                    let name = format!("answer{index}-");
                    each(&name, number, ReaderTextKind::Choice, &item.generated_objects);
                    each(&name, number, ReaderTextKind::Choice, &item.object_list);
                }
                for (index, window) in stage.mwnd_lists.get(&number).into_iter().flatten().enumerate() {
                    for (name, list) in [("button", &window.button_list), ("face", &window.face_list), ("part", &window.object_list)] {
                        each(&format!("{name}{index}-"), number, ReaderTextKind::Object, list);
                    }
                }
            }
        }
        out
    }

    fn reader_backlog(&self, drawn: &Drawn, out: &mut Vec<ReaderText>) {
        let Some(projection) = &self.ui.msg_back.projection else { return };
        let Some(layer) = self.ui.mwnd.layer else { return };
        for (entry, runtime) in projection.text_entries.iter().zip(&self.ui.msg_back.text_entries) {
            let Some(sprite) = runtime.sprite.and_then(|id| drawn.get(&(layer, id))) else { continue };
            let size = projection.moji_size.max(1) as i32;
            let (dl, dt, dr, db) = projection.disp_margin;
            let (top, bottom) = (projection.window_y + dt as i32, projection.window_y + projection.window_h as i32 - db as i32);
            let _ = (dl, dr);
            let cells: Vec<Cell> = self.ui.reader_backlog_places(&entry.text.replace('\u{0007}', "\n"), size,
                entry.width.max(1), entry.height.max(1), projection.moji_space)
                .into_iter()
                .map(|(ch, x, y)| cell(sprite, ch, x, y, size))
                .filter(|cell| cell.y + cell.height * 0.5 > top as f32 && cell.y + cell.height * 0.5 < bottom as f32)
                .collect();
            if cells.is_empty() || drawn.covered(&cells) { continue; }
            let mut found = ReaderText {
                kind: ReaderTextKind::Backlog, source: format!("history{}", entry.history_index),
                row: entry.history_index as u32 + 1, ..ReaderText::default()
            };
            put_lines(&cells, false, &mut found.text, &mut found.places);
            out.push(found);
        }
    }
}
