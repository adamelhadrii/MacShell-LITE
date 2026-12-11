# The MacShell-LITE keybinds and rules for hyprland.conf, sourced by install.sh.
# Hyprland renamed rule and bind syntax several times; each entry lists its spellings, newest first.
# install.sh keeps the first spelling that `Hyprland --verify-config` accepts and skips an entry none fits.
#   bindings: key  MODS  KEY  FLAGS  DESCRIPTION  DISPATCHER  ARGS     (FLAGS like "el"; "-" for none)
#   window rules: wrule  NAME  "CLASS"  "TITLE"  EFFECT...
#   layer rules: lrule  NAMESPACE  EFFECT...
G="~/.local/bin/glassd"
SH="~/.config/macshell/hypr/shell.sh"
ifg() { printf 'pgrep -x glassd >/dev/null && %s %s || %s' "$G" "$1" "$2"; }   # glassd, or a plain fallback

shell_entries() {
    key SUPER        Space       - "Spotlight"                       exec "$G spotlight"
    key SUPER        V           - "Clipboard history"               exec "$G spotlight clipboard"
    key SUPER        period      - "Emoji & symbols"                 exec "$G spotlight emoji"
    key "SUPER SHIFT" V          - "Float or tile the window"        togglefloating ""
    key SUPER        L           - "Lock screen"                     exec "$SH lock"
    key SUPER        N           - "Control Center"                  exec "$G cc"
    key ""           XF86Search  - "Spotlight"                       exec "$G spotlight"
    key ""           XF86Sleep   - "Lock screen"                     exec "$SH lock"
    key ""           Print       - "Screenshot of a selection"       exec "$G shot area"
    key SHIFT        Print       - "Screenshot toolbar"              exec "$G shot menu"
    key "SUPER ALT"  3           - "Screenshot of the whole screen"  exec "$G shot full"
    key "SUPER ALT"  4           - "Screenshot of a selection"       exec "$G shot area"
    key "SUPER ALT"  5           - "Screenshot & recording toolbar"  exec "$G shot menu"
    key "SUPER ALT"  6           - "Screenshot of a window"          exec "$G shot window"
    local k
    for k in XF86LaunchA XF86LaunchB; do
        key CTRL         "$k" - "Screenshot of the whole screen"  exec "$G shot full"
        key "CTRL SHIFT" "$k" - "Screenshot & recording toolbar"  exec "$G shot menu"
        key ""           "$k" - "Switch apps"                     exec "pgrep -x glassd >/dev/null && $G switcher key"
    done
    key SUPER        Tab         - "Mission Control"                 exec "$G overview"
    key "SUPER CTRL" Tab         - "Mission Control (all desktops)"   exec "$G overview all"
    key ""  XF86AudioRaiseVolume  el "Volume up"        exec "$(ifg 'volume up' 'wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+')"
    key ""  XF86AudioLowerVolume  el "Volume down"      exec "$(ifg 'volume down' 'wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-')"
    key ""  XF86AudioMute         el "Volume mute"      exec "$(ifg 'volume mute' 'wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle')"
    key ""  XF86MonBrightnessUp   el "Brightness up"    exec "$(ifg 'brightness up' 'brightnessctl -c backlight -e4 -n2 set 5%+')"
    key ""  XF86MonBrightnessDown el "Brightness down"  exec "$(ifg 'brightness down' 'brightnessctl -c backlight -e4 -n2 set 5%-')"
    key ""  XF86AudioMicMute      l  "Mute the microphone" exec "$(ifg 'mic mute' 'wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle')"
    key ""  Caps_Lock             nri ""                exec "$G caps"
    key "SUPER CTRL"  D          - "Show Desktop"                    exec "$G desktop"
    key "SUPER SHIFT" Escape     - "Shut down…"                      exec "$G power off"
    key "SUPER ALT"   M          - "Minimise window"                 exec "$G minimize"
    key "CTRL ALT"    W          - "Wallpaper picker"                exec "~/.local/bin/mshellpaper toggle"
    key SUPER         slash      - "Keyboard shortcuts"              exec "$G keys"
    key "SUPER SHIFT" C          - "Pick a color from the screen"    exec "$G color"
    key "SUPER SHIFT" T          - "Copy text from the screen"       exec "$G text"
    key ALT           Tab        e "Switch apps"                     exec "pgrep -x glassd >/dev/null && $G switcher next"
    key "ALT SHIFT"   Tab        e "Switch apps"                     exec "pgrep -x glassd >/dev/null && $G switcher prev"

    # three-finger swipe up: Mission Control (Hyprland 0.51 and newer)
    line "gesture = 3, up, dispatcher, exec, $G overview"

    wrule settings '^(glassd)$' '^(Settings)$'           float center "size 780 580" "rounding 12" "border_size 0"
    wrule about    '^(glassd)$' '^(About This Computer)$' float center "rounding 18" "border_size 0"
    wrule pip      ''           '^([Pp]icture[ -]in[ -][Pp]icture)$' float pin "size 480 270"

    local ns
    for ns in waybar glassd-dock glassd-widgets glassd-panel glassd-popup glassd-spot glassd-osd glassd-switch \
              glassd-menu glassd-thumb glassd-shotbar glassd-stack glassd-keys glassd-wedit; do
        lrule "$ns" blur "ignore_alpha 0.05"
    done
    for ns in glassd-menu glassd-dock glassd-osd glassd-switch glassd-spot glassd-stack glassd-overview glassd-minfx glassd-desktop; do
        lrule "$ns" no_anim
    done
}
