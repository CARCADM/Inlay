#include "bindings.hpp"

#include "bindingValues.hpp"

#include <cmath>
#include <cstdint>
#include <glm/gtc/matrix_transform.hpp>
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
    const auto id = scene.physicsWorld.addBody(body(options), options.scalar("gravityFactor", 1));
    lua_pushinteger(lua, static_cast<lua_Integer>(id));
    return 1;
}

int replaceBody(lua_State* lua, Bindings& scene)
{
    const Options options(lua, 2);
    scene.physicsWorld.replaceBody(integer(lua, 1), body(options), options.scalar("gravityFactor", 1));
    return 0;
}

int clearPhysics(lua_State*, Bindings& scene)
{
    scene.physicsWorld.clear();
    return 0;
}

int removeBody(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.physicsWorld.removeBody(integer(lua, 1)));
    return 1;
}

int bodyMotion(lua_State* lua, Bindings& scene)
{
    const auto snapshot = scene.physicsWorld.body(integer(lua, 1));
    pushVector(lua, snapshot.transform.position);
    pushVector(lua, snapshot.velocity);
    pushQuaternion(lua, snapshot.transform.rotation);
    pushVector(lua, snapshot.angularVelocity);
    return 4;
}

int setVelocity(lua_State* lua, Bindings& scene)
{
    scene.physicsWorld.setVelocity(integer(lua, 1), vectorAt(lua, 2));
    return 0;
}

int setAngularVelocity(lua_State* lua, Bindings& scene)
{
    scene.physicsWorld.setAngularVelocity(integer(lua, 1), vectorAt(lua, 2));
    return 0;
}

int setFriction(lua_State* lua, Bindings& scene)
{
    scene.physicsWorld.setFriction(integer(lua, 1), number(lua, 2));
    return 0;
}

int resetBody(lua_State* lua, Bindings& scene)
{
    const auto velocity = lua_isnoneornil(lua, 3) ? Vector{} : vectorAt(lua, 3);
    scene.physicsWorld.resetBody(integer(lua, 1), vectorAt(lua, 2), velocity);
    return 0;
}

int stepPhysics(lua_State* lua, Bindings& scene)
{
    scene.physicsWorld.step(number(lua, 1));
    return 0;
}

int hadContact(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.physicsWorld.hadContact(integer(lua, 1), integer(lua, 2)));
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
    throw std::invalid_argument("Expected cube, triangle, rectangle, prism or mesh");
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

TextureSampling sampling(const Options& options, TextureSampling result)
{
    if (options.has("wrap"))
        result.wrapU = result.wrapV = result.wrapW = wrap(options.name("wrap"));
    if (options.has("wrapU")) result.wrapU = wrap(options.name("wrapU"));
    if (options.has("wrapV")) result.wrapV = wrap(options.name("wrapV"));
    if (options.has("wrapW")) result.wrapW = wrap(options.name("wrapW"));
    if (options.has("minFilter")) result.minFilter = filter(options.name("minFilter"));
    if (options.has("magFilter")) result.magFilter = filter(options.name("magFilter"));
    if (options.has("mipmap")) {
        const auto mipmap = options.name("mipmap");
        if (mipmap == "disabled") result.mipmap = MipmapFilter::Disabled;
        else if (mipmap == "nearest") result.mipmap = MipmapFilter::Nearest;
        else if (mipmap == "linear") result.mipmap = MipmapFilter::Linear;
        else throw std::invalid_argument("Expected mipmap linear, nearest or disabled");
    }
    return result;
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

void setSurface(Renderer& mesh, Bindings& scene, const Options& options, Material surface = {})
{
    if (options.has("shader")) {
        const auto shader = options.name("shader");
        surface.shader = shader.empty() ? Shader{} : scene.shaders.registerShader(shader);
    }
    if (surface.shader.isCompute()) throw std::invalid_argument("Material requires a graphics shader");
    for (const char* slot : {"texture", "normalMap", "metallicMap", "roughnessMap", "occlusionMap", "emissiveMap"}) {
        auto& binding = materialSlot(surface, slot);
        if (options.has(slot)) {
            const auto path = options.name(slot);
            binding.image = path.empty() ? Texture{} : Texture::load2D(path);
        }
        binding.sampling = sampling(options, binding.sampling);
    }
    surface.cubemap.image = options.get("cubemap", surface.cubemap.image, cubemap);
    surface.cubemap.sampling = sampling(options, surface.cubemap.sampling);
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
    surface.castShadows = options.flag("castShadows", surface.castShadows);
    surface.receiveShadows = options.flag("receiveShadows", surface.receiveShadows);
    if (!surface.shader.valid())
        surface.shader = mesh.renderType() == RenderType::TwoD ? ShaderCompiler::builtin2D()
                                                              : ShaderCompiler::builtin3D();
    mesh.material = std::move(surface);
}

Renderer makeMesh(lua_State* lua, Bindings& scene)
{
    if (!scene.window) throw std::logic_error("Create meshes in Start or Update");
    const bool defaults = lua_isnoneornil(lua, 2);
    if (defaults) lua_newtable(lua);
    const Options options(lua, defaults ? -1 : 2);
    auto mesh = geometry(text(lua, 1), options);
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

// Negative IDs let object meshes share the existing renderer API without aliasing standalone IDs.
GameObject& objectAt(Bindings& scene, lua_Integer id)
{
    const auto found = scene.objects.find(id);
    if (found == scene.objects.end()) throw std::invalid_argument("Unknown or destroyed GameObject");
    return found->second;
}

Renderer& meshAt(Bindings& scene, lua_Integer id)
{
    if (id < 0) return objectAt(scene, id).renderable();
    const auto found = scene.meshes.find(id);
    if (found == scene.meshes.end()) throw std::invalid_argument("Unknown or destroyed mesh");
    return found->second;
}

Renderer& meshAt(lua_State* lua, Bindings& scene)
{
    return meshAt(scene, integer(lua, 1));
}

int createObject(lua_State* lua, Bindings& scene)
{
    const bool hasBody = !lua_isnoneornil(lua, 3);
    if (!scene.window) throw std::logic_error("Create GameObjects in Start or Update");
    const auto id = scene.nextObject--;
    if (lua_isnoneornil(lua, 1)) {
        if (!hasBody) throw std::invalid_argument("GameObject requires a renderable or physics body");
        const Options options(lua, 3);
        scene.objects.try_emplace(id, scene.physicsWorld, body(options), options.scalar("gravityFactor", 1));
    } else {
        auto mesh = makeMesh(lua, scene);
        if (hasBody) {
            const Options options(lua, 3);
            const auto object = body(options, mesh.transform);
            scene.objects.try_emplace(id, scene.physicsWorld, std::move(mesh), object, options.scalar("gravityFactor", 1));
        } else {
            scene.objects.try_emplace(id, std::move(mesh));
        }
    }
    lua_pushinteger(lua, id);
    return 1;
}

int destroyObject(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.objects.erase(integer(lua, 1)) != 0);
    return 1;
}

int objectRenderable(lua_State* lua, Bindings& scene)
{
    const auto id = integer(lua, 1);
    if (objectAt(scene, id).hasRenderable()) lua_pushinteger(lua, id);
    else lua_pushnil(lua);
    return 1;
}

int objectBodyId(lua_State* lua, Bindings& scene)
{
    const auto& object = objectAt(scene, integer(lua, 1));
    if (object.hasPhysics()) lua_pushinteger(lua, static_cast<lua_Integer>(object.bodyId()));
    else lua_pushnil(lua);
    return 1;
}

int setFrustumCulling(lua_State* lua, Bindings& scene)
{
    meshAt(lua, scene).setFrustumCulling(boolean(lua, 2));
    return 0;
}

int objectVisible(lua_State* lua, Bindings& scene)
{
    objectAt(scene, integer(lua, 1)).setVisible(boolean(lua, 2));
    return 0;
}

int objectTransform(lua_State* lua, Bindings& scene)
{
    const auto& pose = objectAt(scene, integer(lua, 1)).transform();
    lua_createtable(lua, 0, 3);
    pushVector(lua, pose.position);
    lua_setfield(lua, -2, "position");
    pushQuaternion(lua, pose.rotation);
    lua_setfield(lua, -2, "quaternion");
    pushVector(lua, pose.scale);
    lua_setfield(lua, -2, "scale");
    return 1;
}

int setObjectTransform(lua_State* lua, Bindings& scene)
{
    auto& object = objectAt(scene, integer(lua, 1));
    object.setTransform(Options(lua, 2).transform(object.transform()));
    return 0;
}

int setObjectPhysics(lua_State* lua, Bindings& scene)
{
    auto& object = objectAt(scene, integer(lua, 1));
    if (lua_isnil(lua, 2)) {
        object.removePhysics();
    } else {
        const Options options(lua, 2);
        object.setPhysicsObject(scene.physicsWorld, body(options, object.transform()), options.scalar("gravityFactor", 1));
    }
    return 0;
}

// Forward single-body calls through the same validation and return conventions as Physics.
template<Operation operation>
int withBody(lua_State* lua, Bindings& scene)
{
    const auto id = objectAt(scene, integer(lua, 1)).bodyId();
    lua_pushinteger(lua, static_cast<lua_Integer>(id));
    lua_replace(lua, 1);
    return operation(lua, scene);
}

int objectContact(lua_State* lua, Bindings& scene)
{
    const auto& first = objectAt(scene, integer(lua, 1));
    lua_pushboolean(lua, first.hadContact(objectAt(scene, integer(lua, 2))));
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

int draw(lua_State* lua, Bindings& scene)
{
    auto& mesh = meshAt(lua, scene);
    if (!lua_isnoneornil(lua, 2)) mesh.transform = Options(lua, 2).transform();
    if (!lua_isnoneornil(lua, 3)) mesh.material.baseColor = vectorAt(lua, 3).toGlm();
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
    meshAt(lua, scene).transform = Options(lua, 2).transform();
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
    mesh.transform = Options(lua, 2).transform(mesh.transform);
    return 0;
}

int setSampling(lua_State* lua, Bindings& scene)
{
    auto& surface = meshAt(lua, scene).material;
    const auto slot = text(lua, 2);
    auto& binding = materialSlot(surface, slot);
    binding.sampling = sampling(Options(lua, 3), binding.sampling);
    return 0;
}

int destroy(lua_State* lua, Bindings& scene)
{
    lua_pushboolean(lua, scene.meshes.erase(integer(lua, 1)) != 0);
    return 1;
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

int camera(lua_State* lua, Bindings& scene)
{
    const auto size = current(scene).pixelSize();
    const Options options(lua, 1);
    const float nearPlane = options.scalar("near", 0.1f);
    const float farPlane = options.scalar("far", 100);
    const float fov = options.scalar("fov", 45);
    const auto transform = options.transform();
    const bool orthographic = options.has("halfExtent");
    if (nearPlane >= farPlane || (!orthographic && (nearPlane <= 0 || fov <= 0 || fov >= 180)))
        throw std::invalid_argument("Invalid camera field of view or clipping planes");
    if (size.x > 0 && size.y > 0) {
        scene.camera.projection = orthographic
            ? Viewport::orthographic(size.x, size.y, options.scalar("halfExtent", 1), nearPlane, farPlane)
            : glm::perspective(glm::radians(fov), Viewport::aspectRatio(size.x, size.y), nearPlane, farPlane);
    }
    scene.camera.transform = transform;
    scene.camera.activate();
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
    scene.lights.ambientColor = vectorAt(lua, 1).toGlm();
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
        {"updateLight", invoke<updateLight>}, {"uvRegion", invoke<uvRegion>},
        {"textureSize", invoke<textureSize>}, {"setColor", invoke<setColor>},
        {"prepareShadows", invoke<prepareShadows>},
        {"prepareDirectionalShadow", invoke<prepareDirectionalShadow>},
        {"setShadowBounds", invoke<setShadowBounds>},
        {"updateMaterial", invoke<updateMaterial>}, {"updateTransform", invoke<updateTransform>},
        {"setSampling", invoke<setSampling>}, {"editLight", invoke<editLight>},
        {"setLighting", invoke<setLighting>}, {nullptr, nullptr}
    };
    const luaL_Reg objects[] = {
        {"create", invoke<createObject>}, {"destroy", invoke<destroyObject>},
        {"renderable", invoke<objectRenderable>}, {"bodyId", invoke<objectBodyId>},
        {"setVisible", invoke<objectVisible>}, {"setPhysicsObject", invoke<setObjectPhysics>},
        {"getTransform", invoke<objectTransform>}, {"setTransform", invoke<setObjectTransform>},
        {"setColor", invoke<setColor>}, {"updateMaterial", invoke<updateMaterial>},
        {"bodyMotion", invoke<withBody<bodyMotion>>}, {"setVelocity", invoke<withBody<setVelocity>>},
        {"setAngularVelocity", invoke<withBody<setAngularVelocity>>},
        {"setFriction", invoke<withBody<setFriction>>}, {"resetBody", invoke<withBody<resetBody>>},
        {"hadContact", invoke<objectContact>}, {nullptr, nullptr}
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
        {"setGamma", invoke<setGamma>}, {"gamma", invoke<getGamma>},
        {"graphicsSettings", invoke<settings>}, {"setGraphicsSettings", invoke<setSettings>},
        {"resetGraphicsSettings", invoke<resetSettings>}, {nullptr, nullptr}
    };
    installTable(lua, "GPUResourceManager", resources);
    installTable(lua, "Shader", shader);
    installTable(lua, "Renderer", renderer);
    installTable(lua, "Physics", physics);
    installTable(lua, "GameObject", objects);
    installTable(lua, "Core", graphics);
}
