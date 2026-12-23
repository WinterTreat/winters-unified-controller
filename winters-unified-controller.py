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

Virtual controller type ("virtual_type" in the JSON):
  - "sinput" (default): a HID device created through /dev/uhid that speaks SInput
    (https://docs.handheldlegend.com/s/sinput). SDL 3.4+ reads its gyro and
    accelerometer and shows "virtual_name". It always uses the SInput USB IDs
    2e8a:10c6 ("virtual_vendor"/"virtual_product" only affect the keyboard).
  - "xbox": the previous uinput gamepad, without motion.
Motion is forwarded from the physical controller's motion sensor device, if the
kernel driver exposes one.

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
    sudo modprobe uhid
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
import struct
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


# ----------------------------------------------- SInput virtual controller (uhid)

SINPUT_VENDOR, SINPUT_PRODUCT = 0x2E8A, 0x10C6

# /dev/uhid event types (linux/uhid.h)
UHID_DESTROY, UHID_OPEN, UHID_CLOSE, UHID_OUTPUT = 1, 4, 5, 6
UHID_GET_REPORT, UHID_GET_REPORT_REPLY, UHID_CREATE2, UHID_INPUT2 = 9, 10, 11, 12
UHID_SET_REPORT, UHID_SET_REPORT_REPLY = 13, 14
UHID_EVENT_SIZE = 4380

# Full scale of the raw IMU values we send (announced to SDL in the features reply)
ACCEL_RANGE_G, GYRO_RANGE_DPS = 8, 2048
REPORT_PERIOD_S = 0.004
# At rest, lying flat: 1 g on the "up" axis (SDL frame: x right, y up, z towards the player)
MOTION_REST = ((0.0, 1.0, 0.0), (0.0, 0.0, 0.0))     # (accel in g, gyro in deg/s)


def _button_usages(*usages):
    """One 1-bit button per usage; 0 = bit that evdev must ignore."""
    out = bytearray()
    for u in usages:
        if u:
            out += bytes([0x05, 0x09, 0x09, u, 0x95, 0x01, 0x81, 0x02])
        else:
            out += bytes([0x95, 0x01, 0x81, 0x03])
    return bytes(out)


# The HID descriptor is what the kernel uses to build the evdev gamepad (for programs
# without SInput support). SDL ignores it and parses the raw 64-byte reports.
SINPUT_DESCRIPTOR = b"".join((
    bytes([0x05, 0x01, 0x09, 0x05, 0xA1, 0x01,              # Generic Desktop, Gamepad
           0x85, 0x01,                                      # report 1: input
           0x06, 0x00, 0xFF, 0x09, 0x01, 0x75, 0x08, 0x95, 0x02, 0x81, 0x03,  # power
           0x15, 0x00, 0x25, 0x01, 0x75, 0x01]),
    # byte 3: east, south, north, west, d-pad x4 (kernel reads the hat below instead)
    _button_usages(2, 1, 4, 5, 0, 0, 0, 0),
    # byte 4: L3, R3, LB, RB, digital triggers and paddles (unused)
    _button_usages(14, 15, 7, 8, 0, 0, 0, 0),
    # byte 5: start, back, guide
    _button_usages(12, 11, 13, 0, 0, 0, 0, 0),
    _button_usages(0, 0, 0, 0, 0, 0, 0, 0),                 # byte 6
    bytes([0x05, 0x01, 0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x06,
           0x09, 0x30, 0x09, 0x31, 0x09, 0x33, 0x09, 0x34,  # X Y Rx Ry
           0x09, 0x32, 0x09, 0x35, 0x81, 0x02,              # Z Rz (triggers)
           0x06, 0x00, 0xFF, 0x09, 0x02, 0x75, 0x08, 0x95, 0x1C, 0x81, 0x03,  # IMU, touch
           0x05, 0x01, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x75, 0x04, 0x95, 0x01,
           0x81, 0x42,                                      # byte 47: hat switch
           0x81, 0x03,
           0x06, 0x00, 0xFF, 0x09, 0x03, 0x75, 0x08, 0x95, 0x10, 0x81, 0x03,
           0xC0,
           0x06, 0x00, 0xFF, 0x09, 0x01, 0xA1, 0x01,        # vendor: SInput commands
           0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08,
           0x85, 0x02, 0x09, 0x02, 0x95, 0x3F, 0x81, 0x02,  # report 2: replies
           0x85, 0x03, 0x09, 0x03, 0x95, 0x2F, 0x91, 0x02,  # report 3: commands
           0xC0]),
))

# virtual button -> (byte of the report, mask)
SINPUT_BUTTONS = {
    "BTN_EAST": (3, 0x01), "BTN_SOUTH": (3, 0x02), "BTN_NORTH": (3, 0x04), "BTN_WEST": (3, 0x08),
    "BTN_THUMBL": (4, 0x01), "BTN_THUMBR": (4, 0x02), "BTN_TL": (4, 0x04), "BTN_TR": (4, 0x08),
    "BTN_START": (5, 0x01), "BTN_SELECT": (5, 0x02), "BTN_MODE": (5, 0x04),
}
# hat switch value by (x, y); 8 = centered
HAT = {(0, -1): 0, (1, -1): 1, (1, 0): 2, (1, 1): 3, (0, 1): 4,
       (-1, 1): 5, (-1, 0): 6, (-1, -1): 7, (0, 0): 8}


def _s16(value):
    return max(-32768, min(32767, round(value)))


def sinput_features():
    """Reply to the FEATURES command: tells SDL what this controller has."""
    data = struct.pack("<HBBBBHHH", 1,
                       0xFC,            # accel, gyro, two sticks, two analog triggers
                       0,               # no touchpad / RGB
                       1,               # SDL_GAMEPAD_TYPE_STANDARD
                       1 << 5,          # ABXY face buttons
                       int(REPORT_PERIOD_S * 1e6), ACCEL_RANGE_G, GYRO_RANGE_DPS)
    data += bytes([0xFF, 0x0F, 0x07, 0x00, 0, 0])   # button masks, no touchpads
    data += bytes([0x02, 0x57, 0x55, 0x43, 0x00, 0x01])   # serial (MAC-like)
    return (bytes([0x02, 0x02]) + data).ljust(64, b"\0")


def sinput_report(state, motion, timestamp_us):
    """64-byte input report from the virtual state {(type, code): value}."""
    r = bytearray(64)
    r[0] = 0x01
    r[1], r[2] = 0, 0                   # battery unknown (SDL then reports nothing about it)
    for name, (byte, mask) in SINPUT_BUTTONS.items():
        if state.get(resolve(name)):
            r[byte] |= mask

    def axis(name):
        return state.get(resolve(name), 0)

    hx, hy = axis("ABS_HAT0X"), axis("ABS_HAT0Y")
    for pressed, mask in ((hy < 0, 0x10), (hy > 0, 0x20), (hx < 0, 0x40), (hx > 0, 0x80)):
        if pressed:
            r[3] |= mask
    triggers = [axis(n) * 257 - 32768 for n in ("ABS_Z", "ABS_RZ")]     # 0..255 -> s16
    struct.pack_into("<6h", r, 7, *(_s16(v) for v in
                     (axis("ABS_X"), axis("ABS_Y"), axis("ABS_RX"), axis("ABS_RY"), *triggers)))
    accel, gyro = motion
    # SDL decodes SInput as: sdl = (-raw_x, raw_z, -raw_y)
    for offset, (x, y, z), full in ((23, accel, ACCEL_RANGE_G), (29, gyro, GYRO_RANGE_DPS)):
        scale = 32768 / full
        struct.pack_into("<3h", r, offset, _s16(-x * scale), _s16(-z * scale), _s16(y * scale))
    struct.pack_into("<I", r, 19, timestamp_us & 0xFFFFFFFF)
    r[47] = HAT[(hx, hy)]
    return bytes(r)


class SInputPad:
    """Same interface as VirtualPad, backed by a uhid device. Needs a running asyncio loop."""

    def __init__(self, cfg, shortcuts):
        self.keys = {resolve(n)[1] for n in PROFILE_BUTTONS}
        self.abs = {resolve(n)[1]: (mn, mx) for n, (mn, mx, _, _) in PROFILE_AXES.items()}
        self.state = {}
        self.motion = MOTION_REST
        self.motion_owner = None     # physical controller whose motion is being forwarded
        self.opened = False
        self.timer = None
        self.loop = asyncio.get_running_loop()
        self.fd = os.open("/dev/uhid", os.O_RDWR | os.O_NONBLOCK)

        name = cfg["virtual_name"].encode()[:127].decode(errors="ignore").encode()
        self._send(UHID_CREATE2, struct.pack(
            "<128s64s64sHHIIII", name, b"winters-unified-controller", b"",
            len(SINPUT_DESCRIPTOR), e.BUS_USB, SINPUT_VENDOR, SINPUT_PRODUCT, 1, 0)
            + SINPUT_DESCRIPTOR)
        self.loop.add_reader(self.fd, self._on_readable)
        self.engine = ShortcutEngine(shortcuts, self.abs, cfg) if shortcuts else None

    def _send(self, kind, payload=b""):
        try:
            os.write(self.fd, struct.pack("<I", kind) + payload)
        except BlockingIOError:
            pass

    def _input(self, report):
        self._send(UHID_INPUT2, struct.pack("<H", len(report)) + report)

    def _send_state(self):
        self._input(sinput_report(self.state, self.motion, time.monotonic_ns() // 1000))

    def _stream(self):
        """Motion needs a steady flow of reports while somebody has the device open."""
        self._send_state()
        self.timer = self.loop.call_later(REPORT_PERIOD_S, self._stream)

    def _stop_stream(self):
        if self.timer:
            self.timer.cancel()
            self.timer = None

    def _on_readable(self):
        try:
            ev = os.read(self.fd, UHID_EVENT_SIZE).ljust(UHID_EVENT_SIZE, b"\0")
        except BlockingIOError:
            return
        kind = struct.unpack_from("<I", ev)[0]
        if kind == UHID_OPEN and not self.opened:
            self.opened = True
            self._stream()
        elif kind == UHID_CLOSE:
            self.opened = False
            self._stop_stream()
        elif kind == UHID_OUTPUT:
            data = ev[4:4 + 4096]
            if data[0] == 0x03 and data[1] == 0x02:     # FEATURES command
                self._input(sinput_features())
        elif kind == UHID_GET_REPORT:
            rid = struct.unpack_from("<I", ev, 4)[0]
            self._send(UHID_GET_REPORT_REPLY, struct.pack("<IHH", rid, 5, 0))   # EIO
        elif kind == UHID_SET_REPORT:
            rid = struct.unpack_from("<I", ev, 4)[0]
            self._send(UHID_SET_REPORT_REPLY, struct.pack("<IH", rid, 0))

    def write(self, etype, code, value):
        self.state[(etype, code)] = value
        if self.engine:
            self.engine.update(etype, code, value)

    def syn(self):
        self._send_state()
        if self.engine:
            self.engine.evaluate()

    def reset(self):
        try:
            self.motion, self.motion_owner = MOTION_REST, None
            for code in self.keys:
                self.write(e.EV_KEY, code, 0)
            for code in self.abs:
                self.write(e.EV_ABS, code, 0)
            self.syn()
        except OSError:
            pass

    def close(self):
        self._stop_stream()
        if self.engine:
            self.engine.close()
        self.loop.remove_reader(self.fd)
        try:
            self._send(UHID_DESTROY)
        finally:
            os.close(self.fd)


# ------------------------------------------------------------------ motion

def motion_node(event_path):
    """evdev node of the motion sensors that belong to the same HID device, or None."""
    hid = Path("/sys/class/input") / os.path.basename(event_path) / "device" / "device"
    for node in sorted(hid.glob("input/input*/event*")):
        try:
            props = int((node.parent / "properties").read_text().split()[-1], 16)
        except (OSError, ValueError, IndexError):
            continue
        if props & (1 << e.INPUT_PROP_ACCELEROMETER):
            return f"/dev/input/{node.name}"
    return None


class Motion:
    """Reads a physical motion sensor device and converts it to g and deg/s in SDL's frame."""

    def __init__(self, dev):
        self.dev = dev
        self.nintendo = dev.info.vendor == 0x057E
        axes = dict(dev.capabilities().get(e.EV_ABS, []))
        self.res = {c: info.resolution for c, info in axes.items() if info.resolution}
        self.value = {c: info.value for c, info in axes.items()}

    def _vector(self, codes):
        x, y, z = (self.value.get(c, 0) / self.res.get(c, 1) for c in codes)
        # hid-nintendo: x forward, y left, z up. hid-playstation is already in SDL's frame.
        return (-y, z, -x) if self.nintendo else (x, y, z)

    def sample(self):
        return (self._vector((e.ABS_X, e.ABS_Y, e.ABS_Z)),
                self._vector((e.ABS_RX, e.ABS_RY, e.ABS_RZ)))

    async def run(self, virt, owner):
        try:
            async for ev in self.dev.async_read_loop():
                if ev.type == e.EV_ABS:
                    self.value[ev.code] = ev.value
                elif ev.type == e.EV_SYN and ev.code == e.SYN_REPORT:
                    if virt.motion_owner is None:
                        virt.motion_owner = owner
                    if virt.motion_owner == owner:
                        virt.motion = self.sample()
        except OSError:
            pass  # controller unplugged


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
    imu = None
    imu_task = None
    hidden = {}
    try:
        dev = InputDevice(path)
        mapper = Mapper(dev, spec, virt)

        if cfg.get("grab_physical", True):
            dev.grab()   # lock the physical controller's evdev/joydev for everybody else

        log(f"[+] {dev.name} ({path}) -> {cfg['virtual_name']}")

        nodes = physical_nodes(path)
        imu_path = motion_node(path) if isinstance(virt, SInputPad) else None
        if imu_path:
            try:
                imu = InputDevice(imu_path)
                if cfg.get("grab_physical", True):
                    imu.grab()
                nodes += physical_nodes(imu_path)
                imu_task = asyncio.create_task(Motion(imu).run(virt, path))
                log(f"    motion: {imu.name} ({imu_path})")
            except OSError as exc:
                log(f"[!] Motion sensors of {dev.name} not available: {exc}")

        if cfg.get("hide_physical", True):
            hidden = hide_nodes(dict.fromkeys(nodes))   # without duplicates

        async for ev in dev.async_read_loop():
            if ev.type == e.EV_SYN:
                if ev.code == e.SYN_REPORT:
                    virt.syn()
            else:
                # The last controller with a button (or d-pad) press owns the motion. Sticks and
                # triggers do not count: a drifting stick would steal it.
                pressed = ev.value and (ev.type == e.EV_KEY or
                                        (ev.type == e.EV_ABS and ev.code in (e.ABS_HAT0X, e.ABS_HAT0Y)))
                if pressed and isinstance(virt, SInputPad) and virt.motion_owner != path:
                    virt.motion_owner = path
                    virt.motion = MOTION_REST    # stays like this if it has no sensors
                for t, c, v in mapper.translate(ev):
                    virt.write(t, c, v)
    except OSError:
        pass  # controller unplugged
    except asyncio.CancelledError:
        raise
    except Exception as exc:
        log(f"[!] Error with {path}: {exc}")
    finally:
        if imu_task:
            imu_task.cancel()
        restore_nodes(hidden)
        if imu is not None:
            try:
                imu.ungrab()
            except OSError:
                pass
            imu.close()
        if getattr(virt, "motion_owner", None) == path:
            virt.motion, virt.motion_owner = MOTION_REST, None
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


def running_apps(wanted):
    """Which of the wanted executables (casefolded names) are running."""
    found = set()
    for pid in os.listdir("/proc"):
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
    return found


async def scan_loop(cfg, specs, shortcuts):
    kind = cfg.get("virtual_type", "sinput")
    pad_class = VirtualPad if kind == "xbox" else SInputPad
    watched = {str(a).strip().casefold() for a in cfg.get("pause_apps") or [] if str(a).strip()}
    virt = None      # None while paused

    active = {}      # path -> task of the controller in use
    ignored = set()  # paths already inspected that we are not interested in

    loop = asyncio.get_running_loop()
    stop = asyncio.Event()
    for sig in (signal.SIGINT, signal.SIGTERM):
        loop.add_signal_handler(sig, stop.set)

    if ARGS.exit_on_stdin_close:
        watch_stdin(loop, stop)

    async def release():
        """Lets go of the physical controllers and removes the virtual one."""
        nonlocal virt
        tasks = list(active.values())
        for t in tasks:
            t.cancel()          # their cleanup restores the permissions
        await asyncio.gather(*tasks, return_exceptions=True)
        active.clear()
        ignored.clear()         # inspect every device again afterwards
        if virt is not None:
            virt.close()
            virt = None

    while not stop.is_set():
        running = running_apps(watched) if watched else set()
        if running:
            if virt is not None:
                log(f"[*] Paused: {', '.join(sorted(running))} is running.")
                await release()
            try:
                await asyncio.wait_for(stop.wait(), timeout=cfg.get("scan_interval", 1.0))
            except asyncio.TimeoutError:
                pass
            continue

        if virt is None:
            virt = pad_class(cfg, shortcuts)
            log(f"[*] '{cfg['virtual_name']}' created ({kind}, {len(shortcuts)} active shortcuts).")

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
    await release()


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
        log("No permission for /dev/uinput, /dev/uhid or /dev/input/*. Run with sudo.")
        sys.exit(1)
    except FileNotFoundError as exc:
        log(f"[!] {exc} (is the uhid module loaded? sudo modprobe uhid)")
        sys.exit(1)


if __name__ == "__main__":
    main()
