-- Autostart and keybinds.
local sh = os.getenv("HOME") .. "/.config/macshell/hypr/shell.sh"
local glassd = os.getenv("HOME") .. "/.local/bin/glassd"

hl.on("hyprland.start", function()
    hl.exec_cmd(sh .. " start")
end)

local function rebind(keys, cmd)
    pcall(hl.unbind, keys)
    hl.bind(keys, hl.dsp.exec_cmd(cmd))
end

rebind("SUPER + Space", glassd .. " spotlight")
rebind("SUPER + L",     sh .. " lock")
rebind("SUPER + N",     glassd .. " cc")

-- Laptop keys that the stock config points at Quickshell
rebind("XF86Search", glassd .. " spotlight")
rebind("XF86Sleep",  sh .. " lock")
rebind("PRINT",      "slurp | grim -g - - | wl-copy")

hl.window_rule({
    name   = "glassd-settings",
    match  = { class = "^glassd$", title = "^Settings$" },
    float  = true,
    rounding = 18,
    border_size = 0,
    size   = "720 500",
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
