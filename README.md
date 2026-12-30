<h1 align="center">Winter's Unified Controller</h1>

<div align="center">

<p>
  <img src="resources/winters-unified-controller-gui.svg" alt="Winter's Unified Controller logo" width="128">
</p>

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
- **Lives in the tray** on KDE Plasma, if you want: choose whether closing the window keeps the capture going.
- **Remembers the capture:** if it was on when the app closed, it starts again on the next launch.
- **Make it yours:** light or dark, accent color and background.

## Requirements

- Linux with **polkit** and a polkit agent (Plasma has one)
- The `uinput` kernel module (loaded for you when the capture starts)
- To build: CMake, a C++17 compiler, Qt ≥ 6.4 (base, svg, tools), SDL3 and libevdev

```
base-devel cmake pkgconf qt6-base qt6-svg qt6-tools qt6-translations qt6-wayland
sdl3 libevdev kwindowsystem polkit wayland wayland-protocols
```

## Build and run

The build produces a single executable. It works on its own, with no installation:

```bash
git clone https://github.com/WinterTreat/winters-unified-controller.git
cd winters-unified-controller
cmake -S . -B build && cmake --build build -j
./build/winters-unified-controller-gui
```

On Arch and derivatives, `./install.sh` (as your **normal user**) also installs the dependencies and adds the menu entry.

## How it works

- **The app holds the capture.** Press play to start it. It does not start with the system.
- **Tray icon (KDE Plasma only for now).** Open, Play / Pause and Close. Close stops the capture and restores your
  controllers. It can be turned off in Settings.
- **Closing the window.** With "Keep running in the background" (on by default on KDE Plasma, off elsewhere) the app
  stays running: open it again to show the window. With it off, the app quits and the capture stops.
- **One instance.** Opening the app again shows the window you already have.
- **Root only where needed.** The capture runs as root (`--daemon`, through `pkexec`); the window never does. The
  first start asks for your password, copies the program to `/usr/local/lib/winters-unified-controller/` and lets
  your user start that copy without a password. It asks again after you update the program.
- **If the app crashes**, the capture notices, restores the controllers and exits.

Note that the password-free rule lets any program running as your user start the capture with a configuration of its
choice. The daemon only takes game controllers and reads that file with your user's permissions.

<details>
<summary>What gets installed and where</summary>

| Path | What |
| --- | --- |
| `/usr/local/lib/winters-unified-controller/` | The copy that runs as root (only root can modify it) |
| `/etc/polkit-1/rules.d/49-winters-unified-controller.rules` | Password-free start of that copy, for your user |
| `/usr/local/bin/winters-unified-controller-gui` | The app (`install.sh` only) |
| `/usr/local/share/applications/` and `/usr/local/share/icons/` | Menu entry and icon (`install.sh` only) |
| `~/.config/winters-unified-controller/` | Your `controllers.json` and `settings.json` |

</details>

## Uninstall

```bash
./uninstall.sh        # add -y to skip the confirmation
```

Your settings in `~/.config/winters-unified-controller` **stay put**. Want them gone too?

```bash
rm -rf ~/.config/winters-unified-controller
```
