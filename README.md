<p align="center"><img src="assets/proofclick.svg" width="148" height="148" alt="Pip the woodpecker tapping a clipboard"></p>
<h1 align="center">ProofClick</h1>
<p align="center"><strong>Hear when your clipboard text changes.</strong></p>
<p align="center">
  <em>No GUI toolkit in the Linux watcher · No keylogger · No history</em>
</p>
<p align="center">
  <a href="https://github.com/KartikeyaKotkar/proofclick/releases/latest">Download</a> ·
  <a href="assets/demo.mp4">Demo with sound</a> ·
  <a href="assets/snap.wav">Hear the snap</a> ·
  <a href="#how-it-works">How it works</a>
</p>

Copy `hello`. **Snap.**  
Copy `hello` again. *Silence.*  
Copy `world`. **Snap.**

You press `Ctrl+C` in a terminal, a browser, or an IDE and wonder if it actually copied. ProofClick gives you an instant, subtle 45 ms mechanical click when readable clipboard text genuinely changes — so you never have to double-check or paste just to be sure.

<p align="center">
  <a href="assets/demo.mp4">
    <img src="assets/demo.gif" width="720" alt="ProofClick demo: three copies showing snap on change and silence on duplicate">
  </a>
  <br>
  <sub>Watch <a href="assets/demo.mp4">demo.mp4</a> for audio, or <a href="assets/snap.wav">hear the 45 ms snap</a> directly.</sub>
</p>

> [!IMPORTANT]
> **Privacy first:** ProofClick never listens to your keyboard, never logs clipboard text, and never writes history to disk. It hashes text in memory with a per-run random key and checks for the markers listed below before requesting text. Unmarked secrets look like ordinary text. Reading an unmarked single-use paste can consume it, including at startup.

## Download

Get the latest release for your system from the [Releases page](https://github.com/KartikeyaKotkar/proofclick/releases/latest):

| System / Distribution | Package | Install / Run |
| --- | --- | --- |
| **Windows 10/11** | `proofclick-windows-x86_64.exe` | Double-click (tray icon: Mute, Test Snap, Start with Windows, Quit) |
| **macOS 11+** (Intel & Apple Silicon) | `proofclick-macos-universal.dmg` | Drag `ProofClick` to `Applications` (menu bar: Mute, Test Snap, Quit) |
| **Debian / Ubuntu / Mint** | `proofclick_*_amd64.deb` | `sudo apt install ./proofclick_*_amd64.deb` |
| **Fedora** | `proofclick-*.x86_64.rpm` | `sudo dnf install ./proofclick-*.x86_64.rpm` |
| **Linux AppImage** (x86-64) | `proofclick-linux-x86_64.AppImage` | `chmod +x proofclick-linux-x86_64.AppImage && ./proofclick-linux-x86_64.AppImage` |
| **Arch / CachyOS** | [packaging/PKGBUILD](packaging/PKGBUILD) | `cd packaging && makepkg -si` |
| **Portable Linux CLI** (`x86_64` / `arm64`) | `proofclick-linux-x86_64` / `arm64` | `chmod +x proofclick-linux-x86_64 && ./proofclick-linux-x86_64` |

On ARM64, substitute `proofclick-linux-arm64` in the CLI command. Linux downloads use glibc, Wayland client libraries, X11, XFixes and libcanberra with an audio backend. The AppImage and tarball use GLib/GIO, libpng, libxkbcommon and the Wayland cursor library for settings. The optional accessible panel uses GTK 3 and an SVG loader. Run the AppImage with `--cli` to skip the panel. For musl systems or incompatible library versions, build from source.

Windows uses the native system tray and macOS uses a Cocoa menu bar item. These downloads have no publisher certificate or Apple notarization, so the OS may warn or block launch.

### Linux UI (`proofclick-ui`)

Open ProofClick to start the watcher. The Linux panel uses native Wayland or X11 windows. Choose **Snap**, **Thock** or **Pop**, press **Play** to preview it, or enable **Start at login**. Closing the window leaves an enabled watcher running. Use Tab or the arrow keys to move between controls, Space or Enter to activate, and Escape to close.

The compact panel uses a fixed palette and pre-rendered controls at 1× or 2× scale. For screen readers, desktop themes or custom text sizes, close the compact panel and run `proofclick-ui-gtk` (AppImage users can pass `--gtk`). When the desktop accessibility bus reports an active screen reader, ProofClick selects GTK automatically.

For the lowest memory use, close the panel after choosing a sound. On KDE and other launchers with desktop actions, right-click the installed ProofClick entry and choose **Start Watching** or **Stop Watching**. These actions control the panel-managed watcher without opening a window. They leave separate command-line and systemd instances alone.

```sh
proofclick-ui --start-watcher
proofclick-ui --stop-watcher
```

## Build from source (Linux)

You need a Wayland compositor exposing [ext-data-control-v1](https://wayland.app/protocols/ext-data-control-v1) or `zwlr-data-control-v1` (KDE Plasma, Sway, Hyprland), or an **X11** session (`XFixes`). Wayland sessions without either protocol, including some GNOME sessions, cannot be monitored. Switching distro alone does not guarantee clipboard access.

| Distribution | Packages |
| --- | --- |
| Arch / CachyOS | `gcc make pkgconf wayland libsodium libcanberra libx11 libxfixes` *(+ `gtk3 librsvg ttf-dejavu libpng libxkbcommon` for UI)* |
| Debian / Ubuntu | `build-essential pkg-config libwayland-dev libwayland-bin libsodium-dev libcanberra-dev libx11-dev libxfixes-dev` *(+ `libgtk-3-dev librsvg2-bin libpng-dev libxkbcommon-dev fonts-dejavu-core` for UI)* |

```sh
git clone https://github.com/KartikeyaKotkar/proofclick.git
cd proofclick
make
./build/bin/proofclick          # or --sound thock | pop | /path/to/sound.wav
```

Send `SIGUSR1` (`kill -USR1 $(pidof proofclick)`) to toggle mute at any time.

To build and launch the optional settings panel:

```sh
make ui
./build/bin/proofclick-ui
```

To preview a sound without reading the clipboard, run `proofclick --preview --sound pop`.

If [assets/snap.wav](assets/snap.wav) sounds clear in a media player but quiet on copy, check the **Notification Sounds** volume in your desktop audio mixer.

<details>
<summary>Systemd user service, uninstall, or portable Linux build</summary>

Choose either **Start at Login** in the panel or the systemd service to avoid duplicate watchers. To use systemd under `~/.local`:

```sh
make install
systemctl --user daemon-reload
systemctl --user enable --now proofclick.service
```

Uninstall:

```sh
systemctl --user disable --now proofclick.service
make uninstall
systemctl --user daemon-reload
```

To build the standalone x86-64 or ARM64 binary (with bundled `libsodium.a` and `--license` notices):

```sh
make portable
```

</details>

## How it works

- **Startup establishes a silent baseline.** Clearing the clipboard or copying non-text resets the baseline to empty.
- **Zero-history hashing:** ProofClick compares text with a keyed BLAKE2b hash (Linux) or keyed HMAC-SHA256 (Windows/macOS) with a fresh random key per run. It retains only the previous digest between comparisons.
- **Password-manager aware:** Skips entries marked with KDE's `x-kde-passwordManagerHint` / `application/x-kde-syncselection` / `application/x-kde-onlyReplaceEmpty`, Windows' `ExcludeClipboardContentFromMonitorProcessing` / `CanIncludeInClipboardHistory`, and macOS's `org.nspasteboard.{Concealed,Transient,AutoGenerated}Type`.
- **Resilient on Linux Wayland:** Primary selections are ignored, new offers supersede unfinished reads, and transfers with embedded NUL bytes, >1 MiB payloads, or ≥500 ms stalls are discarded without clobbering the previous baseline.

## Test

```sh
make test
```

Runs `proofclick` against a private Wayland peer ([tests/test.py](tests/test.py)) and verifies offer priority, password-hint skipping, duplicate suppression, cancellation, 500 ms timeout, and bit-exact captured PCM against [assets/snap.wav](assets/snap.wav).

With Xvfb, xauth, dbus-run-session and the UI development packages installed, run the X11 and panel tests on an isolated display.

```sh
xvfb-run -a sh -c 'PROOFCLICK_TEST_DISPLAY="$DISPLAY" make test-desktop'
```

## License

[MIT](LICENSE) for ProofClick and its original assets. The [protocol XML](protocol/ext-data-control-v1.xml) comes from [wayland-protocols 1.43](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.43/staging/ext-data-control/ext-data-control-v1.xml) and retains its own license. The [xdg-shell protocol](protocol/xdg-shell.xml) comes from wayland-protocols 1.18 via Qt Wayland and includes its MIT license.
