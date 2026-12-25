#include "bindings.hpp"

#include "bindingValues.hpp"

#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
#include <initializer_list>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace LuaBinding;

PhysicsObject body(const Options& options, Transform pose = {})
{
    const auto shape = options.name("shape");
    Collision::Shape collider;
    if (shape == "sphere")
        collider = Collisions::Sphere{options.vec("center"), options.scalar("radius", 0.5f)};
    else if (shape == "capsule")
        collider = Collisions::Capsule{options.vec("start"), options.vec("finish"), options.scalar("radius", 0.5f)};
    else if (shape == "aabb")
        collider = Collisions::AABB{options.vec("min", Vector(-0.5f)), options.vec("max", Vector(0.5f))};
    else if (shape == "obb")
        collider = Collisions::OBB{options.vec("center"), options.vec("halfExtents", Vector(0.5f)), {}};
    else
        throw std::invalid_argument("Expected shape sphere, capsule, aabb or obb");

    PhysicsObject result(Collision(collider), options.scalar("mass", 1), options.scalar("restitution", 0));
    result.transform = options.transform(pose);
    result.velocity = options.vec("velocity");
    result.angularVelocity = options.vec("angularVelocity");
    result.friction = options.scalar("friction", result.friction);
    result.lockRotationX = options.flag("lockRotationX", false);
    result.lockRotationY = options.flag("lockRotationY", false);
    result.lockRotationZ = options.flag("lockRotationZ", false);
    return result;
}

int addBody(lua_State* lua, Bindings& scene)
{
    const Options options(lua, 1);
    const auto id = scene.entities.physics().addBody(body(options), options.scalar("gravityFactor", 1));
    lua_pushinteger(lua, static_cast<lua_Integer>(id));
    return 1;
}

int replaceBody(lua_State* lua, Bindings& scene)
{
    const Options options(lua, 2);
    scene.entities.physics().replaceBody(integer(lua, 1), body(options), options.scalar("gravityFactor", 1));
    return 0;
}

int clearPhysics(lua_State*, Bindings& scene)
{
    scene.entities.physics().clear();
    return 0;
}

int removeBody(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.physics().removeBody(integer(lua, 1)));
    return 1;
}

int bodyMotion(lua_State* lua, Bindings& scene)
{
    const auto snapshot = scene.entities.physics().body(integer(lua, 1));
    pushVector(lua, snapshot.transform.position);
    pushVector(lua, snapshot.velocity);
    pushQuaternion(lua, snapshot.transform.rotation);
    pushVector(lua, snapshot.angularVelocity);
    return 4;
}

int setVelocity(lua_State* lua, Bindings& scene)
{
    scene.entities.physics().setVelocity(integer(lua, 1), vectorAt(lua, 2));
    return 0;
}

int setAngularVelocity(lua_State* lua, Bindings& scene)
{
    scene.entities.physics().setAngularVelocity(integer(lua, 1), vectorAt(lua, 2));
    return 0;
}

int setFriction(lua_State* lua, Bindings& scene)
{
    scene.entities.physics().setFriction(integer(lua, 1), number(lua, 2));
    return 0;
}

int resetBody(lua_State* lua, Bindings& scene)
{
    const auto velocity = lua_isnoneornil(lua, 3) ? Vector{} : vectorAt(lua, 3);
    scene.entities.physics().resetBody(integer(lua, 1), vectorAt(lua, 2), velocity);
    return 0;
}

int stepPhysics(lua_State* lua, Bindings& scene)
{
    scene.entities.step(number(lua, 1));
    return 0;
}

int hadContact(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.physics().hadContact(integer(lua, 1), integer(lua, 2)));
    return 1;
}

int overlaps(lua_State* lua, Bindings&)
{
    const auto a = body({lua, 1});
    const auto b = body({lua, 2});
    lua_pushboolean(lua, a.collider.overlaps(b.collider, a.transform, b.transform));
    return 1;
}

void pushContact(lua_State* lua, const CollisionContact& hit)
{
    lua_newtable(lua);
    pushVector(lua, hit.normal);
    lua_setfield(lua, -2, "normal");
    lua_pushnumber(lua, hit.penetrationDepth);
    lua_setfield(lua, -2, "penetrationDepth");
}

int contact(lua_State* lua, Bindings&)
{
    const auto a = body({lua, 1});
    const auto b = body({lua, 2});
    const auto hit = a.collider.contact(b.collider, a.transform, b.transform);
    if (hit) pushContact(lua, *hit);
    else lua_pushnil(lua);
    return 1;
}

void pushResponse(lua_State* lua, const CollisionResponse& response)
{
    lua_newtable(lua);
    pushVector(lua, response.positionCorrection);
    lua_setfield(lua, -2, "positionCorrection");
    pushVector(lua, response.velocityChange);
    lua_setfield(lua, -2, "velocityChange");
}

int testCollision(lua_State* lua, Bindings&)
{
    const auto a = body({lua, 1});
    const auto b = body({lua, 2});
    const auto hit = lua_rawequal(lua, 1, 2) ? std::nullopt : a.testCollision(b);
    if (!hit) {
        lua_pushnil(lua);
        return 1;
    }
    pushContact(lua, hit->contact);
    pushResponse(lua, hit->first);
    lua_setfield(lua, -2, "first");
    pushResponse(lua, hit->second);
    lua_setfield(lua, -2, "second");
    return 1;
}

template<class T>
std::vector<T> readArray(lua_State* lua, int index, T (*read)(lua_State*, int))
{
    if (!lua_istable(lua, index)) throw std::invalid_argument("Expected an array");
    index = lua_absindex(lua, index);
    const auto count = lua_rawlen(lua, index);
    // A sparse table can have a raw length shorter than its last index. Reject
    // unvisited elements instead of silently dropping vertices, casters or compute data.
    lua_pushnil(lua);
    while (lua_next(lua, index)) {
        if (!lua_isinteger(lua, -2) || lua_tointeger(lua, -2) < 1 ||
            static_cast<std::size_t>(lua_tointeger(lua, -2)) > count)
            throw std::invalid_argument("Expected a dense array indexed from 1");
        lua_pop(lua, 1);
    }
    std::vector<T> result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        lua_rawgeti(lua, index, static_cast<lua_Integer>(i + 1));
        result.push_back(read(lua, -1));
        lua_pop(lua, 1);
    }
    return result;
}

std::vector<glm::vec3> positions(lua_State* lua, int index)
{
    return readArray<glm::vec3>(lua, index, [](lua_State* state, int i) {
        return vectorAt(state, i).toGlm();
    });
}

std::vector<unsigned int> indices(lua_State* lua, int index)
{
    return readArray<unsigned int>(lua, index, [](lua_State* state, int i) {
        const auto value = integer(state, i);
        if (value < 1 || value > std::numeric_limits<unsigned int>::max())
            throw std::invalid_argument("Mesh indices start at 1");
        return static_cast<unsigned int>(value - 1);
    });
}

std::vector<Vector2> texCoords(lua_State* lua, int index)
{
    return readArray(lua, index, vector2At);
}

Renderer geometry(const std::string& kind, const Options& options)
{
    if (kind == "model") return Renderer::loadModel(options.name("path"));
    if (kind == "mesh") {
        const auto type = options.name("renderType", "3D");
        if (type != "2D" && type != "3D") throw std::invalid_argument("Expected renderType 2D or 3D");
        return Renderer(options.get("points", {}, positions), options.get("indices", {}, indices),
                        options.get("normals", {}, positions),
                        type == "2D" ? RenderType::TwoD : RenderType::ThreeD,
                        options.get("texCoords", {}, texCoords));
    }
    if (kind == "cube") return Renderer::cube(options.scalar("side", 1));
    if (kind == "triangle") return Renderer::triangle(options.scalar("side", 1));
    if (kind == "rectangle") return Renderer::rectangle(options.scalar("width", 1), options.scalar("height", 1));
    if (kind == "prism") {
        const float sides = options.scalar("sides", 3);
        if (sides < 3 || sides > 4096 || std::floor(sides) != sides)
            throw std::invalid_argument("Prism sides must be an integer from 3 to 4096");
        return Renderer::prism(options.scalar("radius", 0.5f), options.scalar("depth", 1),
                               static_cast<unsigned int>(sides));
    }
    throw std::invalid_argument("Expected cube, triangle, rectangle, prism, mesh or model");
}

TextureWrap wrap(const std::string& name)
{
    if (name == "repeat") return TextureWrap::Repeat;
    if (name == "mirror") return TextureWrap::MirroredRepeat;
    if (name == "clamp") return TextureWrap::ClampToEdge;
    throw std::invalid_argument("Expected wrap clamp, repeat or mirror");
}

TextureFilter filter(const std::string& name)
{
    if (name == "nearest") return TextureFilter::Nearest;
    if (name == "linear") return TextureFilter::Linear;
    throw std::invalid_argument("Expected nearest or linear texture filtering");
}

// Read the Lua fields once per change, preserving per-slot overrides for omitted settings.
void applySampling(const Options& options, std::initializer_list<TextureBinding*> slots)
{
    auto set = [&](const char* key, auto member, auto parse) {
        if (!options.has(key)) return;
        const auto value = parse(options.name(key));
        for (auto* slot : slots) slot->sampling.*member = value;
    };
    if (options.has("wrap")) {
        const auto value = wrap(options.name("wrap"));
        for (auto* slot : slots)
            slot->sampling.wrapU = slot->sampling.wrapV = slot->sampling.wrapW = value;
    }
    set("wrapU", &TextureSampling::wrapU, wrap);
    set("wrapV", &TextureSampling::wrapV, wrap);
    set("wrapW", &TextureSampling::wrapW, wrap);
    set("minFilter", &TextureSampling::minFilter, filter);
    set("magFilter", &TextureSampling::magFilter, filter);
    set("mipmap", &TextureSampling::mipmap, [](const std::string& name) {
        if (name == "disabled") return MipmapFilter::Disabled;
        if (name == "nearest") return MipmapFilter::Nearest;
        if (name == "linear") return MipmapFilter::Linear;
        throw std::invalid_argument("Expected mipmap linear, nearest or disabled");
    });
}

Texture cubemap(lua_State* lua, int index)
{
    if (lua_isboolean(lua, index) && !lua_toboolean(lua, index)) return {};
    const Options faces(lua, index);
    return Texture::loadCubemap({faces.name("positiveX"), faces.name("negativeX"),
                                 faces.name("positiveY"), faces.name("negativeY"),
                                 faces.name("positiveZ"), faces.name("negativeZ")});
}

TextureBinding& materialSlot(Material& surface, const std::string& slot)
{
    if (slot == "texture") return surface.texture2D;
    if (slot == "cubemap") return surface.cubemap;
    if (slot == "normalMap") return surface.normalMap;
    if (slot == "metallicMap") return surface.metallicMap;
    if (slot == "roughnessMap") return surface.roughnessMap;
    if (slot == "occlusionMap") return surface.occlusionMap;
    if (slot == "emissiveMap") return surface.emissiveMap;
    throw std::invalid_argument("Unknown material texture slot: " + slot);
}

int spriteInteger(lua_State* lua, int index)
{
    const auto value = integer(lua, index);
    if (value < 0 || value > std::numeric_limits<int>::max())
        throw std::invalid_argument("Sprite values must be nonnegative 32-bit integers");
    return static_cast<int>(value);
}

struct SheetOptions {
    SpriteGrid grid;
    float fps = 0;
    int frame = 1;
    bool enabled = false;
};

SheetOptions readSheet(lua_State* lua, int index)
{
    if (lua_isboolean(lua, index) && !boolean(lua, index)) return {};
    const Options options(lua, index);
    const int padding = options.get("padding", 0, spriteInteger);
    const int spacing = options.get("spacing", 0, spriteInteger);
    SheetOptions result;
    result.enabled = true;
    result.grid.columns = options.get("columns", 1, spriteInteger);
    result.grid.rows = options.get("rows", 1, spriteInteger);
    result.grid.paddingX = options.get("paddingX", padding, spriteInteger);
    result.grid.paddingY = options.get("paddingY", padding, spriteInteger);
    result.grid.spacingX = options.get("spacingX", spacing, spriteInteger);
    result.grid.spacingY = options.get("spacingY", spacing, spriteInteger);
    result.fps = options.scalar("fps", 0);
    result.frame = options.get("frame", 1, spriteInteger);
    return result;
}

void setSurface(Renderer& mesh, Bindings& scene, const Options& options, Material surface = {})
{
    if (options.has("shader")) {
        const auto shader = options.name("shader");
        surface.shader = shader.empty() ? Shader{} : scene.shaders.registerShader(shader);
    }
    if (surface.shader.isCompute()) throw std::invalid_argument("Material requires a graphics shader");
    auto load = [&](const char* key, TextureBinding& binding) {
        if (!options.has(key)) return;
        const auto path = options.name(key);
        binding.image = path.empty() ? Texture{} : Texture::load2D(path);
    };
    load("texture", surface.texture2D);
    load("normalMap", surface.normalMap);
    load("metallicMap", surface.metallicMap);
    load("roughnessMap", surface.roughnessMap);
    load("occlusionMap", surface.occlusionMap);
    load("emissiveMap", surface.emissiveMap);
    surface.cubemap.image = options.get("cubemap", surface.cubemap.image, cubemap);
    if (options.has("spriteSheet")) {
        const auto sheet = options.get("spriteSheet", SheetOptions{}, readSheet);
        if (sheet.enabled) {
            surface.setSpriteSheet(surface.texture2D.image, sheet.grid, sheet.fps);
            surface.spriteSheet.setFrame(sheet.frame - 1);
        } else {
            surface.spriteSheet = {};
        }
    } else if (options.has("texture")) {
        surface.spriteSheet = {};
    }
    applySampling(options, {&surface.texture2D, &surface.cubemap, &surface.normalMap,
                            &surface.metallicMap, &surface.roughnessMap, &surface.occlusionMap,
                            &surface.emissiveMap});
    if (options.has("color")) surface.baseColor = options.vec("color").toGlm();
    if (options.has("ambient")) surface.ambientColor = options.vec("ambient").toGlm();
    if (options.has("diffuse")) surface.diffuseColor = options.vec("diffuse").toGlm();
    if (options.has("specular")) surface.specularColor = options.vec("specular").toGlm();
    surface.metallic = options.scalar("metallic", surface.metallic);
    surface.roughness = options.scalar("roughness", surface.roughness);
    surface.ambientOcclusion = options.scalar("ambientOcclusion", surface.ambientOcclusion);
    surface.normalScale = options.scalar("normalScale", surface.normalScale);
    surface.emissiveStrength = options.scalar("emissiveStrength", surface.emissiveStrength);
    if (options.has("emissiveColor")) surface.emissiveColor = options.vec("emissiveColor").toGlm();
    if (surface.metallic < 0 || surface.metallic > 1 || surface.roughness < 0 || surface.roughness > 1 ||
        surface.ambientOcclusion < 0 || surface.ambientOcclusion > 1)
        throw std::invalid_argument("Metallic, roughness and ambient occlusion must be in [0,1]");
    if (surface.normalScale < 0 || surface.emissiveStrength < 0 ||
        glm::any(glm::lessThan(surface.emissiveColor, glm::vec3(0))))
        throw std::invalid_argument("Emission and normal scale must be nonnegative");
    surface.shininess = options.scalar("shininess", surface.shininess);
    surface.opacity = options.scalar("opacity", surface.opacity);
    surface.alphaCutoff = options.scalar("alphaCutoff", surface.alphaCutoff);
    if (!(surface.alphaCutoff >= 0 && surface.alphaCutoff <= 1))
        throw std::invalid_argument("Material alphaCutoff must be in [0,1]");
    surface.packedMetalRough = options.flag("packedMetalRough", surface.packedMetalRough);
    surface.ignoreTextureAlpha = options.flag("ignoreTextureAlpha", surface.ignoreTextureAlpha);
    surface.castShadows = options.flag("castShadows", surface.castShadows);
    surface.receiveShadows = options.flag("receiveShadows", surface.receiveShadows);
    if (!surface.shader.valid())
        surface.shader = mesh.renderType() == RenderType::TwoD ? ShaderCompiler::builtin2D()
                                                              : ShaderCompiler::builtin3D();
    mesh.material = std::move(surface);
}

Renderer makeMesh(lua_State* lua, Bindings& scene, int kind = 1)
{
    if (!scene.window) throw std::logic_error("Create meshes in Start or Update");
    const bool defaults = lua_isnoneornil(lua, kind + 1);
    if (defaults) lua_newtable(lua);
    const Options options(lua, defaults ? -1 : kind + 1);
    auto mesh = geometry(text(lua, kind), options);
    mesh.setFrustumCulling(options.flag("frustumCulling", true));
    mesh.transform = options.transform();
    mesh.uvRegion.scale = {options.scalar("repeatU", 1), options.scalar("repeatV", 1)};
    setSurface(mesh, scene, options);
    return mesh;
}

int create(lua_State* lua, Bindings& scene)
{
    auto mesh = makeMesh(lua, scene);
    const auto id = scene.nextMesh++;
    scene.meshes.emplace(id, std::move(mesh));
    lua_pushinteger(lua, id);
    return 1;
}

Entity entityAt(lua_State* lua, int index = 1)
{
    return static_cast<Entity>(integer(lua, index));
}

Renderer& meshAt(Bindings& scene, lua_Integer id)
{
    if (id < 0) return scene.entities.mesh(static_cast<Entity>(id));
    const auto found = scene.meshes.find(id);
    if (found == scene.meshes.end()) throw std::invalid_argument("Unknown or destroyed mesh");
    return found->second;
}

Renderer& meshAt(lua_State* lua, Bindings& scene)
{
    return meshAt(scene, integer(lua, 1));
}

int createEntity(lua_State* lua, Bindings& scene)
{
    if (!scene.window) throw std::logic_error("Create entities in Start or Update");
    const bool hasBody = !lua_isnoneornil(lua, 3);
    std::optional<Renderer> mesh;
    Transform pose;
    if (!lua_isnoneornil(lua, 1)) {
        mesh.emplace(makeMesh(lua, scene));
        pose = mesh->transform;
    } else if (!lua_isnoneornil(lua, 2)) {
        pose = Options(lua, 2).transform();
    }
    std::optional<PhysicsObject> rigidBody;
    float gravity = 1;
    if (hasBody) {
        const Options options(lua, 3);
        rigidBody = body(options, pose);
        pose = rigidBody->transform;
        gravity = options.scalar("gravityFactor", 1);
    }
    const auto id = scene.entities.create(pose);
    try {
        if (mesh) scene.entities.setMesh(id, std::move(*mesh));
        if (rigidBody) scene.entities.setBody(id, *rigidBody, gravity);
    } catch (...) {
        scene.entities.destroy(id);
        throw;
    }
    lua_pushinteger(lua, static_cast<lua_Integer>(id));
    return 1;
}

int destroyEntity(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.destroy(entityAt(lua)));
    return 1;
}

int alive(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.alive(entityAt(lua)));
    return 1;
}

int animationHas(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.hasAnimator(entityAt(lua)));
    return 1;
}

int animationClips(lua_State* lua, Bindings& scene)
{
    const auto names = scene.entities.animator(entityAt(lua)).clips();
    lua_createtable(lua, static_cast<int>(names.size()), 0);
    lua_Integer index = 1;
    for (const auto& name : names) {
        lua_pushlstring(lua, name.data(), name.size());
        lua_rawseti(lua, -2, index++);
    }
    return 1;
}

int animationPlay(lua_State* lua, Bindings& scene)
{
    scene.entities.animator(entityAt(lua)).play(text(lua, 2));
    return 0;
}

int animationCrossFade(lua_State* lua, Bindings& scene)
{
    scene.entities.animator(entityAt(lua)).crossFade(text(lua, 2), number(lua, 3));
    return 0;
}

int animationPause(lua_State* lua, Bindings& scene)
{
    scene.entities.animator(entityAt(lua)).pause();
    return 0;
}

int animationResume(lua_State* lua, Bindings& scene)
{
    scene.entities.animator(entityAt(lua)).resume();
    return 0;
}

int animationStop(lua_State* lua, Bindings& scene)
{
    scene.entities.animator(entityAt(lua)).stop();
    return 0;
}

int animationSeek(lua_State* lua, Bindings& scene)
{
    scene.entities.animator(entityAt(lua)).seek(number(lua, 2));
    return 0;
}

int animationSetSpeed(lua_State* lua, Bindings& scene)
{
    scene.entities.animator(entityAt(lua)).setSpeed(number(lua, 2));
    return 0;
}

int animationSetLooping(lua_State* lua, Bindings& scene)
{
    scene.entities.animator(entityAt(lua)).setLooping(boolean(lua, 2));
    return 0;
}

int animationCurrent(lua_State* lua, Bindings& scene)
{
    lua_pushstring(lua, scene.entities.animator(entityAt(lua)).current().c_str());
    return 1;
}

int animationPlaying(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.animator(entityAt(lua)).playing());
    return 1;
}

int animationTime(lua_State* lua, Bindings& scene)
{
    lua_pushnumber(lua, scene.entities.animator(entityAt(lua)).time());
    return 1;
}

int animationDuration(lua_State* lua, Bindings& scene)
{
    lua_pushnumber(lua, scene.entities.animator(entityAt(lua)).duration());
    return 1;
}

int animationSpeed(lua_State* lua, Bindings& scene)
{
    lua_pushnumber(lua, scene.entities.animator(entityAt(lua)).speed());
    return 1;
}

int animationLooping(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.animator(entityAt(lua)).looping());
    return 1;
}

int animationUpdate(lua_State* lua, Bindings& scene)
{
    scene.entities.updateAnimations(number(lua, 1));
    return 0;
}

int queryEntities(lua_State* lua, Bindings& scene)
{
    auto required = Component::Transform;
    for (int i = 1; i <= lua_gettop(lua); ++i) {
        const auto name = text(lua, i);
        if (name == "mesh") required = required | Component::Mesh;
        else if (name == "animator") required = required | Component::Animator;
        else if (name == "rigidBody") required = required | Component::RigidBody;
        else if (name != "transform") throw std::invalid_argument("Unknown component: " + name);
    }
    const auto ids = scene.entities.query(required);
    lua_createtable(lua, static_cast<int>(ids.size()), 0);
    lua_Integer index = 1;
    for (const auto id : ids) {
        lua_pushinteger(lua, static_cast<lua_Integer>(id));
        lua_rawseti(lua, -2, index++);
    }
    return 1;
}

int entityMesh(lua_State* lua, Bindings& scene)
{
    if (scene.entities.hasMesh(entityAt(lua))) lua_pushvalue(lua, 1);
    else lua_pushnil(lua);
    return 1;
}

int setEntityMesh(lua_State* lua, Bindings& scene)
{
    const auto id = entityAt(lua);
    scene.entities.setMesh(id, makeMesh(lua, scene, 2));
    return 0;
}

int removeEntityMesh(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.removeMesh(entityAt(lua)));
    return 1;
}

int entityBodyId(lua_State* lua, Bindings& scene)
{
    const auto id = entityAt(lua);
    if (scene.entities.hasBody(id))
        lua_pushinteger(lua, static_cast<lua_Integer>(scene.entities.bodyId(id)));
    else lua_pushnil(lua);
    return 1;
}

int setFrustumCulling(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).setFrustumCulling(boolean(lua, 2));
    return 0;
}

int entityVisible(lua_State* lua, Bindings& scene)
{
    scene.entities.setVisible(entityAt(lua), boolean(lua, 2));
    return 0;
}

int pushEntityPose(lua_State* lua, const Transform& pose)
{
    lua_createtable(lua, 0, 3);
    pushVector(lua, pose.position);
    lua_setfield(lua, -2, "position");
    pushQuaternion(lua, pose.rotation);
    lua_setfield(lua, -2, "quaternion");
    pushVector(lua, pose.scale);
    lua_setfield(lua, -2, "scale");
    return 1;
}

int entityTransform(lua_State* lua, Bindings& scene)
{
    return pushEntityPose(lua, scene.entities.transform(entityAt(lua)));
}

int entityLocalTransform(lua_State* lua, Bindings& scene)
{
    return pushEntityPose(lua, scene.entities.localTransform(entityAt(lua)));
}

int setEntityLocalTransform(lua_State* lua, Bindings& scene)
{
    const auto id = entityAt(lua);
    scene.entities.setLocalTransform(id, Options(lua, 2).transform(scene.entities.localTransform(id)));
    return 0;
}

int destroyEntityTree(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.destroyTree(entityAt(lua)));
    return 1;
}

int loadEntityModel(lua_State* lua, Bindings& scene)
{
    if (!scene.window) throw std::logic_error("Load models in Start or Update");
    lua_pushinteger(lua, static_cast<lua_Integer>(scene.entities.loadModel(text(lua, 1))));
    return 1;
}

int entityName(lua_State* lua, Bindings& scene)
{
    const auto& name = scene.entities.name(entityAt(lua));
    lua_pushlstring(lua, name.data(), name.size());
    return 1;
}

int setEntityName(lua_State* lua, Bindings& scene)
{
    scene.entities.setName(entityAt(lua), text(lua, 2));
    return 0;
}

int findEntityChild(lua_State* lua, Bindings& scene)
{
    const auto child = scene.entities.findChild(entityAt(lua), text(lua, 2),
                                                lua_isnoneornil(lua, 3) || boolean(lua, 3));
    if (child == Entity{}) lua_pushnil(lua);
    else lua_pushinteger(lua, static_cast<lua_Integer>(child));
    return 1;
}

int entityParent(lua_State* lua, Bindings& scene)
{
    const auto parent = scene.entities.parent(entityAt(lua));
    if (parent == Entity{}) lua_pushnil(lua);
    else lua_pushinteger(lua, static_cast<lua_Integer>(parent));
    return 1;
}

int entityChildren(lua_State* lua, Bindings& scene)
{
    const auto children = scene.entities.children(entityAt(lua));
    lua_createtable(lua, static_cast<int>(children.size()), 0);
    lua_Integer index = 1;
    for (auto child : children) {
        lua_pushinteger(lua, static_cast<lua_Integer>(child));
        lua_rawseti(lua, -2, index++);
    }
    return 1;
}

int setEntityParent(lua_State* lua, Bindings& scene)
{
    const auto parent = lua_isnoneornil(lua, 2) ? Entity{} : entityAt(lua, 2);
    scene.entities.setParent(entityAt(lua), parent, lua_isnoneornil(lua, 3) || boolean(lua, 3));
    return 0;
}

int setEntityTransform(lua_State* lua, Bindings& scene)
{
    const auto id = entityAt(lua);
    scene.entities.setTransform(id, Options(lua, 2).transform(scene.entities.transform(id)));
    return 0;
}

int setEntityBody(lua_State* lua, Bindings& scene)
{
    const Options options(lua, 2);
    const auto id = scene.entities.setBody(entityAt(lua), body(options), options.scalar("gravityFactor", 1));
    lua_pushinteger(lua, static_cast<lua_Integer>(id));
    return 1;
}

int removeEntityBody(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.entities.removeBody(entityAt(lua)));
    return 1;
}

// Forward single-body calls through the same validation and return conventions as Physics.
template<Operation operation>
int withBody(lua_State* lua, Bindings& scene)
{
    const auto id = scene.entities.bodyId(entityAt(lua));
    lua_pushinteger(lua, static_cast<lua_Integer>(id));
    lua_replace(lua, 1);
    return operation(lua, scene);
}

int entityContact(lua_State* lua, Bindings& scene)
{
    const auto first = scene.entities.bodyId(entityAt(lua));
    const auto second = scene.entities.bodyId(entityAt(lua, 2));
    lua_pushboolean(lua, scene.entities.physics().hadContact(first, second));
    return 1;
}

int shadowResolution(const Options& options, int fallback)
{
    const auto resolution = options.get<lua_Integer>("resolution", fallback, integer);
    if (resolution <= 0 || resolution > std::numeric_limits<int>::max())
        throw std::invalid_argument("Shadow resolution must be a positive integer in range");
    return static_cast<int>(resolution);
}

int setShadowBounds(lua_State* lua, Bindings& scene)
{
    const Options options(lua, 1);
    const auto minimum = options.vec("minimum", scene.lights.shadowBounds.minimum);
    const auto maximum = options.vec("maximum", scene.lights.shadowBounds.maximum);
    if (maximum.x <= minimum.x || maximum.y <= minimum.y || maximum.z <= minimum.z)
        throw std::invalid_argument("Shadow bounds must have positive extents");
    const int resolution = shadowResolution(options, scene.lights.shadowResolution);
    const auto budget = options.get<lua_Integer>("layerBudget", scene.lights.shadowLayerBudget, integer);
    if (budget < 0 || budget > std::numeric_limits<int>::max())
        throw std::invalid_argument("Shadow layer budget must be a nonnegative integer");
    scene.lights.shadowLayerBudget = static_cast<int>(budget);
    scene.lights.shadowBounds = {minimum, maximum};
    scene.lights.shadowResolution = resolution;
    return 0;
}

std::vector<const Renderer*> shadowCasters(lua_State* lua, Bindings& scene, int index)
{
    const auto ids = readArray(lua, index, integer);
    std::vector<const Renderer*> casters;
    casters.reserve(ids.size());
    for (const auto id : ids) casters.push_back(&meshAt(scene, id));
    return casters;
}

int prepareShadows(lua_State* lua, Bindings& scene)
{
    if (!scene.updating) throw std::logic_error("Prepare shadows in Update");
    scene.shadowsPrepared = false;
    scene.shadows.prepare(scene.lights, shadowCasters(lua, scene, 1));
    scene.shadowsPrepared = true;
    return 0;
}

int prepareDirectionalShadow(lua_State* lua, Bindings& scene)
{
    if (!scene.updating) throw std::logic_error("Prepare directional shadows in Update");
    scene.shadowsPrepared = false;
    const auto light = integer(lua, 1);
    const Options options(lua, 2);
    if (!options.has("minimum") || !options.has("maximum"))
        throw std::invalid_argument("Provide minimum and maximum directional shadow bounds");
    const int resolution = shadowResolution(options, 1024);
    const auto casters = shadowCasters(lua, scene, 3);
    scene.shadows.prepare(scene.lights, static_cast<SceneLighting::LightId>(light),
                          {options.vec("minimum"), options.vec("maximum")}, casters,
                          resolution);
    scene.shadowsPrepared = true;
    return 0;
}

void applyPose(lua_State* lua, Bindings& scene, const Transform& pose)
{
    const auto id = integer(lua, 1);
    if (id < 0) scene.entities.setTransform(static_cast<Entity>(id), pose);
    else meshAt(scene, id).transform = pose;
}

int draw(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    const auto pose = lua_isnoneornil(lua, 2) ? mesh.transform : Options(lua, 2).transform();
    const auto color = lua_isnoneornil(lua, 3) ? mesh.material.baseColor : vectorAt(lua, 3).toGlm();
    if (glm::any(glm::lessThan(color, glm::vec3(0))))
        throw std::invalid_argument("Base color components must be nonnegative");
    if (!lua_isnoneornil(lua, 2)) applyPose(lua, scene, pose);
    mesh.material.baseColor = color;
    if (scene.drawing) {
        if (mesh.renderType() == RenderType::ThreeD && scene.useSceneLights) {
            if (scene.shadowsPrepared) mesh.draw(scene.lights, scene.shadows);
            else mesh.draw(scene.lights);
        } else mesh.draw();
    }
    return 0;
}

int registerRenderable(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, Renderer::RegisterRenderable(meshAt(lua, scene)));
    return 1;
}

int removeRenderable(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, Renderer::RemoveRenderable(meshAt(lua, scene)));
    return 1;
}

int purgeDrawBuffer(lua_State*, Bindings&)
{
    Renderer::PurgeDrawBuffer();
    return 0;
}

int setTransform(lua_State* lua, Bindings& scene)
{
    applyPose(lua, scene, Options(lua, 2).transform());
    return 0;
}

int material(lua_State* lua, Bindings& scene)
{
    setSurface(meshAt(lua, scene), scene, Options(lua, 2));
    return 0;
}

int setColor(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    const auto color = vectorAt(lua, 2).toGlm();
    if (color.r < 0 || color.g < 0 || color.b < 0)
        throw std::invalid_argument("Base color components must be nonnegative");
    mesh.material.baseColor = color;
    return 0;
}

int updateMaterial(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    setSurface(mesh, scene, Options(lua, 2), mesh.material);
    return 0;
}

int updateTransform(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    applyPose(lua, scene, Options(lua, 2).transform(mesh.transform));
    return 0;
}

int setSampling(lua_State* lua, Bindings& scene)
{
    auto& surface = meshAt(lua, scene).material;
    const auto slot = text(lua, 2);
    auto& binding = materialSlot(surface, slot);
    TextureBinding updated;
    updated.sampling = binding.sampling;
    applySampling(Options(lua, 3), {&updated});
    binding.sampling = updated.sampling;
    return 0;
}

int destroy(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.meshes.erase(integer(lua, 1)) != 0);
    return 1;
}

int spriteFrame(lua_State* lua, Bindings& scene)
{
    lua_pushinteger(lua, meshAt(lua, scene).material.spriteSheet.frame() + 1);
    return 1;
}

int setSpriteFrame(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).material.spriteSheet.setFrame(spriteInteger(lua, 2) - 1);
    return 0;
}

int stepSprite(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).material.spriteSheet.step();
    return 0;
}

int backstepSprite(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).material.spriteSheet.backstep();
    return 0;
}

int setSpriteFrameRate(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).material.spriteSheet.setFrameRate(number(lua, 2));
    return 0;
}

int uvRegion(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).uvRegion = {vector2At(lua, 2), vector2At(lua, 3)};
    return 0;
}

Texture resourceTexture(lua_State* lua, Bindings& scene)
{
    if (lua_type(lua, 1) == LUA_TSTRING && text(lua, 1) == "skybox")
        return Renderer::skybox().cubemap;
    auto& surface = meshAt(lua, scene).material;
    const auto slot = lua_isnoneornil(lua, 2) ? "texture" : text(lua, 2);
    return materialSlot(surface, slot).image;
}

std::uint64_t byteCount(lua_State* lua)
{
    const auto value = integer(lua, 1);
    if (value < 0) throw std::invalid_argument("Resource byte count must be nonnegative");
    return static_cast<std::uint64_t>(value);
}

int setTextureBudget(lua_State* lua, Bindings&)
{
    GPUResourceManager::setBudget(byteCount(lua));
    return 0;
}

int trimTextures(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, GPUResourceManager::trimTo(byteCount(lua)));
    return 1;
}

int textureBudget(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, GPUResourceManager::budget());
    return 1;
}

int textureUsage(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, GPUResourceManager::usage());
    return 1;
}

int residentCount(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, GPUResourceManager::residentCount());
    return 1;
}

int setGeometryBudget(lua_State* lua, Bindings&)
{
    GPUResourceManager::setGeometryBudget(byteCount(lua));
    return 0;
}

int geometryBudget(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, GPUResourceManager::geometryBudget());
    return 1;
}

int geometryUsage(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, GPUResourceManager::geometryUsage());
    return 1;
}

int geometryCount(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, GPUResourceManager::geometryCount());
    return 1;
}

int trimGeometry(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, GPUResourceManager::trimGeometryTo(byteCount(lua)));
    return 1;
}

bool geometrySlot(lua_State* lua)
{
    return lua_type(lua, 2) == LUA_TSTRING && text(lua, 2) == "geometry";
}

int resourceBytes(lua_State* lua, Bindings& scene)
{
    const auto result = geometrySlot(lua) ? GPUResourceManager::sizeBytes(meshAt(lua, scene))
                                          : GPUResourceManager::sizeBytes(resourceTexture(lua, scene));
    lua_pushinteger(lua, result);
    return 1;
}

int resourceResident(lua_State* lua, Bindings& scene)
{
    const auto result = geometrySlot(lua) ? GPUResourceManager::isResident(meshAt(lua, scene))
                                          : GPUResourceManager::isResident(resourceTexture(lua, scene));
    lua_pushboolean(lua, result);
    return 1;
}

int loadResource(lua_State* lua, Bindings& scene)
{
    if (geometrySlot(lua)) GPUResourceManager::load(meshAt(lua, scene));
    else GPUResourceManager::load(resourceTexture(lua, scene));
    return 0;
}

int unloadResource(lua_State* lua, Bindings& scene)
{
    const auto result = geometrySlot(lua) ? GPUResourceManager::unload(meshAt(lua, scene))
                                          : GPUResourceManager::unload(resourceTexture(lua, scene));
    lua_pushboolean(lua, result);
    return 1;
}

int textureSize(lua_State* lua, Bindings& scene)
{
    const auto image = resourceTexture(lua, scene);
    if (!image.valid()) {
        lua_pushnil(lua);
        return 1;
    }
    lua_pushinteger(lua, image.width());
    lua_pushinteger(lua, image.height());
    lua_pushinteger(lua, image.mipLevels());
    return 3;
}

glm::mat4 perspective(float fov, float aspect, float nearPlane, float farPlane)
{
    // Multiplying the clipping distances can overflow float before the division.
    const auto projection = glm::perspective(glm::radians(static_cast<double>(fov)),
        static_cast<double>(aspect), static_cast<double>(nearPlane), static_cast<double>(farPlane));
    for (double factor : {projection[0][0], projection[1][1], projection[3][2]}) {
        if (std::abs(factor) > std::numeric_limits<float>::max() || static_cast<float>(factor) == 0)
            throw std::invalid_argument("Perspective projection is outside the supported float range");
    }
    return glm::mat4(projection);
}

int camera(lua_State* lua, Bindings& scene)
{
    const auto size = current(scene).pixelSize();
    const Options options(lua, 1);
    const float nearPlane = options.scalar("near", 0.1f);
    const float farPlane = options.scalar("far", 100);
    const float fov = options.scalar("fov", 45);
    const auto transform = options.transform();
    const bool orthographic = options.has("halfExtent");
    if (transform.scale.x == 0 || transform.scale.y == 0 || transform.scale.z == 0)
        throw std::invalid_argument("Camera scale must be nonzero");
    if (nearPlane >= farPlane || (!orthographic && (nearPlane <= 0 || fov <= 0 || fov >= 180)))
        throw std::invalid_argument("Invalid camera field of view or clipping planes");
    if (size.x > 0 && size.y > 0) {
        scene.camera.projection = orthographic
            ? Viewport::orthographic(size.x, size.y, options.scalar("halfExtent", 1), nearPlane, farPlane)
            : perspective(fov, Viewport::aspectRatio(size.x, size.y), nearPlane, farPlane);
    }
    scene.camera.transform = transform;
    scene.camera.activate();
    scene.recordCamera();
    return 0;
}

Light readLight(const Options& options, Light light = {}, bool partial = false)
{
    if (!partial || options.has("type")) {
        const auto type = options.name("type");
        if (type == "spot") light.type = LightType::Spot;
        else if (type == "point") light.type = LightType::Point;
        else if (type == "directional") light.type = LightType::Directional;
        else throw std::invalid_argument("Expected directional, point or spot");
    }
    light.transform = options.transform(light.transform);
    if (options.has("color")) light.color = options.vec("color").toGlm();
    light.intensity = options.scalar("intensity", light.intensity);
    light.range = options.scalar("range", light.range);
    light.innerAngleDegrees = options.scalar("inner", light.innerAngleDegrees);
    light.outerAngleDegrees = options.scalar("outer", light.outerAngleDegrees);
    light.castShadows = options.flag("castShadows", light.castShadows);
    light.receiveShadows = options.flag("receiveShadows", light.receiveShadows);
    light.shadowStrength = options.scalar("shadowStrength", light.shadowStrength);
    light.shadowBias = options.scalar("shadowBias", light.shadowBias);
    const auto priority = options.get<lua_Integer>("shadowPriority", light.shadowPriority, integer);
    if (priority < std::numeric_limits<int>::min() || priority > std::numeric_limits<int>::max())
        throw std::invalid_argument("Shadow priority must fit a signed 32-bit integer");
    light.shadowPriority = static_cast<int>(priority);
    const auto radius = options.get<lua_Integer>("shadowFilterRadius", light.shadowFilterRadius, integer);
    if (radius < 0 || radius > 2 || light.shadowStrength < 0 || light.shadowStrength > 1 ||
        light.shadowBias < 0 || light.shadowBias > 1)
        throw std::invalid_argument("Shadow strength and bias must be in [0,1] and filter radius in [0,2]");
    if (light.intensity < 0 || glm::any(glm::lessThan(light.color, glm::vec3(0))))
        throw std::invalid_argument("Light intensity and color must be nonnegative");
    if (light.type != LightType::Directional && light.range <= 0)
        throw std::invalid_argument("Point and spot lights need a positive range");
    if (light.type == LightType::Spot &&
        (light.innerAngleDegrees < 0 || light.innerAngleDegrees >= light.outerAngleDegrees ||
         light.outerAngleDegrees > 90))
        throw std::invalid_argument("Spot lights require 0 <= inner < outer <= 90 degrees");
    light.shadowFilterRadius = static_cast<int>(radius);
    return light;
}

int updateLight(lua_State* lua, Bindings& scene)
{
    scene.lights.light(integer(lua, 1)) = readLight({lua, 2});
    return 0;
}

int editLight(lua_State* lua, Bindings& scene)
{
    auto& light = scene.lights.light(integer(lua, 1));
    light = readLight(Options(lua, 2), light, true);
    return 0;
}

int setLighting(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    const Options options(lua, 2);
    auto lighting = mesh.lighting;
    if (options.has("direction")) lighting.direction = options.vec("direction").toGlm();
    if (options.has("color")) lighting.color = options.vec("color").toGlm();
    if (options.has("ambient")) lighting.ambientColor = options.vec("ambient").toGlm();
    mesh.lighting = lighting;
    return 0;
}

int addLight(lua_State* lua, Bindings& scene)
{
    const Light light = readLight({lua, 1});
    lua_pushinteger(lua, scene.lights.addLight(light));
    scene.useSceneLights = true;
    scene.lights.activate();
    return 1;
}

int setSkybox(lua_State* lua, Bindings&)
{
    if (lua_isboolean(lua, 1) && !lua_toboolean(lua, 1)) {
        Renderer::clearSkybox();
        return 0;
    }
    const Options options(lua, 1);
    auto sky = Renderer::skybox();
    sky.cubemap = options.get("cubemap", sky.cubemap, cubemap);
    if (options.has("tint")) sky.tint = options.vec("tint").toGlm();
    sky.intensity = options.scalar("intensity", sky.intensity);
    sky.yaw = options.scalar("yaw", sky.yaw);
    sky.enabled = options.flag("enabled", sky.enabled);
    Renderer::setSkybox(sky);
    return 0;
}

int setMSAA(lua_State* lua, Bindings&)
{
    const auto samples = integer(lua, 1);
    if (samples < 0 || samples > 8) throw std::invalid_argument("MSAA samples must be 0, 2, 4 or 8");
    Core::setMSAA(static_cast<int>(samples));
    return 0;
}

int msaa(lua_State* lua, Bindings&)
{
    lua_pushinteger(lua, Core::msaa());
    return 1;
}

int setHDR(lua_State* lua, Bindings&)
{
    const Options options(lua, 1);
    auto settings = Core::hdr();
    settings.enabled = options.flag("enabled", settings.enabled);
    settings.exposure = options.scalar("exposure", settings.exposure);
    Core::setHDR(settings);
    return 0;
}

int getHDR(lua_State* lua, Bindings&)
{
    const auto settings = Core::hdr();
    lua_createtable(lua, 0, 2);
    lua_pushboolean(lua, settings.enabled);
    lua_setfield(lua, -2, "enabled");
    lua_pushnumber(lua, settings.exposure);
    lua_setfield(lua, -2, "exposure");
    return 1;
}

int setBloom(lua_State* lua, Bindings&)
{
    const Options options(lua, 1);
    auto settings = Core::bloom();
    settings.enabled = options.flag("enabled", settings.enabled);
    settings.threshold = options.scalar("threshold", settings.threshold);
    settings.intensity = options.scalar("intensity", settings.intensity);
    settings.radius = options.scalar("radius", settings.radius);
    Core::setBloom(settings);
    return 0;
}

int getBloom(lua_State* lua, Bindings&)
{
    const auto settings = Core::bloom();
    lua_createtable(lua, 0, 4);
    lua_pushboolean(lua, settings.enabled);
    lua_setfield(lua, -2, "enabled");
    lua_pushnumber(lua, settings.threshold);
    lua_setfield(lua, -2, "threshold");
    lua_pushnumber(lua, settings.intensity);
    lua_setfield(lua, -2, "intensity");
    lua_pushnumber(lua, settings.radius);
    lua_setfield(lua, -2, "radius");
    return 1;
}

int setOcclusionCulling(lua_State* lua, Bindings&)
{
    Core::setOcclusionCulling(boolean(lua, 1));
    return 0;
}

int getOcclusionCulling(lua_State* lua, Bindings&)
{
    lua_pushboolean(lua, Core::occlusionCulling());
    return 1;
}

int getBackend(lua_State* lua, Bindings&)
{
    lua_pushstring(lua, Core::backend() == GraphicsBackend::DX11 ? "DX11" : "OpenGL");
    return 1;
}

int preferredBackend(lua_State* lua, Bindings&)
{
    lua_pushstring(lua, Core::preferredBackend() == GraphicsBackend::DX11 ? "DX11" : "OpenGL");
    return 1;
}

int setBackend(lua_State* lua, Bindings&)
{
    const auto name = text(lua, 1);
    if (name == "DX11") Core::setBackend(GraphicsBackend::DX11);
    else if (name == "OpenGL") Core::setBackend(GraphicsBackend::OpenGL);
    else throw std::invalid_argument("Expected OpenGL or DX11");
    return 0;
}

int setGamma(lua_State* lua, Bindings&)
{
    Core::setGamma(number(lua, 1));
    return 0;
}

int getGamma(lua_State* lua, Bindings&)
{
    lua_pushnumber(lua, Core::gamma());
    return 1;
}

int background(lua_State* lua, Bindings& scene)
{
    scene.background = glm::vec4(vectorAt(lua, 1).toGlm(), 1);
    return 0;
}

int ambient(lua_State* lua, Bindings& scene)
{
    const auto color = vectorAt(lua, 1).toGlm();
    if (glm::any(glm::lessThan(color, glm::vec3(0))))
        throw std::invalid_argument("Scene ambient color must be nonnegative");
    scene.lights.ambientColor = color;
    scene.useSceneLights = true;
    scene.lights.activate();
    return 0;
}

int removeLight(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.lights.removeLight(integer(lua, 1)));
    return 1;
}

int culling(lua_State* lua, Bindings& scene)
{
    current(scene);
    Core::setBackfaceCulling(boolean(lua));
    return 0;
}

int settings(lua_State* lua, Bindings& scene)
{
    current(scene);
    const auto state = Core::graphicsSettings();
    lua_newtable(lua);
    lua_pushboolean(lua, state.backfaceCulling);
    lua_setfield(lua, -2, "backfaceCulling");
    lua_pushboolean(lua, state.depthTest);
    lua_setfield(lua, -2, "depthTest");
    lua_pushboolean(lua, state.depthWrite);
    lua_setfield(lua, -2, "depthWrite");
    lua_pushstring(lua, state.frontFace == FrontFaceWinding::Clockwise ? "cw" : "ccw");
    lua_setfield(lua, -2, "frontFace");
    lua_pushstring(lua, state.depthComparison == DepthComparison::Less ? "less" : "lessEqual");
    lua_setfield(lua, -2, "depthComparison");
    lua_pushstring(lua, state.rasterMode == RasterMode::Fill ? "fill" : "wireframe");
    lua_setfield(lua, -2, "rasterMode");
    return 1;
}

int setSettings(lua_State* lua, Bindings& scene)
{
    current(scene);
    const Options options(lua, 1);
    auto state = Core::graphicsSettings();
    state.backfaceCulling = options.flag("backfaceCulling", state.backfaceCulling);
    state.depthTest = options.flag("depthTest", state.depthTest);
    state.depthWrite = options.flag("depthWrite", state.depthWrite);
    if (options.has("frontFace")) {
        const auto winding = options.name("frontFace");
        if (winding == "cw") state.frontFace = FrontFaceWinding::Clockwise;
        else if (winding == "ccw") state.frontFace = FrontFaceWinding::CounterClockwise;
        else throw std::invalid_argument("Expected frontFace cw or ccw");
    }
    if (options.has("depthComparison")) {
        const auto comparison = options.name("depthComparison");
        if (comparison == "less") state.depthComparison = DepthComparison::Less;
        else if (comparison == "lessEqual") state.depthComparison = DepthComparison::LessEqual;
        else throw std::invalid_argument("Expected depthComparison less or lessEqual");
    }
    if (options.has("rasterMode")) {
        const auto mode = options.name("rasterMode");
        if (mode == "fill") state.rasterMode = RasterMode::Fill;
        else if (mode == "wireframe") state.rasterMode = RasterMode::Wireframe;
        else throw std::invalid_argument("Expected rasterMode fill or wireframe");
    }
    Core::setGraphicsSettings(state);
    return 0;
}

int resetSettings(lua_State*, Bindings& scene)
{
    current(scene);
    Core::resetGraphicsSettings();
    return 0;
}

int setShaderCache(lua_State* lua, Bindings&)
{
    Shader::setCacheEnabled(boolean(lua));
    return 0;
}

int shaderCacheEnabled(lua_State* lua, Bindings&)
{
    lua_pushboolean(lua, Shader::cacheEnabled());
    return 1;
}

int shaderCacheHit(lua_State* lua, Bindings& scene)
{
    current(scene);
    lua_pushboolean(lua, scene.shaders.registerShader(text(lua, 1)).loadedFromCache());
    return 1;
}

int loadShader(lua_State* lua, Bindings& scene)
{
    current(scene);
    scene.shaders.registerShader(text(lua, 1));
    lua_pushvalue(lua, 1);
    return 1;
}

int reloadShader(lua_State* lua, Bindings& scene)
{
    current(scene);
    scene.shaders.reloadShader(text(lua, 1));
    lua_pushvalue(lua, 1);
    return 1;
}

int isCompute(lua_State* lua, Bindings& scene)
{
    current(scene);
    lua_pushboolean(lua, scene.shaders.registerShader(text(lua, 1)).isCompute());
    return 1;
}

int hasGeometry(lua_State* lua, Bindings& scene)
{
    current(scene);
    lua_pushboolean(lua, scene.shaders.registerShader(text(lua, 1)).hasGeometry());
    return 1;
}

int dispatchShader(lua_State* lua, Bindings& scene)
{
    current(scene);
    const auto groupCount = [&](int index) {
        const auto value = lua_isnoneornil(lua, index) ? 1 : integer(lua, index);
        if (value <= 0 || value > std::numeric_limits<unsigned>::max())
            throw std::invalid_argument("Compute group counts must be positive integers");
        return static_cast<unsigned>(value);
    };
    const auto shader = scene.shaders.registerShader(text(lua, 1));
    const auto values = shader.dispatch(readArray(lua, 2, number), groupCount(3), groupCount(4), groupCount(5));
    lua_createtable(lua, static_cast<int>(values.size()), 0);
    lua_Integer index = 1;
    for (float value : values) {
        lua_pushnumber(lua, value);
        lua_rawseti(lua, -2, index++);
    }
    return 1;
}

int rotate(lua_State* lua, Bindings&)
{
    pushVector(lua, Math::rotate(vectorAt(lua, 1), Math::fromEulerDegrees(vectorAt(lua, 2))));
    return 1;
}
}

void Bindings::install(lua_State* lua)
{
    using namespace LuaBinding;
    // Lua copies this pointer into every new coroutine's extra space.
    static_assert(LUA_EXTRASPACE >= sizeof(Bindings*));
    *static_cast<Bindings**>(lua_getextraspace(lua)) = this;
    installEngine(lua);
    const luaL_Reg resources[] = {
        {"setBudget", invoke<setTextureBudget>}, {"budget", invoke<textureBudget>},
        {"usage", invoke<textureUsage>}, {"residentCount", invoke<residentCount>},
        {"isResident", invoke<resourceResident>}, {"sizeBytes", invoke<resourceBytes>},
        {"load", invoke<loadResource>}, {"unload", invoke<unloadResource>},
        {"trimTo", invoke<trimTextures>},
        {"setGeometryBudget", invoke<setGeometryBudget>}, {"geometryBudget", invoke<geometryBudget>},
        {"geometryUsage", invoke<geometryUsage>}, {"geometryCount", invoke<geometryCount>},
        {"trimGeometryTo", invoke<trimGeometry>}, {nullptr, nullptr}
    };
    const luaL_Reg shader[] = {
        {"setCacheEnabled", invoke<setShaderCache>}, {"cacheEnabled", invoke<shaderCacheEnabled>},
        {"loadedFromCache", invoke<shaderCacheHit>},
        {"load", invoke<loadShader>}, {"reload", invoke<reloadShader>}, {"isCompute", invoke<isCompute>},
        {"hasGeometry", invoke<hasGeometry>}, {"dispatch", invoke<dispatchShader>}, {nullptr, nullptr}
    };
    const luaL_Reg renderer[] = {
        {"create", invoke<create>}, {"destroy", invoke<destroy>}, {"draw", invoke<draw>},
        {"RegisterRenderable", invoke<registerRenderable>}, {"RemoveRenderable", invoke<removeRenderable>},
        {"PurgeDrawBuffer", invoke<purgeDrawBuffer>}, {"setTransform", invoke<setTransform>},
        {"material", invoke<material>}, {"camera", invoke<::camera>}, {"addLight", invoke<addLight>},
        {"removeLight", invoke<removeLight>}, {"ambient", invoke<ambient>},
        {"setSkybox", invoke<setSkybox>}, {"setFrustumCulling", invoke<setFrustumCulling>},
        {"background", invoke<::background>}, {"culling", invoke<culling>}, {"rotate", invoke<rotate>},
        {"spriteFrame", invoke<spriteFrame>}, {"setSpriteFrame", invoke<setSpriteFrame>},
        {"stepSprite", invoke<stepSprite>}, {"backstepSprite", invoke<backstepSprite>},
        {"setSpriteFrameRate", invoke<setSpriteFrameRate>},
        {"updateLight", invoke<updateLight>}, {"uvRegion", invoke<uvRegion>},
        {"textureSize", invoke<textureSize>}, {"setColor", invoke<setColor>},
        {"prepareShadows", invoke<prepareShadows>},
        {"prepareDirectionalShadow", invoke<prepareDirectionalShadow>},
        {"setShadowBounds", invoke<setShadowBounds>},
        {"updateMaterial", invoke<updateMaterial>}, {"updateTransform", invoke<updateTransform>},
        {"setSampling", invoke<setSampling>}, {"editLight", invoke<editLight>},
        {"setLighting", invoke<setLighting>}, {nullptr, nullptr}
    };
    const luaL_Reg animationMethods[] = {
        {"has", invoke<animationHas>},
        {"clips", invoke<animationClips>},
        {"play", invoke<animationPlay>},
        {"crossFade", invoke<animationCrossFade>},
        {"pause", invoke<animationPause>},
        {"resume", invoke<animationResume>},
        {"stop", invoke<animationStop>},
        {"seek", invoke<animationSeek>},
        {"setSpeed", invoke<animationSetSpeed>},
        {"setLooping", invoke<animationSetLooping>},
        {"current", invoke<animationCurrent>},
        {"playing", invoke<animationPlaying>},
        {"time", invoke<animationTime>},
        {"duration", invoke<animationDuration>},
        {"speed", invoke<animationSpeed>},
        {"looping", invoke<animationLooping>},
        {"update", invoke<animationUpdate>},
        {nullptr, nullptr}
    };
    const luaL_Reg entityMethods[] = {
        {"destroyTree", invoke<destroyEntityTree>},
        {"loadModel", invoke<loadEntityModel>}, {"findChild", invoke<findEntityChild>},
        {"name", invoke<entityName>}, {"setName", invoke<setEntityName>},
        {"create", invoke<createEntity>}, {"destroy", invoke<destroyEntity>},
        {"alive", invoke<alive>}, {"query", invoke<queryEntities>},
        {"mesh", invoke<entityMesh>}, {"bodyId", invoke<entityBodyId>},
        {"setMesh", invoke<setEntityMesh>}, {"removeMesh", invoke<removeEntityMesh>},
        {"setBody", invoke<setEntityBody>}, {"removeBody", invoke<removeEntityBody>},
        {"setVisible", invoke<entityVisible>},
        {"parent", invoke<entityParent>}, {"children", invoke<entityChildren>},
        {"setParent", invoke<setEntityParent>},
        {"getLocalTransform", invoke<entityLocalTransform>},
        {"setLocalTransform", invoke<setEntityLocalTransform>},
        {"getTransform", invoke<entityTransform>}, {"setTransform", invoke<setEntityTransform>},
        {"setColor", invoke<setColor>}, {"updateMaterial", invoke<updateMaterial>},
        {"bodyMotion", invoke<withBody<bodyMotion>>}, {"setVelocity", invoke<withBody<setVelocity>>},
        {"setAngularVelocity", invoke<withBody<setAngularVelocity>>},
        {"setFriction", invoke<withBody<setFriction>>}, {"resetBody", invoke<withBody<resetBody>>},
        {"hadContact", invoke<entityContact>}, {nullptr, nullptr}
    };
    const luaL_Reg physics[] = {
        {"replaceBody", invoke<replaceBody>}, {"clear", invoke<clearPhysics>},
        {"addBody", invoke<addBody>}, {"removeBody", invoke<removeBody>},
        {"setAngularVelocity", invoke<setAngularVelocity>}, {"setFriction", invoke<setFriction>},
        {"bodyMotion", invoke<bodyMotion>}, {"setVelocity", invoke<setVelocity>},
        {"resetBody", invoke<resetBody>}, {"step", invoke<stepPhysics>},
        {"hadContact", invoke<hadContact>},
        {"overlaps", invoke<overlaps>}, {"contact", invoke<contact>},
        {"testCollision", invoke<testCollision>}, {nullptr, nullptr}
    };
    const luaL_Reg graphics[] = {
        {"setMSAA", invoke<setMSAA>}, {"msaa", invoke<msaa>},
        {"setHDR", invoke<setHDR>}, {"hdr", invoke<getHDR>},
        {"setBloom", invoke<setBloom>}, {"bloom", invoke<getBloom>},
        {"setOcclusionCulling", invoke<setOcclusionCulling>},
        {"occlusionCulling", invoke<getOcclusionCulling>},
        {"backend", invoke<getBackend>}, {"setBackend", invoke<setBackend>},
        {"preferredBackend", invoke<preferredBackend>},
        {"setGamma", invoke<setGamma>}, {"gamma", invoke<getGamma>},
        {"graphicsSettings", invoke<settings>}, {"setGraphicsSettings", invoke<setSettings>},
        {"resetGraphicsSettings", invoke<resetSettings>}, {nullptr, nullptr}
    };
    installTable(lua, "GPUResourceManager", resources);
    installTable(lua, "Shader", shader);
    installTable(lua, "Renderer", renderer);
    installTable(lua, "Physics", physics);
    installTable(lua, "Animator", animationMethods);
    installTable(lua, "Entity", entityMethods);
    installTable(lua, "Core", graphics);
}
