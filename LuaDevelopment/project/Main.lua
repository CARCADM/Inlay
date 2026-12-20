-- Switch to the physics and input playground by setting this to true.
local physics = false

---@type InlayApplication
local game = {
    window = {
        title = physics and "Inlay | WASD to move | Space to replay | G to toggle grip"
            or "Inlay | Roughness increases right | Metal at top | Space toggles 24 lamps",
        width = 1080, height = 720, vsync = true
    },
    scripts = { (require(physics and "scripts.Playground" or "scripts.Lighting")) }
}

return game
