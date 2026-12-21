<div align="center">
  <h1>Apollo Next</h1>
  <p><strong>Free &amp; open-source game stream host for Moonlight clients</strong></p>
  <p>An Apollo evolution built on Sunshine v2026.1221+</p>
</div>

## About

**Apollo Next** is a 100% free and open-source self-hosted game stream host for Moonlight. It combines the modern
encoding, capture, audio, and Web UI improvements of **Sunshine v2026.1221+** with Apollo's signature features:
virtual displays, per-client permissions, OTP pairing, and application lifecycle commands.

There are **no paid drivers, proprietary add-ons, license keys, or license walls**. Every input backend, virtual
display driver, and feature ships under an open-source license and works without activation.

Apollo Next is **Moonlight-first**: stock Moonlight clients (Moonlight-Qt, Moonlight Android, Moonlight iOS, and other
Moonlight-compatible clients) work out of the box. Newly paired clients default to full permissions, and permissions
can be restricted per client from the Web UI.

## Highlights

### 100% Free & Open Source
- No paid input driver, no machine licenses, and no license activation screens.
- Free open-source input backends on every supported platform:
  - **Linux**: [inputtino](https://github.com/games-on-whales/inputtino) virtual keyboard, mouse, touchscreen, pen
    tablet, and gamepads (Xbox One, DualSense, Switch Pro) through `/dev/uinput` and `/dev/uhid`.
  - **Windows**: [ViGEmBus](https://github.com/nefarius/ViGEmBus) virtual gamepads (Xbox 360 and DualShock 4), plus
    native SendInput keyboard/mouse/Unicode injection and `CreateSyntheticPointerDevice` touch/pen input.
  - **macOS**: native CoreGraphics keyboard and mouse injection; no third-party input driver required.
- Open-source **SudoVDA** virtual display driver for Windows.

### Built on Sunshine v2026.1221+
Apollo Next inherits Sunshine's 2026 encoding, capture, and audio upgrades:
- **NVENC Split Frame encoding** (`nvenc_split_encode`) for lower latency at high resolutions and frame rates.
- **Intra-Refresh SEI** support for more efficient recovery from packet loss.
- **Vulkan Video** encoding on Linux.
- **Linux capture improvements**: KMS VBlank-paced capture (`kms_vblank_capture`), PipeWire audio capture,
  XDG Desktop Portal capture, and KWin screencast capture.
- **CUDA Full Range** color handling for accurate NVENC color output.
- **`continuousAudio`** support so audio packets continue during silence.
- Modern Vue 3.5 single-page Web UI, rotating logs, `bind_address`, and the rest of Sunshine v2026.1221's improvements.

### Hardened SudoVDA Virtual Display (Windows)
- Bundled open-source **SudoVDA** virtual display driver with hardened watchdog, handle, and display-formatting logic.
- **Stable per-client display identity**: Windows remembers display layout and settings for each Moonlight client.
- Automatic resolution and refresh-rate matching for the streamed session.
- Per-application virtual displays with the `virtual-display` application option, or global
  [`headless_mode`](docs/configuration.md#headless_mode) for hosts without a monitor.
- Additional controls: [`double_refreshrate`](docs/configuration.md#double_refreshrate),
  [`isolated_virtual_display_option`](docs/configuration.md#isolated_virtual_display_option), and
  [`fallback_mode`](docs/configuration.md#fallback_mode).

### Per-Client `PERM` Permissions
Apollo's fine-grained `PERM` permission bitmask is enforced in the host HTTP API and input pipeline:
- **Actions**: `list`, `view`, `launch` (`_allow_view = view | launch`).
- **Inputs**: `input_controller`, `input_touch`, `input_pen`, `input_mouse`, `input_kbd`.
- **Operations**: `clipboard_set`, `clipboard_read`, `file_upload`, `file_dwnload`, `server_cmd`.
- Manage client permissions from the Web UI. Disabling a client or removing its view/launch permission gracefully
  terminates active sessions for that client.
- Newly paired and migrated clients start with full permissions so stock Moonlight works without 403 errors.

### OTP Pairing & Pairing Controls
- Standard Moonlight PIN pairing remains supported.
- Time-limited **OTP pairing**: generate a 4-digit code from the Web UI (valid for 180 seconds) and use it with the
  optional `otpauth` pairing flow.
- Global pairing gate via [`enable_pairing`](docs/configuration.md#enable_pairing) to reject new pairing requests while
  keeping already-paired clients connected.
- Hardened pairing state machine, certificate verification, and login rate limiting.

### Application Lifecycle & `state_cmds`
- **`state_cmds`**: run commands on pause/resume while the application stays running, with `do` and `undo` actions and
  the `APOLLO_APP_STATUS` environment variable (`RUNNING`, `PAUSED`, `TERMINATING`).
- Per-application options: `virtual-display`, `virtual-display-primary`, `terminate-on-pause`, `scale-factor`, and
  `allow-client-commands`.
- Clean pause/resume behavior and app identity handling for multi-client hosts.

## Downloads

Builds are published on **GitHub Releases** for **Windows** and **Linux**:
- Windows installer (AMD64; ARM64 experimental) with the bundled SudoVDA virtual display driver; pair it with free
  open-source ViGEmBus for virtual gamepads.
- Linux packages and app builds for common distributions.

See the [latest GitHub Releases](../../releases/latest) for downloadable artifacts and checksums. For detailed platform
setup instructions, see [Getting Started](docs/getting_started.md), [Configuration](docs/configuration.md), and
[Troubleshooting](docs/troubleshooting.md).

## Feature Compatibility

<table>
    <caption id="gamepad_emulation">Virtual Gamepad Backends</caption>
    <tr>
        <th>Platform</th>
        <th>Backend</th>
        <th>Capabilities</th>
    </tr>
    <tr>
        <td>Linux / FreeBSD</td>
        <td>inputtino (open source)</td>
        <td>Xbox One, DualSense (PS5), and Switch Pro gamepads; motion, touchpad, rumble, and LED feedback where supported</td>
    </tr>
    <tr>
        <td>Windows</td>
        <td>ViGEmBus 1.17+ (open source)</td>
        <td>Xbox 360 and DualShock 4 gamepads with rumble, touchpad, motion, and LED feedback</td>
    </tr>
    <tr>
        <td>macOS</td>
        <td>Not supported</td>
        <td>Keyboard and mouse input via CoreGraphics</td>
    </tr>
</table>

> [!NOTE]
> Keyboard and mouse input on Windows uses native SendInput injection; touch and pen input use
> `CreateSyntheticPointerDevice`. No paid driver or license is required on any platform.

<table>
    <caption id="encoding_api">Encoding API</caption>
    <tr>
        <th>Encoding API</th>
        <th>GPU Vendor</th>
        <th>Linux / FreeBSD</th>
        <th>Windows</th>
    </tr>
    <tr>
        <td>AMF</td>
        <td>AMD</td>
        <td>➖</td>
        <td>✅</td>
    </tr>
    <tr>
        <td>NVENC</td>
        <td>NVIDIA</td>
        <td>✅</td>
        <td>✅</td>
    </tr>
    <tr>
        <td>QuickSync</td>
        <td>Intel</td>
        <td>➖</td>
        <td>✅</td>
    </tr>
    <tr>
        <td>VA-API</td>
        <td>AMD / Intel</td>
        <td>✅</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>Vulkan Video</td>
        <td>AMD / Intel / NVIDIA</td>
        <td>✅</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>VideoToolbox</td>
        <td>Apple</td>
        <td>macOS only</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>Software</td>
        <td>Any</td>
        <td>✅</td>
        <td>✅</td>
    </tr>
</table>

<table>
    <caption id="screen_capture">Screen Capture</caption>
    <tr>
        <th>Capture Method</th>
        <th>Linux / FreeBSD</th>
        <th>Windows</th>
    </tr>
    <tr>
        <td>KMS/DRM (VBlank-paced)</td>
        <td>✅</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>NvFBC (X11 only)</td>
        <td>✅</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>Wayland (wlroots)</td>
        <td>✅</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>XDG Desktop Portal</td>
        <td>✅</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>KWin Screencast</td>
        <td>✅</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>X11</td>
        <td>✅</td>
        <td>➖</td>
    </tr>
    <tr>
        <td>DXGI Desktop Duplication</td>
        <td>➖</td>
        <td>✅</td>
    </tr>
    <tr>
        <td>Windows.Graphics.Capture</td>
        <td>➖</td>
        <td>✅</td>
    </tr>
</table>

**Legend:** ✅ Supported | 🟡 Partial Support | ❌ Not Yet Supported | ➖ Not Applicable

## System Requirements

<table>
    <caption id="minimum_requirements">Minimum Requirements</caption>
    <tr>
        <th>Component</th>
        <th>Requirement</th>
    </tr>
    <tr>
        <td>GPU</td>
        <td>
            AMD: VCE 1.0 or higher<br>
            Intel: VA-API compatible (Linux) or Skylake or newer with QuickSync (Windows)<br>
            NVIDIA: NVENC-enabled card
        </td>
    </tr>
    <tr>
        <td>CPU</td>
        <td>AMD Ryzen 3 / Intel Core i3 or higher</td>
    </tr>
    <tr>
        <td>RAM</td>
        <td>4 GB or more</td>
    </tr>
    <tr>
        <td>OS</td>
        <td>Windows 11+, modern Linux distributions (see release notes), macOS 15+ for client/host use</td>
    </tr>
    <tr>
        <td>Network</td>
        <td>5 GHz 802.11ac or wired Ethernet on host and client</td>
    </tr>
</table>

## Quick Start

1. Download the build for your platform from [GitHub Releases](../../releases/latest).
2. **Windows**: run the installer. It bundles the SudoVDA virtual display driver. Install free open-source
   [ViGEmBus](https://github.com/nefarius/ViGEmBus/releases/latest) (version 1.17 or newer) for virtual gamepads if it is
   not already installed. If SudoVDA is not installed by your package, run `drivers\sudovda\install.bat` as
   administrator from the installation directory.
3. **Linux**: install the package or run the app build, and add your user to the `input` group:
   ```bash
   sudo usermod -aG input $USER
   ```
   Log out and back in for the group change to take effect.
4. Start Sunshine, open the Web UI at `https://localhost:47990`, create your credentials, pair a Moonlight client,
   and configure applications and permissions.

> [!TIP]
> For pairing, use the 4-digit PIN shown by Moonlight in the Web UI, or generate a time-limited OTP from the Web UI when
> OTP pairing is enabled. See [Getting Started](docs/getting_started.md) for details.

## Documentation

- [Getting Started](docs/getting_started.md) – installation and initial setup for Windows, Linux, and macOS.
- [Configuration](docs/configuration.md) – every configuration option, including pairing, virtual displays, audio/video,
  and networking.
- [Troubleshooting](docs/troubleshooting.md) – input, virtual display, capture, audio, and performance troubleshooting.
- [Performance Tuning](docs/performance_tuning.md) – encoder and network tuning guidance.

## Credits & License

Apollo Next builds on the work of **Sunshine** (LizardByte / SunshineStream), **Apollo** (ClassicOldSong), **inputtino**,
**ViGEmBus**, and **SudoVDA**. Thank you to all upstream contributors.

Licensed under the **GNU General Public License v3.0**. See [LICENSE](LICENSE) for details.
