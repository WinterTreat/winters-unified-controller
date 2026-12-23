# Winter's Unified Controller

Merge several game controllers into **one virtual controller**.

Winter's Unified Controller creates a single virtual gamepad (SInput, with gyro and accelerometer) on Linux and translates the input of your physical controllers into it. Games and Steam only see one stable controller, no matter which physical device you are actually using.

<!--
  IMAGE: main screenshot (hero).
  Suggested: the main window with one or two controllers in the list and the service running.
  Save it as docs/images/main-window.png
-->
![Main window](docs/images/main-window.png)

## What it does

- **One virtual controller, always there.** A virtual gamepad called "Winter's Unified Controller" (name configurable) stays active while the service runs, whether or not a physical controller is connected.
- **Custom mapping per controller.** Map any button, stick, trigger or D-pad of a physical controller to the virtual one. Analog ranges are normalized, and you can convert between digital and analog (e.g. a button to a trigger, or a trigger to a button).
- **Capture by pressing.** You don't type codes: click a field in the editor and press the control on your controller.
- **Keyboard shortcuts from the controller.** Trigger key combinations (e.g. `META + W`) by pressing controller combos (e.g. `LT + RT + START`). Inputs keep reaching the game, shortcuts don't block them. Shortcuts can be a single tap or held while the combo lasts.
- **Hides the physical controller.** While a controller is in use, it is locked and hidden from other apps so games don't see duplicates (restored when the service stops).
- **Qt6 desktop app.** Manage controllers, shortcuts, the service and its logs from a GUI. Light and dark themes, customizable background and accent color, and available in English and Spanish.

<!--
  IMAGE: controller editor (mapping screen).
  Save it as docs/images/editor.png
-->
![Controller editor](docs/images/editor.png)

## Pause for applications

In **Settings → Pause for applications**, type executable names separated by commas (e.g. `retroarch, eldenring.exe`). While any of them is running, the virtual controller is removed and the physical ones are released; everything comes back when they close. The service still shows as running. Restart it after changing the list.

## Motion support

The virtual controller speaks [SInput](https://docs.handheldlegend.com/s/sinput), so it keeps your custom name and forwards the gyro and accelerometer of the physical controller (if its kernel driver exposes them).

- Native motion and the SInput button mapping need an app that uses **SDL 3.4 or newer**.
- For apps that don't, set `"virtual_type": "xbox"` in `controllers.json` to get the previous Xbox-style controller (no motion).
- After updating, run `./install.sh` again (it adds a udev rule and loads `uhid`), then restart the service.

## Requirements

- Linux with **systemd**
- **Arch Linux or a derivative** (CachyOS, EndeavourOS, Manjaro...) for the automatic installer. On other distributions you can build it manually, see [Other distributions](#other-distributions).
- Kernel `uinput` and `uhid` modules (the service loads them for you)

Dependencies (installed automatically by `install.sh` with `pacman`):

```
base-devel cmake pkgconf qt6-base qt6-svg qt6-tools qt6-translations qt6-wayland
sdl3 kwindowsystem python python-evdev polkit wayland wayland-protocols
```

With a translucent background, KDE Plasma (with its **Blur** desktop effect on) blurs what is behind the cards and buttons. Elsewhere they become more solid instead.

## Installation

Run the installer as your **normal user** (not root); it asks for `sudo` when needed.

```bash
git clone https://github.com/WinterTreat/winters-unified-controller.git
cd winters-unified-controller
./install.sh
```

The installer installs missing dependencies, builds the GUI, copies the files and sets up and enables the systemd service.

Options:

| Option | Effect |
| --- | --- |
| `--no-deps` | Don't install missing packages with `pacman` |
| `--no-enable` | Don't enable the service at boot |

Once it finishes, open **Winter's Unified Controller** from your application menu (or run `winters-unified-controller-gui`).

<details>
<summary>What gets installed and where</summary>

| Path | What |
| --- | --- |
| `/usr/local/bin/winters-unified-controller-gui` | The GUI |
| `/usr/local/lib/winters-unified-controller/winters-unified-controller.py` | The script that runs as root (only root can modify it) |
| `/usr/local/lib/winters-unified-controller/passwordless.sh` | Helper that sets up password-free start/stop on first use |
| `/etc/systemd/system/winters-unified-controller.service` | The systemd service |
| `/usr/local/share/applications/` and `/usr/local/share/icons/` | Menu entry and icon |
| `~/.config/winters-unified-controller/` | Your `controllers.json` and `settings.json` (never overwritten) |

</details>

### Log access

To read the service logs from the app, your user must belong to `wheel`, `adm` or `systemd-journal`. If it doesn't, the installer warns you; fix it with:

```bash
sudo usermod -aG systemd-journal $USER
```

then log out and back in.

## Usage

1. Open the app and press **+** to add a controller.
2. Pick your connected controller from the list (or type its exact name).
3. Map the controls: click a field and press the matching control on your controller; the next field then starts listening by itself (and the list scrolls along), so you can go through them all in one pass. Press nothing for a few seconds to stop. **Standard mapping** fills everything 1 to 1 in one click.
4. Press **Save**.
5. Press **Start service**. The first time, you'll be asked for your password once; after that, start/stop/restart works without one.
6. Optional: open **Keyboard shortcuts** to create combos that press keys on your keyboard.

> Changes are saved instantly, but you need to **restart the service** to apply them.

<!--
  IMAGE: shortcuts screen.
  Save it as docs/images/shortcuts.png
-->
![Keyboard shortcuts](docs/images/shortcuts.png)

<!--
  IMAGE (optional): settings screen (theme, accent color, language), or the logs window.
  Save them as docs/images/settings.png and docs/images/logs.png
-->
![Settings](docs/images/settings.png)

### Diagnostics

List the controllers detected by SDL3 and all input devices:

```bash
winters-unified-controller-gui --list-devices
```

## Uninstall

```bash
./uninstall.sh        # add -y to skip the confirmation
```

This stops and removes the service, the app and the polkit rule. Your configuration in `~/.config/winters-unified-controller` is **kept**; delete it manually if you want:

```bash
rm -rf ~/.config/winters-unified-controller
```

## Other distributions

The installer only supports `pacman`. On other distros, install the equivalent packages (Qt6 base/svg/tools/wayland, SDL3, CMake, Python 3 with `evdev`, polkit), then run `./install.sh --no-deps`. It builds with CMake and needs Qt ≥ 6.4.

## Project structure

```
winters-unified-controller.py   the background service: reads the physical controllers, creates the virtual one
src/                            the Qt interface
  app/        entry point and main window (switches between screens)
  pages/      the screens: controller editor, settings, keyboard shortcuts
  dialogs/    secondary windows: about, logs
  widgets/    reusable controls: capture field, device card, toggles, icons...
  theme/      colors, opacity, style sheet and sizes
  input/      controller detection and input capture
  core/       configuration files, settings, languages and service control
resources/     icons
translations/  one .ts file per language
packaging/     desktop entry, udev rule and permissions
```

The interface and the service do not call each other: the interface writes `controllers.json`, and controls the service through systemd.

## Translations

The interface is written in English; other languages live in `translations/`. See [translations/README.md](translations/README.md) to add one.

Available now: English, Español.

## Contributing

Issues and pull requests are welcome.

## License

<!-- TODO: add a LICENSE file to the repository and name the license here. -->
