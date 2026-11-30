#!/usr/bin/env bash
# MacShell Glass installer. Safe to run repeatedly.
#
#   ./install.sh               link the configs (existing ones are backed up); changes nothing that is running
#   ./install.sh --activate    also make Hyprland load this shell instead of MacShell (Quickshell)
#   ./install.sh --deactivate  put hyprland.lua back the way it was
#   ./install.sh --missing     list the packages that are not installed
set -euo pipefail

ROOT="$HOME/.config/macshell"
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
CFG="$HOME/.config"
BACKUP="$ROOT/backups/$(date +%Y%m%d-%H%M%S)-$$"
MARK="macshell-glass"
LUA="$CFG/hypr/hyprland.lua"
LUA_LINE="dofile(os.getenv(\"HOME\") .. \"/.config/macshell/hypr/init.lua\") -- $MARK"

REQUIRED=(hyprland waybar nwg-dock-hyprland swaync fuzzel hyprlock hypridle
          inter-font ttf-jetbrains-mono-nerd ttf-nerd-fonts-symbols
          wireplumber networkmanager bluez-utils brightnessctl
          grim slurp wl-clipboard libnotify awww kitty)

say()  { printf '%s\n' "$*"; }
die()  { printf 'error: %s\n' "$*" >&2; exit 1; }

missing_packages() {
    local p
    command -v pacman >/dev/null || return 0
    for p in "${REQUIRED[@]}"; do
        pacman -Qq "$p" >/dev/null 2>&1 || printf '%s\n' "$p"
    done
}

backup() {  # move or copy $1 into this run's backup folder
    local mode="$1" path="$2" rel
    rel="${path#"$HOME"/}"
    mkdir -p "$BACKUP/$(dirname -- "$rel")"
    if [[ $mode == move ]]; then mv -- "$path" "$BACKUP/$rel"; else cp -a -- "$path" "$BACKUP/$rel"; fi
    say "  backed up ~/$rel -> ${BACKUP/#"$HOME"/\~}/$rel"
}

link() {  # link SOURCE DEST
    local src="$1" dst="$2"
    [[ -e $src ]] || die "missing source: $src"
    if [[ -L $dst && $(readlink -- "$dst") == "$src" ]]; then
        say "  ok    ${dst/#"$HOME"/\~}"
        return
    fi
    if [[ -e $dst || -L $dst ]]; then backup move "$dst"; fi
    mkdir -p "$(dirname -- "$dst")"
    ln -s -- "$src" "$dst"
    say "  link  ${dst/#"$HOME"/\~}"
}

seed_dock_pins() {
    local file="${XDG_CACHE_HOME:-$HOME/.cache}/nwg-dock-pinned" app dir
    if [[ -e $file ]]; then say "  keeping your existing dock pins"; return; fi
    mkdir -p "$(dirname -- "$file")"
    : > "$file"
    for app in org.gnome.Nautilus chromium kitty discord spotify com.anthropic.Claude; do
        for dir in "$HOME/.local/share/applications" /usr/share/applications; do
            if [[ -f $dir/$app.desktop ]]; then printf '%s\n' "$app" >> "$file"; break; fi
        done
    done
    say "  pinned to dock: $(tr '\n' ' ' < "$file")"
}

verify_hypr() {
    command -v Hyprland >/dev/null || return 0
    Hyprland --verify-config -c "$1" 2>&1 | grep -q '^config ok$'
}

activate() {
    local missing
    missing="$(missing_packages)"
    [[ -z $missing ]] || die "not activating, packages are missing: $(echo $missing)"
    [[ -f $LUA ]] || die "no ~/.config/hypr/hyprland.lua found"

    if grep -qxF -- "$LUA_LINE" "$LUA"; then say "Already activated."; return; fi
    backup copy "$LUA"
    cp -a -- "$LUA" "$LUA.tmp-$MARK"
    # Disable MacShell's autostart module (reversibly), then load this shell last.
    sed -i "s|^require(\"macshell\")[[:space:]]*\$|-- [$MARK disabled] require(\"macshell\")|" "$LUA"
    [[ -z $(tail -c1 "$LUA") ]] || printf '\n' >> "$LUA"
    printf '%s\n' "$LUA_LINE" >> "$LUA"
    if ! verify_hypr "$LUA"; then
        mv -- "$LUA.tmp-$MARK" "$LUA"
        die "Hyprland rejected the edited config; hyprland.lua was restored unchanged"
    fi
    rm -f -- "$LUA.tmp-$MARK"
    say "Activated. Log out and back in to switch shells."
}

deactivate() {
    [[ -f $LUA ]] || die "no ~/.config/hypr/hyprland.lua found"
    backup copy "$LUA"
    sed -i -e "\|\.config/macshell/hypr/init\.lua.*-- $MARK\$|d" -e "s|^-- \[$MARK disabled\] ||" "$LUA"
    say "Deactivated. Log out and back in to return to your previous shell."
}

ACTION="${1:-install}"
case "$ACTION" in
    install|--activate|--deactivate) ;;
    --missing) missing_packages; exit 0 ;;
    -h|--help) sed -n '2,8p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) die "unknown option: $ACTION (try --help)" ;;
esac
[[ $EUID -ne 0 ]] || die "run as your own user, not root"
[[ $HERE == "$(cd -- "$ROOT" && pwd -P)" ]] || die "this folder must live at ~/.config/macshell"

if [[ $ACTION == --deactivate ]]; then deactivate; exit 0; fi

say "Linking configs"
link "$ROOT/waybar"                 "$CFG/waybar"
link "$ROOT/swaync"                 "$CFG/swaync"
link "$ROOT/fuzzel"                 "$CFG/fuzzel"
link "$ROOT/nwg-dock-hyprland"      "$CFG/nwg-dock-hyprland"
link "$ROOT/hyprlock/hyprlock.conf" "$CFG/hypr/hyprlock.conf"
chmod +x "$ROOT/hypr/shell.sh" "$ROOT/verify-ram.sh"
seed_dock_pins

if [[ $ACTION == --activate ]]; then activate; fi

MISSING="$(missing_packages)"
if [[ -n $MISSING ]]; then
    say ""
    say "Missing packages. Install them with:"
    say "  sudo pacman -S --needed $(echo $MISSING)"
elif [[ $ACTION == install ]]; then
    say ""
    say "All packages present. Switch shells with: ~/.config/macshell/install.sh --activate"
fi
