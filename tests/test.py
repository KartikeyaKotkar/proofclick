"""Drive the real client with a private Wayland peer and capture its raw PCM."""

import os
import select
import socket
import struct
import subprocess
import sys
import wave
from contextlib import contextmanager

PLAIN = "text/plain"
UTF8 = "text/plain;charset=utf-8"
MANAGER = "ext_data_control_manager_v1"
WLR_MANAGER = "zwlr_data_control_manager_v1"
OFFER = 0xFF000000  # First server-assigned Wayland object ID.

with wave.open("assets/snap.wav", "rb") as wav:
    assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) == (1, 2, 48000)
    assert wav.getnframes() == 2160
    SNAP = wav.readframes(2160)
    samples = struct.unpack("<2160h", SNAP)
    # Keep the body near KDE Ocean's button press (-19 dBFS over 45 ms)
    # while leaving more peak headroom than its -2.9 dBTP transient.
    rms = (sum(x * x for x in samples) / len(samples)) ** 0.5 / 32768
    assert 10 ** (-19 / 20) <= rms <= 10 ** (-16 / 20)
    assert max(map(abs, samples)) / 32768 <= 10 ** (-4 / 20)


def uint(n):
    return struct.pack("=I", n)


def string(s):
    data = s.encode() + b"\0"
    return uint(len(data)) + data + bytes(-len(data) % 4)


def event(obj, opcode, payload=b""):
    return uint(obj) + uint((len(payload) + 8) << 16 | opcode) + payload


class Clipboard:
    def __init__(self, conn, program):
        self.conn = conn
        self.program = program
        self.buffer = b""
        self.fds = []

    def request(self, obj, opcode):
        # File descriptors can arrive with any byte in a batch of requests.
        def fill(n):
            while len(self.buffer) < n:
                assert select.select([self.conn], [], [], 2)[0], "client timed out"
                data, fds, _, _ = socket.recv_fds(self.conn, 4096, 4)
                assert data, "client disconnected"
                self.buffer += data
                self.fds.extend(fds)

        fill(8)
        target, header = struct.unpack_from("=II", self.buffer)
        assert (target, header & 65535) == (obj, opcode), (target, header)
        size = header >> 16
        fill(size)
        payload, self.buffer = self.buffer[8:size], self.buffer[size:]
        return payload

    def send(self, data):
        while data:
            data = data[self.conn.sendmsg([data]):]

    def advertise(self, supported, manager_name=MANAGER):
        registry, = struct.unpack("=I", self.request(1, 1))  # wl_display.get_registry
        sync, = struct.unpack("=I", self.request(1, 0))
        globals_ = ["wl_seat"] + ([manager_name] if supported else [])
        for name, interface in enumerate(globals_, 1):
            self.send(event(registry, 0, uint(name) + string(interface) + uint(1)))
        self.send(event(sync, 0, uint(0)) + event(1, 1, uint(sync)))
        if supported:
            seat, manager = [struct.unpack("=I", self.request(registry, 0)[-4:])[0]
                             for _ in globals_]
            self.device, bound_seat = struct.unpack("=II", self.request(manager, 1))
            assert bound_seat == seat
            self.send(event(seat, 0, uint(2)))

    def offer(self, *types, expect=None, primary=False):
        # data_offer, MIME advertisements, then regular or primary selection.
        messages = event(self.device, 0, uint(OFFER))
        for mime in types:
            messages += event(OFFER, 0, string(mime))
        self.send(messages + event(self.device, 3 if primary else 1, uint(OFFER)))
        if expect:
            assert self.request(OFFER, 0) == string(expect)
        assert self.request(OFFER, 1) == b""  # destroy, no extra reads
        assert len(self.fds) == int(bool(expect))
        return self.fds.pop() if expect else None

    def audio(self, snap, expected_pcm=SNAP):
        pipe = self.program.stdout
        if snap:
            pcm = b""
            while len(pcm) < len(expected_pcm):
                assert select.select([pipe], [], [], 2)[0], "missing snap"
                block = os.read(pipe.fileno(), len(expected_pcm) - len(pcm))
                assert block, "audio pipe closed"
                pcm += block
            assert pcm == expected_pcm, "unexpected waveform"
        assert not select.select([pipe], [], [], 0.04)[0], "unexpected sound"

    def copy(self, data, snap, expected_pcm=SNAP):
        fd = self.offer(PLAIN, UTF8, expect=UTF8)
        with os.fdopen(fd, "wb") as out:
            out.write(data)
        self.audio(snap, expected_pcm=expected_pcm)


@contextmanager
def session(supported=True, manager_name=MANAGER, extra_args=()):
    server, client = socket.socketpair()
    env = dict(os.environ, WAYLAND_SOCKET=str(client.fileno()),
               WAYLAND_DISPLAY="/nonexistent-proofclick", CANBERRA_DRIVER="alsa",
               ALSA_CONFIG_PATH="tests/alsa.conf")
    with server, client, subprocess.Popen([sys.argv[1], *extra_args], env=env, pass_fds=[client.fileno()],
                                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as program:
        client.close()
        try:
            cb = Clipboard(server, program)
            cb.advertise(supported, manager_name=manager_name)
            yield cb
            if supported:
                cb.send(event(cb.device, 2))  # finished
            status = program.wait(timeout=2)
            errors = program.stderr.read()
            assert status == (0 if supported else 1), errors
            if supported:
                assert errors == b"", errors
            else:
                assert b"ext-data-control-v1" in errors
        finally:
            if program.poll() is None:
                program.kill()


def test():
    if not __debug__:
        raise RuntimeError("Tests require Python assertions")
    # A standalone preview must work without a clipboard or display server.
    capture = {"CANBERRA_DRIVER": "alsa", "ALSA_CONFIG_PATH": "tests/alsa.conf"}
    assert subprocess.check_output([sys.argv[1], "--preview"], env=capture, timeout=6) == SNAP
    with session(False):
        pass
    with session() as cb:
        cb.copy(b"existing", False)
        cb.copy(b"existing", False)
        cb.copy(b"hello", True)
        cb.copy(b"hello", False)
        with os.fdopen(cb.offer(PLAIN, expect=PLAIN), "wb") as out:
            out.write(b"hello")
        cb.audio(False)
        cb.copy(b"world", True)
        cb.offer(PLAIN, "x-kde-passwordManagerHint")
        cb.offer(PLAIN, primary=True)
        cb.offer("application/x-kde-syncselection", PLAIN)
        cb.offer("application/x-kde-onlyReplaceEmpty", PLAIN)
        cb.audio(False)
        # A primary selection must not cancel a regular transfer in progress.
        with os.fdopen(cb.offer(UTF8, expect=UTF8), "wb") as out:
            cb.offer(PLAIN, primary=True)
            out.write(b"new")
        cb.audio(True)
        cb.copy(b"world", True)
        cb.copy(b"world", False)
        cb.copy(b"", False)
        cb.copy(b"bad\0data", False)
        cb.copy(b"world", False)
        cb.offer("image/png")
        cb.audio(False)
        cb.copy(b"world", True)
        cb.send(event(cb.device, 1, uint(0)))
        cb.audio(False)
        cb.copy(b"world", True)
        with os.fdopen(cb.offer(PLAIN, expect=PLAIN), "wb", buffering=0) as stale:
            stale.write(b"stale")
            cb.copy(b"fresh", True)
        cb.audio(False)
        with os.fdopen(cb.offer("UTF8_STRING", expect="UTF8_STRING"), "wb") as hung:
            poller = select.poll()
            poller.register(hung, 0)
            assert poller.poll(1500) == [(hung.fileno(), select.POLLERR)]
        cb.audio(False)
        cb.copy(b"fresh", False)
        cb.copy("café\n".encode(), True)
        cb.copy(b"x" * (1024 * 1024 + 1), False)
        cb.copy(b"y" * 65536, True)
        cb.copy(b"y" * 65536, False)
    with session() as cb:
        cb.send(event(cb.device, 1, uint(0)))
        cb.copy(b"first", True)
    with session(manager_name=WLR_MANAGER) as cb:
        cb.copy(b"baseline", False)
        cb.copy(b"wlr-changed", True)
    for preset in ("thock", "pop"):
        with wave.open(f"assets/{preset}.wav", "rb") as w:
            preset_pcm = w.readframes(w.getnframes())
        with session(extra_args=("--sound", preset)) as cb:
            cb.copy(b"baseline", False)
            cb.copy(b"preset-changed", True, expected_pcm=preset_pcm)
    print("PASS: Wayland ext/wlr offers, presets, privacy, change detection, cancellation, timeout and exact audio")


if __name__ == "__main__":
    test()
