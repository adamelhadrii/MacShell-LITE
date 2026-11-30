-- Single entry point for hyprland.lua users. Load it at the END of hyprland.lua.
local dir = os.getenv("HOME") .. "/.config/macshell/hypr/"
dofile(dir .. "glass.lua")
dofile(dir .. "autostart.lua")
