#!/usr/bin/env bash
# Winter's Unified Controller - uninstaller. Removes the app (your configuration is kept).
#
#     ./uninstall.sh [-y]        (-y: do not ask for confirmation)
#
# It does not depend on the project folder, so it also works after you delete it.
# It does not remove the packages installed as dependencies (qt6-base, sdl3, libevdev...).
# Your configuration in ~/.config/winters-unified-controller is NOT touched.
set -euo pipefail

PREFIX="${PREFIX:-/usr/local}"
POLKIT_DIR="${POLKIT_DIR:-/etc/polkit-1/rules.d}"
APP="winters-unified-controller"
GUI_BIN="${APP}-gui"
LIB_DIR="/usr/local/lib/$APP"   # fixed: the program always puts its root copy there
CONFIG_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/$APP"
CACHE_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/$APP"

die()  { echo "error: $*" >&2; exit 1; }
info() { echo "==> $*"; }

[ "$(id -u)" -ne 0 ] || die "run this as your normal user, not as root (sudo is requested when needed)."
command -v sudo >/dev/null || die "sudo is required."
# Safety net before the rm -rf on a path built from $HOME.
case "$CACHE_DIR" in */"$APP") ;; *) die "unexpected cache path: $CACHE_DIR" ;; esac

ASSUME_YES=0
case "${1:-}" in -y|--yes) ASSUME_YES=1 ;; esac

cat <<MSG
This will remove:
  - $PREFIX/bin/$GUI_BIN
  - $LIB_DIR/ (the copy that runs as root)
  - the polkit rule that lets you start it without a password
  - the menu entry and the icon
  - $CACHE_DIR
Your configuration in $CONFIG_DIR will be kept.
MSG
if [ "$ASSUME_YES" -ne 1 ]; then
    read -r -p "Continue? [y/N] " ans
    [[ "$ans" =~ ^[yYsS]$ ]] || { echo "Cancelled."; exit 0; }
fi

sudo -v

info "Closing the app"
# The capture stops when the app does, and restores the controllers. (-x cannot match a name this long.)
pkill -u "$(id -u)" -f "(^|/)$GUI_BIN( |\$)" 2>/dev/null || true
sleep 1

info "Removing system files"
sudo rm -f  "$PREFIX/bin/$GUI_BIN"
sudo rm -rf "$LIB_DIR"
sudo rm -f  "$POLKIT_DIR/49-$APP.rules"
sudo rm -f  "/run/$APP.lock"
sudo rm -f  "$PREFIX/share/applications/$GUI_BIN.desktop"
sudo rm -f  "$PREFIX/share/icons/hicolor/scalable/apps/$GUI_BIN.svg"
command -v update-desktop-database >/dev/null && sudo update-desktop-database "$PREFIX/share/applications" 2>/dev/null || true

info "Removing cache"
rm -rf "$CACHE_DIR"

info "Uninstalled. Your configuration was kept in $CONFIG_DIR"
echo "    To delete it too:  rm -rf \"$CONFIG_DIR\""
