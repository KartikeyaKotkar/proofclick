<p align="center">
  <img src="assets/proofclick.svg" width="112" alt="Pip the woodpecker tapping a clipboard">
</p>
<h1 align="center">ProofClick</h1>
<p align="center"><strong>A tiny mechanical click when your clipboard text changes.</strong></p>
<p align="center">
  <a href="#download">Download</a> ·
  <a href="assets/demo.mp4">9-second demo with sound</a> ·
  <a href="#how-it-works">Privacy</a> ·
  <a href="#build-from-source-linux">Build from source</a>
</p>

Ever hit Ctrl+C three times just to be sure? ProofClick plays a 45 ms click when the clipboard text changes. Copy the same text again and it stays quiet.

<p align="center">
  <a href="assets/demo.mp4"><img src="assets/demo.gif" width="800" alt="Copy localhost:3000 and hear a snap. Copy it again and hear silence. Change the port to 8080 and hear another snap."></a>
  <br>
  <sub>The GIF is silent. <a href="assets/demo.mp4">Play the demo with sound</a> or listen to <a href="assets/snap.wav">Snap</a>, <a href="assets/thock.wav">Thock</a> and <a href="assets/pop.wav">Pop</a>.</sub>
</p>

**What does a click tell you?** ProofClick saw different, readable text on the clipboard. A right-click copy or a change made by another app can trigger it too. Silence can mean the text stayed the same, the copy failed, or ProofClick skipped the content.

> [!IMPORTANT]
> ProofClick reads clipboard text to compare it in memory. It keeps no clipboard history and never monitors keystrokes. It skips [recognized privacy markers](#how-it-works), but unmarked secrets look like ordinary text. Reading a single-use paste can consume it, even at startup.

## Download

[All releases and checksums](https://github.com/KartikeyaKotkar/proofclick/releases/latest) · [MIT license](LICENSE)

| System | Download | Get started |
| --- | --- | --- |
| Linux x86-64 with settings | [AppImage](https://github.com/KartikeyaKotkar/proofclick/releases/latest/download/proofclick-linux-x86_64.AppImage) | Make it executable and open it. See the commands below. |
| Debian, Ubuntu, Mint x86-64 | [.deb](https://github.com/KartikeyaKotkar/proofclick/releases/latest) | `sudo apt install ./proofclick_*_amd64.deb` |
| Fedora x86-64 | [.rpm](https://github.com/KartikeyaKotkar/proofclick/releases/latest) | `sudo dnf install ./proofclick-*.x86_64.rpm` |
| Arch, CachyOS | [PKGBUILD](packaging/PKGBUILD) | From a clone, run `cd packaging && makepkg -si`. |
| Linux watcher only | [x86-64](https://github.com/KartikeyaKotkar/proofclick/releases/latest/download/proofclick-linux-x86_64) · [ARM64](https://github.com/KartikeyaKotkar/proofclick/releases/latest/download/proofclick-linux-arm64) | Make the file executable and run it in a terminal. |
| Windows 10/11 x86-64 | [EXE](https://github.com/KartikeyaKotkar/proofclick/releases/latest/download/proofclick-windows-x86_64.exe) | Open the EXE. The tray menu offers mute, sound test, startup and quit. |
| macOS 11+ Intel and Apple silicon | [DMG](https://github.com/KartikeyaKotkar/proofclick/releases/latest/download/proofclick-macos-universal.dmg) | Drag ProofClick to Applications. Use the menu bar to mute, test or quit. |

Windows and macOS may warn or block launch. The Windows build has no publisher certificate and the Mac app is ad hoc signed without Apple notarization.

### Try it on Linux

**Check your desktop first.** ProofClick needs X11 with XFixes or a Wayland compositor that exposes [ext-data-control-v1](https://wayland.app/protocols/ext-data-control-v1) or [zwlr-data-control-v1](https://wayland.app/protocols/wlr-data-control-unstable-v1). This includes compatible versions of KDE Plasma, Sway and Hyprland. Some GNOME Wayland sessions expose neither protocol.

From the folder containing the downloaded AppImage, run

```sh
chmod +x proofclick-linux-x86_64.AppImage
./proofclick-linux-x86_64.AppImage
```

Open a text editor. Copy `localhost:3000` twice, then copy `localhost:8080`. With an initially different clipboard, you should hear **snap, silence, snap**. If the sound is quiet, check **Notification Sounds** in your desktop mixer.

<details>
<summary>Linux runtime dependencies</summary>

The downloads use glibc, the Wayland client library, X11, XFixes and libcanberra with an audio backend. The AppImage and tarball use system GLib/GIO, libpng, libxkbcommon and the Wayland cursor library for settings. The GTK option also uses GTK 3 and an SVG loader. For musl or incompatible library versions, [build from source](#build-from-source-linux).

</details>

### Linux settings

<img align="right" src="assets/settings.png" width="324" alt="ProofClick settings with the watcher on, Snap selected, a Play button and Start at login off">

Opening the panel starts the watcher. Pick **Snap**, **Thock** or **Pop** and press **Play** to hear it. Enable **Start at login** to run the watcher automatically.

Close the window to free the panel's memory. The watcher keeps running until you turn it off. On KDE and other supported launchers, right-click the installed app to **Start Watching** or **Stop Watching** without opening a window.

Use Tab or the arrow keys to move, Space or Enter to activate, and Escape to close.

<br clear="right">

The compact panel draws directly on Wayland and X11 using a fixed palette and 1× or 2× graphics. For desktop themes, custom font sizes or screen readers, close it and open **GTK Settings** with `proofclick-ui-gtk` or pass `--gtk` to the AppImage. ProofClick selects GTK automatically when the desktop accessibility bus reports an active screen reader.

#### How much RAM?

| Linux process | Measured resident memory (RSS) |
| --- | ---: |
| Compact panel after preview on virtual KDE Wayland | 8.9 MiB |
| Compact panel after preview on a private X11 display | 8.3 MiB |
| Compact panel after preview on Ubuntu CI with Xvfb | 7.2 MiB |
| Standalone watcher after 19 clicks with PipeWire | 6.5 MiB |

All measurements are from v0.4.0. The watcher runs separately. Each reading includes shared pages. They exclude temporary peaks during redraws and previews. Memory use varies by system, display scale and audio backend.

### Linux commands

Run one command at a time. Press Ctrl+C in the terminal to stop a foreground watcher.

```sh
proofclick --preview --sound thock    # play once without accessing the clipboard
proofclick --sound pop                # start a foreground watcher
proofclick --sound /path/to/click.wav  # use your own sound instead
```

Pass `--cli` before these options when using the AppImage. Send `SIGUSR1` to a running watcher to toggle mute. To control the panel-managed watcher, use `proofclick-ui --start-watcher` or `proofclick-ui --stop-watcher`. Those commands leave separate terminal and systemd instances alone.

## How it works

ProofClick takes a silent baseline at startup. Each run generates a fresh random key. ProofClick compares a keyed digest of new text with the previous digest, using BLAKE2b on Linux and HMAC-SHA256 on Windows and macOS. It retains the previous digest between comparisons. Clearing the clipboard or copying non-text resets the baseline.

ProofClick checks these markers before requesting text.

| Platform | Markers that suppress a read |
| --- | --- |
| Linux | `x-kde-passwordManagerHint`, `application/x-kde-syncselection`, `application/x-kde-onlyReplaceEmpty` |
| Windows | `ExcludeClipboardContentFromMonitorProcessing`, `CanIncludeInClipboardHistory` |
| macOS | `org.nspasteboard.ConcealedType`, `org.nspasteboard.TransientType`, `org.nspasteboard.AutoGeneratedType` |

On Wayland, selecting text for middle-click paste has no effect. A newer clipboard offer cancels an unfinished read. A payload over 1 MiB, an embedded NUL or a transfer that exceeds 500 ms leaves the previous baseline intact.

## Build from source (Linux)

| Distribution | Watcher | Additional packages for both panels |
| --- | --- | --- |
| Arch / CachyOS | `gcc make pkgconf wayland libsodium libcanberra libx11 libxfixes` | `gtk3 librsvg ttf-dejavu libpng libxkbcommon` |
| Debian / Ubuntu | `build-essential pkg-config libwayland-dev libwayland-bin libsodium-dev libcanberra-dev libx11-dev libxfixes-dev` | `libgtk-3-dev librsvg2-bin libpng-dev libxkbcommon-dev fonts-dejavu-core` |

```sh
git clone https://github.com/KartikeyaKotkar/proofclick.git
cd proofclick
make ui
./build/bin/proofclick-ui
```

For the watcher alone, run `make` and then `./build/bin/proofclick`. To install the watcher and settings under `~/.local`, run `make install install-ui`.

<details>
<summary>Systemd, uninstall and portable builds</summary>

Choose either **Start at login** or the systemd user service to avoid duplicate watchers.

```sh
make install
systemctl --user daemon-reload
systemctl --user enable --now proofclick.service
```

To uninstall, disable the startup option you enabled. For systemd installations, run

```sh
systemctl --user disable --now proofclick.service
make uninstall
systemctl --user daemon-reload
```

Run `make portable` to build the standalone watcher on x86-64 or ARM64. It needs `libsodium.a` and the libsodium copyright file. Set `SODIUM_NOTICE` if the file is outside `/usr/share/doc/libsodium-dev/copyright`. The binary includes license notices accessible with `--license`.

</details>

## Test

`make test` runs the watcher against a [private Wayland peer](tests/test.py) and checks privacy markers, duplicate suppression, cancellation, timeouts and exact audio samples.

With Xvfb, xauth, dbus-run-session and the UI development packages installed, test the X11 watcher, both panels and launcher actions on an isolated display.

```sh
xvfb-run -a sh -c 'PROOFCLICK_TEST_DISPLAY="$DISPLAY" make test-desktop'
```

## License

ProofClick and its original assets use the [MIT license](LICENSE). The [ext-data-control](protocol/ext-data-control-v1.xml), [wlr-data-control](protocol/wlr-data-control-unstable-v1.xml) and [xdg-shell](protocol/xdg-shell.xml) protocols retain their own notices.
