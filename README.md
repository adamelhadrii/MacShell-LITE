# MacShell Light

A lightweight take on [MacShell](https://github.com/0-ss/MacShell) for Hyprland, without Quickshell.
Waybar draws the menu bar. One small C program, `glassd`, does everything else.

- Magnifying dock with smart hide
- Desktop widgets: clock, calendar, now playing, picture
- Control Center, notifications, app grid
- Wi-Fi and Bluetooth menus
- Settings and About This Computer windows
- Liquid glass using Hyprland's acrylic blur

## Memory

Measured on one laptop (Intel UHD, two screens). MacShell was measured the same day with a still wallpaper and three widgets.

| | MacShell Light | MacShell |
|---|---|---|
| RSS | about 152 MB | about 640 MB |
| PSS | about 72 MB | about 570 MB |
| Graphics memory held by the shell | none | about 815 MB |

Compositor memory is not included in either column.

## Install

Arch Linux, Hyprland 0.57 or newer with a Lua config (`~/.config/hypr/hyprland.lua`).

```
git clone https://github.com/adamelhadrii/macshell-glass.git
cd macshell-glass
./setup.sh          # install packages, build, switch, reboot
./setup.sh check    # after the reboot: memory report and screenshot
./setup.sh undo     # switch back
```

The scripts install into `~/.config/macshell` and edit `hyprland.lua` (a backup is kept).
If MacShell is installed, its dock pins, widget layout, input settings, font and About details are reused.
Without it there are no desktop widgets and the font falls back to Inter.

## Keys

| Keys | Action |
|---|---|
| Super+Space | App grid |
| Super+N | Control Center |
| Super+L | Lock |
| Print | Screenshot a region to the clipboard |

## Status

Run on one machine only. Not tested: joining a new password-protected Wi-Fi network, connecting a
Bluetooth device, most individual Settings controls, the lock screen on the live desktop, and a fresh
machine without MacShell.

Missing compared with MacShell: wallpaper picker, Alt+Tab switcher, minimise animation, desktop icons,
clipboard history and emoji search.

## Credit

The design, layout and Settings structure follow MacShell by Rickky (MIT). See `THIRD_PARTY.md`.
