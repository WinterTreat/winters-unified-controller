#!/usr/bin/env bash
# Winter's Unified Controller - installer for Arch Linux and derivatives (CachyOS, EndeavourOS, Manjaro...).
#
# Run it as your NORMAL user from the project folder (it asks for sudo when needed):
#     ./install.sh [--no-deps] [--no-enable]
#
#   --no-deps     do not install missing packages with pacman
#   --no-enable   do not enable the service at boot
#
# What goes where:
#   /usr/local/bin/winters-unified-controller-gui                      the GUI
#   /usr/local/lib/winters-unified-controller/winters-unified-controller.py   the script that runs as ROOT (only root can modify it)
#   /usr/local/lib/winters-unified-controller/passwordless.sh          helper that sets up password-free start/stop on first use (root-owned)
#   /etc/systemd/system/winters-unified-controller.service             the service (fixed command, owned by root)
#   /usr/local/share/applications/...desktop + /usr/local/share/icons/...svg   menu entry and icon
#   ~/.config/winters-unified-controller/                              controllers.json, settings.json (yours, never overwritten)
set -euo pipefail

PREFIX="${PREFIX:-/usr/local}"
UNIT_DIR="${UNIT_DIR:-/etc/systemd/system}"
APP="winters-unified-controller"
GUI_BIN="${APP}-gui"
LIB_DIR="$PREFIX/lib/$APP"
SCRIPT_DST="$LIB_DIR/$APP.py"
UNIT_NAME="$APP.service"

DO_DEPS=1; DO_ENABLE=1
for a in "$@"; do
    case "$a" in
        --no-deps)   DO_DEPS=0 ;;
        --no-enable) DO_ENABLE=0 ;;
        -h|--help)   sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "Unknown option: $a" >&2; exit 1 ;;
    esac
done

die()  { echo "error: $*" >&2; exit 1; }
info() { echo "==> $*"; }

[ "$(id -u)" -ne 0 ] || die "run this as your normal user, not as root (sudo is requested when needed)."
command -v sudo >/dev/null || die "sudo is required."

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
for f in CMakeLists.txt "$APP.py" "resources/$GUI_BIN.svg" "packaging/$GUI_BIN.desktop" packaging/passwordless.sh; do
    [ -e "$SRC/$f" ] || die "$SRC/$f not found: run install.sh from the project folder."
done

CONFIG_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/$APP"
# The path goes verbatim into the unit file: keep it to safe characters.
[[ "$CONFIG_DIR" =~ ^[A-Za-z0-9_./@+-]+$ ]] || die "unsupported characters in $CONFIG_DIR"

sudo -v

# ---- 1. Dependencies --------------------------------------------------------------------------
DEPS=(base-devel cmake pkgconf qt6-base qt6-svg qt6-tools qt6-translations qt6-wayland sdl3 kwindowsystem python python-evdev polkit wayland wayland-protocols)
if [ "$DO_DEPS" -eq 1 ]; then
    if command -v pacman >/dev/null; then
        # `pacman -T` prints the ones that are not installed (groups such as base-devel are resolved by -S).
        mapfile -t MISSING < <(pacman -T "${DEPS[@]}" 2>/dev/null || true)
        if [ "${#MISSING[@]}" -gt 0 ]; then
            info "Installing missing packages: ${MISSING[*]}"
            sudo pacman -S --needed --noconfirm "${MISSING[@]}"
        fi
    else
        echo "warning: pacman not found; make sure these are installed: ${DEPS[*]}" >&2
    fi
fi
python3 -c 'import evdev' 2>/dev/null || die "python-evdev is missing."

# ---- 2. Build ---------------------------------------------------------------------------------
info "Building the GUI"
cmake -S "$SRC" -B "$SRC/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$SRC/build" -j"$(nproc)"
[ -x "$SRC/build/$GUI_BIN" ] || die "the build did not produce $GUI_BIN"

# ---- 3. Install files -------------------------------------------------------------------------
info "Installing files (sudo)"
sudo install -Dm755 "$SRC/build/$GUI_BIN"                  "$PREFIX/bin/$GUI_BIN"
sudo install -dm755 -o root -g root "$LIB_DIR"
sudo install -Dm755 -o root -g root "$SRC/$APP.py"         "$SCRIPT_DST"
# Run through pkexec by the GUI the first time you start the service (one password prompt) to write the polkit rule
# that lets you manage this one unit without a password afterwards: it must belong to root.
sudo install -Dm755 -o root -g root "$SRC/packaging/passwordless.sh" "$LIB_DIR/passwordless.sh"
sudo install -Dm644 "$SRC/packaging/$GUI_BIN.desktop"      "$PREFIX/share/applications/$GUI_BIN.desktop"
sudo install -Dm644 "$SRC/resources/$GUI_BIN.svg"          "$PREFIX/share/icons/hicolor/scalable/apps/$GUI_BIN.svg"
command -v update-desktop-database >/dev/null && sudo update-desktop-database "$PREFIX/share/applications" 2>/dev/null || true

# Versions with motion support installed a udev rule: remove it.
if [ -e "/etc/udev/rules.d/60-$APP.rules" ]; then
    sudo rm -f "/etc/udev/rules.d/60-$APP.rules"
    sudo udevadm control --reload-rules
fi

# ---- 4. systemd service -----------------------------------------------------------------------
PYTHON=/usr/bin/python3; [ -x "$PYTHON" ] || PYTHON=/usr/bin/python
UNIT_TMP="$(mktemp)"; trap 'rm -f "$UNIT_TMP"' EXIT
cat > "$UNIT_TMP" <<UNIT
[Unit]
Description=Winter's Unified Controller
After=graphical.target
# Without a controllers.json yet there is nothing to run (the GUI creates it when you add a controller).
ConditionPathExists=$CONFIG_DIR/controllers.json

[Service]
ExecStartPre=-/usr/bin/modprobe uinput
ExecStart=$PYTHON $SCRIPT_DST $CONFIG_DIR/controllers.json
Restart=on-failure
RestartSec=5

[Install]
WantedBy=graphical.target
UNIT
sudo install -Dm644 "$UNIT_TMP" "$UNIT_DIR/$UNIT_NAME"
sudo systemctl daemon-reload
if [ "$DO_ENABLE" -eq 1 ]; then
    sudo systemctl enable "$UNIT_NAME"
fi

# ---- 5. User configuration (never overwritten) ---------------------------------------------------
mkdir -p "$CONFIG_DIR"

# ---- 6. Checks ----------------------------------------------------------------------------------
if ! grep -qxE 'wheel|adm|systemd-journal' < <(id -nG | tr ' ' '\n'); then
    echo "warning: your user is not in wheel/adm/systemd-journal, so the app cannot read the service logs." >&2
    echo "         sudo usermod -aG systemd-journal \$USER   (then log out and in)" >&2
fi
if systemctl is-active --quiet "$UNIT_NAME"; then
    echo "note: the service is running; restart the capture from the app to use the new version."
fi

info "Done. Open 'Winter's Unified Controller' from the application menu (or run: $GUI_BIN)."
echo "    Config: $CONFIG_DIR"
