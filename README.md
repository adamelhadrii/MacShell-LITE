# MacShell Glass

A macOS Tahoe-style desktop shell for Hyprland without Quickshell: Waybar, nwg-dock-hyprland,
SwayNC, Fuzzel and hyprlock, with blur done by the compositor.

Arch Linux, Hyprland 0.57 with a Lua config (`~/.config/hypr/hyprland.lua`).

```
git clone https://github.com/adamelhadrii/macshell-glass.git
cd macshell-glass
./setup.sh          # install, switch, reboot
./setup.sh check    # after the reboot: RAM report and screenshot
./setup.sh undo     # switch back
```

## Keys

| Keys | Action |
|---|---|
| Super+Space | Launcher |
| Super+L | Lock |
| Super+N | Control Center |

## Status

Not yet run on a live desktop. The configs parse and the lock screen renders, but the bar, dock,
Control Center, launcher and the 90 MB idle RAM target are untested.

`hypr/*.conf` are hyprlang reference copies. Hyprland 0.57 does not load them; the `.lua` files are live.
