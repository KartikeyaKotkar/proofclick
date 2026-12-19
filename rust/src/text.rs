use blake2::digest::{typenum::U32, Mac};
use blake2::Blake2bMac;
use subtle::ConstantTimeEq;
use zeroize::Zeroize;

const MAX_BYTES: usize = 1024 * 1024;

type KeyedBlake2b = Blake2bMac<U32>;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Baseline {
    Unknown,
    Empty,
    Text,
}

pub struct TextTracker {
    key: [u8; 32],
    previous: [u8; 32],
    baseline: Baseline,
    hash: Option<KeyedBlake2b>,
    bytes: usize,
}

impl TextTracker {
    pub fn new() -> Result<Self, getrandom::Error> {
        let mut key = [0u8; 32];
        getrandom::getrandom(&mut key)?;
        Ok(Self {
            key,
            previous: [0u8; 32],
            baseline: Baseline::Unknown,
            hash: None,
            bytes: 0,
        })
    }

    pub fn begin(&mut self) {
        self.hash = Some(KeyedBlake2b::new_from_slice(&self.key).expect("32-byte key is valid"));
        self.bytes = 0;
    }

    pub fn append(&mut self, data: &[u8]) -> bool {
        if data.len() > MAX_BYTES - self.bytes || data.contains(&0) {
            return false;
        }
        self.bytes += data.len();
        if let Some(ref mut h) = self.hash {
            h.update(data);
        }
        true
    }

    pub fn cancel(&mut self) {
        self.hash = None;
        self.bytes = 0;
    }

    pub fn clear(&mut self) {
        self.previous.zeroize();
        self.baseline = Baseline::Empty;
    }

    pub fn finish(&mut self) -> bool {
        // An empty pipe can mean the source failed to deliver anything.
        if self.bytes == 0 {
            self.cancel();
            return false;
        }
        let Some(h) = self.hash.take() else {
            self.bytes = 0;
            return false;
        };
        let mut digest: [u8; 32] = h.finalize().into_bytes().into();
        let changed = self.baseline == Baseline::Empty
            || (self.baseline == Baseline::Text
                && bool::from(!digest.ct_eq(&self.previous)));
        self.previous.copy_from_slice(&digest);
        self.baseline = Baseline::Text;
        digest.zeroize();
        self.bytes = 0;
        changed
    }
}

impl Drop for TextTracker {
    fn drop(&mut self) {
        self.key.zeroize();
        self.previous.zeroize();
        self.hash = None;
        self.bytes = 0;
    }
}
