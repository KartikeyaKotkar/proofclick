<p align="center"><img src="assets/proofclick.svg" width="148" height="148" alt="Pip the woodpecker tapping a clipboard"></p>
<h1 align="center">ProofClick</h1>
<p align="center"><strong>Hear when your clipboard text changes.</strong></p>
<p align="center">
  <a href="https://github.com/KartikeyaKotkar/proofclick/releases/download/v0.1.0-beta.2/proofclick-linux-x86_64">Download for Linux x86-64</a> ·
  <a href="assets/demo.mp4">Watch the 10-second demo</a> ·
  <a href="assets/snap.wav">Hear the snap</a> ·
  <a href="#try-it">Try it</a>
</p>

Copy `hello`. **Snap.** Copy `hello` again. Silence. Copy `world`. **Snap.**

ProofClick is a tiny C utility for Wayland compositors exposing `ext-data-control-v1` (such as KDE Plasma). It plays a 45 ms mechanical click when it reads changed text from the clipboard, using **~3.4 MB RAM** and **0% idle CPU**, with no clipboard history or network client. Includes an optional GTK4 control UI (`proofclick-ui`) that closes cleanly while keeping the lightweight watcher running in the background.

The snap confirms that readable text changed. A menu action or another app can trigger it too. ProofClick never listens to your keyboard, so it can't tell a failed copy from a successful copy of identical text.

> [!IMPORTANT]
> ProofClick reads clipboard text into memory, including the current text at startup. **Reading can consume an unmarked single-use paste.** Leave ProofClick off if you rely on those. It skips entries carrying KDE's password marker before requesting any content.

## Try it

You need Linux and a Wayland compositor that exposes [ext-data-control-v1](https://wayland.app/protocols/ext-data-control-v1). Tested with KWin 6.8.4 in a virtual session. ProofClick checks for the protocol at startup and uses the first seat. X11 and compositors offering only the older wlroots protocol are unsupported.

### Download packages

Get the latest release for your distribution from the [Releases page](https://github.com/KartikeyaKotkar/proofclick/releases/latest):

| System / Distribution | Package | Install / Run |
| --- | --- | --- |
| Windows 10/11 | `proofclick-windows-x86_64.exe` | Double-click (tray icon: Mute, Test Snap, Start with Windows, Quit) |
| macOS 11+ (Intel & Apple Silicon) | `proofclick-macos-universal.dmg` | Drag `ProofClick` to `Applications` (menu-bar icon: Mute, Test Snap, Quit) |
| Debian / Ubuntu / Mint | `proofclick_*_amd64.deb` | `sudo apt install ./proofclick_*_amd64.deb` |
| Fedora / RHEL | `proofclick-*.x86_64.rpm` | `sudo dnf install ./proofclick-*.x86_64.rpm` |
| Universal Linux (Arch, Zorin, etc.) | `proofclick-linux-x86_64.AppImage` | `chmod +x proofclick-linux-x86_64.AppImage && ./proofclick-linux-x86_64.AppImage` |
| Arch / CachyOS | [packaging/PKGBUILD](packaging/PKGBUILD) | `cd packaging && makepkg -si` |
| Portable Linux CLI (x86-64 / ARM64) | `proofclick-linux-x86_64` / `arm64` | `chmod +x proofclick-linux-* && ./proofclick-linux-*` |

### Portable executable

Download [ProofClick for Linux x86-64](https://github.com/KartikeyaKotkar/proofclick/releases/download/v0.1.0-beta.2/proofclick-linux-x86_64) and its [SHA-256 checksum](https://github.com/KartikeyaKotkar/proofclick/releases/download/v0.1.0-beta.2/proofclick-linux-x86_64.sha256). Open a terminal in the download folder and run these commands. Stop if the checksum fails.

```sh
sha256sum -c proofclick-linux-x86_64.sha256 &&
chmod +x proofclick-linux-x86_64 &&
./proofclick-linux-x86_64
```

The single executable includes the sound and libsodium. It uses the system's glibc (2.34 or newer), Wayland client library and libcanberra audio backend. No root access, installation or autostart is required. Press Ctrl+C in the terminal to stop. Delete the download to remove it.

### Build from source

Install the build dependencies for your distribution. You'll also need Git to clone the repository.

| Distribution | Packages |
| --- | --- |
| Arch / CachyOS | `gcc make pkgconf wayland libsodium libcanberra` |
| Debian / Ubuntu | `build-essential pkg-config libwayland-dev libwayland-bin libsodium-dev libcanberra-dev` |

Choose a libcanberra backend compatible with your audio setup. For PipeWire's PulseAudio compatibility service on Debian or Ubuntu, install `libcanberra-pulse`.

```sh
git clone https://github.com/KartikeyaKotkar/proofclick.git
cd proofclick
make
./build/bin/proofclick
```

To also build and launch the optional GTK4 control UI (requires `gtk4` / `libgtk-4-dev`):

```sh
make ui
./build/bin/proofclick-ui
```

Keep the terminal open and copy two different words in another window. Repeat the second word to check that it stays quiet. Press Ctrl+C in the ProofClick terminal to stop. Run one instance at a time.

If the [WAV preview](assets/snap.wav) sounds clear but copies are hard to hear, check the separate notification volume in Plasma's audio mixer. ProofClick respects the desktop's sound settings.

## Start at login

These instructions use the source directory. Stop the foreground copy first. On KDE with a systemd user session, run these commands to install under `~/.local` and opt into autostart.

```sh
make install
systemctl --user daemon-reload
systemctl --user enable --now proofclick.service
```

Pause with `systemctl --user stop proofclick.service` and resume with `systemctl --user start proofclick.service`. Without systemd, run just `make install` and add `~/.local/bin/proofclick` to your desktop's startup settings.

<details>
<summary>Uninstall or package ProofClick</summary>

Disable the service if enabled, then uninstall from the source directory.

```sh
systemctl --user disable --now proofclick.service
make uninstall
systemctl --user daemon-reload
```

Packaging supports `PREFIX` and `DESTDIR`. To reproduce the portable build on Ubuntu 24.04 x86-64 with the development packages above, run `make portable`. The binary and checksum go in `build/`. Run the portable binary with `--license` to read the bundled notices.

</details>

## How it works

ProofClick waits for regular clipboard events. It reads supported text in chunks, computes a keyed fingerprint with libsodium, wipes the temporary buffers and compares against the last confirmed value. Each run uses a fresh random key. ProofClick disables core dumps and never logs clipboard contents or stores them on disk. Your existing clipboard manager keeps its own history settings.

- Startup establishes a silent baseline. Clearing the clipboard or offering only unsupported formats resets it to empty.
- The preferred formats are UTF-8 plain text, `UTF8_STRING`, then `text/plain`. Whitespace counts. Formatting alone doesn't.
- Primary selections and offers marked with `x-kde-passwordManagerHint`, `application/x-kde-syncselection` or `application/x-kde-onlyReplaceEmpty` are skipped.
- New offers supersede unfinished reads. Empty transfers, embedded NUL bytes, reads over 1 MiB and reads taking 500 ms or longer are discarded. Skipped reads preserve the last confirmed value. If no baseline is known, the first readable text establishes it silently.

## Test and give feedback

Run `make test` with Python 3.9+ and libcanberra's ALSA backend with the ALSA file and null plugins. The test runs the executable against a private Wayland peer and compares captured audio with the bundled WAV. It never touches your clipboard or speakers. The [demo](assets/demo.mp4) illustrates three copies using audio captured this way.

If a click is missing or plays twice, [open an issue](https://github.com/KartikeyaKotkar/proofclick/issues) with your compositor version, source app, clipboard manager and steps using dummy text. Please leave private clipboard data out of reports.

## License

[MIT](LICENSE) for ProofClick and its original assets. The [protocol XML](protocol/ext-data-control-v1.xml) comes from [wayland-protocols 1.43](https://gitlab.freedesktop.org/wayland/wayland-protocols/-/blob/1.43/staging/ext-data-control/ext-data-control-v1.xml) and retains its own license.
