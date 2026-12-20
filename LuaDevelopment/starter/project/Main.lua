---@type InlayScript
local game = {}

function game.Start()
    Renderer.background({0.04, 0.06, 0.1})
end

function game.Update(dt)
    if Input.GetDown("Escape") then Input.close() end
end

return {
    window = {title = "My Game", width = 1280, height = 720, vsync = true},
    scripts = {game}
}
