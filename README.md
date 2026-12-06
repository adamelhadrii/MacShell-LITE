# MacShell-LITE

A lightweight take on [MacShell](https://github.com/0-ss/MacShell) for Hyprland, without Quickshell.
Waybar draws the menu bar. One small C program, `glassd`, does everything else.

![MacShell-LITE: Now Playing widget with synced lyrics, About This Computer and the dock](assets/demo.gif)

- Magnifying dock with smart hide, right-click menus, unread badges and a Downloads stack
- Desktop widgets with an editor: clock, calendar, now playing with lyrics, weather, batteries, notes, picture
- Spotlight: apps, files, actions, clipboard history, emoji, timers and web search
- Mission Control, Alt+Tab switcher, hot corners
- Control Center, notifications and Notification Center
- Screenshots and screen recording, colour picker, copy text from the screen
- Wi-Fi and Bluetooth menus, sound output picker, battery alerts and Low Power Mode
- Settings and About This Computer windows
- Liquid glass using Hyprland's acrylic blur

See [What's new in v3](#whats-new-in-v3) for the full list.

## Memory

Measured on one laptop (Intel UHD, two screens). MacShell was measured the same day with a still wallpaper and three widgets.

| | MacShell-LITE | MacShell |
|---|---|---|
| RSS | about 152 MB | about 640 MB |
| PSS | about 72 MB | about 570 MB |
| Graphics memory held by the shell | none | about 815 MB |

Compositor memory is not included in either column. These numbers are from the first version; v3 has not
been measured the same way yet.

## Install

Arch Linux, Hyprland 0.57 or newer with a Lua config (`~/.config/hypr/hyprland.lua`).

```
git clone https://github.com/adamelhadrii/MacShell-LITE.git
cd MacShell-LITE
./setup.sh          # install packages, build, switch, reboot
./setup.sh check    # after the reboot: memory report and screenshot
./setup.sh undo     # switch back
```

The scripts install into `~/.config/macshell` and edit `hyprland.lua` (a backup is kept).
If MacShell is installed, its dock pins, widget layout, input settings, font and About details are reused.
Without it you start with an empty widget layout (add widgets in Settings > Widgets) and the system sans-serif font.

## Keys

| Keys | Action |
|---|---|
| Super+Space | Spotlight |
| Super+V | Clipboard history |
| Super+. | Emoji and symbols |
| Super+N | Control Center |
| Super+Tab | Mission Control (Super+Ctrl+Tab: all desktops), or swipe up with three fingers |
| Alt+Tab | Switch apps |
| Super+L | Lock |
| Super+Alt+3 / 4 / 5 / 6 | Screenshot of the screen / a selection / toolbar and recording / a window |
| Print | Screenshot of a selection |
| Super+Shift+C | Pick a colour from the screen |
| Super+Shift+T | Copy text from the screen |
| Super+Ctrl+D | Show Desktop |
| Super+Shift+Escape | Shut down dialog |
| Super+/ | Keyboard shortcuts cheat sheet |
| Super+Shift+V | Float or tile the window (was Super+V) |

## Status

Run on one machine only. Not tested: joining a new password-protected Wi-Fi network, pairing a
Bluetooth device, many individual Settings controls, and a fresh machine without MacShell.

Missing compared with MacShell: wallpaper picker, minimise animation and desktop icons.

## What's new in v3

**Dock**
- Right-click an app: its open windows, the app's own actions, Keep in Dock, Hide, Show All Windows, Quit.
  Middle-click opens a new window. Right-click the Trash to empty it.
- Unread badges from notifications, cleared when you switch to the app.
- Drop files on an app icon to open them with it, or on the Trash to delete them.
- Downloads stack (`dock.downloads`), with Quick Look on Space.

**Windows and desktops**
- Mission Control (`glassd overview`): live thumbnails, desktop strip, drag a window to another desktop.
- Alt+Tab switcher with one icon per app; the Chromebook overview key works too.
- Hot corners (`corners.tl/tr/bl/br`; defaults: bottom left Mission Control, bottom right Show Desktop).
- App menu on the bar's app name: Hide, Hide Others, Show All, Keep on Top, Quit, Force Quit.
- Picture in Picture windows float above everything in the bottom right corner.

**Spotlight** (replaces the app grid)
- Apps, files, actions, clipboard history with pins (Ctrl+P), emoji search.
- Timers and reminders ("timer 5m tea", "remind me in 10m …").
- Web prefixes: `yt`, `gh`, `wiki`, `maps`, `aur`, `aw`, `g`, `tr`.
- Quick Look on file results (Ctrl+Y): images, text, PDF pages, video frames.

**Notifications**
- Rewritten banners: app avatars, action buttons, sounds, per-app mute.
- Notification Center with calendar, grouped notifications and widgets (batteries, weather). The clock and
  the bell open it; the bell shows an unread dot or a moon in Do Not Disturb.
- Scheduled Do Not Disturb, and Do Not Disturb while a window is fullscreen.

**Screen tools**
- Screenshots like macOS (`glassd shot full|area|window|menu`), floating thumbnail you can drag out,
  toolbar with options, screen recording with wf-recorder and a stop button in the bar.
- Colour picker with a swatch notification and recent colours (hex, rgb or hsl).
- Copy text from the screen (Live Text, via tesseract).
- Share the current Wi-Fi network as a QR code from the Wi-Fi menu.

**Control Center and menu bar**
- Smaller Control Center, plus Low Power, Record, Colour picker and Microphone tiles.
- Volume, brightness, microphone and Caps Lock popups.
- Sound menu: output picker (unplugged ports hidden) and per-app volume.
- Battery menu, Bluetooth device battery levels, and a rewritten Bluetooth menu that finds and pairs new devices.
- Orange and green privacy dots while the microphone or camera is in use.
- Input sources with a bar badge (Alt+Shift to switch).
- Tray icons sit in the bar directly, with no drawer.

**Power**
- Battery alerts at 20, 10 and 5 %, full-charge alert, plug-in sounds.
- Low Power Mode through power-profiles-daemon, switched on by itself at 20 %.
- macOS-style shut down, restart, log out and sleep dialog with a 60 second countdown.
- Lock Screen settings: display off on battery and on power, require password.

**Widgets**
- Widget editor: right-click a widget or `glassd widgets edit`. Drag to move, resize, remove,
  or add from a gallery with live previews.
- New widgets: Now Playing (cover art, synced lyrics, seek bar), Weather, Batteries, Notes.
- Widgets appear on screens plugged in after start.

**Settings**
- Rebuilt in MacShell's System Settings look with search and 20 panes.
- New panes and options: Screenshots, Screen Time, hot corners, Night Shift schedule (sunset to sunrise or
  custom), muted apps, default apps, login items, storage bar in About, wallpaper rotation and accent colour.

**Under the hood**
- Video wallpapers pause when covered; memory is handed back after windows close.
- New dependencies, installed by `setup.sh`: wayland-protocols, curl, cliphist, wtype, libpulse, upower,
  libcanberra, sound-theme-freedesktop, wf-recorder, hyprpicker, tesseract, qrencode, poppler, ffmpeg,
  zenity, power-profiles-daemon.

## Credit

The design, layout and Settings structure follow MacShell by Rickky (MIT). See `THIRD_PARTY.md`.

## License

MIT, see [LICENSE](LICENSE). Third-party credits are in [THIRD_PARTY.md](THIRD_PARTY.md).
