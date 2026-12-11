-- Compositor-side liquid glass: Hyprland's acrylic blur gives a curved lens edge with real refraction on the GPU.
hl.config({
    decoration = {
        blur = {
            enabled            = true,
            variant            = 8,     -- acrylic
            size               = 6,
            passes             = 3,
            acrylic            = { refraction = 26, bulb = 24, clarity = 0.12, aberration = 0.03 },
            new_optimizations  = true,
            noise              = 0.012,
            contrast           = 1.05,
            brightness         = 1.0,
            vibrancy           = 0.55,
            vibrancy_darkness  = 0.3,
            popups             = true,
            popups_ignorealpha = 0.1,
        },
    },
})

for _, ns in ipairs({ "waybar", "glassd-dock", "glassd-widgets", "glassd-panel", "glassd-popup", "glassd-spot", "glassd-osd", "glassd-switch", "glassd-menu", "glassd-thumb", "glassd-shotbar", "glassd-stack", "glassd-keys", "glassd-wedit" }) do
    hl.layer_rule({
        name         = "glass-" .. ns,
        match        = { namespace = "^" .. ns .. "$" },
        blur         = true,
        ignore_alpha = 0.05,
        no_anim      = (ns == "glassd-menu" or ns == "glassd-dock" or ns == "glassd-osd" or ns == "glassd-switch" or ns == "glassd-spot" or ns == "glassd-stack") or nil,
    })
end

-- Mission Control draws its own fade and flight; Hyprland's layer animation would fight it
hl.layer_rule({ name = "glassd-overview", match = { namespace = "^glassd-overview$" }, no_anim = true })
-- the minimise animation and the desktop icons are drawn by glassd itself
hl.layer_rule({ name = "glassd-minfx", match = { namespace = "^glassd-minfx$" }, no_anim = true })
hl.layer_rule({ name = "glassd-desktop", match = { namespace = "^glassd-desktop$" }, no_anim = true })
