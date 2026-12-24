//! Plays a game without a window: `lucifen-probe GAME SAVES OUT FRAMES [FRAME:ACTION ...]`.
//! Actions: `click@X,Y`, `right@X,Y`, `move@X,Y`, `enter`, `cancel`, `up`, `down`, `pageup`,
//! `wheel@N`, `skip@FRAMES`, `shot`,
//! `every@N` (a picture every N frames, 0 to stop), `pace@1` (real time; films are passed over otherwise; `pace@0` as fast as it goes), and
//! `auto@N` (Enter every N frames from there on, 0 to stop). Pictures are binary PPM files in OUT.
use reader_lucifen::{reader::{Buttons, Input, Player}, reader_text};
use std::{collections::BTreeMap, io::Write, path::Path, time::Duration};

fn word(at: usize) -> i32 {
    let mut bytes = [0; 4];
    reader_text::read(reader_text::BASE + at as u64, &mut bytes);
    i32::from_le_bytes(bytes)
}

fn words(at: usize) -> String {
    let mut bytes = vec![0; 8192];
    let read = reader_text::read(reader_text::BASE + at as u64, &mut bytes);
    let end = bytes[..read].iter().position(|&byte| byte == 0).unwrap_or(read);
    String::from_utf8_lossy(&bytes[..end]).into_owned()
}

/// Reads the text block as a script does: prints what is new and keeps what is on the screen, so
/// that the pictures show each character's place.
#[derive(Default)]
struct Reading {
    seen: i32,
    messages: BTreeMap<i32, Vec<[i32; 4]>>,
    choices: Vec<[i32; 4]>,
}

impl Reading {
    fn frame(&mut self, frame: u64, print: bool) {
        let (serial, slots, size) = (word(8), word(12), word(28));
        for number in (self.seen + 1).max(serial - slots + 1)..=serial {
            let slot = 256 + (number % slots * size) as usize;
            let places = (0..word(slot + 16) as usize)
                .map(|n| std::array::from_fn(|side| word(slot + 192 + n * 16 + side * 4)))
                .collect();
            let (kind, text) = (word(slot + 4), words(slot + 192 + 16384));
            match kind {
                1 => { self.messages.insert(word(slot + 8), places); }
                2 => self.choices = places,
                3 => self.choices.clear(),
                _ => {}
            }
            if print {
                println!("{frame:8} {} w{} v{} [{}] {text:?}",
                    ["", "MESSAGE", "CHOICES", "CLOSED", "SURFACE"][kind as usize],
                    word(slot + 8), word(slot + 12), words(slot + 64));
            }
        }
        self.seen = serial;
    }

    fn draw(&self, pixels: &mut [u8], width: i32, height: i32) {
        let message = (0..word(32) as usize).flat_map(|n| {
            let [window, x, y] = [0, 4, 8].map(|field| word(64 + n * 12 + field));
            self.messages.get(&window).into_iter().flatten().map(move |&[l, t, w, h]| [l + x, t + y, w, h])
        });
        for [left, top, w, h] in message.chain(self.choices.iter().copied()) {
            for at in 0..w { for row in [top, top + h - 1] { dot(pixels, width, height, left + at, row); } }
            for at in 0..h { for column in [left, left + w - 1] { dot(pixels, width, height, column, top + at); } }
        }
    }
}

fn dot(pixels: &mut [u8], width: i32, height: i32, x: i32, y: i32) {
    if (0..width).contains(&x) && (0..height).contains(&y) {
        let at = (y * width + x) as usize * 4;
        pixels[at..at + 3].copy_from_slice(&[255, 64, 64]);
    }
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let (game, saves, out) = (Path::new(&args[1]), Path::new(&args[2]), Path::new(&args[3]));
    let frames: u64 = args[4].parse().unwrap();
    let mut actions: BTreeMap<u64, Vec<&str>> = BTreeMap::new();
    for action in &args[5..] {
        let (frame, action) = action.split_once(':').unwrap();
        actions.entry(frame.parse().unwrap()).or_default().push(action);
    }
    std::fs::create_dir_all(out).unwrap();
    let mut player = Player::open(game, saves).unwrap();
    println!("picture {:?}", player.size());
    let mut sound = vec![0.0f32; 1600];
    let (mut auto, mut skip_until, mut peak) = (0u64, 0u64, 0.0f32);
    let mut release: BTreeMap<u64, u8> = BTreeMap::new();
    let mut input = Input::default();
    let mut reading = Reading::default();
    let print = std::env::var_os("QUIET").is_none();
    let (mut paced, mut every) = (false, 0u64);
    for frame in 0..frames {
        let began = std::time::Instant::now();
        let mut shot = false;
        for action in actions.remove(&frame).unwrap_or_default() {
            let (name, value) = action.split_once('@').unwrap_or((action, ""));
            let point = || {
                let (x, y) = value.split_once(',').unwrap();
                Some([x.parse().unwrap(), y.parse().unwrap()])
            };
            match name {
                "click" => { input.pointer = point(); input.buttons.primary = true; release.insert(frame + 5, 0); }
                "right" => { input.pointer = point(); input.buttons.secondary = true; release.insert(frame + 5, 1); }
                "move" => input.pointer = point(),
                "enter" => { input.buttons.confirm = true; release.insert(frame + 5, 2); }
                "cancel" => { input.buttons.cancel = true; release.insert(frame + 5, 3); }
                "skip" => skip_until = frame + value.parse::<u64>().unwrap(),
                "auto" => auto = value.parse().unwrap(),
                "shot" => shot = true,
                "up" => { input.buttons.up = true; release.insert(frame + 5, 4); }
                "down" => { input.buttons.down = true; release.insert(frame + 5, 5); }
                "pageup" => { input.buttons.page_up = true; release.insert(frame + 5, 6); }
                "wheel" => input.wheel = value.parse().unwrap(),
                "every" => every = value.parse().unwrap(),
                "pace" => paced = value == "1",
                _ => panic!("unknown action {name}"),
            }
        }
        shot |= every != 0 && frame % every == 0;
        if auto != 0 && frame % auto == 0 { input.buttons.confirm = true; release.insert(frame + 5, 2); }
        if let Some(button) = release.remove(&frame) {
            let Buttons { primary, secondary, confirm, cancel, up, down, page_up, .. } = &mut input.buttons;
            *[primary, secondary, confirm, cancel, up, down, page_up][usize::from(button)] = false;
        }
        // Films are passed over unless the run is in real time.
        if !paced && player.film() {
            std::thread::sleep(Duration::from_millis(2));
            if frame % 20 == 0 { input.buttons.cancel = true; release.insert(frame + 5, 3); }
        }
        input.buttons.skip = frame < skip_until;
        let ran = player.run(Duration::from_nanos(16_666_667), input);
        input.wheel = 0;
        match ran {
            Ok(true) => {}
            Ok(false) => { println!("frame {frame}: the game ended"); break; }
            Err(error) => { println!("frame {frame}: {error}"); break; }
        }
        reading.frame(frame, print);
        player.sound(&mut sound);
        if paced { std::thread::sleep(Duration::from_nanos(16_666_667).saturating_sub(began.elapsed())); }
        peak = sound.iter().fold(peak, |peak, s| peak.max(s.abs()));
        if frame % 600 == 599 { println!("frame {frame}: loudest {peak:.3}"); peak = 0.0; }
        if shot && let Some(picture) = player.picture() {
            let mut file = std::io::BufWriter::new(std::fs::File::create(out.join(format!("{frame:06}.ppm"))).unwrap());
            write!(file, "P6 {} {} 255\n", picture.width, picture.height).unwrap();
            let mut pixels = picture.pixels().to_vec();
            reading.draw(&mut pixels, picture.width as i32, picture.height as i32);
            for pixel in pixels.chunks_exact(4) { file.write_all(&pixel[..3]).unwrap(); }
        }
    }
}
