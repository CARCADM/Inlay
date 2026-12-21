#include "lighting.hpp"
#include "Inlay.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <list>
#include <vector>

namespace {
Renderer sphere()
{
    constexpr unsigned slices = 48;
    constexpr unsigned stacks = 24;
    std::vector<glm::vec3> normals;
    std::vector<unsigned> indices;
    for (unsigned y = 0; y <= stacks; ++y) {
        const float latitude = Math::radians(180.0f * y / stacks - 90.0f);
        for (unsigned x = 0; x <= slices; ++x) {
            const float longitude = Math::radians(360.0f * x / slices);
            normals.emplace_back(std::cos(latitude) * std::sin(longitude), std::sin(latitude),
                                 std::cos(latitude) * std::cos(longitude));
            if (y == stacks || x == slices) continue;
            const unsigned a = y * (slices + 1) + x;
            const unsigned b = a + slices + 1;
            if (y > 0) indices.insert(indices.end(), {a, a + 1, b});
            if (y + 1 < stacks) indices.insert(indices.end(), {a + 1, b + 1, b});
        }
    }
    return Renderer(normals, indices, normals);
}
}

void loadPlaygroundSky()
{
    Skybox sky;
    sky.cubemap = Texture::loadCubemap({
        "sky/px.png", "sky/nx.png", "sky/py.png", "sky/ny.png", "sky/pz.png", "sky/nz.png"
    });
    sky.intensity = 0.85f;
    Renderer::setSkybox(sky);
}

void runLightingScene()
{
    Window window("Inlay | Roughness increases right | Metal at top | Space toggles 24 lamps",
                  1080, 720, WindowFlags::Resizable);
    loadPlaygroundSky();
    Viewer camera;
    camera.transform.position = {0, 0, 9};
    SceneLighting scene;
    scene.activate();
    scene.shadowBounds = {{-6, -4, -2}, {6, 4, 3}};
    scene.shadowLayerBudget = 1;
    Light key;
    key.transform.rotation = Math::fromEulerDegrees({-22, 28, 0});
    key.intensity = 2.4f;
    scene.addLight(key);

    GameObject wall(Renderer::cube());
    wall.renderable().transform.position = {0, 0, -1};
    wall.renderable().transform.scale = {8.4f, 4.45f, 0.1f};
    wall.material().baseColor = {0.034f, 0.051f, 0.085f};
    wall.material().roughness = 0.95f;
    wall.material().castShadows = false;

    // Compute a single row of roughness values and reuse it across three materials.
    const auto ramp = Shader::load("shaders/roughness.inlay").dispatch({0, 0.2f, 0.4f, 0.6f, 0.8f, 1});
    const glm::vec3 colors[] = {{0.08f, 0.38f, 0.49f}, {0.76f, 0.78f, 0.8f}, {1, 0.47f, 0.18f}};
    std::list<GameObject> samples;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 6; ++column) {
            auto& ball = samples.emplace_back(sphere());
            ball.renderable().transform.position = {(column - 2.5f) * 1.28f, (row - 1) * 1.22f, 0};
            ball.renderable().transform.scale = Vector(0.55f);
            ball.material().baseColor = colors[row];
            ball.material().metallic = row * 0.5f;
            ball.material().roughness = ramp[column];
        }
    }

    const auto marker = Shader::load("shaders/marker.inlay");
    std::list<GameObject> lamps;
    std::vector<SceneLighting::LightId> ids;
    for (int i = 0; i < 24; ++i) {
        const bool upper = i >= 12;
        Light light;
        light.type = LightType::Point;
        light.color = upper ? glm::vec3(1, 0.38f, 0.12f) : glm::vec3(0.12f, 0.55f, 1);
        light.transform.position = {(i % 12 - 5.5f) * 0.6f, upper ? 2.06f : -2.06f, 1.25f};
        light.range = 4;
        light.castShadows = false;
        ids.push_back(scene.addLight(light));
        auto& lamp = lamps.emplace_back(Renderer::cube(0.105f));
        lamp.renderable().transform.position = light.transform.position;
        lamp.material().shader = marker;
        lamp.material().baseColor = light.color;
        lamp.material().castShadows = false;
    }

    bool enabled = true;
    float time = 0;
    while (EventBus::PollEvents()) {
        if (Input::GetDown(KeyCode::Escape)) break;
        if (Input::GetDown(KeyCode::Space)) {
            enabled = !enabled;
            for (auto& lamp : lamps) lamp.setVisible(enabled);
        }
        time += Engine::GetDeltaTimeF();
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const float wave = 1.0f + std::sin(2 * time - 0.55f * i);
            scene.light(ids[i]).intensity = enabled ? 0.55f + 1.7f * wave : 0;
        }
        if (!window.beginFrame({0.018f, 0.024f, 0.045f, 1})) continue;
        const auto size = window.pixelSize();
        camera.projection = glm::perspective(Math::radians(36), Viewport::aspectRatio(size.x, size.y),
                                             0.1f, 100.0f);
        window.present();
    }
}
