-- MacShell Glass: compositor-side Liquid Glass.
-- All blur and vibrancy happens here on the GPU; the GTK stylesheets only tint and rim-light.
-- ignore_alpha 0.2 sits between the glass fills (alpha >= 0.36) and the drop shadows
-- (alpha <= 0.18), so surfaces are blurred and their shadows are not.
hl.config({
    decoration = {
        blur = {
            enabled            = true,
            size               = 8,
            passes             = 3,
            new_optimizations  = true,
            xray               = false,
            noise              = 0.012,
            contrast           = 1.05,
            brightness         = 0.95,
            vibrancy           = 0.35,
            vibrancy_darkness  = 0.2,
            popups             = true,
            popups_ignorealpha = 0.2,
        },
    },
})

for _, ns in ipairs({ "waybar", "nwg-dock", "swaync-control-center", "swaync-notification-window", "launcher" }) do
    hl.layer_rule({
        name         = "glass-" .. ns,
        match        = { namespace = "^" .. ns .. "$" },
        blur         = true,
        ignore_alpha = 0.2,
    })
end
