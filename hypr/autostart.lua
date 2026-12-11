-- Autostart and keybinds.
local sh = os.getenv("HOME") .. "/.config/macshell/hypr/shell.sh"
local glassd = os.getenv("HOME") .. "/.local/bin/glassd"

hl.on("hyprland.start", function()
    hl.exec_cmd(sh .. " start")
end)

local function rebind(keys, cmd, desc)
    pcall(hl.unbind, keys)
    hl.bind(keys, hl.dsp.exec_cmd(cmd), desc and { description = desc } or nil)
end

rebind("SUPER + Space", glassd .. " spotlight", "Spotlight")
-- MacShell's clipboard and emoji shortcuts. Super+V used to float the window: that moves to Super+Shift+V.
rebind("SUPER + V", glassd .. " spotlight clipboard", "Clipboard history")
rebind("SUPER + period", glassd .. " spotlight emoji", "Emoji & symbols")
hl.bind("SUPER + SHIFT + V", hl.dsp.window.float({ action = "toggle" }), { description = "Float or tile the window" })
rebind("SUPER + L", sh .. " lock", "Lock screen")
rebind("SUPER + N", glassd .. " cc", "Control Center")

-- Laptop keys that the stock config points at Quickshell
rebind("XF86Search", glassd .. " spotlight", "Spotlight")
rebind("XF86Sleep", sh .. " lock", "Lock screen")
-- Screenshots like macOS (Super+Shift+number already moves windows, so Super+Alt):
-- Super+Alt+3 whole screen, 4 selection, 5 toolbar (also stops a recording), 6 a window.
-- Chromebook: Ctrl+Overview key whole screen, Ctrl+Shift+Overview key the toolbar.
rebind("PRINT", glassd .. " shot area", "Screenshot of a selection")
rebind("SHIFT + PRINT", glassd .. " shot menu", "Screenshot toolbar")
rebind("SUPER + ALT + 3", glassd .. " shot full", "Screenshot of the whole screen")
rebind("SUPER + ALT + 4", glassd .. " shot area", "Screenshot of a selection")
rebind("SUPER + ALT + 5", glassd .. " shot menu", "Screenshot & recording toolbar")
rebind("SUPER + ALT + 6", glassd .. " shot window", "Screenshot of a window")
for _, key in ipairs({ "XF86LaunchA", "XF86LaunchB" }) do
    rebind("CTRL + " .. key,         glassd .. " shot full", "Screenshot of the whole screen")
    rebind("CTRL + SHIFT + " .. key, glassd .. " shot menu", "Screenshot & recording toolbar")
end

-- Mission Control: Super+Tab (all desktops: Super+Ctrl+Tab), or swipe up with three fingers
rebind("SUPER + TAB", glassd .. " overview", "Mission Control")
rebind("SUPER + CTRL + TAB", glassd .. " overview all", "Mission Control, all desktops")
pcall(hl.gesture, { fingers = 3, direction = "up", action = function() hl.exec_cmd(glassd .. " overview") end })

-- Volume and brightness keys: glassd makes the change and shows the popup; without glassd the keys still work.
local function level(key, args, fallback)
    pcall(hl.unbind, key)
    hl.bind(key, hl.dsp.exec_cmd("pgrep -x glassd >/dev/null && " .. glassd .. " " .. args .. " || " .. fallback),
        { locked = true, repeating = true, description = args:gsub("^%l", string.upper) })
end
level("XF86AudioRaiseVolume",  "volume up",       "wpctl set-volume -l 1 @DEFAULT_AUDIO_SINK@ 5%+")
level("XF86AudioLowerVolume",  "volume down",     "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-")
level("XF86AudioMute",         "volume mute",     "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle")
level("XF86MonBrightnessUp",   "brightness up",   "brightnessctl -c backlight -e4 -n2 set 5%+")
level("XF86MonBrightnessDown", "brightness down", "brightnessctl -c backlight -e4 -n2 set 5%-")

-- Microphone mute key and Caps Lock show a popup too
pcall(hl.unbind, "XF86AudioMicMute")
hl.bind("XF86AudioMicMute", hl.dsp.exec_cmd("pgrep -x glassd >/dev/null && " .. glassd .. " mic mute || wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle"), { locked = true, description = "Mute the microphone" })
hl.bind("Caps_Lock", hl.dsp.exec_cmd(glassd .. " caps"), { non_consuming = true, release = true, ignore_mods = true })

-- Show Desktop (Super+Ctrl+D; Super+D is the lid-inhibit toggle) and the shutdown dialog (Super+Shift+Escape)
rebind("SUPER + CTRL + D", glassd .. " desktop", "Show Desktop")
rebind("SUPER + SHIFT + ESCAPE", glassd .. " power off", "Shut down…")

-- Keyboard shortcuts cheat sheet
rebind("SUPER + ALT + M", glassd .. " minimize", "Minimise window")
rebind("SUPER + slash", glassd .. " keys", "Keyboard shortcuts")
rebind("SUPER + SHIFT + C", glassd .. " color", "Pick a color from the screen")
rebind("SUPER + SHIFT + T", glassd .. " text", "Copy text from the screen")

-- Alt+Tab switcher. glassd itself notices Alt being released.
for keys, dir in pairs({ ["ALT + TAB"] = "next", ["ALT + SHIFT + TAB"] = "prev" }) do
    pcall(hl.unbind, keys)
    hl.bind(keys, hl.dsp.exec_cmd("pgrep -x glassd >/dev/null && " .. glassd .. " switcher " .. dir), { repeating = true, description = "Switch apps" })
end

-- Chromebook overview key (top row, F5): tap to open, tap again to move on, switches after a pause.
for _, key in ipairs({ "XF86LaunchA", "XF86LaunchB" }) do
    pcall(hl.unbind, key)
    hl.bind(key, hl.dsp.exec_cmd("pgrep -x glassd >/dev/null && " .. glassd .. " switcher key"), { description = "Switch apps" })
end

-- Picture in Picture (Chromium "Picture in picture", Firefox "Picture-in-Picture"): floats above everything on
-- every desktop in the bottom right corner, the way macOS keeps it. pcall: an unknown field must not stop this file.
pcall(hl.window_rule, {
    name              = "glassd-pip",
    match             = { title = "^([Pp]icture[ -]in[ -][Pp]icture)$" },
    float             = true,
    pin               = true,
    keep_aspect_ratio = true,
    size              = "480 270",
    move              = "(monitor_w-window_w-24) (monitor_h-window_h-96)",
})

hl.window_rule({
    name   = "glassd-settings",
    match  = { class = "^glassd$", title = "^Settings$" },
    float  = true,
    rounding = 12,
    border_size = 0,
    size   = "780 580",
    center = true,
})

hl.window_rule({
    name        = "glassd-about",
    match       = { class = "^glassd$", title = "^About This Computer$" },
    float       = true,
    center      = true,
    rounding    = 18,
    border_size = 0,
})
