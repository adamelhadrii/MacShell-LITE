#!/usr/bin/env bash
# MacShell-LITE: one script for the whole setup, on Arch, Fedora, Debian/Ubuntu, openSUSE and Void
# (and their derivatives), with any Hyprland.
#
#   ./setup.sh          install what is missing, copy the configs, build glassd, switch shells, offer to log out
#   ./setup.sh check    after logging back in: RAM report and a screenshot
#   ./setup.sh undo     switch back
set -euo pipefail

SRC="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
ROOT="$HOME/.config/macshell"
PARTS=(hypr waybar glassd hyprlock mshellpaper install.sh deps.sh verify-ram.sh)

# shellcheck source=deps.sh
source "$SRC/deps.sh"

say() { printf '%s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
ask() { local reply; read -r -p "$1 [y/N] " reply || return 1; [[ $reply == [yY]* ]]; }

offer_logout() {
    if ask "Log out now to start MacShell-LITE? Save your work first."; then
        if [[ $(hyprctl dispatch 'hl.dsp.no_op()' 2>/dev/null) == ok ]]; then hyprctl dispatch 'hl.dsp.exit()' >/dev/null
        else hyprctl dispatch exit >/dev/null
        fi
    else
        say "Log out and back in when you are ready."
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
    done < <(cd -- "$SRC" && find "${PARTS[@]}" -type f ! -name glassd ! -name 'ext-idle-notify-v1-*' ! -path 'hypr/user.*' ! -path 'hypr/conf/shell.conf')
}

# Fedora keeps several Hyprland tools (swww, cliphist, hyprsunset...) in the solopasha/hyprland COPR
offer_copr() {
    local pm="$1"; shift
    [[ $pm == dnf && $# -gt 0 ]] || return 1
    local enabled
    enabled="$(dnf -q copr list 2>/dev/null)" || true
    grep -q 'solopasha/hyprland' <<< "$enabled" && return 1
    say ""
    say "Fedora's own repositories lack: $*"
    say "The community COPR solopasha/hyprland has them."
    ask "Enable that COPR?" || return 1
    sudo dnf install -y dnf-plugins-core >/dev/null 2>&1 || true
    sudo dnf copr enable -y solopasha/hyprland
}

install_missing() {
    local pm="$1" name pkgs line
    local -a missing=() install=() unavailable=() hard=()
    mapfile -t missing < <(deps_missing)
    ((${#missing[@]})) || { say "Everything MacShell-LITE uses is already installed."; return; }

    if [[ -z $pm ]]; then
        say "No supported package manager found (pacman, dnf, apt, zypper, xbps). Install these yourself:"
        printf '  %s\n' "${missing[@]}"
        return
    fi
    say "Looking up packages for: ${missing[*]}"
    [[ $pm == apt ]] && deps_refresh apt
    resolve() {
        install=(); unavailable=()
        while read -r name pkgs; do
            if [[ -n $pkgs ]]; then install+=($pkgs); else unavailable+=("$name"); fi
        done < <(deps_resolve "$pm" "${missing[@]}")
    }
    resolve
    if offer_copr "$pm" "${unavailable[@]}"; then resolve; fi

    if ((${#install[@]})); then
        say ""
        say "Installing: ${install[*]}"
        deps_install_cmd "$pm" "${install[@]}" ||
            die "the package install failed.$([[ $pm == pacman ]] && echo " After a 404, run 'sudo pacman -Syu', then run this again.")"
    fi
    for name in "${unavailable[@]}"; do
        [[ $name == font-symbols ]] && deps_symbols_font && say "  downloaded the Nerd Fonts symbols font" && continue
        [[ $(deps_need "$name") == extra ]] || hard+=("$name")
    done
    if ((${#hard[@]})); then
        say ""
        say "Your distribution's repositories do not have: ${hard[*]}"
        [[ " ${hard[*]} " == *" hyprland "* ]] &&
            say "Install Hyprland first: https://wiki.hypr.land/Getting-Started/Installation/"
        die "install those, then run ./setup.sh again"
    fi
}

check_versions() {
    if ! pkg-config --atleast-version=1.27 wayland-protocols 2>/dev/null; then
        die "wayland-protocols is older than 1.27 (glassd needs ext-idle-notify). Your distribution is too old."
    fi
}

report_extras() {
    local -a off=()
    mapfile -t off < <(deps_missing extra)
    ((${#off[@]})) || return 0
    say ""
    say "Not available here, so a few extras stay off: ${off[*]}"
    say "  (wallpaper=wallpaper picker, cliphist=clipboard history, hyprsunset=Night Shift,"
    say "   hyprpicker=colour picker, tesseract=Live Text, wf-recorder=screen recording)"
}

setup() {
    local pm
    pm="$(deps_pm)"
    say "MacShell-LITE setup on $(deps_distro)"
    command -v Hyprland >/dev/null 2>&1 || command -v hyprland >/dev/null 2>&1 ||
        say "(Hyprland is not installed yet; it will be installed too if your distribution has it.)"
    copy_configs
    install_missing "$pm"
    check_versions
    "$ROOT/install.sh"
    report_extras

    say ""
    if [[ -d $HOME/.config/quickshell/MacShell ]]; then
        say "Switching turns off MacShell and these of its features: desktop icons, video wallpaper,"
        say "wallpaper picker and minimise animation."
    fi
    if ! ask "Make Hyprland start MacShell-LITE at login now?"; then
        say "Everything is in place. Switch later with: ~/.config/macshell/install.sh --activate"
        return
    fi
    "$ROOT/install.sh" --activate
    say ""
    say "After logging back in, run: $SRC/setup.sh check"
    offer_logout
}

check() {
    local report="$HOME/macshell-lite-ram.txt" shot="$HOME/macshell-lite.png" status=0
    [[ -x $ROOT/verify-ram.sh ]] || die "run ./setup.sh first"

    "$ROOT/verify-ram.sh" | tee "$report" || status=$?
    if ((status == 2)); then
        die "the new shell is not fully running. Run ./setup.sh, log out and in, then check again."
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
    say "  Super+Space   Spotlight"
    say "  Super+Tab     Mission Control"
    say "  Super+L       lock, then unlock with your password"
}

undo() {
    [[ -x $ROOT/install.sh ]] || die "nothing to undo"
    "$ROOT/install.sh" --deactivate
    offer_logout
}

[[ $EUID -ne 0 ]] || die "run as your own user, not root"
case "${1:-setup}" in
    setup) setup ;;
    check) check ;;
    undo)  undo ;;
    -h|--help) sed -n '2,7p' "${BASH_SOURCE[0]}" ;;
    *) die "unknown command: $1 (try --help)" ;;
esac
