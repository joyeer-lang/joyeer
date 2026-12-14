# Joyeer macOS RDP Server (`example/remote-desktop`)

Low-latency macOS Remote Desktop (RDP) server built in Joyeer for Windows
built-in **Remote Desktop Connection (`mstsc.exe`)**
([plan 0019](../../docs/plan/0019-windows-macos-remote-desktop.md)).

## Module layout

| Directory | Module | Role |
|---|---|---|
| `hal/` | `remote_desktop.host.hal` | Pure-Joyeer macOS bindings for the AppKit menu bar, ScreenCaptureKit, VideoToolbox, virtual displays, input, cursor and clipboard |
| `rdp/tls/` | `remote_desktop.rdp.tls` | Pure-Joyeer non-blocking IPv4 TCP + OpenSSL 3 STARTTLS (`TLS 1.2/1.3`) over a thin C self-signed RSA-2048 X.509 v3 certificate helper |
| `rdp/protocol/` | `remote_desktop.rdp.wire` | Pure-Joyeer `[MS-RDPBCGR]` + `[MS-RDPEDYC]` + `[MS-RDPEGFX]` AVC420 (ZGFX `0x04`) + `[MS-RDPEUDP]` over `System.udp*` + XT scancode keymap, clipboard echo suppression, and resize debouncing |
| `rdp/session/` | `remote_desktop.rdp.session` | Live macOS RDP session wiring TLS, `[MS-RDPEGFX]` AVC420 VideoToolbox H.264 streaming, `CAPSTYPE_LARGE_POINTER` HiDPI hardware cursors, and `CGEventPost` input |
| `rdp/server/` | `remote_desktop.rdp.server` | macOS RDP server CLI and menu bar app entry point |
| `tests/rdp_wire/` | `remote_desktop.rdp.wire.tests` | Portable pure-Joyeer unit tests (TPKT/X.224, MCS, EGFX/ZGFX, scancode/ergonomics, and `[MS-RDPEUDP]` loopback over `System.udp*`) |
| `tests/rdp_e2e/` | `remote_desktop.rdp.e2e` | macOS ARM64 E2E test (real TCP + OpenSSL 3 TLS + `[MS-RDPBCGR]` + `[MS-RDPEGFX]` AVC420 hardware H.264 encode/decode + dynamic resize + Fast-Path input) |

## macOS menu bar app

With the Release toolchain and OpenSSL 3 static archives available, run from
the repository root:

```bash
cmake -S example/remote-desktop -B out/build/remote-desktop-hal -G Ninja \
  -DJOYEER_FERN="$PWD/out/build/macos-release/bin/fern"
cmake --build out/build/remote-desktop-hal --target JoyeerRemoteDesktopApp
open "out/build/remote-desktop-hal/Joyeer Remote Desktop.app"
```

On first launch, the app explains any missing macOS permissions. Choose
**Screen Recording** to share the display or **Accessibility** to allow remote
keyboard and mouse input. Approve each in macOS, then return to the display
icon in the menu bar → **System Permissions** to check progress or continue.
Choose **Later** to defer setup. Retrying a permission opens its pane in
System Settings → Privacy & Security. Reopen the app if macOS asks.

The app starts **stopped**, without a Dock icon or main window. It checks both
permissions again before starting the server; granting access does not start
sharing automatically. Choose access, port, frame rate, bit rate, Ctrl key
mapping, cursor and virtual display settings, then choose **Start Server**.
The menu shows the listener or connected client and remembers your choices.
Stop the server before changing settings. **Stop Server** and **Quit Remote
Desktop** both disconnect the client and release the listener.

**This Mac Only** (the default) binds to `127.0.0.1`. To connect from Windows,
choose **All Interfaces** and confirm when starting.
Connect to `<mac-ip>:<port>` in `mstsc.exe`. The standalone CLI also accepts
`--menu-bar` as its first argument to run the same menu without packaging.

> **Warning:** TLS encrypts traffic but this example does not authenticate
> clients. Anyone who can reach the port can view and control the Mac. Only
> expose the server on an isolated, trusted network, never to the internet.

## Command line: Connect from Windows `mstsc.exe` to macOS

1. Build the macOS HAL + TLS archives and the Release RDP server binary:

```text
cmake -S example/remote-desktop -B out/build/remote-desktop-hal -G Ninja
cmake --build out/build/remote-desktop-hal
out/build/macos-release/bin/fern build --release --manifest-path example/remote-desktop/rdp/server/project.toml
```

2. Run the macOS RDP server (grant **Screen Recording** and **Accessibility**
   permissions to your terminal in macOS System Settings -> Privacy & Security):

```text
example/remote-desktop/rdp/server/target/release/remote_desktop-rdp-server/build-1/remote-desktop-rdp-server \
  --bind 0.0.0.0 --port 3389 --fps 60 --bitrate 16000000 --keymap productivity
```

3. On Windows, open **Remote Desktop Connection (`mstsc.exe`)**, enter
   `<mac-ip>:3389`, accept the self-signed TLS certificate prompt, and connect
   directly to your Mac.

## Running tests

Portable pure-Joyeer RDP + `[MS-RDPEUDP]` wire tests (macOS, Windows, Linux):

```text
out/build/<preset>/bin/fern test --workspace example/remote-desktop/workspace.toml
```

macOS ARM64 hardware VideoToolbox + TLS + RDP EGFX AVC420 E2E tests:

```text
out/build/macos-debug/bin/fern test --manifest-path example/remote-desktop/tests/rdp_e2e/project.toml
```
