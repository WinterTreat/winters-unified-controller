#!/usr/bin/env python3
"""
Winter's Unified Controller
---------------------------
Keeps ONE virtual controller (uinput) called "Winter's Unified Controller", with a fixed
Xbox 360-style profile, always active while the program is running, whether or
not a physical controller is connected.

When a controller listed in controllers.json is connected, its controls are
translated to the virtual profile according to its "mapping", normalizing the
ranges of the analog axes, and the physical controller gets locked.

"mapping" format: {"physical_code": "virtual_code"}
  - button -> button
  - axis   -> axis    (normalized from the physical range to the virtual one)
  - button -> axis    (digital to analog trigger: pressed = maximum)
  - axis   -> button  (analog to digital trigger: pressed from 50 % onwards)
  - "invert_axes": list of physical axes to invert.
Anything that is not in the mapping is discarded.

Keyboard shortcuts ("shortcuts" in the JSON):
  - Each shortcut is {"combo": "LT + DPAD_UP", "keys": "META + C"}.
  - The combo is evaluated on what the VIRTUAL controller does (that is, with
    the mapping already applied) and accepts any number of controls at once.
    Triggers and sticks count as pressed once they go past "analog_threshold"
    (0.5 = half of the travel).
  - Inputs keep reaching the game; shortcuts do not block them.
  - By default a shortcut presses and releases the keys once ("tap") when the
    combo is completed. With "hold": true the keys are held for as long as the
    combo lasts. "enabled": false disables a shortcut without deleting it.
  - If one combo contains another (LT+UP and LT+UP+A) and both are completed at
    the same time, only the bigger one fires.
  - The keys are emitted through a second uinput device, a virtual keyboard
    ("Winter's Unified Controller Keyboard"), which is only created if there are active
    shortcuts.

Locking the physical controller:
  - grab():        locks the evdev (and joydev) interface for everybody else.
  - hide_physical: (needs root) removes all permissions from the physical
                   controller's /dev/input/eventX, /dev/input/jsX and
                   /dev/hidrawX, so that SDL/Steam cannot see or read it
                   directly. They are restored on exit.

To see the codes of a physical controller: sudo evtest /dev/input/eventXX

Usage:
    sudo pacman -S python-evdev
    sudo modprobe uinput
    sudo python winters-unified-controller.py [path/to/controllers.json]

The GUI runs this script as the systemd service winters-unified-controller.service
(it stops with SIGTERM, which restores permissions and closes the virtual controller).

  --exit-on-stdin-close  (optional) exit cleanly when stdin is closed. Not used by the
                         service: under systemd stdin is /dev/null, so never add it there.
"""

import argparse
import asyncio
import json
import os
import signal
import sys
from pathlib import Path

import evdev
from evdev import AbsInfo, InputDevice, UInput, ecodes as e

parser = argparse.ArgumentParser(description="Winter's Unified Controller: one virtual controller for many physical ones.")
parser.add_argument("config", nargs="?", type=Path, default=Path(__file__).with_name("controllers.json"),
                    help="path to controllers.json (default: next to this script)")
parser.add_argument("--exit-on-stdin-close", action="store_true",
                    help="exit cleanly when stdin is closed")
ARGS = parser.parse_args()
CONFIG_PATH = ARGS.config

# Fixed profile of the virtual controller (Xbox 360 layout)
PROFILE_BUTTONS = [
    "BTN_SOUTH", "BTN_EAST", "BTN_NORTH", "BTN_WEST",
    "BTN_TL", "BTN_TR", "BTN_SELECT", "BTN_START", "BTN_MODE",
    "BTN_THUMBL", "BTN_THUMBR",
]
PROFILE_AXES = {
    # name: (min, max, fuzz, flat)
    "ABS_X": (-32768, 32767, 16, 128),
    "ABS_Y": (-32768, 32767, 16, 128),
    "ABS_RX": (-32768, 32767, 16, 128),
    "ABS_RY": (-32768, 32767, 16, 128),
    "ABS_Z": (0, 255, 0, 0),      # left trigger
    "ABS_RZ": (0, 255, 0, 0),     # right trigger
    "ABS_HAT0X": (-1, 1, 0, 0),   # d-pad
    "ABS_HAT0Y": (-1, 1, 0, 0),
}

# Simple names for the virtual controller's controls, to use in combos.
# ("key", code) or ("abs", code, direction): direction +1 / -1 = side of the axis.
CONTROL_ALIASES = {
    "LT": ("abs", "ABS_Z", 1), "RT": ("abs", "ABS_RZ", 1),
    "LB": ("key", "BTN_TL"), "RB": ("key", "BTN_TR"),
    "L3": ("key", "BTN_THUMBL"), "R3": ("key", "BTN_THUMBR"),
    "START": ("key", "BTN_START"), "SELECT": ("key", "BTN_SELECT"), "GUIDE": ("key", "BTN_MODE"),
    "SOUTH": ("key", "BTN_SOUTH"), "EAST": ("key", "BTN_EAST"),
    "NORTH": ("key", "BTN_NORTH"), "WEST": ("key", "BTN_WEST"),
    "DPAD_UP": ("abs", "ABS_HAT0Y", -1), "DPAD_DOWN": ("abs", "ABS_HAT0Y", 1),
    "DPAD_LEFT": ("abs", "ABS_HAT0X", -1), "DPAD_RIGHT": ("abs", "ABS_HAT0X", 1),
    "LS_UP": ("abs", "ABS_Y", -1), "LS_DOWN": ("abs", "ABS_Y", 1),
    "LS_LEFT": ("abs", "ABS_X", -1), "LS_RIGHT": ("abs", "ABS_X", 1),
    "RS_UP": ("abs", "ABS_RY", -1), "RS_DOWN": ("abs", "ABS_RY", 1),
    "RS_LEFT": ("abs", "ABS_RX", -1), "RS_RIGHT": ("abs", "ABS_RX", 1),
}

# Key aliases. Any other name is looked up as KEY_<NAME> (C -> KEY_C,
# F5 -> KEY_F5, TAB -> KEY_TAB...) or can be written in full (KEY_LEFTMETA).
KEY_ALIASES = {
    "META": "KEY_LEFTMETA", "SUPER": "KEY_LEFTMETA", "WIN": "KEY_LEFTMETA",
    "CTRL": "KEY_LEFTCTRL", "CONTROL": "KEY_LEFTCTRL",
    "ALT": "KEY_LEFTALT", "SHIFT": "KEY_LEFTSHIFT",
    "ENTER": "KEY_ENTER", "RETURN": "KEY_ENTER",
    "ESC": "KEY_ESC", "DEL": "KEY_DELETE",
}


def log(msg):
    print(msg, flush=True)


def resolve(name):
    """'BTN_SOUTH' -> (EV_KEY, code); 'ABS_X' -> (EV_ABS, code)."""
    value = getattr(e, name, None)
    if not isinstance(value, int):
        raise ValueError(f"unknown code: {name}")
    if name.startswith("ABS_"):
        return e.EV_ABS, value
    if name.startswith(("BTN_", "KEY_")):
        return e.EV_KEY, value
    raise ValueError(f"only ABS_*, BTN_* and KEY_* codes are supported: {name}")


VIRTUAL_CODES = {resolve(n) for n in PROFILE_BUTTONS} | {resolve(n) for n in PROFILE_AXES}


# ------------------------------------------------- hiding the physical device

def physical_nodes(event_path):
    """event, js and hidraw nodes of the physical controller (via sysfs)."""
    name = os.path.basename(event_path)
    base = Path("/sys/class/input") / name / "device"      # .../inputN
    nodes = [event_path]
    for js in base.glob("js*"):
        nodes.append(f"/dev/input/{js.name}")
    for hr in (base / "device").glob("hidraw/hidraw*"):    # .../<hid device>/hidraw
        nodes.append(f"/dev/{hr.name}")
    return nodes


def hide_nodes(nodes):
    """chmod 000 the nodes. Returns {node: original_mode}."""
    if os.geteuid() != 0:
        log("[!] hide_physical needs root (sudo). Only grab() of the evdev device will be done.")
        return {}
    saved = {}
    for node in nodes:
        try:
            saved[node] = os.stat(node).st_mode & 0o7777
            os.chmod(node, 0)
        except OSError:
            pass
    if saved:
        log(f"    hidden: {', '.join(saved)}")
    return saved


def restore_nodes(saved):
    for node, mode in saved.items():
        try:
            os.chmod(node, mode)
        except OSError:
            pass  # the node no longer exists (controller unplugged)


# ---------------------------------------------------------------- shortcuts

def split_plus(text):
    return [p.strip().upper() for p in str(text).split("+") if p.strip()]


def parse_control(name):
    if name in CONTROL_ALIASES:
        raw = CONTROL_ALIASES[name]
    elif name in PROFILE_BUTTONS:
        raw = ("key", name)
    else:
        raise ValueError(f"unknown control in a combo: '{name}' (see _shortcuts_help)")
    if raw[0] == "key":
        return ("key", resolve(raw[1])[1])
    return ("abs", resolve(raw[1])[1], raw[2])


def parse_key(name):
    full = KEY_ALIASES.get(name) or (name if name.startswith("KEY_") else "KEY_" + name)
    value = getattr(e, full, None)
    if not isinstance(value, int):
        raise ValueError(f"unknown key: '{name}' (looked up {full})")
    return value


class Shortcut:
    """A shortcut from the JSON, already validated."""

    def __init__(self, d):
        combo = split_plus(d["combo"])
        keys = split_plus(d["keys"])
        if not combo or not keys:
            raise ValueError(f"incomplete shortcut: {d}")
        self.controls = frozenset(parse_control(n) for n in combo)
        self.keys = [parse_key(n) for n in keys]
        self.hold = bool(d.get("hold", False))
        self.label = f"{' + '.join(combo)} -> {' + '.join(keys)}"


class KeyOutput:
    """Virtual keyboard used to emit the shortcuts' keys."""

    def __init__(self, cfg, extra_codes):
        codes = sorted(set(range(1, 249)) | set(extra_codes))   # a full "normal" keyboard
        self.ui = UInput(
            events={e.EV_KEY: codes},
            name=cfg.get("keyboard_name", cfg["virtual_name"] + " Keyboard"),
            vendor=int(str(cfg.get("virtual_vendor", "0x1209")), 0),
            product=int(str(cfg.get("virtual_product", "0x0001")), 0) + 1,
            version=1,
            bustype=e.BUS_USB,
        )
        self.down = set()
        self.tap_s = cfg.get("tap_ms", 30) / 1000

    def press(self, codes):
        if self.ui is None:
            return
        for c in codes:
            self.ui.write(e.EV_KEY, c, 1)
            self.down.add(c)
        self.ui.syn()

    def release(self, codes):
        if self.ui is None:
            return
        for c in reversed(codes):
            if c in self.down:
                self.ui.write(e.EV_KEY, c, 0)
                self.down.discard(c)
        self.ui.syn()

    def tap(self, codes):
        self.press(codes)
        asyncio.get_running_loop().call_later(self.tap_s, self.release, codes)

    def close(self):
        if self.ui is not None:
            self.release(list(self.down))
            self.ui.close()
            self.ui = None


class ShortcutEngine:
    """Watches the virtual controller's state and fires the shortcuts."""

    def __init__(self, shortcuts, ranges, cfg):
        self.shortcuts = shortcuts
        self.ranges = ranges   # axis code -> (min, max) of the virtual controller
        self.threshold = cfg.get("analog_threshold", 0.5)
        self.specs = set().union(*(s.controls for s in shortcuts))
        self.out = KeyOutput(cfg, {c for s in shortcuts for c in s.keys})
        self.keys = {}
        self.axes = {}
        self.on = set()   # indexes of the shortcuts whose combo is complete right now

    def update(self, etype, code, value):
        if etype == e.EV_KEY:
            self.keys[code] = value
        elif etype == e.EV_ABS:
            self.axes[code] = value

    def _active(self, spec):
        if spec[0] == "key":
            return self.keys.get(spec[1], 0) == 1
        _, code, direction = spec
        value = self.axes.get(code, 0)
        mn, mx = self.ranges[code]
        if direction > 0:
            return mx > 0 and value / mx >= self.threshold
        return mn < 0 and value / mn >= self.threshold

    def evaluate(self):
        """Called after every SYN_REPORT of the virtual controller."""
        active = {sp for sp in self.specs if self._active(sp)}
        now = {i for i, s in enumerate(self.shortcuts) if s.controls <= active}
        rising = now - self.on
        for i in rising:
            s = self.shortcuts[i]
            # If a bigger combo containing this one was completed at the same time, the bigger one wins.
            if any(s.controls < self.shortcuts[j].controls for j in rising):
                continue
            log(f"[shortcut] {s.label}")
            if s.hold:
                self.out.press(s.keys)
            else:
                self.out.tap(s.keys)
        for i in self.on - now:
            if self.shortcuts[i].hold:
                self.out.release(self.shortcuts[i].keys)
        self.on = now

    def close(self):
        self.out.close()


# ------------------------------------------------------ virtual controller

class VirtualPad:
    """Single, persistent virtual controller with a fixed profile."""

    def __init__(self, cfg, shortcuts):
        caps = {
            e.EV_KEY: [resolve(n)[1] for n in PROFILE_BUTTONS],
            e.EV_ABS: [
                (resolve(n)[1], AbsInfo(0, mn, mx, fz, fl, 0))
                for n, (mn, mx, fz, fl) in PROFILE_AXES.items()
            ],
        }
        self.keys = set(caps[e.EV_KEY])
        self.abs = {resolve(n)[1]: (mn, mx) for n, (mn, mx, _, _) in PROFILE_AXES.items()}
        self.ui = UInput(
            events=caps,
            name=cfg["virtual_name"],
            vendor=int(str(cfg.get("virtual_vendor", "0x1209")), 0),
            product=int(str(cfg.get("virtual_product", "0x0001")), 0),
            version=1,
            bustype=e.BUS_USB,
        )
        self.engine = ShortcutEngine(shortcuts, self.abs, cfg) if shortcuts else None

    def write(self, etype, code, value):
        self.ui.write(etype, code, value)
        if self.engine:
            self.engine.update(etype, code, value)

    def syn(self):
        self.ui.syn()
        if self.engine:
            self.engine.evaluate()

    def reset(self):
        """Puts the virtual controller at rest: buttons released and axes at 0 (this
        also releases the keys of "hold" shortcuts)."""
        try:
            for code in self.keys:
                self.write(e.EV_KEY, code, 0)
            for code in self.abs:
                self.write(e.EV_ABS, code, 0)
            self.syn()
        except OSError:
            pass

    def close(self):
        if self.engine:
            self.engine.close()
        self.ui.close()


# ------------------------------------------------------------------ mapping

class DeviceSpec:
    """Mapping of a physical controller as it is in the JSON (validated)."""

    def __init__(self, d):
        self.name = d["name"]
        self.table = {}   # (type, physical code) -> (type, virtual code)
        self.names = {}   # (type, physical code) -> original name (for logs)
        for src_name, dst_name in d.get("mapping", {}).items():
            src, dst = resolve(src_name), resolve(dst_name)
            if dst not in VIRTUAL_CODES:
                raise ValueError(f"{self.name}: '{dst_name}' does not exist in the virtual controller profile")
            self.table[src] = dst
            self.names[src] = src_name
        if not self.table:
            raise ValueError(f"{self.name}: 'mapping' is empty or missing")
        self.invert = {resolve(n) for n in d.get("invert_axes", [])}


class Mapper:
    """Translates the events of one specific physical controller to the virtual one."""

    def __init__(self, dev, spec, virt):
        self.virt = virt
        self.invert = spec.invert
        caps = dev.capabilities()
        self.src_abs = {c: info for c, info in caps.get(e.EV_ABS, [])}
        src_keys = set(caps.get(e.EV_KEY, []))

        self.table = {}
        missing = []
        for src, dst in spec.table.items():
            present = src[1] in (self.src_abs if src[0] == e.EV_ABS else src_keys)
            if present:
                self.table[src] = dst
            else:
                missing.append(spec.names[src])
        if missing:
            log(f"[i] {dev.name} does not have: {', '.join(missing)} (ignored)")
        self.pressed = {}   # axis->button state, to send only changes

    def translate(self, ev):
        """Returns [(type, code, value)] for the virtual controller."""
        dst = self.table.get((ev.type, ev.code))
        if dst is None:
            return ()
        dtype, dcode = dst

        if ev.type == e.EV_KEY:
            if dtype == e.EV_KEY:                              # button -> button
                return ((dtype, dcode, 1 if ev.value else 0),)
            dmin, dmax = self.virt.abs[dcode]                  # button -> axis
            return ((dtype, dcode, dmax if ev.value else dmin),)

        src = self.src_abs[ev.code]
        if src.max == src.min:
            return ()
        if dtype == e.EV_KEY:                                  # axis -> button
            pressed = int(ev.value >= src.min + (src.max - src.min) / 2)
            if self.pressed.get(ev.code) == pressed:
                return ()
            self.pressed[ev.code] = pressed
            return ((dtype, dcode, pressed),)

        dmin, dmax = self.virt.abs[dcode]                      # axis -> axis (normalized)
        ratio = (ev.value - src.min) / (src.max - src.min)
        if (ev.type, ev.code) in self.invert:
            ratio = 1.0 - ratio
        return ((dtype, dcode, round(dmin + ratio * (dmax - dmin))),)


def supports(dev, spec):
    """Does this node have at least one control of the mapping? (discards
    auxiliary nodes with the same name)."""
    caps = dev.capabilities()
    keys = set(caps.get(e.EV_KEY, []))
    axes = {c for c, _ in caps.get(e.EV_ABS, [])}
    return any(c in (keys if t == e.EV_KEY else axes) for t, c in spec.table)


# ------------------------------------------------------------------ runtime

async def run_device(path, spec, cfg, virt, active):
    dev = None
    hidden = {}
    try:
        dev = InputDevice(path)
        mapper = Mapper(dev, spec, virt)

        if cfg.get("grab_physical", True):
            dev.grab()   # lock the physical controller's evdev/joydev for everybody else

        log(f"[+] {dev.name} ({path}) -> {cfg['virtual_name']}")

        if cfg.get("hide_physical", True):
            hidden = hide_nodes(physical_nodes(path))

        async for ev in dev.async_read_loop():
            if ev.type == e.EV_SYN:
                if ev.code == e.SYN_REPORT:
                    virt.syn()
            else:
                for t, c, v in mapper.translate(ev):
                    virt.write(t, c, v)
    except OSError:
        pass  # controller unplugged
    except asyncio.CancelledError:
        raise
    except Exception as exc:
        log(f"[!] Error with {path}: {exc}")
    finally:
        restore_nodes(hidden)
        if dev is not None:
            try:
                dev.ungrab()
            except OSError:
                pass
            dev.close()
        active.pop(path, None)
        if not active:
            virt.reset()   # last physical one gone: virtual controller at rest (it stays active)
        log(f"[-] Disconnected: {path}")


def watch_stdin(loop, stop):
    """Sets `stop` when stdin reaches EOF (the GUI closed it, or the GUI died)."""
    fd = sys.stdin.fileno()

    def on_readable():
        try:
            data = os.read(fd, 4096)
        except OSError:
            data = b""
        if not data:
            loop.remove_reader(fd)
            log("[*] stdin closed, stopping.")
            stop.set()

    loop.add_reader(fd, on_readable)


async def scan_loop(cfg, specs, shortcuts):
    virt = VirtualPad(cfg, shortcuts)
    log(f"[*] '{cfg['virtual_name']}' created ({len(shortcuts)} active shortcuts).")

    active = {}      # path -> task of the controller in use
    ignored = set()  # paths already inspected that we are not interested in

    loop = asyncio.get_running_loop()
    stop = asyncio.Event()
    for sig in (signal.SIGINT, signal.SIGTERM):
        loop.add_signal_handler(sig, stop.set)

    if ARGS.exit_on_stdin_close:
        watch_stdin(loop, stop)

    while not stop.is_set():
        current = set(evdev.list_devices())
        ignored &= current   # forget the ones that disappeared (numbers get reused)

        # Only new devices are opened.
        for path in sorted(current - ignored - set(active)):
            try:
                dev = InputDevice(path)
            except PermissionError:
                ignored.add(path)
                continue
            except OSError:
                continue   # it disappeared in the meantime; retry later
            spec = specs.get(dev.name.casefold())
            usable = spec is not None and dev.name != cfg["virtual_name"] and supports(dev, spec)
            dev.close()
            if usable:
                active[path] = asyncio.create_task(run_device(path, spec, cfg, virt, active))
            else:
                ignored.add(path)

        try:
            await asyncio.wait_for(stop.wait(), timeout=cfg.get("scan_interval", 1.0))
        except asyncio.TimeoutError:
            pass

    # Clean exit: cancel the tasks so that they restore the permissions
    log("Exiting and restoring permissions...")
    tasks = list(active.values())
    for t in tasks:
        t.cancel()
    await asyncio.gather(*tasks, return_exceptions=True)
    virt.close()


def main():
    cfg = json.loads(CONFIG_PATH.read_text())
    log(f"Config: {CONFIG_PATH}")
    try:
        specs = {
            d["name"].casefold(): DeviceSpec(d)
            for d in cfg["devices"]
            if d.get("enabled", True)
        }
        shortcuts = [Shortcut(d) for d in cfg.get("shortcuts", []) if d.get("enabled", True)]
    except (ValueError, KeyError) as exc:
        log(f"[!] Error in {CONFIG_PATH.name}: {exc}")
        sys.exit(1)

    try:
        asyncio.run(scan_loop(cfg, specs, shortcuts))
    except PermissionError:
        log("No permission for /dev/uinput or /dev/input/*. Run with sudo.")
        sys.exit(1)


if __name__ == "__main__":
    main()
