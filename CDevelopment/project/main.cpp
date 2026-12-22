#include "Inlay.hpp"
#include "lighting.hpp"
#include <string_view>

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <optional>
#include <thread>

// Mouse look and movement are playground behavior, independent of the renderer.
struct FlyCamera {
    Viewer viewer;
    static constexpr float lookSensitivity = 0.15f;
    float pitch = -9.0f;
    float yaw = 0.0f;
    float moveSpeed = 3.0f;
    bool looking = false;

    Vector update(Window& window)
    {
        const auto windowId = window.id();
        const bool rightHeld = Input::GetPressed(KeyCode::MouseRight, windowId);
        if (rightHeld != looking) {
            window.setRelativeMouseMode(rightHeld);
            looking = rightHeld;
        } else if (looking) {
            const Vector2 mouse = Input::GetMouseDelta(windowId);
            yaw -= mouse.x * lookSensitivity;
            pitch = std::clamp(pitch - mouse.y * lookSensitivity, -89.0f, 89.0f);
            viewer.transform.rotation = Math::fromEulerDegrees({pitch, yaw, 0.0f});
        }

        const int scroll = Input::GetMouseScroll(windowId);
        if (scroll > 0) moveSpeed = std::min(moveSpeed * 1.25f, 30.0f);
        if (scroll < 0) moveSpeed = std::max(moveSpeed / 1.25f, 0.25f);

        // Move in camera space, including pitch, with equal speed on diagonals.
        const auto held = [windowId](KeyCode key) {
            return Input::GetPressed(key, windowId) ? 1.0f : 0.0f;
        };
        const Vector movement{held(KeyCode::D) - held(KeyCode::A), 0.0f,
                              held(KeyCode::S) - held(KeyCode::W)};
        if (Math::dot(movement, movement) > 0.0f) {
            const auto direction = Math::rotate(Math::normalize(movement), viewer.transform.rotation);
            return Math::multiply(direction, moveSpeed);
        }
        return {};
    }
};

PhysicsObject staticBox(Vector position, Vector size, float restitution = 0.0f)
{
    PhysicsObject box(Collision{Collisions::AABB{Vector(-0.5f), Vector(0.5f)}}, 0.0f, restitution);
    box.transform.position = position;
    box.transform.scale = size;
    return box;
}

// Declare the window first so the meshes are destroyed before it.
void runScene()
{
    Window mainWindow("Inlay Playground | WASD: move | Space: replay | G: toggle grip | 1/2/3: lights",
                      960, 640, WindowFlags::Resizable);
    Core::setBackfaceCulling(true);

    loadPlaygroundSky();
    FlyCamera camera;
    camera.viewer.transform.rotation = Math::fromEulerDegrees({camera.pitch, camera.yaw, 0.0f});
    camera.viewer.activate();

    const Vector eyeOffset{0.0f, 0.65f, 0.0f};
    PhysicsObject player(Collision{Collisions::Capsule{{0.0f, -0.45f, 0.0f}, {0.0f, 0.45f, 0.0f}, 0.28f}});
    player.lockRotationX = player.lockRotationY = player.lockRotationZ = true;
    player.friction = 0;
    player.transform.position = {0.0f, 0.73f, 7.0f};

    const auto floor = staticBox({0.0f, -0.15f, 0.0f}, {14.0f, 0.3f, 16.0f}, 0.65f);
    const auto wall = staticBox({0.0f, 0.85f, -0.65f}, {1.1f, 1.7f, 0.6f});
    Scene scene;
    auto& world = scene.physics();
    const Entity controller = scene.create(player.transform);
    const auto playerBody = scene.setBody(controller, player, 0.0f);

    ShaderCompiler shaders;
    Material custom;
    custom.shader = shaders.registerShader("shaders/example.inlay");
    custom.baseColor = {0.9f, 0.12f, 0.16f};
    const Entity triangleObject = scene.create(Renderer::triangle());
    auto& triangle = scene.mesh(triangleObject);
    Transform trianglePose;
    triangle.material = custom;
    trianglePose.position = {-3.35f, 2.18f, -1.4f};
    const auto triangleTilt = Math::fromEulerDegrees({0.0f, 0.0f, 15.0f});
    trianglePose.rotation = triangleTilt;

    // One image demonstrates repeat sampling, textured lighting, and an unlit panel.
    const auto textTexture = Texture::load2D("TextTexture.jpg");
    const float textureAspect = static_cast<float>(textTexture.width()) / textTexture.height();
    const float textWidth = std::min(1.55f, 1.2f * textureAspect);
    const Entity panel = scene.create(Renderer::rectangle(textWidth, textWidth / textureAspect));
    auto& rectangle = scene.mesh(panel);
    Transform rectanglePose;
    rectanglePose.position = {3.15f, 2.18f, -1.4f};
    rectangle.material.texture2D.image = textTexture;
    scene.setTransform(panel, rectanglePose);

    constexpr float cubeSize = 0.85f;
    const Vector dropPosition{-1.85f, 2.4f, 0.3f};
    PhysicsObject fallingCube(Collision{Collisions::OBB{{}, Vector(cubeSize / 2), {}}},
                              1.0f, 0.65f);
    fallingCube.transform.position = dropPosition;
    fallingCube.angularVelocity = {3, 2, 4};
    fallingCube.friction = 0.8f;

    const Entity ground = scene.create(floor.transform);
    scene.setBody(ground, floor);
    auto& groundMesh = scene.setMesh(ground, Renderer::cube());
    groundMesh.material.baseColor = {0.42f, 0.49f, 0.54f};
    groundMesh.material.texture2D.image = textTexture;
    groundMesh.material.texture2D.sampling.wrapU = TextureWrap::Repeat;
    groundMesh.material.texture2D.sampling.wrapV = TextureWrap::Repeat;
    groundMesh.uvRegion.scale = {7.0f, 8.0f};
    groundMesh.material.castShadows = false;
    const Entity cube = scene.create(fallingCube.transform);
    const auto cubeBody = scene.setBody(cube, fallingCube);
    scene.setMesh(cube, Renderer::cube(cubeSize));
    scene.mesh(cube).material.texture2D.image = textTexture;

    // The sliding crate can spin around Y while remaining upright.
    const Vector cratePosition{-3.4f, 0.45f, -1.5f};
    auto crate = fallingCube;
    crate.transform.position = cratePosition;
    crate.setMass(0.6f);
    crate.lockRotationX = crate.lockRotationZ = true;
    crate.angularVelocity = {0, 5, 0};
    crate.velocity = {0, 0, 3};
    bool grip = true;
    const Entity slider = scene.create(crate.transform);
    const auto sliderBody = scene.setBody(slider, crate);
    scene.setMesh(slider, Renderer::cube(cubeSize));
    scene.mesh(slider).material.baseColor = {0.9f, 0.42f, 0.12f};
    const Entity barrier = scene.create(wall.transform);
    const auto barrierBody = scene.setBody(barrier, wall);
    scene.setMesh(barrier, Renderer::cube());

    const Entity decoration = scene.create(Renderer::prism(0.63f, 0.8f, 5));
    auto& prism = scene.mesh(decoration);
    Transform prismPose;
    prismPose.position = {1.9f, 0.84f, 0.0f};
    prismPose.rotation = Math::fromEulerDegrees({12.0f, -30.0f, 0.0f});
    prism.material.baseColor = {0.32f, 0.29f, 0.85f};
    prism.material.shininess = 20.0f;

    SceneLighting sceneLights;
    sceneLights.ambientColor = {0.45f, 0.45f, 0.45f};

    Light sun{LightType::Directional};
    sun.transform.rotation = Math::fromEulerDegrees({-36.0f, 22.0f, 0.0f});
    sun.intensity = 0.85f;

    Light point{LightType::Point};
    point.transform.position = {2.15f, 1.55f, 1.1f};
    point.color = {0.32f, 0.62f, 1.0f};
    point.intensity = 1.8f;
    point.range = 4.0f;
    point.shadowStrength = 0.8f;

    Light spot{LightType::Spot};
    spot.transform.position = {-1.85f, 2.5f, 2.4f};
    spot.transform.rotation = Math::fromEulerDegrees({-35.0f, 0.0f, 0.0f});
    spot.color = {1.0f, 0.65f, 0.35f};
    spot.intensity = 2.0f;
    spot.range = 5.0f;
    spot.innerAngleDegrees = 14.0f;
    spot.outerAngleDegrees = 26.0f;
    spot.shadowFilterRadius = 2;

    const std::array demoLights{sun, point, spot};
    constexpr std::array lightKeys{KeyCode::Digit1, KeyCode::Digit2, KeyCode::Digit3};
    std::array<std::optional<SceneLighting::LightId>, demoLights.size()> lightIds;
    for (std::size_t i = 0; i < demoLights.size(); ++i)
        lightIds[i] = sceneLights.addLight(demoLights[i]);
    sceneLights.shadowBounds = {{-7, -0.3f, -8}, {7, 3.5f, 8}};
    sceneLights.activate();
    prism.material.castShadows = false;

    bool flipped = false;
    bool useCustomMaterial = true;
    while (EventBus::PollEvents()) {
        if (Input::GetDown(KeyCode::Escape)) {
            mainWindow.close();
            break;
        }
        const float deltaSeconds = Engine::GetDeltaTimeF();
        const bool toggleGrip = Input::GetDown(KeyCode::G);
        if (toggleGrip) {
            grip = !grip;
            world.setFriction(sliderBody, grip ? crate.friction : 0.0f);
        }
        if (toggleGrip || Input::GetDown(KeyCode::Space)) {
            world.resetBody(cubeBody, dropPosition);
            world.setAngularVelocity(cubeBody, fallingCube.angularVelocity);
            world.resetBody(sliderBody, cratePosition, crate.velocity);
            world.setAngularVelocity(sliderBody, crate.angularVelocity);
        }
        world.setVelocity(playerBody, camera.update(mainWindow));
        scene.step(std::min(deltaSeconds, 0.1f));

        camera.viewer.transform.position = Math::add(scene.transform(controller).position, eyeOffset);
        const bool touchedWall = world.hadContact(playerBody, barrierBody);
        scene.mesh(barrier).material.baseColor = touchedWall ? glm::vec3(1.0f, 0.53f, 0.13f) :
                                                   glm::vec3(0.13f, 0.50f, 0.43f);

        for (std::size_t i = 0; i < lightKeys.size(); ++i) {
            if (!Input::GetDown(lightKeys[i])) continue;
            if (lightIds[i]) {
                sceneLights.removeLight(*lightIds[i]);
                lightIds[i].reset();
            } else {
                lightIds[i] = sceneLights.addLight(demoLights[i]);
            }
        }

        if (Input::GetDown(KeyCode::C)) {
            const bool enabled = !Core::graphicsSettings().backfaceCulling;
            Core::setBackfaceCulling(enabled);
            std::cout << "Backface culling " << (enabled ? "on" : "off") << '\n';
        }
        if (Input::GetDown(KeyCode::F)) {
            // Turn both meshes around without changing their positions or UVs.
            flipped = !flipped;
            const auto flip = Math::fromEulerDegrees({0.0f, flipped ? 180.0f : 0.0f, 0.0f});
            rectanglePose.rotation = flip;
            scene.setTransform(panel, rectanglePose);
            trianglePose.rotation = Math::compose(triangleTilt, flip);
        }

        const auto turn = Math::fromEulerDegrees({0.0f, 25.0f * deltaSeconds, 0.0f});
        prismPose.rotation = Math::compose(turn, prismPose.rotation);
        if (Input::GetPressed(KeyCode::Left)) trianglePose.position.x -= deltaSeconds;
        if (Input::GetPressed(KeyCode::Right)) trianglePose.position.x += deltaSeconds;
        scene.setTransform(decoration, prismPose);
        scene.setTransform(triangleObject, trianglePose);
        if (Input::GetDown(KeyCode::M)) {
            useCustomMaterial = !useCustomMaterial;
            if (useCustomMaterial) triangle.material = custom;
            else triangle.resetMaterial();
        }

        if (mainWindow.beginFrame({0.075f, 0.115f, 0.17f, 1.0f})) {
            const auto size = mainWindow.pixelSize();
            camera.viewer.projection = glm::perspective(Math::radians(45.0f),
                Viewport::aspectRatio(size.x, size.y), 0.1f, 100.0f);
            mainWindow.present();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

int main(int argc, char** argv)
{
    try {
        Assets::setRoot(PLAYGROUND_ASSET_DIR);
        if (argc > 1 && std::string_view(argv[1]) == "--physics") runScene();
        else runLightingScene();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
