#!/usr/bin/env bash
# Winter's Unified Controller - optional installer for Arch Linux and derivatives (CachyOS, EndeavourOS, Manjaro...).
# The program works without it: this only installs the dependencies, builds it and adds it to the menu.
#
# Run it as your NORMAL user from the project folder (it asks for sudo when needed):
#     ./install.sh
#
# What goes where:
#   /usr/local/bin/winters-unified-controller-gui                      the app
#   /usr/local/lib/winters-unified-controller/winters-unified-controller-gui   its copy that runs as ROOT
#   /etc/polkit-1/rules.d/49-winters-unified-controller.rules          lets you start that copy without a password
#   /usr/local/share/applications/...desktop + /usr/local/share/icons/...svg   menu entry and icon
#   ~/.config/winters-unified-controller/                              controllers.json, settings.json (never touched)
# The root copy and the rule are made by the program itself (--install),
# the same step the app runs the first time you start the capture.
set -euo pipefail

PREFIX="${PREFIX:-/usr/local}"
APP="winters-unified-controller"
GUI_BIN="${APP}-gui"

die()  { echo "error: $*" >&2; exit 1; }
info() { echo "==> $*"; }

[ "$(id -u)" -ne 0 ] || die "run this as your normal user, not as root (sudo is requested when needed)."
command -v sudo >/dev/null || die "sudo is required."

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
for f in CMakeLists.txt "resources/$GUI_BIN.svg" "packaging/$GUI_BIN.desktop"; do
    [ -e "$SRC/$f" ] || die "$SRC/$f not found: run install.sh from the project folder."
done

sudo -v

# ---- 1. Dependencies --------------------------------------------------------------------------
DEPS=(base-devel cmake pkgconf qt6-base qt6-svg qt6-tools qt6-translations qt6-wayland sdl3 libevdev kwindowsystem polkit wayland wayland-protocols)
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

# ---- 2. Build ---------------------------------------------------------------------------------
info "Building"
cmake -S "$SRC" -B "$SRC/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$SRC/build" -j"$(nproc)"
[ -x "$SRC/build/$GUI_BIN" ] || die "the build did not produce $GUI_BIN"

# ---- 3. Install -------------------------------------------------------------------------------
info "Installing (sudo)"
sudo install -Dm755 "$SRC/build/$GUI_BIN"              "$PREFIX/bin/$GUI_BIN"
sudo install -Dm644 "$SRC/packaging/$GUI_BIN.desktop"  "$PREFIX/share/applications/$GUI_BIN.desktop"
sudo install -Dm644 "$SRC/resources/$GUI_BIN.svg"      "$PREFIX/share/icons/hicolor/scalable/apps/$GUI_BIN.svg"
command -v update-desktop-database >/dev/null && sudo update-desktop-database "$PREFIX/share/applications" 2>/dev/null || true
# Root copy + polkit rule for your user.
sudo "$SRC/build/$GUI_BIN" --install

info "Done. Open 'Winter's Unified Controller' from the application menu (or run: $GUI_BIN)."
echo "    Config: ${XDG_CONFIG_HOME:-$HOME/.config}/$APP"
