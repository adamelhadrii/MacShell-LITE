#!/bin/sh
# Usage: shell.sh start | stop | restart | lock
DIR="$HOME/.config/macshell"

have()    { command -v "$1" >/dev/null 2>&1; }
running() { pgrep -u "$(id -u)" -x "$1" >/dev/null 2>&1; }
LOGS="${XDG_STATE_HOME:-$HOME/.local/state}/macshell-glass"
mkdir -p "$LOGS"
export PATH="$HOME/.local/bin:$PATH"
# start detached, keeping each program's last output in $LOGS/<name>.log
spawn() {
    name="$1"
    name="${name##*/}"
    setsid -f "$@" >"$LOGS/$name.log" 2>&1
}

case "${1:-}" in
    start)
        # Two shells would fight over the bar, the dock and the notification service.
        if pgrep -u "$(id -u)" -f '^(qs|quickshell) -c MacShell' >/dev/null 2>&1; then
            echo "MacShell (Quickshell) is still running. Run install.sh --activate, then log out and back in." >&2
            exit 1
        fi
        # wallpaper daemon: awww, or swww (its old name) where only that is packaged
        if have awww-daemon; then running awww-daemon || spawn awww-daemon
        elif have swww-daemon; then running swww-daemon || spawn swww-daemon
        fi
        if have hypridle; then
            pkill -u "$(id -u)" -x hypridle
            spawn hypridle -c "$DIR/hypr/hypridle.conf"
        fi
        # glassd: dock, widgets, control centre, notifications, app grid
        # supervised: if glassd ever exits, record why in the log and start it again (at most 5 times)
        if [ -x "$HOME/.local/bin/glassd" ] && ! pgrep -u "$(id -u)" -f 'shell\.sh supervise' >/dev/null 2>&1; then
            setsid -f "$DIR/hypr/shell.sh" supervise >>"$LOGS/glassd.log" 2>&1
        fi
        have waybar && ! running waybar && spawn waybar
        # wallpaper picker: restores a video wallpaper and does "shuffle at login"
        [ -x "$HOME/.local/bin/mshellpaper" ] && spawn mshellpaper login glassd
        ;;
    supervise)
        # restart glassd if it ever exits; give up only after 5 exits in quick succession
        n=0
        while [ "$n" -lt 5 ]; do
            t=$(date +%s)
            "$HOME/.local/bin/glassd"
            rc=$?
            echo "$(date '+%F %T') glassd exited with status $rc"
            if [ $(($(date +%s) - t)) -gt 60 ]; then n=0; else n=$((n + 1)); fi
            sleep 1
        done
        ;;
    stop)
        pkill -u "$(id -u)" -f 'shell\.sh supervise'
        pkill -u "$(id -u)" -x waybar
        pkill -u "$(id -u)" -x glassd
        if have hypridle; then
            pkill -u "$(id -u)" -x hypridle
            spawn hypridle
        fi
        ;;
    restart)
        # from Settings: stop, then have Hyprland start the shell again so it outlives the caller
        "$DIR/hypr/shell.sh" stop
        # start skips anything still running, so wait (up to 5 s) until the old bar and glassd are gone
        n=0
        while { running waybar || running glassd; } && [ "$n" -lt 50 ]; do sleep 0.1; n=$((n + 1)); done
        if [ "$(hyprctl dispatch 'hl.dsp.no_op()' 2>/dev/null)" = ok ]; then
            hyprctl dispatch "hl.dsp.exec_cmd('$DIR/hypr/shell.sh start')" >/dev/null
        else
            hyprctl dispatch exec "$DIR/hypr/shell.sh start" >/dev/null
        fi
        ;;
    lock)
        running hyprlock && exit 0
        # a video wallpaper stops decoding while the lock screen hides it
        running glassd && glassd wall lock
        # Fall back to hyprlock's default config lookup if ours fails to load.
        hyprlock -c "$DIR/hyprlock/hyprlock.conf" || hyprlock
        running glassd && glassd wall unlock
        ;;
    *)
        echo "usage: $0 start|stop|restart|lock" >&2
        exit 2
        ;;
esac
