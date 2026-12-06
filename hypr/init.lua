-- Single entry point for hyprland.lua users. Load it at the END of hyprland.lua.
local dir = os.getenv("HOME") .. "/.config/macshell/hypr/"
dofile(dir .. "glass.lua")
dofile(dir .. "autostart.lua")
-- written by glassd Settings; absent until you change something there
local user = io.open(dir .. "user.lua")
if user then
    user:close()
    dofile(dir .. "user.lua")
end
local picker = io.open(os.getenv("HOME") .. "/.local/bin/mshellpaper")
if picker then
    picker:close()
    dofile(dir .. "mshellpaper.lua")
end
