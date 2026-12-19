use std::os::fd::{AsFd, AsRawFd, FromRawFd, OwnedFd};
use std::time::{Duration, Instant};

use wayland_client::protocol::{wl_registry, wl_seat};
use wayland_client::{Connection, Dispatch, QueueHandle};
use zeroize::Zeroize;

use crate::canberra::Audio;
use crate::text::TextTracker;

mod protocol {
    use wayland_client;
    use wayland_client::protocol::*;

    pub mod __interfaces {
        use wayland_client::protocol::__interfaces::*;
        wayland_scanner::generate_interfaces!("../protocol/ext-data-control-v1.xml");
    }
    use self::__interfaces::*;

    wayland_scanner::generate_client_code!("../protocol/ext-data-control-v1.xml");
}

use protocol::ext_data_control_device_v1::{self, ExtDataControlDeviceV1};
use protocol::ext_data_control_manager_v1::ExtDataControlManagerV1;
use protocol::ext_data_control_offer_v1::{self, ExtDataControlOfferV1};

const TRANSFER_TIMEOUT: Duration = Duration::from_millis(500);

struct Transfer {
    fd: OwnedFd,
    deadline: Instant,
}

struct Watcher {
    audio: Audio,
    seat: Option<wl_seat::WlSeat>,
    manager: Option<ExtDataControlManagerV1>,
    seat_id: Option<u32>,
    manager_id: Option<u32>,
    finished: bool,

    // The compositor introduces one offer immediately before its selection event.
    mime: String,
    priority: u8,
    skip: bool,

    text: TextTracker,
    transfer: Option<Transfer>,
}

impl Watcher {
    fn new(audio: Audio, text: TextTracker) -> Self {
        Self {
            audio,
            seat: None,
            manager: None,
            seat_id: None,
            manager_id: None,
            finished: false,
            mime: String::new(),
            priority: 0,
            skip: false,
            text,
            transfer: None,
        }
    }

    fn cancel_transfer(&mut self) {
        if self.transfer.take().is_some() {
            self.text.cancel();
        }
    }

    fn start_transfer(&mut self, offer: &ExtDataControlOfferV1) {
        // Only our end is nonblocking. The source may expect blocking writes.
        let mut fds = [-1; 2];
        if unsafe { libc::pipe2(fds.as_mut_ptr(), libc::O_CLOEXEC) } < 0 {
            eprintln!("proofclick: pipe: {}", std::io::Error::last_os_error());
            return;
        }
        let read_fd = unsafe { OwnedFd::from_raw_fd(fds[0]) };
        let write_fd = unsafe { OwnedFd::from_raw_fd(fds[1]) };

        if unsafe { libc::fcntl(read_fd.as_raw_fd(), libc::F_SETFL, libc::O_NONBLOCK) } < 0 {
            eprintln!(
                "proofclick: nonblocking read: {}",
                std::io::Error::last_os_error()
            );
            return;
        }

        self.transfer = Some(Transfer {
            fd: read_fd,
            deadline: Instant::now() + TRANSFER_TIMEOUT,
        });
        self.text.begin();
        offer.receive(self.mime.clone(), write_fd.as_fd());
        // write_fd is dropped and closed here.
    }

    fn read_chunk(&mut self) {
        let Some(ref transfer) = self.transfer else {
            return;
        };
        let mut buf = [0u8; 16384];
        let n = unsafe {
            libc::read(
                transfer.fd.as_raw_fd(),
                buf.as_mut_ptr() as *mut libc::c_void,
                buf.len(),
            )
        };
        if n < 0 {
            let err = std::io::Error::last_os_error();
            if err.kind() == std::io::ErrorKind::Interrupted
                || err.kind() == std::io::ErrorKind::WouldBlock
            {
                return;
            }
        } else if n > 0 {
            let count = n as usize;
            let ok = self.text.append(&buf[..count]);
            buf[..count].zeroize();
            if ok {
                return;
            }
        }

        let snap = n == 0 && self.text.finish();
        self.cancel_transfer();
        if snap {
            self.audio.play_snap();
        }
    }
}

impl Dispatch<wl_registry::WlRegistry, ()> for Watcher {
    fn event(
        state: &mut Self,
        registry: &wl_registry::WlRegistry,
        event: wl_registry::Event,
        _: &(),
        _: &Connection,
        qh: &QueueHandle<Self>,
    ) {
        match event {
            wl_registry::Event::Global {
                name,
                interface,
                version: _,
            } => {
                if state.seat.is_none() && interface == "wl_seat" {
                    state.seat_id = Some(name);
                    state.seat = Some(registry.bind::<wl_seat::WlSeat, _, _>(name, 1, qh, ()));
                } else if state.manager.is_none() && interface == "ext_data_control_manager_v1" {
                    state.manager_id = Some(name);
                    state.manager =
                        Some(registry.bind::<ExtDataControlManagerV1, _, _>(name, 1, qh, ()));
                }
            }
            wl_registry::Event::GlobalRemove { name } => {
                if state.seat_id == Some(name) || state.manager_id == Some(name) {
                    state.finished = true;
                }
            }
            _ => {}
        }
    }
}

impl Dispatch<wl_seat::WlSeat, ()> for Watcher {
    fn event(
        _: &mut Self,
        _: &wl_seat::WlSeat,
        _: wl_seat::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
    }
}

impl Dispatch<ExtDataControlManagerV1, ()> for Watcher {
    fn event(
        _: &mut Self,
        _: &ExtDataControlManagerV1,
        _: protocol::ext_data_control_manager_v1::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
    }
}

impl Dispatch<ExtDataControlOfferV1, ()> for Watcher {
    fn event(
        state: &mut Self,
        _: &ExtDataControlOfferV1,
        event: ext_data_control_offer_v1::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        let ext_data_control_offer_v1::Event::Offer { mime_type } = event;
        if mime_type.eq_ignore_ascii_case("x-kde-passwordManagerHint")
            || mime_type.eq_ignore_ascii_case("application/x-kde-syncselection")
            || mime_type.eq_ignore_ascii_case("application/x-kde-onlyReplaceEmpty")
        {
            state.skip = true;
            return;
        }

        let priority = if mime_type.eq_ignore_ascii_case("text/plain;charset=utf-8")
            || mime_type.eq_ignore_ascii_case("text/plain; charset=utf-8")
        {
            3
        } else if mime_type.eq_ignore_ascii_case("UTF8_STRING") {
            2
        } else if mime_type.eq_ignore_ascii_case("text/plain") {
            1
        } else {
            0
        };

        if priority > state.priority && mime_type.len() < 64 {
            state.priority = priority;
            state.mime = mime_type;
        }
    }
}

impl Dispatch<ExtDataControlDeviceV1, ()> for Watcher {
    fn event(
        state: &mut Self,
        _: &ExtDataControlDeviceV1,
        event: ext_data_control_device_v1::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        match event {
            ext_data_control_device_v1::Event::DataOffer { id: _ } => {
                state.priority = 0;
                state.skip = false;
                state.mime.clear();
            }
            ext_data_control_device_v1::Event::Selection { id } => {
                state.cancel_transfer();
                match id {
                    None => state.text.clear(),
                    Some(offer) => {
                        if !state.skip {
                            if state.priority > 0 {
                                state.start_transfer(&offer);
                            } else {
                                state.text.clear();
                            }
                        }
                        offer.destroy();
                    }
                }
            }
            ext_data_control_device_v1::Event::PrimarySelection { id } => {
                if let Some(offer) = id {
                    offer.destroy();
                }
            }
            ext_data_control_device_v1::Event::Finished => {
                state.finished = true;
            }
        }
    }

    wayland_client::event_created_child!(Watcher, ExtDataControlDeviceV1, [
        ext_data_control_device_v1::EVT_DATA_OFFER_OPCODE => (ExtDataControlOfferV1, ())
    ]);
}

pub fn watch_clipboard(audio: Audio) -> i32 {
    let Ok(conn) = Connection::connect_to_env() else {
        eprintln!("proofclick: cannot connect to Wayland. Run inside a Wayland session.");
        return 1;
    };

    let Ok(text) = TextTracker::new() else {
        eprintln!("proofclick: cannot initialize private clipboard processing.");
        return 1;
    };

    let mut event_queue = conn.new_event_queue::<Watcher>();
    let qh = event_queue.handle();
    let display = conn.display();
    let _registry = display.get_registry(&qh, ());

    let mut watcher = Watcher::new(audio, text);
    if event_queue.roundtrip(&mut watcher).is_err()
        || watcher.finished
        || watcher.manager.is_none()
        || watcher.seat.is_none()
    {
        eprintln!("proofclick: need a Wayland seat and access to ext-data-control-v1.");
        return 1;
    }

    let manager = watcher.manager.as_ref().unwrap();
    let seat = watcher.seat.as_ref().unwrap();
    let device = manager.get_data_device(seat, &qh, ());

    let mut status = 0;
    while !watcher.finished {
        if event_queue.dispatch_pending(&mut watcher).is_err() {
            status = 1;
            break;
        }
        if watcher.finished {
            break;
        }
        if let Err(err) = event_queue.flush() {
            if !matches!(
                err,
                wayland_client::backend::WaylandError::Io(ref io)
                    if io.kind() == std::io::ErrorKind::WouldBlock
            ) {
                status = 1;
                break;
            }
        }

        let Some(guard) = conn.prepare_read() else {
            continue;
        };
        let wl_fd = guard.connection_fd().as_raw_fd();

        let (pipe_fd, timeout_ms) = match watcher.transfer {
            Some(ref t) => {
                let now = Instant::now();
                if now >= t.deadline {
                    drop(guard);
                    watcher.cancel_transfer();
                    continue;
                }
                let left = t.deadline.saturating_duration_since(now);
                (t.fd.as_raw_fd(), left.as_millis().min(i32::MAX as u128) as i32)
            }
            None => (-1, -1),
        };

        let mut fds = [
            libc::pollfd {
                fd: wl_fd,
                events: libc::POLLIN,
                revents: 0,
            },
            libc::pollfd {
                fd: pipe_fd,
                events: libc::POLLIN,
                revents: 0,
            },
        ];

        let rc = unsafe { libc::poll(fds.as_mut_ptr(), 2, timeout_ms) };
        if rc < 0 {
            drop(guard);
            let err = std::io::Error::last_os_error();
            if err.kind() == std::io::ErrorKind::Interrupted {
                continue;
            }
            status = 1;
            break;
        }

        // Replacement takes precedence over EOF, even if the new pipe reuses the fd.
        if (fds[0].revents & (libc::POLLIN | libc::POLLERR | libc::POLLHUP)) != 0 {
            if guard.read().is_err() {
                status = 1;
                break;
            }
            if event_queue.dispatch_pending(&mut watcher).is_err() {
                status = 1;
                break;
            }
        } else {
            drop(guard);
            if fds[1].revents != 0 {
                let expired = watcher
                    .transfer
                    .as_ref()
                    .is_some_and(|t| Instant::now() >= t.deadline);
                if !expired {
                    watcher.read_chunk();
                }
            }
        }
    }

    watcher.cancel_transfer();
    device.destroy();
    if let Some(ref manager) = watcher.manager {
        manager.destroy();
    }
    let _ = conn.flush();

    if status != 0 {
        eprintln!("proofclick: Wayland connection lost.");
    }
    status
}
