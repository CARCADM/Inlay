-- Switch to the physics and input playground by setting this to true.
local physics = false

local sky = {}
function sky.Start()
    Renderer.setSkybox({
        cubemap = {
            positiveX = "sky/px.png", negativeX = "sky/nx.png",
            positiveY = "sky/py.png", negativeY = "sky/ny.png",
            positiveZ = "sky/pz.png", negativeZ = "sky/nz.png"
        },
        intensity = 0.85
    })
end

---@type InlayApplication
local game = {
    window = {
        title = physics and "Inlay | WASD to move | Space to replay | G to toggle grip"
            or "Inlay | Roughness increases right | Metal at top | Space toggles 24 lamps",
        width = 1080, height = 720, vsync = true
    },
    scripts = { sky, (require(physics and "scripts.Playground" or "scripts.Lighting")) }
}

return game
