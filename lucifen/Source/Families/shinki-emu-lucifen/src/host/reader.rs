//! Reader fork: what the host tells the text block (src/reader_text.rs).

use super::Host;
use crate::{
    reader_text::{self, Place},
    text::Text,
};
use std::{collections::BTreeMap, io};

#[derive(Default)]
pub(super) struct Reading {
    /// Each choice list's rows: the text and its places in the row's picture.
    rows: BTreeMap<i32, Vec<(String, Vec<Place>)>>,
    /// The windows a line was opened in.
    windows: std::collections::BTreeSet<i32>,
    choices: Option<(i32, String, Vec<Place>)>,
}

impl Host {
    fn reading_text(&mut self) -> io::Result<&Text> {
        if self.text.is_none() {
            self.text = Some(Text::open(self.text_encoding == encoding_rs::GBK)?);
        }
        Ok(self.text.as_ref().unwrap())
    }

    /// A line was opened in a message window: laid out whole as `draw_scroll_text` will once the
    /// window has typed all of it.
    pub(super) fn read_message(&mut self, handle: i32, text: &str, speaker: &str) -> io::Result<()> {
        let Some((bitmap, font, settings)) = self.menu.message_layout(handle) else {
            return Ok(());
        };
        let Some(mut font) = self.fonts.get(&font).cloned() else {
            return Ok(());
        };
        if let Some(size) = settings.font_size {
            font.size = size;
        }
        font.line_spacing = settings.flow[2];
        let surface = self.graphics.surface(bitmap)?;
        let width = surface.width as i32;
        let [left, top, right, _] = settings.padding;
        let left = left.clamp(0, width - 1);
        let top = top.clamp(0, surface.height as i32 - 1);
        let right = width.saturating_sub(right).clamp(left + 1, width);
        let text = text.replace("\r\n", "\n").replace('\r', "\n");
        let layout = self.reading_text()?.shape_with_wrap(
            &font,
            text.clone(),
            (right - left) as u32,
            roukaku_text::WrapPolicy::WordOrGlyph,
        )?;
        let places = reader_text::places(&layout, &text, &font, [left, top], settings.flow[1]);
        let from_backlog = self
            .dialogue
            .packet
            .as_ref()
            .is_some_and(|packet| packet.address.is_none());
        reader_text::publish(
            reader_text::MESSAGE,
            handle,
            i32::from(from_backlog),
            speaker,
            &text,
            &places,
        );
        self.reading.windows.insert(handle);
        Ok(())
    }

    pub(super) fn read_choice_row(&mut self, list: i32, text: String, places: Vec<Place>) {
        let count = self.menu.text_list_rows(list).len();
        let rows = self.reading.rows.entry(list).or_default();
        // The list's handle may have been another list's before.
        rows.truncate(count.saturating_sub(1));
        rows.push((text, places));
    }

    /// Once a frame, after the script's turn.
    pub(crate) fn read_frame(&mut self) {
        let display = self.graphics.display();
        let shown = |handle: i32| {
            self.graphics.texture_visible(handle) && self.graphics.contains_layer(display, handle)
        };
        self.reading
            .windows
            .retain(|&window| self.menu.is_message_window(window));
        let windows: Vec<_> = self
            .reading
            .windows
            .iter()
            .filter(|&&window| self.menu.message_active(window) && shown(window))
            .filter_map(|&window| {
                let [x, y, ..] = self.graphics.texture_bounds(window)?;
                Some((window, [x, y]))
            })
            .collect();
        reader_text::frame(&windows);

        let choices = self.menu.text_lists.keys().rev().find_map(|&list| {
            let rows = self.menu.text_list_rows(list);
            let texts = self.reading.rows.get(&list)?;
            if rows.is_empty() || rows.len() != texts.len() || !rows.iter().all(|&row| shown(row)) {
                return None;
            }
            let mut places = Vec::new();
            for (&row, (_, own)) in rows.iter().zip(texts) {
                let [x, y, ..] = self.graphics.texture_bounds(row)?;
                places.extend(own.iter().map(|&[left, top, w, h]| [x + left, y + top, w, h]));
            }
            let text: Vec<_> = texts.iter().map(|(text, _)| text.as_str()).collect();
            Some((list, text.join("\n"), places))
        });
        if choices != self.reading.choices {
            match &choices {
                Some((list, text, places)) => {
                    reader_text::publish(reader_text::CHOICES, *list, 0, "", text, places);
                }
                None => {
                    let list = self.reading.choices.as_ref().map_or(0, |choices| choices.0);
                    reader_text::publish(reader_text::CHOICES_CLOSED, list, 0, "", "", &[]);
                }
            }
            self.reading.choices = choices;
        }
    }
}
