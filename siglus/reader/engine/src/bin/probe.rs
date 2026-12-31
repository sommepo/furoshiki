//! The engine without Furoshiki, for finding faults: probe GAME-FOLDER SAVE-FOLDER, with commands
//! on standard input: run N | click X Y | tap X Y N | rclick X Y | move X Y | wheel N | keys BITS N | hold BITS N | skim N |
//! shot FILE | boxes FILE | texts | status | film NAME SECONDS FILE (one of the game's films by the clock,
//! with its picture at the end) | quit. SIGLUS_FAST=1 runs without waiting for the clock.

use reader_siglus::player::{Input, Player};
use std::io::BufRead;
use std::time::{Duration, Instant};

struct Probe { player: Player, pixels: Vec<u8>, fast: bool, last: std::collections::HashMap<String, String> }

impl Probe {
    fn run(&mut self, pictures: u32, input: Input, tell: bool) -> anyhow::Result<bool> {
        let (start, mut busy, mut slowest, mut loudest) = (Instant::now(), 0, 0, 0.0f32);
        for _ in 0..pictures {
            let before = Instant::now();
            if !self.player.run(input, 1)? { println!("the game ended itself"); return Ok(false); }
            self.player.picture(&mut self.pixels)?;
            let mut sound = [[0.0; 2]; 800];
            self.player.sound(&mut sound)?;
            loudest = sound.as_flattened().iter().fold(loudest, |loudest, value| loudest.max(value.abs()));
            slowest = slowest.max(before.elapsed().as_millis());
            busy += before.elapsed().as_micros();
            if !self.fast { std::thread::sleep(Duration::from_micros(16_600).saturating_sub(before.elapsed())); }
        }
        if tell { println!("ran {pictures} in {:?}, a picture {} us, slowest {slowest} ms, loudest {loudest:.3}", start.elapsed(), busy / u128::from(pictures.max(1))); }
        Ok(true)
    }

    fn save(&self, file: &str, boxes: bool) -> anyhow::Result<()> {
        let [width, height] = self.player.size();
        let mut pixels = self.pixels.clone();
        for pixel in pixels.chunks_exact_mut(4) { pixel.swap(0, 2); pixel[3] = 255; }
        if boxes {
            for [x, y, w, h] in self.player.texts().iter().flat_map(|found| &found.places).copied() {
                let edge = (x..x + w).flat_map(|x| [[x, y], [x, y + h - 1]]).chain((y..y + h).flat_map(|y| [[x, y], [x + w - 1, y]]));
                for [x, y] in edge.filter(|[x, y]| (0..width as i32).contains(x) && (0..height as i32).contains(y)) {
                    let at = (y as usize * width as usize + x as usize) * 4;
                    pixels[at..at + 4].copy_from_slice(&[255, 60, 60, 255]);
                }
            }
        }
        image::save_buffer(file, &pixels, width, height, image::ColorType::Rgba8)?;
        Ok(())
    }
}

fn main() -> anyhow::Result<()> {
    let arguments: Vec<String> = std::env::args().collect();
    let before = Instant::now();
    let player = Player::open(arguments[1].as_ref(), arguments[2].as_ref())?;
    let [width, height] = player.size();
    println!("picture {width}x{height}, {}, opened in {:?}", player.device(), before.elapsed());
    let mut probe = Probe { player, pixels: vec![0; width as usize * height as usize * 4], fast: std::env::var_os("SIGLUS_FAST").is_some(), last: Default::default() };
    let mut at = Input::default();
    for line in std::io::stdin().lock().lines() {
        let line = line?;
        let words: Vec<&str> = line.split_whitespace().collect();
        let number = |index: usize| words.get(index).and_then(|word| word.parse::<i32>().ok()).unwrap_or(0);
        let result = (|| -> anyhow::Result<()> {
            match words.first().copied().unwrap_or("") {
                "run" => { probe.run(number(1) as u32, at, true)?; }
                "move" => at.pointer = Some([number(1), number(2)]),
                "click" | "rclick" => {
                    at.pointer = Some([number(1), number(2)]);
                    probe.run(3, at, false)?;
                    probe.run(4, Input { buttons: if words[0] == "click" { 1 } else { 2 }, ..at }, false)?;
                    probe.run(3, at, false)?;
                }
                // A finger: the press comes with the place, for so many pictures.
                "tap" => {
                    at.pointer = Some([number(1), number(2)]);
                    probe.run(number(3).max(1) as u32, Input { buttons: 1, ..at }, false)?;
                    probe.run(3, at, false)?;
                }
                "wheel" => { probe.run(1, Input { wheel: number(1), ..at }, false)?; }
                "keys" => {
                    probe.run(number(2).max(4) as u32, Input { buttons: number(1) as u32, ..at }, false)?;
                    probe.run(2, at, false)?;
                }
                // Holds keys for so many pictures and tells how long they took: 128 is Ctrl, the skip.
                "hold" => {
                    probe.run(number(2) as u32, Input { buttons: number(1) as u32, ..at }, true)?;
                    probe.run(2, at, false)?;
                }
                // Presses Enter now and then for so many pictures and prints each string once it is complete.
                "skim" => for picture in 0..number(1) {
                    let buttons = if picture % 30 < 4 { 1 << 6 } else { 0 };
                    if !probe.run(1, Input { buttons, ..at }, false)? { break; }
                    let now: std::collections::HashMap<String, String> = probe.player.texts().iter().filter(|found| found.waiting == 0)
                        .map(|found| (found.source.clone(), format!("{:?} {:?} {:?}", found.speaker, found.text, found.ruby))).collect();
                    for (source, text) in &now {
                        if probe.last.get(source) != Some(text) { println!("{picture} {source} {text}"); }
                    }
                    probe.last = now;
                },
                "shot" => probe.save(words[1], false)?,
                "boxes" => probe.save(words[1], true)?,
                "texts" => for found in probe.player.texts() {
                    println!("{:?} {} waits {} {:?} {:?} {:?} first {:?} last {:?}", found.kind, found.source, found.waiting,
                        found.speaker, found.text, found.ruby, found.places.first(), found.places.last());
                },
                "film" => {
                    let mut films = siglus_scene_vm::movie::MovieManager::new(arguments[1].clone().into());
                    let (start, mut last, mut pictures, mut missing) = (Instant::now(), None, 0, 0);
                    while start.elapsed() < Duration::from_secs(number(2) as u64) {
                        match films.poll_global_movie_frame(words[1], start.elapsed().as_millis() as u64)? {
                            Some(frame) => {
                                if last.as_ref().is_none_or(|(index, _)| *index != frame.frame_idx) { pictures += 1; }
                                last = Some((frame.frame_idx, frame));
                            },
                            None => missing += 1,
                        }
                        std::thread::sleep(Duration::from_millis(8));
                    }
                    if let Some((index, frame)) = last {
                        println!("{pictures} pictures, the last is number {index}, {missing} polls without one; {:?} a second, {:?} ms long, sound {}", frame.fps, frame.total_ms, frame.audio.is_some());
                        image::save_buffer(words[3], &frame.frame.rgba, frame.frame.width, frame.frame.height, image::ColorType::Rgba8)?;
                    }
                },
                "status" => println!("{}", probe.player.status()),
                "quit" => return Err(anyhow::anyhow!("quit")),
                other => println!("? {other}"),
            }
            Ok(())
        })();
        if let Err(error) = result { if words == ["quit"] { break; } println!("error {error:#}"); }
        println!("ok");
    }
    Ok(())
}
