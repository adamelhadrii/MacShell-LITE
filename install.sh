#!/usr/bin/env bash
# MacShell-LITE installer. Safe to run repeatedly. Works with Hyprland on a Lua config (hyprland.lua) or on the
# classic one (hyprland.conf), on any distribution.
#
#   ./install.sh               link the configs (existing ones are backed up) and build glassd; switches nothing
#   ./install.sh --activate    also make Hyprland start this shell (your Hyprland config is backed up first)
#   ./install.sh --deactivate  take that out of your Hyprland config again
#   ./install.sh --missing     list what is not installed yet (see deps.sh)
set -euo pipefail

ROOT="$HOME/.config/macshell"
HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
CFG="$HOME/.config"
BACKUP="$ROOT/backups/$(date +%Y%m%d-%H%M%S)-$$"
MARK="macshell-glass"
LUA="$CFG/hypr/hyprland.lua"
CONF="$CFG/hypr/hyprland.conf"
LUA_LINE="dofile(os.getenv(\"HOME\") .. \"/.config/macshell/hypr/init.lua\") -- $MARK"
CONF_LINE="source = $ROOT/hypr/conf/init.conf # $MARK"

# shellcheck source=deps.sh
source "$HERE/deps.sh"

say()  { printf '%s\n' "$*"; }
die()  { printf 'error: %s\n' "$*" >&2; exit 1; }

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

hyprland_bin() { command -v Hyprland 2>/dev/null || command -v hyprland 2>/dev/null || true; }

verify_hypr() {  # does this Hyprland accept the config file $1?
    local bin
    bin="$(hyprland_bin)"
    [[ -n $bin ]] || return 0
    local out
    out="$("$bin" --verify-config -c "$1" 2>&1)" || true
    grep -qx 'config ok' <<< "$out"
}

# lua (hyprland.lua), classic (hyprland.conf) or none (Hyprland has never been started)
hypr_mode() {
    if [[ -f $LUA ]]; then echo lua
    elif [[ -f $CONF ]]; then echo classic
    else echo none
    fi
}

# ---- hyprland.conf: write the keybinds and rules in the syntax this Hyprland version takes ----
ENTRIES=()          # one per entry: its spellings, newest first, separated by \x1f
SEP=$'\x1f'
entry() { local IFS="$SEP"; ENTRIES+=("$*"); }

key() {  # key MODS KEY FLAGS DESCRIPTION DISPATCHER ARGS
    local mods="$1" k="$2" f="${3#-}" desc="$4" disp="$5" args="$6"
    entry "unbind = $mods, $k"
    if [[ -n $desc ]]; then
        entry "bind${f}d = $mods, $k, $desc, $disp, $args" "bind${f} = $mods, $k, $disp, $args" "bind = $mods, $k, $disp, $args"
    else
        entry "bind${f} = $mods, $k, $disp, $args" "bind = $mods, $k, $disp, $args"
    fi
}

line() { entry "$1"; }

wrule() {  # wrule NAME CLASS TITLE EFFECT...
    local cls="$2" title="$3" e new old newm="" oldm=""; shift 3
    [[ -n $cls ]]   && { newm+=", match:class $cls"; oldm+=", class:$cls"; }
    [[ -n $title ]] && { newm+=", match:title $title"; oldm+=", title:$title"; }
    for e in "$@"; do
        if [[ $e == *" "* ]]; then new="$e"; else new="$e on"; fi
        old="${e/border_size/bordersize}"
        entry "windowrule = $new$newm" "windowrule = $old$oldm" "windowrulev2 = $old$oldm"
    done
}

lrule() {  # lrule NAMESPACE EFFECT...
    local ns="^($1)\$" e; shift
    for e in "$@"; do
        case $e in
            blur)           entry "layerrule = blur on, match:namespace $ns" "layerrule = blur, $ns" ;;
            no_anim)        entry "layerrule = no_anim on, match:namespace $ns" "layerrule = noanim, $ns" ;;
            ignore_alpha*)  entry "layerrule = $e, match:namespace $ns" "layerrule = ignorealpha ${e#* }, $ns" "layerrule = ignorezero, $ns" ;;
        esac
    done
}

build_classic() {
    local out="$ROOT/hypr/conf/shell.conf" tmp e c picked skipped=0 fast=1
    local -a alts
    ENTRIES=()
    # shellcheck source=hypr/conf/entries.sh
    source "$ROOT/hypr/conf/entries.sh"
    shell_entries
    tmp="$(mktemp)"
    : > "$tmp"
    if [[ -z $(hyprland_bin) ]] || ! verify_hypr "$tmp"; then fast=2; fi   # no --verify-config: oldest spelling
    {
        printf '# Written by install.sh for %s. Run install.sh --activate again after a Hyprland upgrade.\n' \
            "$("$(hyprland_bin)" --version 2>/dev/null | head -n1 || echo Hyprland)"
        if ((fast == 2)); then
            for e in "${ENTRIES[@]}"; do IFS="$SEP" read -r -a alts <<< "$e"; printf '%s\n' "${alts[-1]}"; done
        else
            # first try the newest spelling of everything at once, then pick line by line
            for e in "${ENTRIES[@]}"; do IFS="$SEP" read -r -a alts <<< "$e"; printf '%s\n' "${alts[0]}"; done > "$tmp"
            if verify_hypr "$tmp"; then
                cat "$tmp"
            else
                say "  checking which syntax your Hyprland takes (about 20 seconds)" >&2
                for e in "${ENTRIES[@]}"; do
                    IFS="$SEP" read -r -a alts <<< "$e"
                    picked=""
                    for c in "${alts[@]}"; do
                        printf '%s\n' "$c" > "$tmp"
                        if verify_hypr "$tmp"; then picked="$c"; break; fi
                    done
                    if [[ -n $picked ]]; then printf '%s\n' "$picked"; else printf '# not supported here: %s\n' "${alts[0]}"; skipped=$((skipped + 1)); fi
                done
            fi
        fi
    } > "$out.new"
    rm -f -- "$tmp"
    mv -- "$out.new" "$out"
    ((skipped == 0)) || say "  $skipped keybinds or rules are not supported by this Hyprland version and were left out"
    cat > "$ROOT/hypr/conf/init.conf" <<EOF
# MacShell-LITE for hyprland.conf. Written by install.sh; sourced from the end of ~/.config/hypr/hyprland.conf.
source = $ROOT/hypr/conf/glass.conf
source = $ROOT/hypr/conf/shell.conf
source = $ROOT/hypr/user.conf
exec-once = $ROOT/hypr/shell.sh start
EOF
    [[ -f $ROOT/hypr/user.conf ]] || printf '# written by glassd Settings\n' > "$ROOT/hypr/user.conf"
}

warn_conflicts() {  # other bars and notification daemons started by the user's own config
    local f="$1" p lines
    lines="$(grep -v 'hl\.bind' "$f" 2>/dev/null)" || true
    for p in mako dunst swaync fnott hyprpanel ags eww quickshell; do
        # an autostart line (not a keybind) that runs the program itself, not just a path containing its name
        if grep -Eq "(^[[:space:]]*exec-once[[:space:]]*=|exec_cmd\().*(^|[[:space:]\"'(=&;])$p([[:space:]\"')&;]|\$)" <<< "$lines"; then
            say "  note: your Hyprland config starts $p; it may clash with MacShell-LITE's bar or notifications."
            say "        comment that line out if you see two bars or doubled notifications."
        fi
    done
}

activate_lua() {
    if grep -qxF -- "$LUA_LINE" "$LUA"; then say "Already activated."; return; fi
    backup copy "$LUA"
    cp -a -- "$LUA" "$LUA.tmp-$MARK"
    # MacShell (Quickshell) users: turn its autostart module off (reversibly); this shell loads last.
    sed -i "s|^require(\"macshell\")[[:space:]]*\$|-- [$MARK disabled] require(\"macshell\")|" "$LUA"
    [[ -z $(tail -c1 "$LUA") ]] || printf '\n' >> "$LUA"
    printf '%s\n' "$LUA_LINE" >> "$LUA"
    if ! verify_hypr "$LUA"; then
        mv -- "$LUA.tmp-$MARK" "$LUA"
        die "Hyprland rejected the edited config; hyprland.lua was restored unchanged"
    fi
    rm -f -- "$LUA.tmp-$MARK"
    warn_conflicts "$LUA"
}

activate_classic() {
    say "Writing keybinds and rules for your Hyprland version"
    build_classic
    if grep -qxF -- "$CONF_LINE" "$CONF"; then say "Already activated (keybinds refreshed)."; return; fi
    backup copy "$CONF"
    cp -a -- "$CONF" "$CONF.tmp-$MARK"
    [[ -z $(tail -c1 "$CONF") ]] || printf '\n' >> "$CONF"
    printf '%s\n' "$CONF_LINE" >> "$CONF"
    if ! verify_hypr "$CONF"; then
        mv -- "$CONF.tmp-$MARK" "$CONF"
        die "Hyprland rejected the edited config; hyprland.conf was restored unchanged. Details: Hyprland --verify-config -c $ROOT/hypr/conf/init.conf"
    fi
    rm -f -- "$CONF.tmp-$MARK"
    warn_conflicts "$CONF"
}

activate() {
    local missing
    missing="$(deps_missing build core)"
    [[ -z $missing ]] || die "not activating, these are missing: $(echo $missing) (run ./setup.sh to install them)"
    [[ -x $HOME/.local/bin/glassd ]] || die "glassd is not built yet; run ./install.sh first"
    case "$(hypr_mode)" in
        lua)     activate_lua ;;
        classic) activate_classic ;;
        none)    die "no Hyprland config yet: log into Hyprland once so it writes one, then run this again" ;;
    esac
    # one notification service at a time: glassd is it now
    systemctl --user mask swaync.service >/dev/null 2>&1 || true
    say "Activated. Log out and back in to start MacShell-LITE."
}

deactivate() {
    local done=0
    if [[ -f $LUA ]] && grep -q -- "-- $MARK\$" "$LUA"; then
        backup copy "$LUA"
        sed -i -e "\|\.config/macshell/hypr/init\.lua.*-- $MARK\$|d" -e "s|^-- \[$MARK disabled\] ||" "$LUA"
        done=1
    fi
    if [[ -f $CONF ]] && grep -q -- "# $MARK\$" "$CONF"; then
        backup copy "$CONF"
        sed -i "\|macshell/hypr/conf/init\.conf # $MARK\$|d" "$CONF"
        done=1
    fi
    if ((done)); then say "Deactivated. Log out and back in to return to your previous setup."
    else say "MacShell-LITE was not active in your Hyprland config."; fi
}

ACTION="${1:-install}"
case "$ACTION" in
    install|--activate|--deactivate) ;;
    --missing) deps_missing; exit 0 ;;
    -h|--help) sed -n '2,9p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) die "unknown option: $ACTION (try --help)" ;;
esac
[[ $EUID -ne 0 ]] || die "run as your own user, not root"
[[ $HERE == "$(cd -- "$ROOT" 2>/dev/null && pwd -P)" ]] || die "this folder must live at ~/.config/macshell (./setup.sh puts it there)"

if [[ $ACTION == --deactivate ]]; then deactivate; exit 0; fi

say "Linking configs"
link "$ROOT/waybar"                 "$CFG/waybar"
link "$ROOT/hyprlock/hyprlock.conf" "$CFG/hypr/hyprlock.conf"
chmod +x "$ROOT/hypr/shell.sh" "$ROOT/verify-ram.sh"
# MshellPaper, the wallpaper picker (Ctrl + Alt + W): a Quickshell config plus its launcher
if [[ -d $ROOT/mshellpaper ]]; then
    chmod +x "$ROOT/mshellpaper/mshellpaper" "$ROOT"/mshellpaper/scripts/*.sh "$ROOT"/mshellpaper/wall/*.py
    link "$ROOT/mshellpaper" "$CFG/quickshell/MshellPaper"
    link "$ROOT/mshellpaper/mshellpaper" "$HOME/.local/bin/mshellpaper"
fi

if [[ -z $(deps_missing build) ]]; then
    say "Building glassd"
    make -s -C "$ROOT/glassd" install || die "glassd did not build"
fi
# MacShell's rounded font, copied from your own MacShell if it is installed
FONTS="$CFG/quickshell/MacShell/assets/fonts"
if [[ -d $FONTS ]]; then
    mkdir -p "$HOME/.local/share/fonts/open-runde"
    cp -u "$FONTS"/*.otf "$HOME/.local/share/fonts/open-runde/"
    fc-cache "$HOME/.local/share/fonts" >/dev/null 2>&1 || true
fi

if [[ $ACTION == --activate ]]; then activate; exit 0; fi

MISSING="$(deps_missing)"
if [[ -n $MISSING ]]; then
    say ""
    say "Not installed yet: $(echo $MISSING)"
    say "Run ./setup.sh to install them with your package manager."
else
    say ""
    say "Everything is installed. Start the shell with: ~/.config/macshell/install.sh --activate"
fi
