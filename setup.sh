#!/usr/bin/env bash
# MacShell Glass: one script for the whole switch.
#
#   ./setup.sh          install packages, copy the configs, switch from MacShell, offer to reboot
#   ./setup.sh check    after the reboot: RAM report and a screenshot
#   ./setup.sh undo     switch back
set -euo pipefail

SRC="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
ROOT="$HOME/.config/macshell"
PARTS=(hypr waybar nwg-dock-hyprland swaync fuzzel hyprlock install.sh verify-ram.sh)

say() { printf '%s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
ask() { local reply; read -r -p "$1 [y/N] " reply || return 1; [[ $reply == [yY]* ]]; }

offer_reboot() {
    if ask "Reboot now? Save your work first."; then
        systemctl reboot
    else
        say "Reboot when you are ready."
    fi
}

copy_configs() {
    local file stamp
    mkdir -p "$ROOT"
    if [[ $SRC == "$(cd -- "$ROOT" && pwd -P)" ]]; then return; fi
    stamp="$ROOT/backups/$(date +%Y%m%d-%H%M%S)-setup"
    while IFS= read -r file; do
        # keep a copy of anything you have edited since the last run
        if [[ -f $ROOT/$file ]] && ! cmp -s "$SRC/$file" "$ROOT/$file"; then
            mkdir -p "$stamp/$(dirname -- "$file")"
            cp -p -- "$ROOT/$file" "$stamp/$file"
            say "  backed up your $file"
        fi
        mkdir -p "$ROOT/$(dirname -- "$file")"
        cp -p -- "$SRC/$file" "$ROOT/$file"
    done < <(cd -- "$SRC" && find "${PARTS[@]}" -type f)
}

setup() {
    local list
    local -a missing=()
    command -v pacman >/dev/null || die "this script is for Arch Linux"
    copy_configs

    list="$("$ROOT/install.sh" --missing)"
    if [[ -n $list ]]; then
        mapfile -t missing <<< "$list"
        say "Installing: ${missing[*]}"
        sudo pacman -S --needed "${missing[@]}" ||
            die "package install failed. After a 404, run 'sudo pacman -Syu', then run this again."
    fi

    say ""
    say "Switching turns off these MacShell features: desktop icons, widgets, video wallpaper,"
    say "wallpaper picker, clipboard and emoji search, Settings, Alt+Tab switcher, Print screenshot."
    if ! ask "Switch from MacShell now?"; then
        say "Packages and configs are in place. Nothing was switched."
        return
    fi
    "$ROOT/install.sh" --activate
    say ""
    say "After the reboot, run: $SRC/setup.sh check"
    offer_reboot
}

check() {
    local report="$HOME/macshell-glass-ram.txt" shot="$HOME/macshell-glass.png" status=0
    [[ -x $ROOT/verify-ram.sh ]] || die "run ./setup.sh first"

    "$ROOT/verify-ram.sh" | tee "$report" || status=$?
    if ((status == 2)); then
        die "the new shell is not fully running. Run ./setup.sh, reboot, then check again."
    fi

    say ""
    say "Press Super+N now to open the Control Center. Screenshot in 5 seconds."
    sleep 5
    grim "$shot"
    say ""
    say "RAM report: $report"
    say "Screenshot: $shot"
    say ""
    say "Still to try by hand:"
    say "  Super+Space   launcher"
    say "  Super+L       lock, then unlock with your password"
    say "  Close the lid, reopen it, and make sure it is locked"
}

undo() {
    [[ -x $ROOT/install.sh ]] || die "nothing to undo"
    "$ROOT/install.sh" --deactivate
    offer_reboot
}

[[ $EUID -ne 0 ]] || die "run as your own user, not root"
case "${1:-setup}" in
    setup) setup ;;
    check) check ;;
    undo)  undo ;;
    -h|--help) sed -n '2,6p' "${BASH_SOURCE[0]}" ;;
    *) die "unknown command: $1 (try --help)" ;;
esac
