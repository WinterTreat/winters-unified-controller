#!/usr/bin/env bash
# Winter's Unified Controller - uninstaller. Removes the app and the service (your configuration is kept).
#
#     ./uninstall.sh [-y]        (-y: do not ask for confirmation)
#
# It does not depend on the project folder, so it also works after you delete it.
# It does not remove the packages installed as dependencies (qt6-base, sdl3, python-evdev...).
# Your configuration in ~/.config/winters-unified-controller is NOT touched.
set -euo pipefail

PREFIX="${PREFIX:-/usr/local}"
UNIT_DIR="${UNIT_DIR:-/etc/systemd/system}"
POLKIT_DIR="${POLKIT_DIR:-/etc/polkit-1/rules.d}"
APP="winters-unified-controller"
GUI_BIN="${APP}-gui"
UNIT_NAME="$APP.service"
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
  - the service $UNIT_NAME (stopped and disabled)
  - $PREFIX/bin/$GUI_BIN
  - $PREFIX/lib/$APP/
  - the polkit rule that lets you manage the service without a password (created on first start)
  - the menu entry and the icon
  - $CACHE_DIR
Your configuration in $CONFIG_DIR will be kept.
MSG
if [ "$ASSUME_YES" -ne 1 ]; then
    read -r -p "Continue? [y/N] " ans
    [[ "$ans" =~ ^[yYsS]$ ]] || { echo "Cancelled."; exit 0; }
fi

sudo -v

info "Closing the app and stopping the service"
pkill -x "$GUI_BIN" 2>/dev/null || true
# Stopping the service (SIGTERM) makes the script restore the permissions of the physical controllers.
sudo systemctl disable --now "$UNIT_NAME" 2>/dev/null || true

info "Removing system files"
sudo rm -f  "$UNIT_DIR/$UNIT_NAME"
sudo rm -rf "$UNIT_DIR/$UNIT_NAME.d"
sudo systemctl daemon-reload
sudo rm -f  "/etc/udev/rules.d/60-$APP.rules"
sudo udevadm control --reload-rules 2>/dev/null || true
sudo systemctl reset-failed "$UNIT_NAME" 2>/dev/null || true
sudo rm -f  "$PREFIX/bin/$GUI_BIN"
sudo rm -rf "$PREFIX/lib/$APP"
sudo rm -f  "$PREFIX/share/applications/$GUI_BIN.desktop"
sudo rm -f  "$PREFIX/share/icons/hicolor/scalable/apps/$GUI_BIN.svg"
sudo rm -f  "$POLKIT_DIR/49-$APP.rules"   # only exists once the service has been started from the app
command -v update-desktop-database >/dev/null && sudo update-desktop-database "$PREFIX/share/applications" 2>/dev/null || true

info "Removing cache"
rm -rf "$CACHE_DIR"

info "Uninstalled. Your configuration was kept in $CONFIG_DIR"
echo "    To delete it too:  rm -rf \"$CONFIG_DIR\""
