"""Run in a private display, runtime directory and session bus."""
import os
import subprocess as sp
import time
from pathlib import Path

if os.environ.get("PROOFCLICK_TEST_DISPLAY") != os.environ.get("DISPLAY") or not os.environ.get("DISPLAY"):
    raise RuntimeError("Run via tests/desktop.py with a private display")

ui = "build/bin/proofclick-ui"
pidfile = Path(os.environ["XDG_RUNTIME_DIR"]) / "proofclick.pid"


def action(name):
    sp.run([ui, f"--{name}-watcher"], check=True, timeout=5, stdout=sp.DEVNULL)


def check_started():
    for _ in range(200):
        if pidfile.exists():
            pid = int(pidfile.read_text())
            if Path(f"/proc/{pid}/comm").read_text().strip() == "proofclick":
                return pid
        time.sleep(0.025)
    raise AssertionError("watcher failed to start")


def check_controls():
    pid = check_started()
    action("start")
    assert check_started() == pid, "duplicate watcher"
    action("stop")
    assert not pidfile.exists()
    action("stop")
    action("start")
    assert check_started() != pid
    action("stop")


# Start and stop without opening the panel, then repeat with it open.
action("start")
check_controls()
with sp.Popen([ui], stdout=sp.DEVNULL) as panel:
    try:
        check_controls()
        action("start")
        check_started()
        time.sleep(0.2)
        stats = Path(f"/proc/{panel.pid}/smaps_rollup").read_text().splitlines()
        print("Open panel after launcher actions", [s for s in stats if s.startswith(("Rss:", "Pss:"))])
        action("stop")
        assert panel.poll() is None
    finally:
        panel.terminate()
