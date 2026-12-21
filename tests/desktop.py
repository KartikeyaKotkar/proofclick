"""Run under a private X server, never a user's session."""
import os
import subprocess as sp
import tempfile
import wave

from test import Clipboard

assert os.environ.get("PROOFCLICK_TEST_DISPLAY") == os.environ["DISPLAY"]
with tempfile.TemporaryDirectory() as home:
    env = dict(HOME=home, XDG_RUNTIME_DIR=home, PATH="/usr/bin", LANG="C.UTF-8",
               DISPLAY=os.environ["DISPLAY"], PROOFCLICK_TEST_DISPLAY=os.environ["DISPLAY"],
               GDK_BACKEND="x11", CANBERRA_DRIVER="alsa",
               ALSA_CONFIG_PATH="tests/alsa.conf")
    if "XAUTHORITY" in os.environ:
        env["XAUTHORITY"] = os.environ["XAUTHORITY"]
    with sp.Popen(["build/test-owner", "--private-display"], env=env,
                  stdout=sp.PIPE, stdin=sp.PIPE) as owner:
        try:
            assert owner.stdout.readline() == b"ready\n"
            with sp.Popen(["build/bin/proofclick"], env=env, stdout=sp.PIPE) as watcher:
                try:
                    assert owner.stdout.readline() == b"done\n"
                    Clipboard(None, watcher).audio(True)
                finally:
                    watcher.terminate()
        finally:
            owner.stdin.close()
    for binary in ("build/bin/test-panel", "build/bin/test-ui"):
        preview = sp.check_output([binary], env=env, timeout=10)
        with wave.open("assets/pop.wav", "rb") as wav:
            assert preview == wav.readframes(wav.getnframes())
    sp.run(["dbus-run-session", "--", "python3", "tests/launcher.py"], env=env,
           check=True, timeout=30)
print("PASS: X11 privacy, INCR, duplicates, audio, launcher actions and UI controls")
