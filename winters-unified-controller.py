#!/usr/bin/env python3
"""
Winter's Unified Controller
---------------------------
Keeps ONE virtual controller called "Winter's Unified Controller", with a fixed
Xbox 360-style set of controls, always active while the program is running, whether or
not a physical controller is connected.

When a controller listed in controllers.json is connected, its controls are
translated to the virtual profile according to its "mapping", normalizing the
ranges of the analog axes, and the physical controller gets locked.

The virtual controller is a uinput gamepad named "virtual_name", laid out like an Xbox one.
Button names in the JSON are positions: BTN_NORTH is the top face button, BTN_WEST the left one.

"mapping" format: {"physical_code": "virtual_code"}
  - button -> button
  - axis   -> axis    (normalized from the physical range to the virtual one)
  - button -> axis    (digital to analog trigger: pressed = maximum)
  - axis   -> button  (analog to digital trigger: pressed from 50 % onwards)
  - "invert_axes": list of physical axes to invert. A button mapped to a d-pad axis
                   presses right / down, or left / up if it is listed here.
Anything that is not in the mapping is discarded.

Changes to controllers.json are applied while the program runs, without restarting it:
  - A controller's mapping or enabled state (and "grab_physical" / "hide_physical"):
    the affected physical controllers are released and taken again.
  - Shortcuts, "analog_threshold", "tap_ms" and "pause_apps": applied without touching
    the controllers.
  - "virtual_name", "virtual_vendor" and "virtual_product": the virtual controller is removed and created
    again, so games see it disconnect and reconnect.
An invalid file is reported in the log and the previous settings stay in effect.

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

Pausing for applications ("pause_apps" in the JSON):
  - A list of executable names, e.g. ["retroarch", "eldenring.exe"] (case does not matter).
  - While any of them is running, the virtual controller and keyboard are removed and
    the physical controllers are released. Everything comes back when they all close.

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
import re
import signal
import stat
import sys
import time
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

    def _complete(self):
        """Indexes of the shortcuts whose combo is complete."""
        active = {sp for sp in self.specs if self._active(sp)}
        return {i for i, s in enumerate(self.shortcuts) if s.controls <= active}

    def prime(self, state):
        """Takes over the controller's current state: combos already held do not fire."""
        for (etype, code), value in state.items():
            self.update(etype, code, value)
        self.on = self._complete()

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
        now = self._complete()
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

# Programs reading a gamepad expect the Xbox driver's codes, where the left button (X) is BTN_X and the top
# one (Y) is BTN_Y. BTN_X has the same number as BTN_NORTH (and BTN_Y as BTN_WEST), so those two are swapped
# on the way out. Everywhere else in this script the names mean positions.
OUTPUT_CODES = {e.BTN_NORTH: e.BTN_WEST, e.BTN_WEST: e.BTN_NORTH}


def set_shortcuts(pad, shortcuts, cfg):
    """Replaces the shortcuts of a virtual controller without recreating it."""
    if pad.engine:
        pad.engine.close()      # releases any key it was holding
        pad.engine = None
    if shortcuts:
        engine = ShortcutEngine(shortcuts, pad.abs, cfg)
        engine.prime(pad.state)
        pad.engine = engine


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
        self.state = {}
        self.engine = ShortcutEngine(shortcuts, self.abs, cfg) if shortcuts else None

    def write(self, etype, code, value):
        self.state[(etype, code)] = value
        self.ui.write(etype, OUTPUT_CODES.get(code, code) if etype == e.EV_KEY else code, value)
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
        self.hat_held = {}  # d-pad axis -> {physical button held: direction}

    def translate(self, ev):
        """Returns [(type, code, value)] for the virtual controller."""
        dst = self.table.get((ev.type, ev.code))
        if dst is None:
            return ()
        dtype, dcode = dst

        if ev.type == e.EV_KEY:
            if dtype == e.EV_KEY:                              # button -> button
                return ((dtype, dcode, 1 if ev.value else 0),)
            if dcode in (e.ABS_HAT0X, e.ABS_HAT0Y):            # button -> one side of the d-pad
                held = self.hat_held.setdefault(dcode, {})
                if ev.value:
                    held[ev.code] = -1 if (ev.type, ev.code) in self.invert else 1
                else:
                    held.pop(ev.code, None)
                return ((dtype, dcode, max(-1, min(1, sum(held.values())))),)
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
            hidden = hide_nodes(dict.fromkeys(physical_nodes(path)))   # without duplicates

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


def running_apps(wanted, pids=None):
    """Which of the wanted executables (casefolded names) are running, and in which processes.
    With `pids` only those processes are looked at."""
    found = set()
    hits = set()
    for pid in os.listdir("/proc") if pids is None else pids:
        if not pid.isdigit() or int(pid) == os.getpid():
            continue
        try:
            with open(f"/proc/{pid}/comm", "rb") as f:
                names = [f.read().strip()]          # truncated to 15 characters by the kernel
            with open(f"/proc/{pid}/cmdline", "rb") as f:
                names.append(f.read().split(b"\0", 1)[0])
        except OSError:
            continue                                # the process has already ended
        for raw in names:
            # split on / and on \ (Windows games under Wine / Proton)
            name = re.split(r"[/\\]", raw.decode(errors="ignore"))[-1].casefold()
            if name in wanted:
                found.add(name)
                hits.add(pid)
    return found, hits


# While paused, how often to look whether the apps have been closed.
PAUSED_CHECK_S = 0.2


# While the app's editor is open it writes the name of the controller being edited to this file (next to the
# config) and keeps touching it. That controller is let go of so the app can read it.
EDITING_PATH = CONFIG_PATH.with_name(".editing")
EDITING_TTL_S = 5      # an older file is a leftover (the app crashed): ignored


def edited_controller():
    """Name (casefolded) of the controller the app is editing, or None."""
    try:
        # The script runs as root and the file is the user's: no links, pipes or large reads.
        fd = os.open(EDITING_PATH, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    except OSError:
        return None
    try:
        info = os.fstat(fd)
        if not stat.S_ISREG(info.st_mode) or abs(time.time() - info.st_mtime) > EDITING_TTL_S:
            return None
        return os.read(fd, 1024).decode(errors="ignore").strip().casefold() or None
    except OSError:
        return None
    finally:
        os.close(fd)


# How long controllers.json must stay unchanged before it is applied: the app saves while the user types.
RELOAD_QUIET_S = 0.5


class Settings:
    """controllers.json, parsed and validated as a whole. Raises if the script cannot run with it."""

    def __init__(self, data):
        cfg = json.loads(data.decode())
        self.cfg = cfg
        enabled = [d for d in cfg["devices"] if d.get("enabled", True)]
        self.specs = {d["name"].casefold(): DeviceSpec(d) for d in enabled}
        self.devices = {d["name"].casefold(): d for d in enabled}   # as written, to detect changes
        active = [d for d in cfg.get("shortcuts", []) if d.get("enabled", True)]
        self.shortcuts = [Shortcut(d) for d in active]
        self.watched = {str(a).strip().casefold() for a in cfg.get("pause_apps") or [] if str(a).strip()}

        name = cfg["virtual_name"]
        if not isinstance(name, str) or not name.strip():
            raise ValueError("'virtual_name' must be a non-empty text")
        ids = (int(str(cfg.get("virtual_vendor", "0x1209")), 0), int(str(cfg.get("virtual_product", "0x0001")), 0))
        if not (0 <= ids[0] <= 0xFFFF and 0 <= ids[1] < 0xFFFF):
            raise ValueError("'virtual_vendor' / 'virtual_product' out of range")
        for key, default in (("scan_interval", 1.0), ("analog_threshold", 0.5), ("tap_ms", 30)):
            if not isinstance(cfg.get(key, default), (int, float)):
                raise ValueError(f"'{key}' must be a number")

        # What each kind of change affects.
        self.identity = (name, ids)          # the virtual controller itself
        self.locking = (cfg.get("grab_physical", True), cfg.get("hide_physical", True))
        self.keyboard = (active, cfg.get("analog_threshold", 0.5), cfg.get("tap_ms", 30),
                         cfg.get("keyboard_name"), ids)


class ConfigWatcher:
    """Notices changes in controllers.json."""

    def __init__(self, path, data):
        self.path = path
        self.seen = data        # content already dealt with
        self.pending = None     # new content, waiting to stay unchanged
        self.since = 0.0

    def poll(self, now=False):
        """Returns the new Settings once the file has changed, else None. now=True does not
        wait for the file to stay unchanged."""
        try:
            data = self.path.read_bytes()
        except OSError:
            return None
        if data == self.seen:
            self.pending = None
            return None
        if data != self.pending:
            self.pending, self.since = data, time.monotonic()
        if not now and time.monotonic() - self.since < RELOAD_QUIET_S:
            return None
        self.seen, self.pending = data, None
        try:
            return Settings(data)
        except (ValueError, KeyError, TypeError, AttributeError) as exc:
            log(f"[!] Error in {self.path.name}, keeping the previous settings: {exc}")
            return None


async def scan_loop(settings, watcher):
    virt = None      # None while paused

    active = {}      # path -> task of the controller in use
    ignored = set()  # paths already inspected that we are not interested in
    names = {}       # path -> name (casefolded) of the controller in use
    editing = None   # controller released because the app is editing it
    update = None    # new Settings not applied yet
    paused = set()   # pause_apps running right now; the app reads the changes from the log
    paused_pids = set()

    loop = asyncio.get_running_loop()
    stop = asyncio.Event()
    for sig in (signal.SIGINT, signal.SIGTERM):
        loop.add_signal_handler(sig, stop.set)

    if ARGS.exit_on_stdin_close:
        watch_stdin(loop, stop)

    async def drop(wanted_names):
        """Lets go of the controllers with these names. Returns whether any was in use."""
        paths = [p for p in active if names.get(p) in wanted_names]
        tasks = [active[p] for p in paths]
        for t in tasks:
            t.cancel()          # their cleanup restores the permissions
        await asyncio.gather(*tasks, return_exceptions=True)
        for p in paths:
            active.pop(p, None)   # a task cancelled before it started has no cleanup
        return bool(paths)

    async def release():
        """Lets go of the physical controllers and removes the virtual one."""
        nonlocal virt
        await drop(set(names.values()))
        ignored.clear()         # inspect every device again afterwards
        if virt is not None:
            virt.close()
            virt = None

    async def apply(new):
        """Switches to new settings, touching only what they change."""
        nonlocal settings
        old, settings = settings, new
        if new.identity != old.identity:
            if virt is not None:
                log("[*] The virtual controller changed: creating it again.")
            await release()                 # the loop creates it again
        else:
            if new.locking != old.locking:
                changed = set(old.devices)
            else:
                changed = {n for n in old.devices.keys() | new.devices.keys()
                           if old.devices.get(n) != new.devices.get(n)}
            if await drop(changed) and virt is not None:
                virt.reset()                # nothing the released controllers held stays pressed
            if virt is not None and new.keyboard != old.keyboard:
                set_shortcuts(virt, new.shortcuts, new.cfg)
            ignored.clear()
        log(f"[*] Changes in {CONFIG_PATH.name} applied ({len(new.shortcuts)} active shortcuts).")

    async def wait(interval=None):
        """Waits until the next scan, or less if there is something new to apply."""
        nonlocal update
        deadline = loop.time() + (interval or settings.cfg.get("scan_interval", 1.0))
        while not stop.is_set() and loop.time() < deadline and edited_controller() == editing:
            update = watcher.poll()
            if update:
                return
            try:
                await asyncio.wait_for(stop.wait(), timeout=min(0.2, max(0.0, deadline - loop.time())))
            except asyncio.TimeoutError:
                pass

    while not stop.is_set():
        wanted = edited_controller()
        # When the editor lets go of a controller, what it saved must be in place before taking it again.
        if editing is not None and wanted != editing:
            update = watcher.poll(now=True) or update
        if update:
            await apply(update)
            update = None
        if wanted != editing:
            editing = wanted
            await drop({editing})

        # While paused only the processes already found are checked (cheap, so it can be done often); every process
        # is looked at again as soon as those are gone.
        running, paused_pids = running_apps(settings.watched, paused_pids)
        if not running and settings.watched:
            running, paused_pids = running_apps(settings.watched)
        # Logged on every change, also when the service starts with one of the apps already open.
        if running != paused:
            log(f"[*] Paused: {', '.join(sorted(running))} is running." if running else "[*] Resumed.")
            paused = running
        if running:
            if virt is not None:
                await release()
            await wait(PAUSED_CHECK_S)
            continue

        if virt is None:
            virt = VirtualPad(settings.cfg, settings.shortcuts)
            log(f"[*] '{settings.cfg['virtual_name']}' created ("
                f"{len(settings.shortcuts)} active shortcuts).")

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
            if dev.name.casefold() == editing:
                dev.close()
                continue
            spec = settings.specs.get(dev.name.casefold())
            usable = spec is not None and dev.name != settings.cfg["virtual_name"] and supports(dev, spec)
            dev.close()
            if usable:
                names[path] = dev.name.casefold()
                active[path] = asyncio.create_task(run_device(path, spec, settings.cfg, virt, active))
            else:
                ignored.add(path)

        await wait()

    # Clean exit: cancel the tasks so that they restore the permissions
    log("Exiting and restoring permissions...")
    await release()


def main():
    log(f"Config: {CONFIG_PATH}")
    data = CONFIG_PATH.read_bytes()
    try:
        settings = Settings(data)
    except (ValueError, KeyError, TypeError, AttributeError) as exc:
        log(f"[!] Error in {CONFIG_PATH.name}: {exc}")
        sys.exit(1)

    try:
        asyncio.run(scan_loop(settings, ConfigWatcher(CONFIG_PATH, data)))
    except PermissionError:
        log("No permission for /dev/uinput or /dev/input/*. Run with sudo.")
        sys.exit(1)
    except FileNotFoundError as exc:
        log(f"[!] {exc} (is the uinput module loaded? sudo modprobe uinput)")
        sys.exit(1)


if __name__ == "__main__":
    main()
