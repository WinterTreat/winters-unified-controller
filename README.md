<h1 align="center">Winter's Unified Controller</h1>

<div align="center">

<img src="resources/winters-unified-controller-gui.svg" alt="Winter's Unified Controller logo" width="128">
<br>

**All your controllers, one virtual gamepad.**

</div>

Got more than one controller? This app turns them into a single virtual one on Linux. Your games and Steam always see the same controller, no matter which one you pick up.

![Main window](docs/images/main-window.png)

## What it can do

- **One virtual controller** that stays there, even with nothing plugged in.
- **Custom mapping** for each controller, filled in automatically.
- **Press to assign:** just hit the button you want, no codes to type.
- **Keyboard shortcuts** triggered by controller combos.
- **No duplicates:** your real controller is hidden while in use.
- **Test screen** to check that everything responds.
- **Auto-pause** while the apps you choose are running.
- **Make it yours:** light or dark, accent color and background.

## Requirements

- Linux with **systemd**
- **Arch Linux or a derivative** (CachyOS, EndeavourOS, Manjaro...) if you want the automatic installer. On another distro? See [Other distributions](#other-distributions).
- The `uinput` kernel module (the service loads it for you)

Dependencies (don't worry, `install.sh` grabs them for you with `pacman`):

```
base-devel cmake pkgconf qt6-base qt6-svg qt6-tools qt6-translations qt6-wayland
sdl3 kwindowsystem python python-evdev polkit wayland wayland-protocols
```

With a translucent background, KDE Plasma (with its **Blur** desktop effect on) blurs what is behind the cards and buttons. Elsewhere they become more solid instead.

## Installation

Run this as your **normal user** (not root). It'll ask for `sudo` when it needs it.

```bash
git clone https://github.com/WinterTreat/winters-unified-controller.git
cd winters-unified-controller
./install.sh
```

The installer installs missing dependencies, builds the GUI, copies the files and sets up and enables the systemd service.

When it's done, open **Winter's Unified Controller** from your app menu (or run `winters-unified-controller-gui`).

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

## Uninstall

```bash
./uninstall.sh        # add -y to skip the confirmation
```

This removes the service, the app and the polkit rule. Your settings in `~/.config/winters-unified-controller` **stay put**. Want them gone too?

```bash
rm -rf ~/.config/winters-unified-controller
```

## Other distributions

The installer can only fetch packages with `pacman`. On other distros, install the equivalent packages yourself (Qt6 base/svg/tools/wayland, SDL3, CMake, Python 3 with `evdev`, polkit), then run `./install.sh`. It builds with CMake and needs Qt ≥ 6.4.

## Contributing

Issues and pull requests are welcome!
