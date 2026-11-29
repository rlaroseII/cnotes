#!/bin/sh
# Installs or removes the cnotes reminder: a systemd user timer that runs
# `cnotes remind --scheduled` every minute. That shows a desktop notification
# when a task's [remind:: HH:MM] time arrives, and a morning summary of tasks
# due today or overdue (remind_at in the config file, default 08:00).
# Used by `make install-reminder` and `make uninstall-reminder`.
#
#   tools/reminder.sh install     tools/reminder.sh uninstall
#
# Settings (environment): BIN (cnotes binary), VAULT (default: your configured
# vault), REMIND_AT (HH:MM: morning summary time, overriding remind_at in the
# config file). For tests: UNIT_DIR, NO_SYSTEMCTL=1.
set -eu

UNIT_DIR=${UNIT_DIR:-${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user}
SERVICE=cnotes-remind.service
TIMER=cnotes-remind.timer
systemctl_user() {
    [ "${NO_SYSTEMCTL:-}" = 1 ] && return 0
    systemctl --user "$@"
}

if [ "$(id -u)" = 0 ] && [ "${NO_SYSTEMCTL:-}" != 1 ]; then
    echo "Run this without sudo: the reminder belongs to your user account."
    echo "  make install-reminder"
    exit 1
fi

case "${1:-}" in
uninstall)
    systemctl_user disable --now "$TIMER" 2>/dev/null || true
    rm -f "$UNIT_DIR/$SERVICE" "$UNIT_DIR/$TIMER"
    systemctl_user daemon-reload
    echo "Daily reminder removed."
    exit 0
    ;;
install) ;;
*)
    echo "usage: $0 install|uninstall" >&2
    exit 2
    ;;
esac

BIN=${BIN:-/usr/local/bin/cnotes}
REMIND_AT=${REMIND_AT:-}

if [ ! -x "$BIN" ]; then
    echo "cnotes is not installed at $BIN. Install it first:  sudo make install"
    exit 1
fi
if ! command -v notify-send >/dev/null 2>&1; then
    echo "notify-send is missing. Install it first:"
    echo "  Fedora/RHEL:   sudo dnf install libnotify"
    echo "  Debian/Ubuntu: sudo apt install libnotify-bin"
    exit 1
fi
case "$REMIND_AT" in
"" | [01][0-9]:[0-5][0-9] | 2[0-3]:[0-5][0-9]) ;;
*)
    echo "REMIND_AT must be a time like 08:00 or 17:30, not '$REMIND_AT'."
    exit 1
    ;;
esac

# The vault: VAULT=..., else whatever cnotes itself would open.
if [ -z "${VAULT:-}" ]; then
    VAULT=$("$BIN" config | sed -n 's/^vault  *//p')
fi
case "$VAULT" in
"~") VAULT=$HOME ;;
"~/"*) VAULT=$HOME/${VAULT#"~/"} ;;
esac
if [ -z "$VAULT" ] || [ "$VAULT" = "." ]; then
    echo "Which vault should the reminder check? Name it, for example:"
    echo "  make install-reminder VAULT=~/notes"
    echo "(or set  vault = ~/notes  in ~/.config/cnotes/config)"
    exit 1
fi
if [ ! -d "$VAULT" ]; then
    echo "The vault folder '$VAULT' does not exist."
    exit 1
fi
VAULT=$(cd "$VAULT" && pwd)

case "$VAULT$BIN" in
*'"'* | *'\'* | *'%'*)
    echo "The vault path contains a character systemd cannot take here (\" \\ or %)."
    exit 1
    ;;
esac

AT=""
[ -n "$REMIND_AT" ] && AT=" --at $REMIND_AT"
SUMMARY=${REMIND_AT:-"$("$BIN" config | sed -n 's/^remind_at  *//p')"}

mkdir -p "$UNIT_DIR"
cat > "$UNIT_DIR/$SERVICE" <<EOF
# Created by cnotes (make install-reminder). Remove: make uninstall-reminder
[Unit]
Description=cnotes: task reminders

[Service]
Type=oneshot
ExecStart="$BIN" --vault "$VAULT" remind --scheduled$AT
# It runs every minute: keep the journal to warnings and errors.
LogLevelMax=notice
EOF
cat > "$UNIT_DIR/$TIMER" <<EOF
# Created by cnotes (make install-reminder). Remove: make uninstall-reminder
[Unit]
Description=cnotes: check task reminders every minute

[Timer]
OnCalendar=*-*-* *:*:00
AccuracySec=5s

[Install]
WantedBy=timers.target
EOF

systemctl_user daemon-reload
systemctl_user enable "$TIMER"
systemctl_user restart "$TIMER"         # picks up a changed schedule too
echo "Reminders installed for $VAULT:"
echo "  - at the time of each task's [remind:: HH:MM] on its due date"
echo "  - a summary of today's and overdue tasks every morning at ${SUMMARY:-08:00}"
echo "Anything missed while the computer was off or asleep arrives when it wakes."
