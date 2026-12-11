-- MshellPaper wallpaper picker (CTRL + ALT + W); its host runs only while needed. The login step is in shell.sh.
local mp = os.getenv("HOME") .. "/.local/bin/mshellpaper"

pcall(hl.unbind, "CTRL + ALT + W")
hl.bind("CTRL + ALT + W", hl.dsp.exec_cmd(mp .. " toggle"), { description = "Wallpaper picker" })
