//! Reader fork: the mixer's output with no device. The mixer's thread keeps a short queue full
//! and the frontend takes each frame's sound from it, which is also what moves the play position.

use std::{
    collections::VecDeque,
    io,
    sync::{
        Arc, Condvar, Mutex,
        atomic::{AtomicBool, Ordering},
    },
    time::Duration,
};

/// About 43 ms at 48 kHz: more than two frames of a 60 Hz picture.
const QUEUE_FRAMES: usize = 2048;

#[derive(Default)]
struct Queue {
    samples: VecDeque<f32>,
    accepted: u64,
    played: u64,
}

#[derive(Clone, Default)]
pub(crate) struct AudioControl {
    pub(crate) stop: Arc<AtomicBool>,
    pub(super) worker: Arc<std::sync::OnceLock<std::thread::Thread>>,
    queue: Arc<(Mutex<Queue>, Condvar)>,
}

impl AudioControl {
    pub(crate) fn cancel(&self) {
        self.stop.store(true, Ordering::Release);
        self.queue.1.notify_all();
        if let Some(worker) = self.worker.get() {
            worker.unpark();
        }
    }

    pub(crate) fn pull(&self, output: &mut [f32]) {
        output.fill(0.0);
        let mut queue = self.queue.0.lock().unwrap();
        let count = output.len().min(queue.samples.len()) & !1;
        for (to, from) in output.iter_mut().zip(queue.samples.drain(..count)) {
            *to = from;
        }
        queue.played += count as u64 / 2;
        self.queue.1.notify_all();
    }
}

pub(crate) struct Progress {
    pub(crate) accepted_frames: u64,
    pub(crate) played_frames: u64,
}

pub(crate) struct Output(AudioControl);

impl Output {
    pub(crate) fn open(control: &AudioControl) -> io::Result<Self> {
        Ok(Self(control.clone()))
    }

    pub(super) fn write(
        &mut self,
        samples: Vec<f32>,
        stop: &AtomicBool,
    ) -> io::Result<Option<Vec<f32>>> {
        let (lock, taken) = &*self.0.queue;
        let mut queue = lock.lock().unwrap();
        while queue.samples.len() / 2 >= QUEUE_FRAMES {
            if stop.load(Ordering::Acquire) {
                return Ok(None);
            }
            queue = taken
                .wait_timeout(queue, Duration::from_millis(50))
                .unwrap()
                .0;
        }
        queue.samples.extend(&samples);
        queue.accepted += samples.len() as u64 / 2;
        Ok((!stop.load(Ordering::Acquire)).then_some(samples))
    }

    pub(super) fn progress(&self) -> io::Result<Progress> {
        let queue = self.0.queue.0.lock().unwrap();
        Ok(Progress {
            accepted_frames: queue.accepted,
            played_frames: queue.played,
        })
    }
}
