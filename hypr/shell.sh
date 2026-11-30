#!/bin/sh
# Usage: shell.sh start | stop | lock
DIR="$HOME/.config/macshell"
DOCK_RE='^([^ ]*/)?nwg-dock-hyprland( |$)'

have()    { command -v "$1" >/dev/null 2>&1; }
running() { pgrep -u "$(id -u)" -x "$1" >/dev/null 2>&1; }
spawn()   { setsid -f "$@" >/dev/null 2>&1; }

case "${1:-}" in
    start)
        # Two shells would fight over the bar, the dock and the notification service.
        if pgrep -u "$(id -u)" -f '^(qs|quickshell) -c MacShell' >/dev/null 2>&1; then
            echo "MacShell (Quickshell) is still running. Run install.sh --activate, then log out and back in." >&2
            exit 1
        fi
        have awww-daemon && ! running awww-daemon && spawn awww-daemon
        if have hypridle; then
            pkill -u "$(id -u)" -x hypridle
            spawn hypridle -c "$DIR/hypr/hypridle.conf"
        fi
        # Cairo rendering keeps Mesa's GL stack out of SwayNC, which saves memory.
        have swaync && ! running swaync && spawn env GSK_RENDERER=cairo swaync
        have waybar && ! running waybar && spawn waybar
        if have nwg-dock-hyprland && ! pgrep -u "$(id -u)" -f "$DOCK_RE" >/dev/null 2>&1; then
            spawn nwg-dock-hyprland -d -p bottom -i 44 -mb 10 -hd 20 -lp start -c fuzzel
        fi
        ;;
    stop)
        pkill -u "$(id -u)" -x waybar
        pkill -u "$(id -u)" -x swaync
        pkill -u "$(id -u)" -f "$DOCK_RE"
        if have hypridle; then
            pkill -u "$(id -u)" -x hypridle
            spawn hypridle
        fi
        ;;
    lock)
        running hyprlock && exit 0
        # Fall back to hyprlock's default config lookup if ours fails to load.
        hyprlock -c "$DIR/hyprlock/hyprlock.conf" || hyprlock
        ;;
    *)
        echo "usage: $0 start|stop|lock" >&2
        exit 2
        ;;
esac
