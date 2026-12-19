use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int, c_void};
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
use std::ptr;

const CA_ERROR_DISABLED: c_int = -16;
const SNAP_WAV: &[u8] = include_bytes!("../../assets/snap.wav");

#[repr(C)]
struct CaContext {
    _private: [u8; 0],
}

extern "C" {
    fn ca_context_create(c: *mut *mut CaContext) -> c_int;
    fn ca_context_destroy(c: *mut CaContext) -> c_int;
    fn ca_context_change_props(c: *mut CaContext, ...) -> c_int;
    fn ca_context_play(c: *mut CaContext, id: u32, ...) -> c_int;
    fn ca_strerror(code: c_int) -> *const c_char;
}

fn strerror(code: c_int) -> String {
    unsafe {
        let p = ca_strerror(code);
        if p.is_null() {
            format!("error {code}")
        } else {
            CStr::from_ptr(p).to_string_lossy().into_owned()
        }
    }
}

pub struct Audio {
    ctx: *mut CaContext,
    _memfd: OwnedFd,
    sound_path: CString,
}

impl Audio {
    pub fn new() -> Result<Self, String> {
        let memfd = create_memfd()?;
        let sound_path = CString::new(format!("/proc/self/fd/{}", memfd.as_raw_fd()))
            .map_err(|e| format!("invalid fd path: {e}"))?;

        let mut ctx: *mut CaContext = ptr::null_mut();
        let rc = unsafe { ca_context_create(&mut ctx) };
        if rc < 0 {
            return Err(format!("audio initialization failed: {}", strerror(rc)));
        }

        let prop_app = b"application.name\0".as_ptr() as *const c_char;
        let app_name = b"ProofClick\0".as_ptr() as *const c_char;
        unsafe {
            ca_context_change_props(ctx, prop_app, app_name, ptr::null::<c_void>());
        }

        Ok(Self {
            ctx,
            _memfd: memfd,
            sound_path,
        })
    }

    pub fn play_snap(&self) {
        let prop_media = b"media.filename\0".as_ptr() as *const c_char;
        let rc = unsafe {
            ca_context_play(
                self.ctx,
                0,
                prop_media,
                self.sound_path.as_ptr(),
                ptr::null::<c_void>(),
            )
        };
        if rc < 0 && rc != CA_ERROR_DISABLED {
            eprintln!("proofclick: playback failed: {}", strerror(rc));
        }
    }
}

impl Drop for Audio {
    fn drop(&mut self) {
        unsafe {
            ca_context_destroy(self.ctx);
        }
    }
}

fn create_memfd() -> Result<OwnedFd, String> {
    let name = b"proofclick.wav\0".as_ptr() as *const c_char;
    let fd = unsafe { libc::memfd_create(name, libc::MFD_CLOEXEC) };
    if fd < 0 {
        return Err("cannot load the embedded snap into memory.".to_string());
    }
    let owned = unsafe { OwnedFd::from_raw_fd(fd) };

    let mut offset = 0;
    while offset < SNAP_WAV.len() {
        let n = unsafe {
            libc::write(
                owned.as_raw_fd(),
                SNAP_WAV[offset..].as_ptr() as *const c_void,
                SNAP_WAV.len() - offset,
            )
        };
        if n < 0 {
            let err = std::io::Error::last_os_error();
            if err.kind() == std::io::ErrorKind::Interrupted {
                continue;
            }
            return Err("cannot load the embedded snap into memory.".to_string());
        }
        if n == 0 {
            return Err("cannot load the embedded snap into memory.".to_string());
        }
        offset += n as usize;
    }

    Ok(owned)
}
