---@type InlayScript
local Lighting = {}
local lamps, lights = {}, {}
local time, enabled = 0, true

local function sphere()
    local slices, stacks = 48, 24
    local normals, indices = {}, {}
    local function triangle(a, b, c)
        indices[#indices + 1] = a
        indices[#indices + 1] = b
        indices[#indices + 1] = c
    end
    for y = 0, stacks do
        local latitude = math.rad(180 * y / stacks - 90)
        for x = 0, slices do
            local longitude = math.rad(360 * x / slices)
            normals[#normals + 1] = {
                math.cos(latitude) * math.sin(longitude), math.sin(latitude),
                math.cos(latitude) * math.cos(longitude)
            }
            if x < slices and y < stacks then
                local a = #normals
                local b = a + slices + 1
                if y > 0 then triangle(a, a + 1, b) end
                if y + 1 < stacks then triangle(a + 1, b + 1, b) end
            end
        end
    end
    return {points = normals, indices = indices, normals = normals, scale = {0.55, 0.55, 0.55}}
end

function Lighting.Start()
    Renderer.background({0.018, 0.024, 0.045})
    Renderer.ambient({0.2, 0.2, 0.2})
    Renderer.setShadowBounds({minimum = {-6, -4, -2}, maximum = {6, 4, 3}, layerBudget = 1})
    Renderer.addLight({type = "directional", rotation = {-22, 28, 0}, intensity = 2.4})
    Entity.create("cube", {
        position = {0, 0, -1}, scale = {8.4, 4.45, 0.1}, color = {0.034, 0.051, 0.085},
        roughness = 0.95, castShadows = false
    })

    local ramp = Shader.dispatch("shaders/roughness.inlay", {0, 0.2, 0.4, 0.6, 0.8, 1})
    local colors = {{0.08, 0.38, 0.49}, {0.76, 0.78, 0.8}, {1, 0.47, 0.18}}
    local ball = sphere()
    for row, color in ipairs(colors) do
        ball.color = color
        ball.metallic = (row - 1) * 0.5
        for column, roughness in ipairs(ramp) do
            ball.position = {(column - 3.5) * 1.28, (row - 2) * 1.22, 0}
            ball.roughness = roughness
            local sample = Entity.create()
            Entity.setTransform(sample, ball)
            Entity.setMesh(sample, "mesh", ball)
        end
    end

    local marker = Shader.load("shaders/marker.inlay")
    for i = 0, 23 do
        local upper = i >= 12
        local color = upper and {1, 0.38, 0.12} or {0.12, 0.55, 1}
        local position = {(i % 12 - 5.5) * 0.6, upper and 2.06 or -2.06, 1.25}
        lights[i + 1] = Renderer.addLight({
            type = "point", color = color, position = position, range = 4, castShadows = false
        })
        lamps[i + 1] = Entity.create("cube", {
            position = position, color = color, side = 0.105, shader = marker, castShadows = false
        })
    end
end

function Lighting.Update(dt)
    if Input.GetDown("Escape") then
        Input.close()
        return
    end
    if Input.GetDown("Space") then
        enabled = not enabled
        for _, lamp in ipairs(lamps) do Entity.setVisible(lamp, enabled) end
    end
    time = time + dt
    for i, id in ipairs(lights) do
        local wave = 1 + math.sin(2 * time - 0.55 * (i - 1))
        Renderer.editLight(id, {intensity = enabled and 0.55 + 1.7 * wave or 0})
    end
    Renderer.camera({position = {0, 0, 9}, fov = 36})
end

return Lighting
