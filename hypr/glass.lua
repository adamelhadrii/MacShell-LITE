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

for _, ns in ipairs({ "waybar", "glassd-dock", "glassd-widgets", "glassd-panel", "glassd-popup", "glassd-spot" }) do
    hl.layer_rule({
        name         = "glass-" .. ns,
        match        = { namespace = "^" .. ns .. "$" },
        blur         = true,
        ignore_alpha = 0.05,
        no_anim      = ns == "glassd-dock" or nil,
    })
end
