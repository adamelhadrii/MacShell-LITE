-- MacShell Glass: autostart and keybinds.
local sh = os.getenv("HOME") .. "/.config/macshell/hypr/shell.sh"

hl.on("hyprland.start", function()
    hl.exec_cmd(sh .. " start")
end)

local function rebind(keys, cmd, opts)
    pcall(hl.unbind, keys)
    hl.bind(keys, hl.dsp.exec_cmd(cmd), opts)
end

rebind("SUPER + Space", "pkill -x fuzzel || fuzzel")
rebind("SUPER + L",     sh .. " lock")
rebind("SUPER + N",     "swaync-client -t -sw")

-- Laptop keys that the stock config points at Quickshell
rebind("XF86Search",    "pkill -x fuzzel || fuzzel")
rebind("XF86Sleep",     sh .. " lock")
