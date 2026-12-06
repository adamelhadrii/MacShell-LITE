-- MshellPaper wallpaper picker (CTRL + ALT + W); its host runs only while needed.
local mp = os.getenv("HOME") .. "/.local/bin/mshellpaper"

hl.on("hyprland.start", function()
    hl.exec_cmd(mp .. " login glassd")
end)

pcall(hl.unbind, "CTRL + ALT + W")
hl.bind("CTRL + ALT + W", hl.dsp.exec_cmd(mp .. " toggle"), { description = "Wallpaper picker" })
