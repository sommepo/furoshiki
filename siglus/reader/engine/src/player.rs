//! One game in the engine, driven a picture at a time.
//!
//! The engine draws with wgpu into a texture of ours, and the finished picture is read back for
//! Furoshiki. Two buffers take turns, so a picture is handed over one run after it was drawn and the
//! graphics chip is not waited for.

use anyhow::{Context, Result};
use siglus_scene_vm::host::{SiglusHost, SiglusHostConfig};
use siglus_scene_vm::original_save;
use siglus_scene_vm::render::Renderer;
use siglus_scene_vm::runtime::input::{VmKey, VmMouseButton};
use siglus_scene_vm::runtime::reader_text::ReaderText;
use std::path::Path;
use std::sync::mpsc;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Input {
    /// The pointer in the picture's pixels.
    pub pointer: Option<[i32; 2]>,
    /// Notches, up positive.
    pub wheel: i32,
    /// Bits in the order of the header's enumeration: the left and right mouse buttons, then `KEYS`.
    pub buttons: u32,
}

/// The arrows, Enter, Ctrl (skip), Page Up and Page Down, Space.
const KEYS: [VmKey; 9] = [
    VmKey::ArrowUp, VmKey::ArrowDown, VmKey::ArrowLeft, VmKey::ArrowRight, VmKey::Enter, VmKey::Control,
    VmKey::Other(0x21), VmKey::Other(0x22), VmKey::Space,
];

struct Slot {
    buffer: wgpu::Buffer,
    /// The copy into the buffer, and what tells that it can be read.
    ready: Option<(wgpu::SubmissionIndex, mpsc::Receiver<Result<(), wgpu::BufferAsyncError>>)>,
}

struct Screen {
    device: wgpu::Device,
    queue: wgpu::Queue,
    texture: wgpu::Texture,
    size: [u32; 2],
    row: u32,
    slots: [Slot; 2],
    next: usize,
    name: String,
}

impl Screen {
    fn open(size: [u32; 2]) -> Result<(Self, Renderer)> {
        let mut settings = wgpu::InstanceDescriptor::new_without_display_handle();
        settings.backends = if cfg!(windows) { wgpu::Backends::DX12 | wgpu::Backends::VULKAN } else { wgpu::Backends::VULKAN | wgpu::Backends::GL };
        let instance = wgpu::Instance::new(settings);
        let adapter = pollster::block_on(instance.request_adapter(&wgpu::RequestAdapterOptions {
            power_preference: wgpu::PowerPreference::HighPerformance, ..Default::default()
        })).context("no graphics device")?;
        let (device, queue) = pollster::block_on(adapter.request_device(&wgpu::DeviceDescriptor {
            label: Some("siglus"), required_limits: adapter.limits(), ..Default::default()
        })).context("the graphics device did not open")?;
        let format = wgpu::TextureFormat::Bgra8Unorm;
        let texture = device.create_texture(&wgpu::TextureDescriptor {
            label: Some("picture"),
            size: wgpu::Extent3d { width: size[0], height: size[1], depth_or_array_layers: 1 },
            mip_level_count: 1, sample_count: 1, dimension: wgpu::TextureDimension::D2, format,
            usage: wgpu::TextureUsages::RENDER_ATTACHMENT | wgpu::TextureUsages::TEXTURE_BINDING | wgpu::TextureUsages::COPY_SRC,
            view_formats: &[],
        });
        let view = texture.create_view(&Default::default());
        let renderer = Renderer::for_host(&instance, &adapter, &device, &queue, &view, format, size[0], size[1])?;
        let row = (size[0] * 4).next_multiple_of(wgpu::COPY_BYTES_PER_ROW_ALIGNMENT);
        let slots = std::array::from_fn(|_| Slot {
            buffer: device.create_buffer(&wgpu::BufferDescriptor {
                label: Some("picture for Furoshiki"), size: u64::from(row) * u64::from(size[1]),
                usage: wgpu::BufferUsages::COPY_DST | wgpu::BufferUsages::MAP_READ, mapped_at_creation: false,
            }),
            ready: None,
        });
        let info = adapter.get_info();
        let name = format!("{} ({:?})", info.name, info.backend);
        Ok((Self { device, queue, texture, size, row, slots, next: 0, name }, renderer))
    }

    /// Starts reading back the picture that was just drawn.
    fn send(&mut self) {
        let slot = &mut self.slots[self.next];
        if slot.ready.is_some() { return; }
        let mut encoder = self.device.create_command_encoder(&Default::default());
        encoder.copy_texture_to_buffer(
            self.texture.as_image_copy(),
            wgpu::TexelCopyBufferInfo {
                buffer: &slot.buffer,
                layout: wgpu::TexelCopyBufferLayout { offset: 0, bytes_per_row: Some(self.row), rows_per_image: None },
            },
            wgpu::Extent3d { width: self.size[0], height: self.size[1], depth_or_array_layers: 1 },
        );
        let copy = self.queue.submit([encoder.finish()]);
        let (tell, ready) = mpsc::channel();
        slot.buffer.slice(..).map_async(wgpu::MapMode::Read, move |result| { let _ = tell.send(result); });
        slot.ready = Some((copy, ready));
        self.next = 1 - self.next;
    }

    /// The older of the pictures on their way, as blue, green, red and a fourth byte for each pixel.
    fn receive(&mut self, pixels: &mut [u8]) -> Result<bool> {
        let slot = &mut self.slots[self.next];
        let Some((copy, ready)) = slot.ready.take() else { return Ok(false) };
        // Only this picture's copy: a wait without an index is for the newest submission, the picture
        // that was sent a moment ago.
        self.device.poll(wgpu::PollType::Wait { submission_index: Some(copy), timeout: None }).context("the graphics device stopped")?;
        ready.recv().context("the picture was lost")??;
        {
            let view = slot.buffer.slice(..).get_mapped_range()?;
            let line = self.size[0] as usize * 4;
            for (to, from) in pixels.chunks_exact_mut(line).zip(view.chunks_exact(self.row as usize)) {
                to.copy_from_slice(&from[..line]);
            }
        }
        slot.buffer.unmap();
        Ok(true)
    }
}

pub struct Player {
    // Dropped before the device it draws with.
    engine: SiglusHost,
    screen: Screen,
    input: Input,
    /// Sixtieths of a second since the game was opened.
    ticks: u64,
}

impl Player {
    pub fn open(root: &Path, saves: &Path) -> Result<Self> {
        std::fs::create_dir_all(saves)?;
        original_save::set_host_folder(Some(saves.to_path_buf()));
        let config = SiglusHostConfig::new(root.to_path_buf());
        let size = SiglusHost::picture_size(&config);
        let (screen, renderer) = Screen::open([size.0, size.1])?;
        log::info!("draws with {}", screen.name);
        let engine = SiglusHost::new_with_renderer_sync(config, renderer)?;
        crate::block::reset(screen.size);
        Ok(Self { engine, screen, input: Input::default(), ticks: 0 })
    }

    pub fn size(&self) -> [u32; 2] { self.screen.size }
    pub fn device(&self) -> &str { &self.screen.name }
    pub fn texts(&self) -> &[ReaderText] { self.engine.reader_texts() }
    pub fn status(&mut self) -> String { self.engine.debug_status_summary() }

    fn apply(&mut self, input: Input) {
        if let Some([x, y]) = input.pointer && input.pointer != self.input.pointer {
            self.engine.mouse_move(f64::from(x), f64::from(y));
        }
        let changed = input.buttons ^ self.input.buttons;
        for (bit, button) in [VmMouseButton::Left, VmMouseButton::Right].into_iter().enumerate() {
            if changed >> bit & 1 != 0 {
                if input.buttons >> bit & 1 != 0 { self.engine.mouse_down(button) } else { self.engine.mouse_up(button) }
            }
        }
        for (index, key) in KEYS.into_iter().enumerate() {
            if changed >> (index + 2) & 1 != 0 {
                if input.buttons >> (index + 2) & 1 != 0 { self.engine.key_down(key) } else { self.engine.key_up(key) }
            }
        }
        if input.wheel != 0 { self.engine.mouse_wheel(input.wheel * 120); }
        self.input = Input { pointer: input.pointer.or(self.input.pointer), ..input };
    }

    /// One picture, `ticks` sixtieths of a second after the last one: false once the game has ended itself.
    pub fn run(&mut self, input: Input, ticks: u32) -> Result<bool> {
        self.apply(input);
        // Whole milliseconds that add up to 50 for three ticks.
        let ms = |ticks: u64| ticks * 50 / 3;
        let step = ms(self.ticks + u64::from(ticks)) - ms(self.ticks);
        self.ticks += u64::from(ticks);
        if self.engine.step(step as u32)? { return Ok(false); }
        self.screen.send();
        crate::block::publish(self.engine.reader_texts());
        Ok(true)
    }

    /// Writes the newest picture that is ready; false when there is none.
    pub fn picture(&mut self, pixels: &mut [u8]) -> Result<bool> { self.screen.receive(pixels) }

    /// 48 kHz stereo sound.
    pub fn sound(&mut self, output: &mut [[f32; 2]]) -> Result<()> { self.engine.render_host_pcm(output) }
}

impl Drop for Player {
    fn drop(&mut self) {
        if let Err(error) = self.engine.try_save_before_exit() { log::error!("the last save: {error:#}"); }
    }
}
