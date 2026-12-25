#include "Inlay.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {
void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

void checkRotations()
{
    // Compare directions because Euler triples are not unique at the poles.
    const Vector up{0, 1, 0};
    for (int x = -180; x < 180; x += 3) {
        for (int z = -180; z < 180; z += 3) {
            for (float y : {-90.f, -89.9999f, -89.999f, 0.f, 45.f, 89.999f, 89.9999f, 90.f}) {
                const auto q = Math::fromEulerDegrees({static_cast<float>(x), y, static_cast<float>(z)});
                const auto recovered = Math::fromEulerDegrees(Math::toEulerDegrees(q));
                const auto a = Math::rotate(up, q).toGlm();
                const auto b = Math::rotate(up, recovered).toGlm();
                require(glm::length(a - b) < 1e-4f, "Euler conversion changed a direction");
            }
        }
    }
}

void checkPhysics()
{
    const Collision a(Collisions::Sphere{{}, 0.25f});
    const Collision b(Collisions::Sphere{{1, 0, 0}, 0.25f});
    Transform farAway;
    farAway.position.x = 1e8f;
    require(!a.overlaps(b, farAway, farAway), "Large translation lost collider offset");

    PhysicsWorld world;
    PhysicsObject ball(Collision{Collisions::Sphere{{0.75f, 0, 0}, 0.5f}});
    ball.transform = farAway;
    const auto id = world.addBody(ball, 0);
    world.resetBody(id, {}, {});
    require(std::abs(world.body(id).transform.position.x) < 1e-5f, "Reset changed the object origin");
    PhysicsObject obstacle(Collision{Collisions::Sphere{{}, 0.1f}}, 0);
    obstacle.transform.position.x = 1.3f;
    const auto wall = world.addBody(obstacle);
    world.step(1.0f / 120);
    require(world.hadContact(id, wall), "Reset lost the collider offset");

    for (int i = 2; i < 1024; ++i) {
        obstacle.transform.position.x = 2.0f * i;
        world.addBody(obstacle);
    }
    ball.transform = {};
    for (int i = 0; i < 3000; ++i) world.replaceBody(id, ball, 0);
    ball.velocity.x = std::numeric_limits<float>::max();
    bool rejected = false;
    try {
        world.replaceBody(id, ball, 0);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected && world.body(id).velocity.x == 0, "Failed replacement changed a live body");
}

void checkWindowTargets(Window& main)
{
    // Use offscreen targets and two different drawable sizes. Switching windows
    // must restore the right color, viewport and depth hierarchy mid-frame.
    Core::setOcclusionCulling(true);
    auto panel = Renderer::rectangle(2, 2);
    auto behind = Renderer::rectangle(0.25f, 0.25f);
    behind.transform.position.z = 0.5f;
    require(GPUResourceManager::unload(behind), "Could not unload depth probe");

    const auto checkCenter = [](const Window& window, int channel) {
        const auto size = window.pixelSize();
        if (Core::backend() == GraphicsBackend::OpenGL) {
            GLint viewport[4]{};
            glGetIntegerv(GL_VIEWPORT, viewport);
            require(viewport[2] == size.x && viewport[3] == size.y, "Wrong window viewport");
        }
        const auto pixel = Core::readPixels(size.x / 2, size.y / 2, 1, 1);
        require(pixel[channel] > 240 && pixel[1 - channel] < 10, "Wrong window color target");
    };

    require(main.beginFrame({0, 0, 0, 1}), "Main frame unavailable");
    panel.material.baseColor = {1, 0, 0};
    panel.draw();
    {
        Window second("Second target", 173, 165);
        second.setVSync(false);
        require(second.beginFrame({0, 0, 0, 1}), "Second frame unavailable");
        main.select();
        checkCenter(main, 0);
        behind.draw();
        require(!GPUResourceManager::isResident(behind), "Lost main window occlusion depth");

        second.select();
        behind.material.baseColor = {0, 1, 0};
        behind.draw();
        require(GPUResourceManager::isResident(behind), "Occlusion leaked into another window");
        checkCenter(second, 1);
        second.present();
    }
    // Destroying the selected window must reselect the surviving open frame.
    checkCenter(main, 0);
    main.present();
    Core::setOcclusionCulling(false);
    require(main.beginFrame({0, 0, 0, 1}), "Direct frame unavailable");
    behind.draw();
    checkCenter(main, 1);
    main.present();
    require(Core::backend() != GraphicsBackend::OpenGL || glGetError() == GL_NO_ERROR, "Graphics error switching window targets");
}

void checkRegistration(Window& window)
{
    std::vector<Renderer> meshes;
    meshes.reserve(8000);
    for (int i = 0; i < 8000; ++i) {
        meshes.push_back(Renderer::cube());
        meshes.back().transform.position.x = 10;
        require(Renderer::RegisterRenderable(meshes.back()), "First registration failed");
        require(!Renderer::RegisterRenderable(meshes.back()), "Duplicate registration succeeded");
    }
    GPUResourceManager::trimGeometryTo(0);
    for (int i = 0; i < 16; ++i) {
        require(window.beginFrame(), "Window unavailable");
        window.present();
        require(GPUResourceManager::geometryCount() == 0, "Culled mesh reloaded");
    }
    for (std::size_t i = 0; i < meshes.size(); i += 2)
        require(Renderer::RemoveRenderable(meshes[i]), "Removal failed");
    for (std::size_t i = 0; i < meshes.size(); i += 2)
        require(Renderer::RegisterRenderable(meshes[i]), "Re-registration failed");
    Renderer::PurgeDrawBuffer();
    require(Renderer::RegisterRenderable(meshes.back()), "Purge left a stale registration");
}

void checkEntities()
{
    Scene scene;
    Scene other;
    const auto moving = scene.create();
    require(!other.alive(moving), "Foreign entity resolved in another scene");
    PhysicsObject ball(Collision{Collisions::Sphere{{}, 0.5f}});
    ball.velocity = {1, 0, 0};
    const auto body = scene.setBody(moving, ball, 0);
    scene.step(0.25f);
    scene.setMesh(moving, Renderer::cube());
    require(std::abs(scene.mesh(moving).transform.position.x - 0.25f) < 0.001f,
            "Late mesh attachment lost the simulated pose");
    const auto visual = scene.create(Renderer::triangle());
    for (int i = 0; i < 2048; ++i) (void)scene.create();
    const auto both = scene.query(Component::Mesh | Component::RigidBody);
    require(both.size() == 1 && both.front() == moving, "Unexpected component query result");
    scene.removeMesh(moving);
    scene.physics().resetBody(body, {3, 0, 0});
    scene.setMesh(moving, Renderer::cube());
    scene.setMesh(moving, Renderer::triangle());
    scene.physics().resetBody(body, {4, 0, 0});
    require(scene.mesh(moving).transform.position.x == 4, "Replacement mesh lost the pose link");
    ball.velocity.x = std::numeric_limits<float>::max();
    try {
        scene.setBody(moving, ball);
        throw std::runtime_error("Invalid body replacement succeeded");
    } catch (const std::invalid_argument&) {
        require(scene.bodyId(moving) == body, "Failed replacement detached the body");
    }
    require(scene.destroy(moving) && !scene.destroy(moving), "Stale entity accepted");
    require(!scene.physics().removeBody(body), "Entity leaked its body");
    require(scene.hasMesh(visual) && !scene.hasBody(visual), "Unrelated component changed");
    for (Entity id : scene.query()) scene.destroy(id);
    require(scene.query().empty() && !scene.alive(visual), "Entity cleanup failed");
}

void checkHierarchy()
{
    Scene scene;
    const auto root = scene.create();
    const auto branch = scene.create();
    const auto first = scene.create();
    const auto second = scene.create(Transform{{8, 0, 0}});
    const auto marker = scene.create(Renderer::cube());
    scene.setParent(branch, root);
    scene.setParent(first, branch);
    scene.setParent(second, root);
    scene.setParent(marker, first);
    scene.setLocalTransform(marker, Transform{{0, 2, 0}});
    PhysicsObject ball(Collision{Collisions::Sphere{{}, 0.25f}});
    ball.velocity.x = 1;
    const auto body = scene.setBody(first, ball, 0);
    scene.setBody(second, ball, 0);
    PhysicsObject fixed(Collision{Collisions::Sphere{{}, 0.1f}}, 0);
    const auto anchor = scene.setBody(marker, fixed);
    auto rejected = [](auto operation) {
        try {
            operation();
            throw std::runtime_error("Invalid hierarchy edit accepted");
        } catch (const std::invalid_argument&) {}
    };
    rejected([&] { scene.setParent(root, marker); });
    rejected([&] { scene.setParent(branch, second); });
    rejected([&] { scene.setBody(root, ball); });
    rejected([&] { scene.physics().replaceBody(anchor, ball); });
    require(scene.parent(branch) == root && scene.children(root).size() == 2 &&
            !scene.hasBody(root) && scene.physics().body(anchor).mass() == 0, "Failed edit mutated tree");
    scene.setTransform(root, Transform{{4, 0, 0}});
    require(scene.localTransform(first).position.x == -4 && scene.transform(second).position.x == 8,
            "Parent dragged a dynamic body");
    scene.physics().step(0.25f);
    require(std::abs(scene.mesh(marker).transform.position.x - 0.25f) < 0.001f, "Stale visual child");
    scene.physics().resetBody(body, {3, 0, 0});
    require(scene.physics().body(anchor).transform.position.x == 3, "Stale static child");
    scene.destroy(first);
    require(scene.parent(marker) == Entity{} && scene.localTransform(marker).position.x == 3,
            "Destroyed parent moved its child");
    scene.setParent(marker, branch);
    scene.setLocalTransform(marker, Transform{{1, 0, 0}});
    scene.setTransform(branch, Transform{{}, Math::fromEulerDegrees({0, 0, 90}), Vector(2)});
    require(std::abs(scene.transform(marker).position.y - 2) < 0.001f, "Incorrect TRS composition");
    rejected([&] { scene.setTransform(branch, Transform{{}, {}, {2, 1, 2}}); });
    require(scene.transform(branch).scale.y == 2 && scene.physics().body(anchor).transform.scale.y == 2,
            "Rejected scale changed a static descendant");
    scene.setParent(marker);
    require(std::abs(scene.transform(marker).position.y - 2) < 0.001f, "Detach lost world pose");
}

void checkImportedScene()
{
    Assets::setRoot(PLAYGROUND_ASSET_DIR);
    Scene scene;
    const auto before = GPUResourceManager::geometryCount();
    const auto a = scene.loadModel("models/turbine.glb");
    const auto b = scene.loadModel("models/turbine.glb");
    require(GPUResourceManager::geometryCount() == before + 2, "Duplicated imported meshes");
    const auto rotor = scene.findChild(a, "Rotor");
    require(scene.name(rotor) == "Rotor" && scene.children(rotor).size() == 4, "Missing children");
    scene.setTransform(a, Transform{{3, 0, 0}});
    const auto blade = scene.findChild(a, "Blade1");
    auto& first = scene.mesh(blade);
    auto& other = scene.mesh(scene.findChild(b, "Blade2"));
    require(first.transform.position.x == 3 && other.transform.position.x < 0, "Shared pose");
    require(first.material.packedMetalRough && first.material.metallic == 0.6f &&
            first.material.texture2D.image.width() == 2, "Missing PBR surface");
    first.material.metallic = 0;
    require(other.material.metallic == 0.6f, "Shared material edits");
    GPUResourceManager::unload(first);
    require(!GPUResourceManager::isResident(other), "Separate geometry residency");
    GPUResourceManager::load(other);
    GPUResourceManager::unload(first.material.texture2D.image);
    require(!GPUResourceManager::isResident(other.material.texture2D.image), "Separate image residency");
    GPUResourceManager::load(other.material.texture2D.image);
    require(GPUResourceManager::isResident(first.material.texture2D.image), "Embedded reload failed");
    require(scene.destroyTree(a) && !scene.alive(blade) && !scene.destroyTree(a), "Tree removal failed");
    require(GPUResourceManager::isResident(other), "Surviving instance lost geometry");
    scene.destroyTree(b);
    require(GPUResourceManager::geometryCount() == before, "Imported geometry leaked");
}

void checkAnimation(Window& window)
{
    Assets::setRoot(PLAYGROUND_ASSET_DIR);
    const auto before = GPUResourceManager::geometryUsage();
    Scene scene;
    const auto root = scene.loadModel("models/flower.glb");
    const auto other = scene.loadModel("models/flower.glb");
    require(scene.query(Component::Animator).size() == 2, "Missing animator");
    auto& player = scene.animator(root);
    auto& stem = scene.mesh(scene.findChild(root, "Stem"));
    auto& second = scene.mesh(scene.findChild(other, "Stem"));
    const auto tip = scene.findChild(root, "Bloom");
    require(player.clips().size() == 2 && !player.playing(), "Incorrect initial animation");
    player.play("Sway");
    player.setSpeed(2);
    scene.step(0.25f);
    require(player.time() == 0.5f && player.duration() == 2, "Incorrect playback rate");
    require(scene.transform(tip).position.x < -0.3f && !scene.animator(other).playing(),
            "Wrong animated joint pose or instance state");
    player.pause();
    scene.updateAnimations(1);
    require(player.time() == 0.5f, "Paused clip advanced");

    // Read the actual deformed vertex output through an ordinary unlit material.
    stem.material.shader = ShaderCompiler::builtin2D();
    stem.material.baseColor = {1, 0, 0};
    second.material = stem.material;
    auto center = [&](Renderer& mesh) {
        require(window.beginFrame({0, 0, 0, 1}), "Window unavailable");
        glm::mat4 view(1);
        view[3].y = -0.6f;
        mesh.draw(view);
        const auto size = window.pixelSize();
        const auto pixels = Core::readPixels(0, 0, size.x, size.y);
        int count = 0, sum = 0;
        for (int i = 0; i < size.x * size.y; ++i) {
            if (pixels[4 * i] < 200) continue;
            sum += i % size.x;
            ++count;
        }
        window.present();
        require(count > 100, "No skinned pixels");
        return static_cast<float>(sum) / count;
    };
    const float left = center(stem);
    require(center(second) > left + 5, "Shared geometry lost instance pose");
    player.seek(1.5f);
    require(GPUResourceManager::unload(stem), "Skin unloading failed");
    require(center(stem) > left + 10, "GPU skin did not deform after reload");

    SceneLighting lights;
    lights.shadowResolution = 64;
    for (auto type : {LightType::Directional, LightType::Point, LightType::Spot}) {
        Light light;
        light.type = type;
        light.transform.position.z = 3;
        lights.addLight(light);
    }
    SceneShadows shadows;
    shadows.prepare(lights, {&stem});
    GPUResourceManager::unload(stem);
    shadows.prepare(lights, {&stem});
    require(!GPUResourceManager::isResident(stem), "Unchanged shadow pose was rebuilt");
    player.seek(0.5f);
    shadows.prepare(lights, {&stem});
    require(GPUResourceManager::isResident(stem), "Changed skin did not invalidate shadows");

    // A bend can move the tip inside the view while the entire bind mesh is offscreen.
    glm::mat4 edgeView(1);
    edgeView[3].x = -1.6f;
    player.play("Bow");
    GPUResourceManager::unload(stem);
    require(window.beginFrame(), "Window unavailable");
    stem.draw(edgeView);
    require(!GPUResourceManager::isResident(stem), "Offscreen skin reloaded");
    player.seek(1);
    stem.draw(edgeView);
    require(GPUResourceManager::isResident(stem), "Animated bounds culled the visible tip");
    window.present();
    player.play("Sway");
    player.seek(0.5f);
    player.pause();
    player.crossFade("Bow", 0.5f);
    scene.updateAnimations(0.25f);
    const auto mid = scene.transform(tip).position.x;
    require(mid > -0.2f && mid < 0.2f, "Blend did not interpolate");
    player.setLooping(false);
    scene.updateAnimations(1);
    require(!player.playing() && player.time() == 2, "Nonlooping clip failed to stop");
    player.stop();
    require(player.current().empty() && std::abs(scene.transform(tip).position.x) < 0.001f,
            "Rest pose was not restored");
    scene.destroyTree(root);
    scene.destroyTree(other);
    require(GPUResourceManager::geometryUsage() == before, "Leaked skin buffers");
}

void checkPortableShader(Window& window)
{
    // Exercise the same SiSL pair on both APIs, including the screen-space
    // derivative sign and the older single-layer directional shadow binding.
    Assets::setRoot(SDK_CHECK_DIR);
    std::ofstream(SDK_CHECK_DIR "/probe.vert.sisl") << R"(
vertex probe {
    in vec3 position;
    out vec4 clipPosition;
    out vec3 world;
    world = position;
    clipPosition = vec4(position, 1);
})";
    std::ofstream(SDK_CHECK_DIR "/probe.frag.sisl") << R"(
fragment probe {
    in vec3 world;
    uniform int sceneLightCount;
    uniform vec4 sceneLightColorIntensity[1];
    uniform int shadowLightIndex;
    uniform mat4 shadowViewProjection;
    uniform texture2D directionalShadowMap;
    uniform sampler filtering;
    out vec4 color;
    let lightSpace = shadowViewProjection * vec4(world, 1);
    let uvz = lightSpace.xyz / lightSpace.w * 0.5 + 0.5;
    let depth = sample(directionalShadowMap, filtering, uvz.xy).r;
    let shadow = shadowLightIndex == 0i && depth < uvz.z;
    color = vec4(sceneLightCount == 1i ? sceneLightColorIntensity[0i].x : 0,
                 dFdy(world.y) > 0 ? 1 : 0, shadow ? 1 : 0, 1);
})";
    Renderer plane({{-1,-1,0}, {1,-1,0}, {1,1,0}, {-1,1,0}}, {0,1,2,0,2,3});
    plane.material.shader = Shader::load("probe.sisl");
    auto caster = Renderer::cube(0.5f);
    caster.transform.position.z = 0.8f;
    SceneLighting lights;
    lights.shadowResolution = 128;
    lights.shadowBounds = {{-2,-2,-2}, {2,2,2}};
    lights.addLight(Light{});
    lights.addLight(Light{});
    SceneShadows shadows;
    require(window.beginFrame({0, 0, 0, 1}), "Shader test frame unavailable");
    shadows.prepare(lights, {&caster});
    plane.draw(lights, shadows, glm::mat4(1));
    const auto size = window.pixelSize();
    const auto center = Core::readPixels(size.x / 2, size.y / 2, 1, 1);
    require(center[0] > 240, "Wrong bounded light array");
    require(center[1] > 240, "Wrong vertical derivative sign");
    require(center[2] > 240, "Directional depth missing");
    require(Core::readPixels(size.x / 4, size.y / 4, 1, 1)[2] < 10, "Wrong directional depth");
    window.present();
}

void checkLightPixels(Window& window)
{
    Renderer receiver({{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}}, {0,1,2,0,2,3});
    receiver.material.receiveShadows = true;
    receiver.material.baseColor = {1, 1, 1};
    auto caster = Renderer::cube(0.45f);
    caster.transform.position = {0, 0.22f, 0.8f};
    caster.material.castShadows = true;
    const auto size = window.pixelSize();
    Core::setBackfaceCulling(true);
    for (auto type : {LightType::Directional, LightType::Point, LightType::Spot}) {
        SceneLighting lights;
        lights.ambientColor = glm::vec3(0);
        lights.shadowBounds = {{-2,-2,-2},{2,2,2}};
        lights.shadowResolution = 256;
        Light light;
        light.type = type;
        light.transform.position.z = 3;
        light.intensity = 10;
        lights.addLight(light);
        SceneShadows shadows;
        require(window.beginFrame({0, 0, 0, 1}), "Lighting frame unavailable");
        shadows.prepare(lights, {&caster});
        receiver.draw(lights, shadows, glm::mat4(1));
        const auto lit = Core::readPixels(size.x / 2, size.y / 3, 1, 1);
        const auto shaded = Core::readPixels(size.x / 2, 2 * size.y / 3, 1, 1);
        std::cout << "Light " << int(type) << " lit " << int(lit[0]) << " shaded " << int(shaded[0]) << '\n';
        require(lit[0] > 80 && shaded[0] < 10, "Incorrect lighting or shadow position");
        window.present();
    }
    Core::resetGraphicsSettings();
}

void checkModel(Window& window)
{
    Assets::setRoot(SDK_CHECK_DIR);
    {
        std::ofstream obj(SDK_CHECK_DIR "/panels.OBJ");
        obj << "mtllib missing.mtl\no left\n"
            << "v -1 -1 0\nv -0.1 -1 0\nv -0.1 1 0\nv -1 1 0\nf 1 2 3 4\n"
            << "o right\nv 0.1 -1 0\nv 1 -1 0\nv 1 1 0\nv 0.1 1 0\nf -4 -3 -2 -1\n";
    }
    {
        Scene scene;
        const auto root = scene.loadModel("panels.OBJ");
        require(scene.findChild(root, "left") != Entity{} && scene.query(Component::Mesh).size() == 2,
                "OBJ hierarchy lost named groups");
    }
    auto model = Renderer::loadModel("panels.OBJ");
    require(model.renderType() == RenderType::ThreeD, "Expected a lit 3D model");
    model.material.shader = ShaderCompiler::builtin2D();
    model.material.baseColor = {1, 0, 0};
    require(GPUResourceManager::unload(model), "Model was not resident");
    require(window.beginFrame({0, 0, 0, 1}), "Window unavailable");
    model.draw();
    const auto size = window.pixelSize();
    const auto gap = Core::readPixels(size.x / 2, size.y / 2, 1, 1);
    require(gap[0] == 0, "OBJ groups lost their relative placement");
    for (int x : {size.x / 4, 3 * size.x / 4}) {
        const auto rgba = Core::readPixels(x, size.y / 3, 1, 1);
        require(rgba[0] > 240 && rgba[1] < 10 && rgba[2] < 10, "Missing OBJ group after reload");
    }
    window.present();
}

void writeGrid(int width)
{
    std::ofstream image(SDK_CHECK_DIR "/grid.ppm", std::ios::binary);
    image.exceptions(std::ios::badbit | std::ios::failbit);
    image << "P6\n" << width << " 2\n255\n";
    for (int row = 0; row < 2; ++row) {
        for (int x = 0; x < width; ++x) {
            image.put(x == 1 ? static_cast<char>(255) : 0);
            image.put(0);
            image.put(0);
        }
    }
    image.close();
}

void checkSpriteReload(Window& window)
{
    Assets::setRoot(SDK_CHECK_DIR);
    writeGrid(8);
    auto image = Texture::load2D("grid.ppm");
    auto sprite = Renderer::rectangle(2, 2);
    sprite.material.setSpriteSheet(image, {2, 1, 1, 0, 2, 0});
    for (int i = 0; i < 40; ++i) {
        require(GPUResourceManager::unload(image), "Texture unload failed");
        writeGrid(i % 2 == 0 ? 20 : 8);
        require(window.beginFrame(), "Window unavailable");
        sprite.draw();

        // One red texel just inside the padding detects stale UVs on the first draw.
        const auto size = window.pixelSize();
        const auto rgba = Core::readPixels(size.x / 50, size.y / 2, 1, 1);
        require(rgba[0] > 240 && rgba[1] < 10 && rgba[2] < 10, "Wrong sprite pixel after reload");
        window.present();
    }
}
}

int main(int argc, char** argv)
{
    try {
        // Use an isolated settings file even when tests switch asset folders.
        std::filesystem::create_directories(SDK_CHECK_DIR "/backend/assets");
        Assets::setRoot(SDK_CHECK_DIR "/backend/assets");
        const auto active = Core::backend();
        require(active == Core::preferredBackend(), "Saved backend not applied at startup");
        const std::string name = active == GraphicsBackend::DX11 ? "DX11" : "OpenGL";
        if (argc >= 2) require(argv[1] == name, "Unexpected backend after restart");
        if (argc >= 3) {
            const auto next = std::string(argv[2]) == "DX11" ? GraphicsBackend::DX11 : GraphicsBackend::OpenGL;
            Core::setBackend(next);
            require(Core::preferredBackend() == next && Core::backend() == active, "Renderer changed mid-process");
        }
        checkRotations();
        checkPhysics();
        Window window("Inlay SDK checks", 256, 257);
        window.setVSync(false);
        checkWindowTargets(window);
        Core::setMSAA(4);
        Core::setHDR({true, 1});
        Core::setBloom({true});
        require(window.beginFrame({0.25f, 0, 0, 1}), "HDR frame unavailable");
        const auto red = Core::readPixels(2, 3, 1, 1)[0];
        require(red >= 63 && red <= 65, "Incorrect multisampled HDR color");
        window.present();
        Core::resetGraphicsSettings();
        checkRegistration(window);
        checkEntities();
        checkHierarchy();
        checkImportedScene();
        checkAnimation(window);
        checkLightPixels(window);
        checkPortableShader(window);
        checkModel(window);
        checkSpriteReload(window);
        require(Core::backend() != GraphicsBackend::OpenGL || glGetError() == GL_NO_ERROR, "Graphics error during SDK checks");
        require(Core::backend() == active, "Backend changed during rendering");
        std::cout << name << " C++ SDK checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
