#include "Inlay.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>

#include <cmath>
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

void checkModel(Window& window)
{
    Assets::setRoot(SDK_CHECK_DIR);
    {
        std::ofstream obj(SDK_CHECK_DIR "/panels.OBJ");
        obj << "mtllib missing.mtl\no left\n"
            << "v -1 -1 0\nv -0.1 -1 0\nv -0.1 1 0\nv -1 1 0\nf 1 2 3 4\n"
            << "o right\nv 0.1 -1 0\nv 1 -1 0\nv 1 1 0\nv 0.1 1 0\nf -4 -3 -2 -1\n";
    }
    auto model = Renderer::loadModel("panels.OBJ");
    require(model.renderType() == RenderType::ThreeD, "Expected a lit 3D model");
    model.material.shader = ShaderCompiler::builtin2D();
    model.material.baseColor = {1, 0, 0};
    require(GPUResourceManager::unload(model), "Model was not resident");
    require(window.beginFrame({0, 0, 0, 1}), "Window unavailable");
    model.draw();
    const auto size = window.pixelSize();
    unsigned char gap[4] = {};
    glReadPixels(size.x / 2, size.y / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, gap);
    require(gap[0] == 0, "OBJ groups lost their relative placement");
    for (int x : {size.x / 4, 3 * size.x / 4}) {
        unsigned char rgba[4] = {};
        glReadPixels(x, size.y / 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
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
        unsigned char rgba[4] = {};
        glReadPixels(size.x / 50, size.y / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        require(rgba[0] > 240 && rgba[1] < 10 && rgba[2] < 10, "Wrong sprite pixel after reload");
        window.present();
    }
}
}

int main()
{
    try {
        checkRotations();
        checkPhysics();
        Window window("Inlay SDK checks", 256, 257);
        window.setVSync(false);
        checkRegistration(window);
        checkEntities();
        checkModel(window);
        checkSpriteReload(window);
        require(glGetError() == GL_NO_ERROR, "Graphics error during SDK checks");
        std::cout << "C++ SDK checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
