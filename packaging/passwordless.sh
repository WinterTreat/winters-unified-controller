#!/bin/sh
# Winter's Unified Controller - "no more passwords" helper.
#
# The GUI runs this through pkexec (as root, after ONE password prompt) the first time the user starts, restarts or
# stops the service. From then on the GUI talks to systemd directly and polkit stops asking. install.sh puts it,
# owned by root, next to winters-unified-controller.py.
#
#     passwordless.sh enable [start|restart|stop]
#         let the user who called pkexec start / stop / restart winters-unified-controller.service without a
#         password, and then (optionally) do the action the user asked for, so there is a single prompt in total
#     passwordless.sh disable
#         remove that permission (also done by uninstall.sh)
#
# It writes (or removes) one polkit rule, and a marker file next to this script so the GUI can tell whether the
# rule is in place (the rules directory is not readable by normal users). Nothing else is touched.
#
# The user is taken from PKEXEC_UID, which pkexec sets itself: it cannot be chosen by the caller. The optional
# action is checked against a fixed list and only ever applied to the one unit below.
set -eu

UNIT="winters-unified-controller.service"
RULES_DIR="/etc/polkit-1/rules.d"
RULE="$RULES_DIR/49-winters-unified-controller.rules"
HERE="$(cd "$(dirname "$0")" && pwd)"
MARKER="$HERE/passwordless-user"

die() { echo "error: $*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "this helper must run as root (the app starts it with pkexec)."
[ $# -ge 1 ] && [ $# -le 2 ] || die "usage: $0 enable [start|restart|stop] | disable"

case "$1" in
    enable)
        action="${2:-}"
        case "$action" in ''|start|restart|stop) ;; *) die "unsupported action: '$action'" ;; esac

        uid="${PKEXEC_UID:-}"
        case "$uid" in ''|*[!0-9]*) die "run it through pkexec." ;; esac
        [ "$uid" -gt 0 ] || die "refusing to create a rule for root."
        user="$(getent passwd "$uid" | cut -d: -f1)"
        # The name goes inside a JavaScript string of the rule: only plain characters are accepted.
        case "$user" in ''|-*|*[!A-Za-z0-9_.-]*) die "unsupported user name: '$user'" ;; esac
        [ -d "$RULES_DIR" ] || die "$RULES_DIR does not exist (is polkit installed?)"

        tmp="$(mktemp "$RULES_DIR/.winters.XXXXXX")"
        trap 'rm -f "$tmp"' EXIT
        cat > "$tmp" <<RULES
// Written by Winter's Unified Controller the first time the service is started from the app.
// Lets $user start, stop and restart $UNIT without authenticating. Nothing else.
// To undo it, delete this file (uninstall.sh does it too).
polkit.addRule(function(action, subject) {
    if (action.id === "org.freedesktop.systemd1.manage-units" &&
        action.lookup("unit") === "$UNIT" &&
        subject.user === "$user" && subject.local && subject.active) {
        return polkit.Result.YES;
    }
});
RULES
        chmod 644 "$tmp"
        mv -f "$tmp" "$RULE"        # atomic: polkit never sees a half-written rule
        trap - EXIT
        printf '%s\n' "$user" > "$MARKER"
        chmod 644 "$MARKER"
        echo "Access to the service set up for $user."

        # We are already root, so this needs no further authentication.
        if [ -n "$action" ]; then
            systemctl "$action" "$UNIT" || die "systemctl $action $UNIT failed."
        fi
        ;;
    disable)
        [ $# -eq 1 ] || die "usage: $0 disable"
        rm -f "$RULE" "$MARKER"
        echo "Rule removed."
        ;;
    *)
        die "usage: $0 enable [start|restart|stop] | disable"
        ;;
esac
