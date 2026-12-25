# Inlay C++ development

Create a **C++** project in [Inlay Hub](https://github.com/CARCADM/Inlay/releases) on Windows x64. Open the workspace in VS Code and edit `project/main.cpp` and `project/assets/`. C++ gives you direct control of the application loop and native APIs. To write scenes with Lua, choose **Lua** when creating a project.

## C++ API

The included SDK supplies Inlay.hpp, the import library and the engine DLL. Install Visual Studio or Build Tools with the x64 C++ toolchain, CMake 3.20 or newer and Ninja. The script uses the current x64 developer environment or discovers the toolchain with `vswhere`. Run the batch file from the workspace root. Give it your renamed project folder if needed.

~~~powershell
.\build.bat project
.\build\project\Game.exe
~~~

For your own CMake target, add SDK/ to CMAKE_PREFIX_PATH, use find_package(Inlay CONFIG REQUIRED) and link Inlay::Inlay. Use a compatible x64 MSVC toolchain and Release runtime. Keep the matching engine DLL and the native runtime dependencies from Runtime/ beside the executable when moving a native build to another machine. The build script copies the matching DLLs beside the executable. Include the notices in Runtime/Licenses/ when distributing the game. Recompile with matching headers, import library and DLL. See [entity migration](#entities-and-components).

The release starter opens an empty window. The recommended workspace is below. Put reusable implementation files in `src/`, add them to `add_executable` and place headers in `include/`. Asset subfolders are optional. The first example uses your own image.

```text
project/
    CMakeLists.txt
    main.cpp
    inlay.renderer
    include/
    src/
    assets/
        shaders/
        textures/
```

The starter uses the source assets during development. For distribution, copy your assets and licenses and change the asset root to a location relative to the installed game.

### Graphics backend

Choose **OpenGL** or **DX11** under **Graphics backend** when creating a project. To change an existing project, select its row in the Hub and use **Next launch**. Restart the game to apply a change. All windows in a process share one backend.

The Hub and game share `project/inlay.renderer` beside `assets/`. It contains one value, `OpenGL` or `DX11`. Projects without the file use OpenGL. An invalid value stops startup with a diagnostic. Correct it in the Hub or edit the file. Saving requires write access to that folder. Press **F5** in the Hub to reread a change made by the game. A project created with an older runtime needs the updated kit to use DX11.

OpenGL requires a 4.3 core driver. DX11 requests Direct3D feature level 11.0 and can fall back to the Windows software renderer (WARP) when hardware initialization fails. Software rendering can be considerably slower.

Call `Assets::setRoot(GAME_ASSET_DIR)` before creating a window or using any graphics API, including the backend getters. The first graphics call fixes the project location for this process. With no explicit asset root, the engine looks in the working directory. For a distributed game, place `inlay.renderer` alongside the installed `assets/` folder.

```cpp
const auto active = Core::backend();
const auto nextLaunch = Core::preferredBackend();
// Run this when the player chooses Direct3D 11 in a settings menu.
Core::setBackend(GraphicsBackend::DX11);
```

Use `GraphicsBackend::OpenGL` to switch back. Even a call before the first window saves the new choice for the next process. Invalid arguments and read or write failures raise exceptions. `Core::resetGraphicsSettings()` leaves this choice alone.

For diagnostics, `Core::readPixels(x, y, width, height)` reads the selected scene before `present()` and returns bottom-up RGBA8 bytes. Supply a nonempty rectangle within the target, measured from the bottom left. This synchronous operation resolves multisampling and clamps HDR colors before the final display pass. Avoid it in a normal frame loop.

### First scene

This complete `main.cpp` draws a square. Save your image at `project/assets/textures/brick.jpg` first. Press **F** to turn it around and **C** to toggle culling. With culling on, the back disappears. With culling off, the back shows a mirrored image.

```cpp
#include "Inlay.hpp"
#include <exception>
#include <iostream>

int main()
{
    try {
        Assets::setRoot(GAME_ASSET_DIR);
        Window window("Textured square");
        Core::setBackfaceCulling(true);

        Viewer camera;
        camera.transform.position.z = 3.0f;
        Scene scene;
        const Entity wall = scene.create(Renderer::rectangle(2.0f, 2.0f));
        scene.mesh(wall).material.texture2D.image = Texture::load2D("textures/brick.jpg");

        bool flipped = false;
        while (EventBus::PollEvents()) {
            if (Input::GetDown(KeyCode::Escape)) break;

            if (Input::GetDown(KeyCode::C))
                Core::setBackfaceCulling(!Core::graphicsSettings().backfaceCulling);

            if (Input::GetDown(KeyCode::F)) {
                flipped = !flipped;
                const float yaw = flipped ? 180.0f : 0.0f;
                auto pose = scene.transform(wall);
                pose.rotation = Math::fromEulerDegrees({0.0f, yaw, 0.0f});
                scene.setTransform(wall, pose);
            }

            if (!window.beginFrame()) continue;
            const auto size = window.pixelSize();
            camera.projection = Viewport::orthographic(size.x, size.y, 1.5f, 0.1f, 10.0f);
            window.present();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
```

Create the window first and keep it alive until the meshes, textures, shaders and shader compilers have been destroyed. Use the main thread. Load assets once before the loop. Transform and material edits persist, and each `draw()` applies only to the current frame.

The starter CMake project defines `GAME_ASSET_DIR` as its source directory’s `assets/` folder. In another application, pass your own asset directory to `Assets::setRoot()`. The default is `assets/` beneath the working directory. `Assets::resolve()` accepts either slash and rejects absolute paths and paths that escape the root.

### Entities and components

Replace each `GameObject` variable with an `Entity` ID from a persistent `Scene`. Include `Inlay.hpp` and `<algorithm>` for this example and rebuild with the matching SDK and DLL. The scene owns the components. Copying or discarding an ID has no effect on their lifetime. Declare the scene after its window and use it on the main thread.

```cpp
Scene scene;
Transform pose;
pose.position = {0, 2, 0};
const Entity crate = scene.create(pose);
scene.setMesh(crate, Renderer::cube()).material.baseColor = {1, 0.5f, 0.1f};
PhysicsObject box(Collision{Collisions::OBB{{}, Vector(0.5f), {}}});
const auto body = scene.setBody(crate, box);
scene.physics().setAngularVelocity(body, {0, 2, 0});

// Inside the frame loop, after gameplay input and before presentation
scene.step(std::min(Engine::GetDeltaTimeF(), 0.1f));
for (Entity id : scene.query(Component::Mesh | Component::RigidBody)) {
    if (scene.transform(id).position.y < -20) scene.destroy(id);
}
```

| Scene method | Behavior |
| --- | --- |
| `create()`, `create(pose)`, `create(Renderer::cube())` | Create a transform alone or take a renderer and its initial pose. |
| `alive(id)`, `destroy(id)` | A stale or foreign ID returns false. Destruction releases both components. |
| `query(required)` | Return a snapshot in creation order. Omit the filter for all entities. Combine `Component::Transform`, `Component::Mesh`, `Component::RigidBody` and `Component::Animator` with the bitwise OR operator. |
| `transform(id)`, `setTransform(id, pose)` | Read the current transform or move all components together. A body gets rebuilt with its velocities and gravity preserved. Use solver velocities for continuous motion. |
| `setMesh(id, renderer)`, `removeMesh(id)`, `hasMesh(id)` | Attach or replace a visible mesh at the entity pose, detach it or check for it. |
| `mesh(id)`, `setVisible(id, visible)` | Borrow the renderer for material and mesh edits or toggle automatic drawing. Hidden meshes still match queries. |
| `setBody(id, description, gravityFactor)` | Attach or replace a rigid body at the entity pose. The factor defaults to 1. Replacement preserves the body ID. |
| `bodyId(id)`, `hasBody(id)`, `removeBody(id)` | Get the simulation ID, test membership or detach while keeping the last pose. |
| `physics()`, `step(seconds)` | Borrow the [PhysicsWorld](#physics-world) or advance it once for all bodies in this scene. |

Use `scene.mesh(id).material` for surface edits. A borrowed mesh expires on removal, replacement or destruction. Keep the mesh in its store. Direct writes to its renderer transform affect drawing only and later pose updates overwrite them. Attachments use the current entity pose, overriding the incoming renderer or body transform. Set matching local dimensions on the mesh and collider.

For solver commands, use `scene.physics().setVelocity(scene.bodyId(id), velocity)`. Direct world resets and replacements publish their poses immediately. Clearing the world detaches all rigid bodies, including those attached to entities. Access to a missing component throws. Component removal returns false when already absent. Check `alive` if another action may have destroyed a later query result.

### Scene hierarchies

```cpp
Scene scene;
const auto pivot = scene.create();
const auto marker = scene.create(Renderer::cube(0.15f));
scene.setParent(marker, pivot);
Transform offset;
offset.position = {0, 2, 0};
scene.setLocalTransform(marker, offset);
const auto children = scene.children(pivot);
const auto local = scene.localTransform(marker);
scene.setParent(marker); // Detach at the current world pose
```

`scene.parent(id)` returns `Entity{}` for a root. Use `scene.transform(id)` and `scene.setTransform(id, pose)` for world space. Local and world getters borrow the stored transforms until destruction. Copy a pose before changing it.

Each entity has at most one parent. Children inherit translation, quaternion rotation and component-wise scale. Parent scale applies to the local offset before rotation. Shear is unsupported. Use nonzero scale on every parent axis and respect each collider's world-scale restrictions.

Reparenting keeps the world pose by default. Pass `false` as the third argument to keep the local pose instead. Destroying a parent detaches its direct children at their current world poses. Their descendants stay attached. Children are returned as a snapshot in attachment order.

**One dynamic body per root-to-leaf path.** Positive-mass siblings are fine. A dynamic ancestor and descendant are forbidden even with several empty entities between them. Cycles and conflicting reparenting, body attachments or direct solver replacements raise errors before the edit takes effect.

Jolt owns dynamic world poses. Moving, rotating or scaling an ancestor or reparenting a dynamic body (even with `false`) updates the body's local transform while preserving its world pose and velocity. Explicit local or world edits on that body teleport it. After simulation or a reset, visual children and static colliders follow. Static descendants remain separate colliders, so avoid overlapping them with their dynamic parent.

### Draw buffer

Register a mesh once to draw it just before each drawable window swaps. Call `beginFrame()` to clear the window and `present()` when ready. Buffered draws follow immediate draws. Each presentation draws opaque and cutout 3D meshes first, then blended 3D meshes from far to near using the transformed center of each mesh’s bounds. Equal depths keep registration order. 2D meshes keep their original slots. For immediate rendering, submit opaque meshes first and blended meshes back to front. Intersecting translucent meshes may need to be split for accurate sorting. Set an active `SceneLighting` to use scene lights and [automatic shadows](#scene-shadows) for buffered 3D meshes. Without a scene they use per-mesh fallback lighting.

```cpp
auto mesh = Renderer::rectangle();
Renderer::RegisterRenderable(mesh);

// Inside the frame loop, the window draws the registered mesh when it presents.
if (window.beginFrame()) window.present();

Renderer::RemoveRenderable(mesh);
Renderer::PurgeDrawBuffer();
```

Duplicate registration returns `false`. Removal returns whether the mesh was registered. Purge drops every registration and leaves the meshes alive. Destruction and moves unregister the affected meshes, so register the destination again after a move. Keep mesh and window operations on the main thread. Immediate draws remain useful for per-window control.

### Meshes

Each factory creates a distinct, movable `Renderer`. Dimensions must be finite and positive. All four primitives include normals and UVs.

| Factory with defaults | Geometry | Default shading |
| --- | --- | --- |
| `Renderer::rectangle(1.0f, 1.0f)` | Centered XY plane, width and height, front toward +Z | Unlit 2D |
| `Renderer::triangle(1.0f)` | Equilateral XY triangle centered on its centroid, front toward +Z | Unlit 2D |
| `Renderer::cube(1.0f)` | Centered cube with one full image per face | Lit 3D |
| `Renderer::prism(0.5f, 1.0f, 3)` | Regular prism along Z, circumradius, depth and 3–4096 sides | Lit 3D |

`renderType()` reports the original `RenderType::TwoD` or `RenderType::ThreeD` choice. Both use world transforms, projection, depth and culling. `render()` is an alias for `draw()`. A renderer can be moved but cannot be copied or drawn after being moved from.

### Model hierarchies

Use `Scene::loadModel` with a current window for glTF 2.0, GLB or OBJ. Missing names return `Entity{}`.

```cpp
const Entity turbine = scene.loadModel("models/turbine.glb");
scene.setTransform(turbine, Transform{{1, 0, -2}});
const Entity rotor = scene.findChild(turbine, "Rotor");
if (rotor != Entity{}) {
    auto pose = scene.localTransform(rotor);
    pose.rotation = Math::fromEulerDegrees({0, 0, 45});
    scene.setLocalTransform(rotor, pose);
}
// When finished, call scene.destroyTree(turbine).
```

The returned entity is an identity placement root named after the file stem. It contains the source hierarchy, including empty pivots. A single triangle mesh attaches directly to its node. Multiple primitives become separate mesh children, each with its own material. Edit a pivot in local space to move its whole branch. Loading adds no physics bodies.

- `name(id)` reads a label and `setName(id, label)` changes it. Names can repeat. `findChild(id, label, recursive)` searches descendants in breadth-first order, matching case exactly. Pass `false` for immediate children only.
- `destroyTree(root)` removes the entire current subtree, including any children added later. Detach anything you want to keep first. Ordinary `destroy(root)` preserves the children.
- Put the model under `assets/`. Keep external buffers, images and OBJ material files at the relative paths referenced by the asset, within the asset root. GLB and embedded PNG/JPEG images are supported. Missing required data raises an error and leaves no partial hierarchy.
- The lit shader uses base color, opacity, metallic and roughness factors, normal scale, emission, and available base color, normal, metallic, roughness, occlusion and emissive maps. `packedMetalRough` selects glTF blue metallic and green roughness channels. Clear it when replacing these maps with red-channel images. `ignoreTextureAlpha` controls opaque base textures. Imported wrap modes are applied.
- Live instances share geometry per resolved model path and mesh index. External images share by path and embedded images by model path and image index. Manual GPU unloading affects every instance using the resource. The next required draw restores it. Material edits, visibility and transforms remain independent. Release all instances before replacing files on disk.

Use triangle models with one UV set and decomposable translation, rotation and scale. See [skeletal animation](#skeletal-animation) for skins and clips. Morph animation, imported cameras and lights, vertex colors, additional UV sets, texture transforms, advanced material extensions and per-material double-sided rendering are outside this importer. Use uniform scale above rotated children to avoid shear. The physics playground demonstrates a turbine driven by script rotation.

#### Flattened OBJ models

Create the model on the main thread with a current window. A standalone renderer uses `draw()` or manual registration. A scene registers an attached mesh automatically.

```cpp
Scene scene;
const Entity crate = scene.create(Renderer::loadModel("models/crate.obj"));
scene.mesh(crate).material.baseColor = {0.8f, 0.5f, 0.2f};
```

Supply your own `assets/models/crate.obj` or choose any path under `assets/`. The importer preserves the source origin, coordinates and units. It combines object and group nodes into one lit 3D mesh, triangulates polygons and reads normals and the first UV set. Missing normals are generated. If the entire file lacks UVs, the renderer generates planar coordinates. In mixed files, groups without UVs use (0, 0).

Apply one material and any textures through the existing mesh options. The loader ignores MTL sidecars, points and lines. This single-mesh loader accepts static OBJ only. Unreadable files, unsupported extensions and files without usable faces raise errors. The model has one transform and no physics by default. Attach a primitive collider through the scene API if needed.

#### Custom triangles

Supply positions in local space and zero-based indices in groups of three. List each triangle counterclockwise as viewed from its front. The constructor uploads the data immediately.

```cpp
const std::vector<glm::vec3> points{
    {-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}
};
const std::vector<unsigned int> indices{0, 1, 2, 0, 2, 3};
const std::vector<Vector2> uv{{0, 0}, {1, 0}, {1, 1}, {0, 1}};

Renderer panel(points, indices, {}, RenderType::TwoD, uv);
panel.material.texture2D.image = Texture::load2D("textures/brick.jpg");
```

- The vector overload takes `points, indices, normals, type, texCoords`. Omit the last three for generated normals, 3D shading and generated UVs. Each supplied attribute array needs one entry per vertex.
- The raw array overload takes `points, pointCount, indices, indexCount, normals, type, texCoords`. Use `nullptr` for omitted attribute arrays. Counts are numbers of elements.
- Generated normals average adjacent face contributions by area. Split vertices to get hard edges or separate UVs at a seam. Generated UVs use the XY bounds in 2D and the two widest axes in 3D. A flat axis maps to 0.5.

### Skeletal animation

Import a glTF 2.0 or GLB file with skins or node animation. The placement root owns the Animator. `scene.hasAnimator(root)` checks for it and `scene.query(Component::Animator)` finds all animated roots. A borrowed controller expires when you destroy its root.

```cpp
// Once, with a current window
const auto flower = scene.loadModel("models/flower.glb");
auto& player = scene.animator(flower);
player.play("Sway");

// In your frame loop
if (Input::GetDown(KeyCode::B)) player.crossFade("Bow", 0.4f);
scene.step(dt);
```

Advance once per frame. `scene.step(dt)` runs physics followed by all animators. For animation alone use `scene.updateAnimations(dt)` instead. Calling both advances playback twice. Calling `scene.physics().step(dt)` directly advances only the solver.

| Call | Behavior |
| --- | --- |
| `player.clips()` | Names in file order. A skin without clips returns an empty list. |
| `player.play(name)` | Start or restart at time zero. Clip names are case sensitive. |
| `player.crossFade(name, seconds)` | Blend into a new clip over real seconds. Zero switches immediately. Interrupting a transition starts from the blended pose. |
| `player.pause()` | Freeze playback and any transition. |
| `player.resume()` | Continue the selected clip. |
| `player.stop()` | Clear playback and restore the imported pose on animated nodes. |
| `player.seek(seconds)` | Sample now, clamped to the clip length. Cancels a transition and preserves pause state. |
| `player.setSpeed(rate)` | Nonnegative multiplier, initially 1. Zero holds the playhead. Use pause to freeze fades too. |
| `player.setLooping(enabled)` | Default true. When false, hold the last frame and finish playback. |
| `player.current()` | Current name or an empty string. |
| `player.time()` | Playhead in seconds. |
| `player.duration()` | Length of the current clip in seconds, or zero when stopped. |
| `player.playing()` | Whether playback is enabled. |
| `player.speed()` | Playback multiplier. |
| `player.looping()` | Whether playback repeats. |

The physics playground includes `models/flower.glb`. Press **B** to crossfade between `Sway` and `Bow` or **P** to pause and resume. The stem uses blended skin weights. The petals are ordinary children of the `Bloom` joint. The release starter is empty, so supply your own file and clip names there.

Controllers start stopped. Unknown clips, missing controllers, negative or nonfinite speed or time, and seeking or resuming without a selected clip raise errors. Unnamed clips receive names such as `Clip1`. Duplicate names receive numeric suffixes.

Attach props to named joint entities using the hierarchy API. Keep joints and skinned meshes under their placement root and use `destroyTree` for cleanup. Removing a required joint causes a pose update error. After manual joint edits, call `scene.updateAnimations(0)` before drawing. Active playback overwrites tracked nodes. Put a dynamic character collider on the placement root so Jolt owns world motion while the skeleton animates locally.

**Import limits.** Use unique joint and animated node names, nonzero scale, and uniform scale above rotating children. The four strongest influences per vertex are normalized. STEP and LINEAR keys are supported, with shortest-path spherical interpolation for rotation. Cubic spline keys use their values without tangent interpolation. No morph targets, extracted root motion, IK or ragdolls. Custom vertex shaders receive already deformed positions and normals using the usual mesh layout.

### Materials

Assign a `Material` to change the whole surface. Change just `material.shader` to keep existing colors and textures. Copies share the underlying GPU images and programs, while individual settings remain editable.

```cpp
Material brick;
brick.texture2D.image = Texture::load2D("textures/brick.jpg");
brick.roughness = 0.8f;
brick.metallic = 0.0f;

auto box = Renderer::cube();
box.material = brick;
box.lighting.direction = {-0.5f, -1.0f, -0.8f};
```

| Field | Default | Effect in built-in shaders |
| --- | --- | --- |
| `baseColor` | White | Multiplies sampled RGB. Use white for an untinted image. |
| `ambientColor` | 0.2 per channel | Indirect light response in 3D |
| `diffuseColor` | White | Diffuse tint in 3D |
| `specularColor` | 0.35 per channel | Legacy custom shaders |
| `shininess` | 32 | Legacy custom shaders. Minimum 1. |
| `opacity` | 1 | Multiplies texture alpha. Range 0 to 1. |
| `texture2D`, `cubemap` | Empty | Independent image and sampling settings |
| `shader` | Type-specific built-in on a new renderer | An empty `Shader{}` falls back to the renderer's default shader. |

Use finite, nonnegative RGB values. For draws without scene lighting, each renderer uses its own `lighting.direction` (the world-space direction the light travels), `lighting.color`, and `lighting.ambientColor`. Use a finite, nonzero direction. The built-in 2D shader is unlit.

**`resetMaterial()` clears all texture slots** and restores the original shader and material defaults. It leaves the UV region, transform and lighting alone.

`alphaCutoff` defaults to 0, which allows translucent surfaces to blend with depth writes temporarily disabled. Set a value in (0, 1] for fences, leaves or other cutouts. Built-in shaders discard pixels where opacity times the sampled base texture and cubemap alpha falls below the threshold. Surviving pixels are opaque and follow the configured depth settings. The shadow pass uses the same mask and UV region. Custom fragment shaders should implement the same comparison with `material.alphaCutoff` and `discard`.

Repeated loads of a resolved path or an ordered set of cubemap faces share the live GPU image. Each slot keeps independent wrapping, filtering and mipmap settings. The cache holds weak references, so a later request reloads from disk once the last owner releases the image.

Use `mesh.material.alphaCutoff = 0.5f;` to enable a cutout.

### Physically based materials

The built-in 3D shader uses a metallic-roughness Cook–Torrance model with GGX microfacets, Smith masking and Schlick Fresnel. Point and spot lights use inverse-square attenuation with a smooth cutoff at their range. Revisit brightness values from older scenes. Lighting uses linear RGB, followed by Reinhard tone mapping and sRGB output. The unlit 2D shader still multiplies the image by the tint.

| Property | Default | Meaning |
| --- | --- | --- |
| `metallic` | 0 | 0 for a dielectric, 1 for a metal whose reflection is tinted by base color |
| `roughness` | 0.5 | 0 for polished, 1 for matte. Shading uses a minimum of 0.045 for numerical stability. |
| `ambientOcclusion` | 1 | Ambient visibility. Zero blocks the ambient term only. |
| `normalScale` | 1 | Nonnegative strength of tangent-space XY perturbations |
| `emissiveColor`, `emissiveStrength` | Black, 1 | Linear RGB times a nonnegative multiplier. Emission brightens the surface itself. |
| `normalMap` | Empty | Linear RGB tangent-space normals, +Y up. Provide nondegenerate UVs. |
| `metallicMap`, `roughnessMap`, `occlusionMap` | Empty | Red channel of each linear image multiplies its matching scalar |
| `emissiveMap` | Empty | sRGB image multiplied by emission color and strength |

Keep the first three scalars in [0, 1]. Use white emission or metallic 1 to get the full effect of the corresponding map. Base color images are sRGB. Use linear RGB values for numeric tints. Each map uses the mesh UV region. Ambient light is a simple scene color. Bloom runs on the completed scene. Environment reflections and indirect bounces are outside this model.

Each new image field is a `TextureBinding` with independent `image` and `sampling`. For example, use `box.material.normalMap.image = Texture::load2D("textures/normal.png");` and `box.material.normalScale = 0.6f;`.

### Textures

`Texture::load2D("textures/brick.jpg")` reads your image from `assets/textures/`. Cubemap faces follow the same rule. `valid()`, `width()`, `height()` and `mipLevels()` report image information. Empty textures return false and zero. Assign `Texture{}` to a slot's `image` to remove it.

#### Sampling and image regions

```cpp
auto& sampling = wall.material.texture2D.sampling;
sampling.wrapU = TextureWrap::Repeat;
sampling.wrapV = TextureWrap::Repeat;
sampling.minFilter = TextureFilter::Linear;
sampling.magFilter = TextureFilter::Nearest;
sampling.mipmap = MipmapFilter::Linear;
wall.uvRegion.scale = {2.0f, 2.0f}; // Two repeats on each axis.
```

| Setting | Choices | Default |
| --- | --- | --- |
| `wrapU`, `wrapV`, `wrapW` | `TextureWrap::ClampToEdge`, `Repeat`, `MirroredRepeat`. W applies to cubemaps. | ClampToEdge |
| `minFilter`, `magFilter` | `TextureFilter::Nearest` or `Linear` within an image level | Linear |
| `mipmap` | `MipmapFilter::Disabled` uses level zero, `Nearest` picks one level, `Linear` blends adjacent levels | Linear |

Mipmaps are generated on every load. Disabling mipmap sampling keeps the generated levels available. To get crisp pixel art, select nearest minification and magnification and disable mipmap sampling.

The built-ins sample `offset + uv * scale`. The origin is at the bottom left. Both values belong to the renderer, so you can share a material across sprites.

```cpp
// Select the upper-right tile of a 2 by 2 sheet.
wall.uvRegion.offset = {0.5f, 0.5f};
wall.uvRegion.scale = {0.5f, 0.5f};
// To return to the entire image, assign wall.uvRegion = UVRegion{};
```

Add padding around sprites to reduce bleeding from adjacent tiles when filtering. To mirror just the picture, use `offset = {1, 0}` and `scale = {-1, 1}` on the UV region. This preserves face winding.

#### Sprite sheets

Use one 2D image with equal-sized frames. Frames run left to right from the top row down. Padding is the margin on **each** outer edge. Spacing is the gap **between** neighboring frames. Both use whole pixels and default to zero.

For example, four columns and two rows of 32×32 sprites with two pixels of padding and one pixel of spacing require a **135×69** image. The engine subtracts both margins and all gaps before dividing each axis. Empty or fractional cells, negative margins or gaps, and nonpositive counts raise errors.

C++ indices start at **0**. In a live window, load the image once and keep the entity alive across frames. Poll events once per application frame.

```cpp
Scene scene;
const Entity actor = scene.create(Renderer::rectangle());
SpriteGrid grid;
grid.columns = 4;
grid.rows = 2;
grid.paddingX = grid.paddingY = 2;
grid.spacingX = grid.spacingY = 1;
scene.mesh(actor).material.setSpriteSheet(Texture::load2D("textures/walk.png"), grid, 12.0f);
```

Use the same calls on a standalone renderer’s `material` field. For example, put these controls in your input handler.

```cpp
auto& sheet = scene.mesh(actor).material.spriteSheet;
sheet.setFrameRate(0);
sheet.setFrame(3);              // Fourth frame
sheet.step();
sheet.backstep();
int current = sheet.frame();
int count = sheet.frameCount();
float fps = sheet.frameRate();
sheet.setFrameRate(12.0f);
```

A material copy shares the image and has independent playback. Assign `sheet = {};` to use the full texture. Calling `setSpriteSheet` again replaces the image and grid and starts at frame zero. For a new grid on the existing image with the current sampling settings, assign `SpriteSheet(image, grid, fps)` to the material’s `spriteSheet`. Rebuild native applications with the updated SDK and DLL because the material layout changed.

Playback loops at the specified frames per second. The default rate of zero holds the current frame. Negative or nonfinite rates and out-of-range frame indices raise errors. Stepping wraps in both directions. Selecting a frame, stepping or changing speed restarts the interval on the selected frame. Manual changes during playback keep the rate.

Time advances with event polling, even while the sprite is hidden or its texture is unloaded. Multiple draws and windows share a single time sample. Frame controls never upload the image. The next visible draw or cutout shadow pass can restore it.

Sheet setup defaults to nearest filtering with mip filtering disabled. Linear filtering and whole-image mipmaps can blend neighboring cells. Use extruded edge pixels if you enable them. The renderable’s UV offset and scale apply **inside** the cell, so keep the resulting local UVs within 0–1. All maps using those UVs should share the same grid. Custom shaders should apply the standard UV offset and scale.

#### Frustum culling

Camera culling is automatic for immediate draws, registered meshes and entity meshes. Inlay tests the transformed mesh bounds against all six camera planes before requesting geometry or material textures. A box that touches or crosses a plane stays eligible. The skybox always uses its background pass.

Moving out of view keeps current allocations and registration intact. Manually unloaded resources stay unloaded until needed. A shadow redraw can request off-screen geometry inside the light view and the alpha mask for a cutout. A cached shadow can be reused while the mesh is unloaded.

An explicit view-projection matrix passed to `draw` also controls its visibility test. For shaders that displace vertices beyond the original bounds, call `mesh.setFrustumCulling(false)` or `scene.mesh(id).setFrustumCulling(false)`. Pass `true` to restore camera culling. `Core::setBackfaceCulling` controls triangle back faces separately.

#### Hi-Z occlusion culling

Enable hierarchical depth testing after creating the window, before `beginFrame()`. The setting defaults to off. It applies to each window at its next frame start. Each window keeps its own depth.

```cpp
Core::setOcclusionCulling(true);
const bool enabled = Core::occlusionCulling();
```

Pass `false` to disable it. `Core::resetGraphicsSettings()` also turns it off. The getter reports the requested setting.

- **Draw solid walls first** when drawing manually. Only depth already written this frame can hide later draws. With depth testing and writes enabled, the buffer sorts solid and cutout 3D meshes near to far. Blended meshes keep their far-to-near order and 2D meshes keep their slots.
- **Hidden meshes stay registered.** The camera draw skips geometry and texture requests when depth covers the whole projected bounding box. Existing allocations stay resident until unloaded. A shadow redraw can still request geometry and a cutout mask. Other visible users of a shared texture can also load it.
- **Visibility is conservative.** A gap, an uncovered MSAA sample, a near-plane intersection or a partly covered edge tile can keep the draw. Blended surfaces do not write depth. Disabling depth testing or using wireframe bypasses Hi-Z. Use `mesh.setFrustumCulling(false)` for shaders that extend the mesh bounds or write custom depth. This disables both camera tests for that mesh.

Profile with your scene. Reading reduced depth back from the GPU can outweigh the saved draws in open scenes. The scene framebuffer and Hi-Z storage are separate from the texture and geometry budgets.

#### GPU geometry residency

After opening a window, use `GPUResourceManager` on the main thread. A mesh starts resident. Hide it or stop drawing it before unloading if you want it to stay out of GPU memory.

```cpp
using GPU = GPUResourceManager;
GPU::setGeometryBudget(64ull * 1024 * 1024);
Scene scene;
const Entity wall = scene.create(Renderer::cube());
scene.setVisible(wall, false);
GPU::unload(scene.mesh(wall));

// Later, preload before showing it or let the next draw upload it.
GPU::load(scene.mesh(wall));
scene.setVisible(wall, true);
```

Pass a `Renderer` directly to `load`, `unload`, `isResident` or `sizeBytes`. Use `scene.mesh(id)` for an entity. Rebuild native projects against the matching SDK and DLL because the Renderer layout changed.

Unloading returns true when it frees the vertex buffer, index buffer and vertex array. Materials, transforms and registration survive. A CPU copy of the final vertices and indices stays in memory for the mesh lifetime. The next draw that needs the mesh, including a shadow redraw, uploads the geometry synchronously. Residency and size queries leave the mesh unloaded.

| Operation | Behavior |
| --- | --- |
| `geometryUsage()` | Resident vertex and index bytes across windows, including the skybox cube when present. |
| `geometryCount()` | Number of resident meshes. |
| `setGeometryBudget(bytes)`, `geometryBudget()` | Set or read the independent geometry limit. Zero means unlimited and is the default. |
| `trimGeometryTo(bytes)` | Explicitly release least recently used meshes until usage fits. Returns bytes freed. Zero releases all managed geometry. |

A positive limit below current usage raises an error. An upload exceeding the limit also raises an error. Unload other geometry or increase the budget before retrying. Texture controls and accounting are independent.

#### GPU texture residency

Call `GPUResourceManager` on the main thread after creating a window. The budget applies across all windows. A texture shared by several materials has one allocation. Unloading any copy releases the GPU image and its samplers for all copies. Hiding an object alone keeps its textures resident.

```cpp
using GPU = GPUResourceManager;
GPU::setBudget(256ull * 1024 * 1024); // 256 MiB
auto brick = Texture::load2D("textures/brick.png");
Scene scene;
const Entity wall = scene.create(Renderer::cube());
scene.mesh(wall).material.texture2D.image = brick;
scene.setVisible(wall, false);
GPU::unload(brick);

// Later, preload before showing it to avoid a synchronous load during drawing.
GPU::load(brick);
scene.setVisible(wall, true);
```

Pass any `Texture` to `load`, `unload`, `isResident` and `sizeBytes`, including a material map or `Renderer::skybox().cubemap`. An unloaded handle still reports `valid()`. Use `GPU::isResident(brick)` to check for live GPU storage.

| Operation | Behavior |
| --- | --- |
| `setBudget(bytes)`, `budget()` | Set or read the hard texture limit. Zero means unlimited and is the default. A positive limit below current usage is rejected. |
| `usage()`, `residentCount()` | Estimated resident bytes and unique image count. One cubemap counts as one image. |
| `sizeBytes`, `isResident` | Inspect the last successful upload size and current residency without loading. Empty slots return zero and false. |
| `unload` | Release storage. Returns true if the image was resident. |
| `load` | Make the image resident now. Empty slots raise an error. |
| `trimTo(bytes)` | Explicitly unload least recently used images until usage fits. Returns bytes released. Zero unloads all managed textures. |

The manager counts four bytes per RGBA8 texel across every mip and cube face. Driver overhead, framebuffers, shadow maps, buffers and shaders are outside this budget. A request that exceeds the budget raises an error. Choose images to unload, call `trimTo`, or raise the budget before retrying. Trimming can include visible images. Their next use requests them again.

Each live handle retains its original resolved paths. Loading the same paths or drawing a surface that needs the image reloads it synchronously, including during shadow rendering. Keep the source files available. Failed uploads preserve the handle for retry. Dropping the last reference releases the image. Destroying the last window releases all remaining GPU images and resets the limit.

#### HDR and bloom

```cpp
// After creating the window
Core::setHDR({true, 1.2f});
Core::setBloom({true, 1.0f, 0.2f, 1.0f});

// Edit a copy and reapply it.
auto bloom = Core::bloom();
bloom.intensity = 0.35f;
Core::setBloom(bloom);
```

The setters replace a complete `HDRSettings` or `BloomSettings` value. Read the current settings with `Core::hdr()` and `Core::bloom()`. Set `enabled = false` and reapply to disable an effect.

Both effects default to off. Each window captures the shared settings at frame start. Resetting graphics settings restores the defaults. Invalid values raise an error and preserve the previous settings.

| Field | Default | Meaning |
| --- | --- | --- |
| HDR exposure | 1 | Positive linear multiplier. Doubling adds one stop. |
| Bloom threshold | 1 | Nonnegative luminance cutoff before exposure. Only the excess contributes. |
| Bloom intensity | 0.15 | Nonnegative multiplier for the blurred highlights. |
| Bloom radius | 1 | Sample spacing in half-resolution pixels, greater than 0 and at most 4. |

Either effect enables scene-linear rendering in RGBA16F. Bloom on its own uses exposure 1. The engine resolves MSAA, adds bloom, applies exposure and Reinhard tone mapping, encodes to sRGB, then applies the optional gamma adjustment. The final image targets an SDR display. For a visible glow, try a white emissive material with strength 5 against a dark background.

Clear colors and custom shader RGB outputs are linear in this mode. Built-in shaders decode sRGB base images and skyboxes. Custom shaders can declare `uniform bool linearOutput;` and return linear values when true, including values above 1. Leave display encoding to the final pass in that case.

#### MSAA and output gamma

```cpp
// After creating a window, before beginFrame.
Core::setMSAA(4);
Core::setGamma(1.1f);
// Use Core::setMSAA(0) and Core::setGamma(1.0f) to restore neutral output.
```

Settings apply across windows at the start of each frame. Changes during a frame take effect on the next one. Read the requested values with `Core::msaa()` and `Core::gamma()`. These controls are separate from the raster settings snapshot. `Core::resetGraphicsSettings()` resets both groups.

MSAA accepts 0 (default, off), 2, 4 or 8 samples per pixel. Unsupported counts raise an error and preserve the current setting. Higher sample counts increase GPU memory use and bandwidth. MSAA smooths geometry edges before the display pass.

Gamma is a positive, finite adjustment to the completed image. The default 1 preserves existing colors. Values above 1 brighten midtones and values below 1 darken them. The display pass computes `pow(max(rgb, 0), 1 / gamma)` and preserves alpha. Built-in PBR shading already applies sRGB encoding, so start near 1.

#### Skybox

Create the sky after opening a window. Use `Window::beginFrame` and `Window::present` as usual.

```cpp
Skybox sky;
sky.cubemap = Texture::loadCubemap({
    "sky/px.png", "sky/nx.png", "sky/py.png", "sky/ny.png", "sky/pz.png", "sky/nz.png"
});
sky.intensity = 0.85f;
Renderer::setSkybox(sky);

// Later, edit a copy and apply it.
auto settings = Renderer::skybox();
settings.yaw = 45.0f;
settings.tint = {0.9f, 0.95f, 1.0f};
Renderer::setSkybox(settings);
```

Set `settings.enabled = false` and reapply to hide the sky. Use `Renderer::clearSkybox()` to release it. Settings copies share the GPU texture, so destroy them before the last window. The active Viewer controls the sky even when a mesh uses an explicit view-projection matrix.

Inlay shares one unlit skybox across windows. Load six equally sized square images under `assets/` in the existing cubemap orientation. Set a perspective camera before the first draw. The sky follows camera rotation and field of view, ignores translation, and leaves depth, lighting and shadows alone. Orthographic views and windows without an active viewer use the clear color.

The sky draws once per cleared frame, before the first immediate or buffered mesh, including frames with no meshes. Changes after the first draw take effect on the next frame. Tint defaults to white, intensity to 1, yaw to 0 degrees about world Y, and enabled to true. Tint and intensity are nonnegative multipliers. Closing the last window releases the global skybox.

#### Cubemaps

Provide six equally sized square images in +X, −X, +Y, −Y, +Z, −Z order. The example names stand for your own files.

```cpp
box.material.cubemap.image = Texture::loadCubemap({
    "right.png", "left.png", "top.png", "bottom.png", "front.png", "back.png"
});
```

The built-ins use local vertex position as the cubemap direction. Both image slots can be active, in which case their samples multiply. Clear the 2D slot to show the cubemap alone. Cubemap faces retain their native orientation. Assigning the wrong image type to a slot throws when drawn.

### Culling and depth

Raster settings on `Core` apply immediately to subsequent draws in every window. Create a window first. The engine starts with culling **off**. The first scene explicitly turns it **on**.

```cpp
Core::setBackfaceCulling(true);
const auto saved = Core::graphicsSettings();

Core::setBackfaceCulling(false);
wall.draw(); // Show both sides of this plane.
Core::setGraphicsSettings(saved);
```

From +Z looking toward the origin, a default triangle or rectangle is front-facing. Turn it 180° around Y to see its back. Rotating around Z keeps the same side facing you. The GPU uses projected vertex order to identify the front. Mirroring an X or Y scale can reverse it. Changing normals affects lighting only.

Use a copy of `Core::graphicsSettings()` to change several fields together. Apply it with `Core::setGraphicsSettings(settings)`. `Core::resetGraphicsSettings()` restores all engine defaults.

| Field | Default | What to watch for |
| --- | --- | --- |
| `backfaceCulling` | `false` | When enabled, back-facing triangles disappear, including flat shapes seen from behind. |
| `frontFace` | `FrontFaceWinding::CounterClockwise` | `Clockwise` swaps front and back and changes the lit shader's normal orientation. |
| `depthTest` | `true` | Disabling makes overlaps depend on draw order and prevents depth writes. |
| `depthWrite` | `true` | Disabling can let later objects appear through earlier ones. Frame clears still reset depth. |
| `depthComparison` | `DepthComparison::Less` | `LessEqual` permits later fragments at equal depth to overwrite earlier ones. |
| `rasterMode` | `RasterMode::Fill` | `Wireframe` shows triangle edges, including diagonals. Filled textures disappear except along edges. |

### Scene lighting

Create a `SceneLighting` collection and pass it to each mesh that should use those lights. The built-in 3D shader sums their diffuse and specular contributions. An empty collection supplies ambient light only. Draw calls without a collection still use the mesh's directional fallback.

```cpp
SceneLighting lights;
lights.ambientColor = {0.3f, 0.3f, 0.4f};

Light sun{LightType::Directional};
sun.transform.rotation = Math::fromEulerDegrees({-40.0f, 25.0f, 0.0f});
lights.addLight(sun);

Light lamp{LightType::Point};
lamp.transform.position = {1.0f, 2.0f, 3.0f};
lamp.color = {1.0f, 0.65f, 0.35f};
lamp.intensity = 2.0f;
lamp.range = 5.0f;
const auto lampId = lights.addLight(lamp);

Light beam{LightType::Spot};
beam.transform.position = {0.0f, 0.0f, 4.0f};
beam.innerAngleDegrees = 15.0f;
beam.outerAngleDegrees = 25.0f;
lights.addLight(beam);

lights.light(lampId).transform.position.x += 0.5f;
box.draw(lights);

// Remove the lamp before future draws.
lights.removeLight(lampId);
```

| Type | Transform and parameters |
| --- | --- |
| `Directional` | Rotation aims light along local −Z. It reaches every surface regardless of distance. |
| `Point` | Position sets the origin. Brightness falls off to zero at `range`, in scene units. |
| `Spot` | Position and rotation aim a cone along local −Z. Light falls off with distance and fades between the inner and outer half angles. |

All lights have a finite, nonnegative RGB color and intensity. Scale is ignored. Point and spot lights require a positive finite range. Spot half angles must satisfy `0 <= inner < outer <= 90` degrees. Invalid light data used by a shader throws during drawing.

The scene owns a copy of each added light. Keep the returned ID for later edits and removal. Adding or removing lights can invalidate references from `light(id)`. Scene light storage grows dynamically. The deprecated `SceneLighting::maxLights` describes the old uniform arrays only. A scene that exceeds GPU storage throws `std::length_error` when drawn. Keep the window alive until you release the scene and its GPU resources. Use `box.draw(lights, viewProjection, cameraPosition)` to supply the camera explicitly.

### Scene shadows

The DrawBuffer prepares shadows for participating directional, point and spot lights within the scene’s shadow budget. A shadow dims only that light's direct diffuse and specular contribution. Ambient illumination and other lights remain independent.

| Setting | Default | Effect |
| --- | --- | --- |
| Light `castShadows` | `true` | Allow geometry to block this light. |
| Light `receiveShadows` | `true` | Apply occlusion to the light's contribution on receiving surfaces. |
| Material `castShadows` | `true` | Include this opaque or cutout 3D mesh in the caster set. |
| Material `receiveShadows` | `true` | Shade this 3D surface using participating lights' shadows. |
| Light `shadowStrength` | `1` | Fraction of direct light removed in full shadow, from 0 to 1. |
| Light `shadowBias` | `0.00005` | Normalized depth offset from 0 to 1. Increase slightly to reduce self-shadow speckles. Excess bias separates shadows from objects. |
| Light `shadowPriority` | `0` | Signed 32-bit integer. Higher numbers claim shadow faces first. |
| Light `shadowFilterRadius` | `1` | Use 0 for a hard edge, 1 for 3×3 filtering or 2 for 5×5 filtering. |

Both light flags must be enabled. A caster needs its material's `castShadows`, and a receiver needs its material's `receiveShadows`. These can be different objects. A mesh needs both flags to shadow itself. Only opaque and cutout 3D meshes cast shadows. A light with either flag disabled or zero shadow strength still illuminates the scene.

In this example the floor receives shadows from the cube. The scene owns a copy of each light. Edit that copy by ID after adding it.

```cpp
SceneLighting scene;
scene.shadowBounds = {{-7, -0.3f, -8}, {7, 3.5f, 8}};
scene.shadowResolution = 1024;
scene.shadowLayerBudget = 24;
scene.addLight(Light{LightType::Directional});
Light lamp{LightType::Point};
lamp.transform.position = {2, 3, 1};
const auto lampId = scene.addLight(lamp);
scene.light(lampId).shadowStrength = 0.8f;
scene.light(lampId).shadowFilterRadius = 2;
scene.light(lampId).shadowPriority = 10;
floor.material.castShadows = false;
Renderer::setDrawBufferScene(&scene);
Renderer::RegisterRenderable(floor);
Renderer::RegisterRenderable(cube);
```

The DrawBuffer borrows the scene until it is destroyed or replaced. Pass `nullptr` to restore fallback lighting.

The default budget is 96 shadow faces, capped by the GPU array-layer limit. Inlay considers eligible lights by descending `shadowPriority` with insertion order breaking ties. If a light needs more faces than remain, Inlay tries the next light. Zero-intensity lights keep their scene indices and skip built-in shading and shadow allocation. Lights outside the budget still illuminate the scene. A budget of zero disables shadow maps. Set `scene.shadowLayerBudget` to a nonnegative integer.

Directional bounds default to `{-10, -5, -10}` through `{10, 10, 10}` in world units. Local lights use their own position and range, with a near plane at 0.1% of range. A spotlight also uses its rotation and outer half angle. Resolution defaults to 1024 × 1024 per view. Point lights and spotlights with an outer half angle of at least 85° use six views each. Other lights use one. Lower resolution or disable shadows on fill lights to reduce GPU memory use.

Each scene caches its depth layers across frames and windows. Moving a light refreshes its affected views. Moving a caster, changing the caster set, resizing the maps or changing the layer count can refresh all views. Moving only the camera or a receiver, changing light color, adjusting a positive strength, or editing bias or filtering reuses cached depth.

For immediate draws, keep a `SceneShadows` instance across frames and destroy it before the last window. Supply the caster list after updating transforms and before drawing with the same scene.

```cpp
SceneShadows shadows;

// Inside a successful beginFrame(), after updating transforms
shadows.prepare(scene, {&cube});
floor.draw(scene, shadows);
cube.draw(scene, shadows);
```

The existing `DirectionalShadowMap` name and `prepare(scene, sunId, bounds, casters, resolution)` overload remain available for selecting a single directional light. DrawBuffer registrations and immediate caster lists are independent. Rebuild native applications against the matching SDK headers and DLL after changes to `Light`, `Material` and `Renderer` layouts.

### Shaders

#### SiSL and disk caching

Shader files must be text. Embedded null bytes are rejected. SiSL checks literal indices against fixed bounds and rejects negative literal indices into storage buffers. For variable indices and unsized buffers, keep accesses within the bound data at runtime.

Use a single asset path such as `shaders/surface.sisl` for a Simple Shader Language program. Save its stages as `assets/shaders/surface.vert.sisl` and `assets/shaders/surface.frag.sisl`. The shared path is a logical name. Inlay resolves both files beneath the asset root, validates the stage interface and translates SiSL to GLSL 430 for OpenGL or HLSL for DX11 at runtime.

Use `vec3 position`, `vec3 normal` and `vec2 texCoord` (or `uv`) for mesh inputs. Write `out vec4 clipPosition;`. Matching vertex outputs and fragment inputs share a name and type. Inlay supplies `model`, `viewProjection`, `normalMatrix`, `uvScale`, `uvOffset`, `cameraPosition`, `lightDirection`, `lightColor`, `lightAmbientColor` and `sceneAmbientColor`. Declare material fields directly by name, for example `uniform vec3 baseColor;` and `uniform float opacity;`. Use `albedo` or `surfaceTexture` for the base image. Other supported textures are `normalMap`, `metallicMap`, `roughnessMap`, `occlusionMap` and `emissiveMap`. Each slot uses its material sampling settings and accepts one sampler. Inlay rejects unknown uniform and texture bindings.

Inlay embeds the unlit, metallic-roughness and shadow-depth SiSL shaders in the DLL. Default materials work without shader assets. Use the same bindings in custom SiSL files. Declare only the inputs you need.

| SiSL declaration | What Inlay supplies |
| --- | --- |
| `uniform textureCube surfaceCubemap;` | The six material faces. Sample with a local direction. |
| `uniform bool hasTexture2D;`, `uniform bool hasCubemap;` | Whether each base image is bound. |
| `uniform bool hasNormalMap;` | Presence of the normal map. Use `hasMetallicMap`, `hasRoughnessMap`, `hasOcclusionMap` and `hasEmissiveMap` for the other slots. |
| `uniform int sceneLightCount;` | Number of scene lights. Zero means an empty scene. A negative count selects the renderer’s fallback light. |
| `uniform bool receiveShadows;` | Whether this draw receives the prepared scene shadows. |
| `uniform texture2DArray shadowMaps;` | Depth layers. Use `textureSize` and `texelFetch` with a sampler and integer mip `0i`. |

To read the dynamic light buffer, place these declarations inside your stage. The name `lights`, slot, field types and field order must match. Each record occupies 144 bytes.

```sisl
struct SceneLight {
    vec4 positionType;    // xyz position, w directional 0, point 1, spot 2
    vec4 directionRange;  // xyz travel direction, w range
    vec4 colorIntensity;  // rgb linear color, w intensity
    vec4 spotCosines;     // xy inner and outer cosine
    vec4 shadowSettings;  // signed layer, strength, depth bias, filter radius
    mat4 shadowMatrix;
}
storage readonly SceneLight lights[] binding(0);
uniform int sceneLightCount;
```

Iterate with `for (let i = 0i; i < sceneLightCount; ++i)`. For shadow data, check `receiveShadows` and skip a zero `lights[i].shadowSettings.x`. A positive value identifies one projected layer. A negative value identifies six consecutive faces in +X, −X, +Y, −Y, +Z, −Z order. Start at `int(abs(layer)) - 1i`. Six-face projections use light-relative coordinates rotated into the chosen face.

Legacy light arrays (`sceneLightPositionType`, `sceneLightDirectionRange`, `sceneLightColorIntensity`, `sceneLightSpotCosines`, `shadowSettings` and `shadowMatrices`) support up to 16 entries. They limit the active count to the shortest active array. The legacy directional path uses `directionalShadowMap`, `shadowViewProjection` and `shadowLightIndex`. Use the storage buffer for larger scenes.

Windows enables disk caching by default in `.shader-cache/` next to `assets/`. SiSL entries use the `.sislc` extension. Inlay fingerprints both stage sources, including embedded sources for built-ins. OpenGL and DX11 have separate cache entries. A hit skips SiSL parsing, validation and translation. OpenGL reuses driver-specific binaries and rebuilds on GPU or driver changes. DX11 caches compiled Shader Model 5 bytecode and creates device shaders from it. Source edits and invalid entries trigger a rebuild. A successful rebuild replaces the previous version of that shader. The first run after this cache format upgrade recompiles older entries.

Inlay removes entries unused for 30 days and evicts older programs to keep the cache within 256 entries and 128 MiB. Locked files may delay cleanup. The switch controls disk reads, writes and cleanup for subsequent loads and reloads across the process. Live program sharing still applies. You can delete the folder with the application closed.

After creating a window, assign the sample to a mesh.

```cpp
Shader::setCacheEnabled(false); // Optional. Omit to use the disk cache.
auto shader = Shader::load("shaders/surface.sisl");
mesh.material.shader = shader;
mesh.material.texture2D.image = Texture::load2D("TextTexture.jpg");
bool enabled = Shader::cacheEnabled();
bool restored = shader.loadedFromCache();
```

#### Native DX11 shaders

Use paired `.vert.sisl` and `.frag.sisl` files for portable graphics shaders. Inlay translates them for the active backend. For native shaders, keep the same stage markers and load the usual path. On DX11, loading `shaders/surface.inlay` looks for `shaders/surface.dx11.inlay` first, then treats `surface.inlay` as HLSL. OpenGL reads the GLSL file. Include both files in the game if you use both backends. Inlay cannot convert arbitrary GLSL into HLSL.

- Each HLSL section has a `main` entry point targeting Shader Model 5. Use `#stage vertex`, optional `#stage geometry` with triangle input, and `#stage fragment` for the pixel shader.
- Mesh input semantics are `float3 POSITION`, `float3 NORMAL` and `float2 TEXCOORD0`. Use a column-major constant buffer at `b0` per stage. Match the SiSL field names directly, including `baseColor` and `opacity`. Textures use slots `t0` through `t15`, each with its matching sampler slot. The scene buffer is a `StructuredBuffer` named `SceneLights` with the 144-byte records described above.
- Native HLSL must output depth in the Direct3D range. For a position `p` transformed by the engine's view-projection matrix, apply `p.z = 0.5 * (p.z + p.w);` before returning `SV_Position`. SiSL handles this conversion automatically.
- For compute, use only `#stage compute` with `RWStructuredBuffer<float>` at `register(u1)`. The group counts passed to dispatch must be between 1 and 65535 per axis. Check the input length before accessing the buffer.

A DX11 companion for a shader that doubles each input could be saved as `assets/shaders/scale.dx11.inlay`.

```hlsl
#stage compute
RWStructuredBuffer<float> values : register(u1);
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint count, stride;
    values.GetDimensions(count, stride);
    if (id.x < count) values[id.x] *= 2.0;
}
```

#### Custom GLSL programs

```cpp
ShaderCompiler shaders;
wall.material.shader = shaders.registerShader("shaders/example.inlay");
// Switch back later without losing the image.
wall.material.shader = ShaderCompiler::builtin2D();
```

`ShaderCompiler::builtin3D()` selects the lit 3D shader. `Shader::valid()` reports whether a handle references a compiled program. A compiler caches successful registrations by resolved path. Use `wall.material.shader.reload();` on a file-backed shader or `shaders.reloadShader("shaders/example.inlay");` on its compiler. Reload on the main thread with a current window. Successful reload updates every copy of that program. Failures throw and preserve the previous program, including when switching between graphics and compute. The compiler registers an uncached path on first use.

A graphics `.inlay` file needs exactly one `#stage vertex` and one `#stage fragment`. Add one optional `#stage geometry` using `layout(triangles) in;`. A compute file contains only `#stage compute`. Use each marker on its own line. Each section has its own GLSL source and version directive. Blank lines and `//` comments may precede the first stage. Existing GLSL 330 graphics shaders still work. Use GLSL 430 for compute and shader storage. Errors identify the asset and the offending section or link step.

Save this graphics program as `assets/shaders/example.inlay`. The middle stage forwards one triangle. Remove that entire stage for a two-stage program with the same output.

```glsl
#stage vertex
#version 430 core
layout(location = 0) in vec3 position;
uniform mat4 model, viewProjection;
void main() {
    gl_Position = viewProjection * model * vec4(position, 1.0);
}

#stage geometry
#version 430 core
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;
void main() {
    for (int i = 0; i < 3; ++i) {
        gl_Position = gl_in[i].gl_Position;
        EmitVertex();
    }
    EndPrimitive();
}

#stage fragment
#version 430 core
struct Material { vec3 baseColor; };
uniform Material material;
out vec4 fragmentColor;
void main() {
    fragmentColor = vec4(material.baseColor, 1.0);
}
```

Save this compute example as `assets/shaders/double.inlay`.

```glsl
#stage compute
#version 430 core
layout(local_size_x = 8) in;
layout(std430, binding = 1) buffer Data { float values[]; };
void main() {
    uint i = gl_GlobalInvocationID.x;
    if (i < values.length()) values[i] *= 2.0;
}
```

Dispatch takes a nonempty array of floats and optional **workgroup counts** X, Y, Z, each defaulting to 1. One group above runs eight invocations. For larger arrays round the group count up and guard the last group. Keep accesses in bounds and use only the provided buffer. Dispatch waits for GPU readback and returns a fresh array. Prefer setup or occasional batch work over per-object dispatches. Only graphics programs can be assigned to materials. Create a window before loading programs.

```cpp
auto program = Shader::load("shaders/double.inlay");
if (program.isCompute()) {
    const auto doubled = program.dispatch({1.0f, 2.0f, 3.0f});  // 2, 4, 6
}
```

`Shader::load(path)` returns a managed program. Use a persistent `ShaderCompiler` for path caching. `hasGeometry()` identifies the optional geometry stage. Set `wall.material.shader` to your graphics program. An invalid stage combination or incompatible link throws with the asset path.

#### Shader contract

The renderer uploads one shader storage buffer per scene. Each record is 144 bytes. The GPU's maximum shader storage block size limits the count and an oversized scene fails on draw. Every additional light adds shading work. Turn off shadows on decorative lights.

Custom GLSL 430 graphics shaders can read the same data. Keep the block name, layout and field order exactly as shown.

```glsl
struct SceneLight {
    vec4 positionType;    // xyz position, w directional 0, point 1, spot 2
    vec4 directionRange;  // xyz travel direction, w range
    vec4 colorIntensity;  // rgb linear color, w intensity
    vec4 spotCosines;     // xy inner and outer cosine
    vec4 shadowSettings;  // signed layer, strength, depth bias, filter radius
    mat4 shadowMatrix;
};
layout(std430, binding = 0) readonly buffer SceneLights { SceneLight lights[]; };
uniform int sceneLightCount;
uniform vec3 sceneAmbientColor;
uniform bool receiveShadows;
uniform sampler2DArray shadowMaps;
```

Iterate from 0 up to but excluding `sceneLightCount`. A negative count selects fallback lighting. An empty scene has count zero. Only sample shadows when `receiveShadows` is true and the layer is nonzero. Positive layers select a single view, negative layers select six faces. The first texture layer is `int(abs(layer)) - 1`. Legacy uniform arrays still work with the count limited to the smallest active array, at most 16.

Declare only the inputs you use. Match the attribute locations and the exact uniform names and types below. The engine supplies their values on each draw.

| GLSL type | Name or location |
| --- | --- |
| `vec3` vertex inputs | Location 0 for position, 1 for normal |
| `vec2` vertex input | Location 2 for texture coordinates |
| `mat4` | `model`, `viewProjection` |
| `mat3` | `normalMatrix` |
| `vec3` | `cameraPosition`, `lightDirection`, `lightColor`, `lightAmbientColor` |
| `vec3` material fields | `material.baseColor`, `material.ambientColor`, `material.diffuseColor`, `material.specularColor`, `material.emissiveColor` |
| `float` material fields | `material.shininess`, `material.opacity`, `material.alphaCutoff`, `material.metallic`, `material.roughness`, `material.ambientOcclusion`, `material.emissiveStrength`, `material.normalScale` |
| `sampler2D` | `normalMap`, `metallicMap`, `roughnessMap`, `occlusionMap`, `emissiveMap` on units 4 through 8 |
| `bool` | `hasNormalMap`, `hasMetallicMap`, `hasRoughnessMap`, `hasOcclusionMap`, `hasEmissiveMap` |
| `vec2` | `uvOffset`, `uvScale` |
| `sampler2D`, `samplerCube` | `surfaceTexture`, `surfaceCubemap`, respectively |
| `bool` | `hasTexture2D`, `hasCubemap` |
| `int` | `sceneLightCount`. A negative value indicates a draw without a scene lighting collection. |
| `vec3` | `sceneAmbientColor` |
| `vec4[16]` | `sceneLightPositionType`. World position in XYZ, type in W (0 directional, 1 point, 2 spot). |
| `vec4[16]` | `sceneLightDirectionRange`. World-space travel direction in XYZ, range in W. |
| `vec4[16]` | `sceneLightColorIntensity`. RGB color in XYZ, intensity in W. |
| `vec4[16]` | `sceneLightSpotCosines`. Cosines of the inner and outer half angles in X and Y. |

Custom shaders opt into scene lighting by declaring and using these uniforms. Iterate over indices below `sceneLightCount`. A count of zero or less means there are no scene array entries to read. The legacy `lightDirection`, `lightColor`, and `lightAmbientColor` still carry the mesh's fallback values.

For legacy multi-light receivers, declare `sampler2DArray shadowMaps` (unit 3), `mat4 shadowMatrices[16]` and `vec4 shadowSettings[16]`. The settings store a signed layer number, strength, bias and radius. Zero in X disables shadows. A positive X selects layer `int(x) - 1` and a world-to-clip matrix. A negative X selects six consecutive layers starting at `int(-x) - 1` in +X, −X, +Y, −Y, +Z, −Z order. Rotate the light-relative position into the dominant cube face before applying its projection matrix. Divide clip XYZ by W and remap to [0, 1] before comparing depth. The built-in 3D shader handles all of this automatically.

For the first participating directional light, older custom receivers can also declare `int shadowLightIndex`, `mat4 shadowViewProjection`, and `sampler2D directionalShadowMap`. An index of −1 disables lookup. Otherwise, the index selects the occluded scene light. Transform the world position by the orthographic shadow view-projection matrix, remap clip coordinates from [−1, 1] to [0, 1], and compare the remapped Z with the map's stored depth. Coordinates outside that volume are lit. The shadow sampler uses texture unit 2.

In the vertex stage use `viewProjection * model * vec4(position, 1.0)` for clip position. Pass `uvOffset + texCoord * uvScale` to the fragment stage. A custom shader must actually sample the image, for example with `hasTexture2D ? texture(surfaceTexture, surfaceUV) : vec4(1.0)`. Declare the material as a uniform struct named `material` as in the example.

Malformed sections, missing files, compilation and link failures raise exceptions. Keep the first scene's error handler to see the filename and any available line number or driver log.

### Transforms

```cpp
wall.transform.position = {0.5f, 0.0f, -1.0f};
wall.transform.rotation = Math::fromEulerDegrees({0.0f, 30.0f, 0.0f});
wall.transform.scale = {1.5f, 1.5f, 1.0f};
Vector angles = Math::toEulerDegrees(wall.transform.rotation);
```

`Transform{}` starts at the origin with identity rotation and unit scale. `matrix()` applies local scale, then rotation, then translation. Use nonzero scale on every axis for viewers and lit meshes. To reset an object, assign `Transform{}` to its `transform`.

- `Vector2` stores float X and Y. `Vector` (also `Vector3`) adds Z. A `Vector2` converts to `Vector` with Z zero. Use `to3D(z)`, `to2D()` or `toGlm()` for explicit conversions. A two-component scale assigned to a `Vector` sets Z to zero, so spell out all three scale components.
- `Quaternion` uses W, X, Y, Z order. Euler vectors require explicit conversion. `fromEulerDegrees` applies X, then Y, then Z. `toEulerDegrees` gives an equivalent set of angles, choosing Z zero at gimbal lock.
- `Math::add`, `multiply` by a scalar, `dot`, `length` and `normalize` support both vector sizes. `cross` takes 3D vectors. Normalizing a zero or nonfinite vector or quaternion throws.
- `Math::rotate` takes a 2D vector and counterclockwise degrees, or a 3D vector and quaternion. `Math::compose(left, right)` applies the right rotation first.
- `Math::radians`, `degrees`, `sin`, `cos` and `sqrt` use floats. Sine and cosine take radians.

### Viewers

A `Viewer` has a world `transform` and a `projection` matrix, initially identity. It looks along local −Z with +Y up. The first viewer activates automatically. `camera.activate()` or `Viewer::activate(camera)` replaces the global selection for every window. `Viewer::active()` returns a non-owning pointer. Deactivating or destroying the active viewer clears the selection.

For perspective, include `<glm/gtc/matrix_transform.hpp>` and update the projection after a successful `beginFrame()`.

```cpp
const auto pixels = window.pixelSize();
camera.projection = glm::perspective(
    Math::radians(45.0f), Viewport::aspectRatio(pixels.x, pixels.y), 0.1f, 100.0f);
```

`Viewport::orthographic(width, height, halfExtent, nearPlane, farPlane)` centers the view and applies the half extent to the shorter axis. Both viewport helpers require positive pixel dimensions. `viewMatrix()` inverts the camera transform, and `viewProjectionMatrix()` multiplies projection by view.

`wall.draw()` uses the active viewer. With none active it uses identity and a lighting camera position of (0, 0, 5). Use `wall.draw(camera.viewProjectionMatrix(), camera.transform.position.toGlm())` to override the viewer for one draw.

### Windows

`Window(title, width, height, flags)` defaults to 800 × 600 and `WindowFlags::Resizable`. Combine `Resizable`, `Borderless`, `Hidden`, `Fullscreen` and `AlwaysOnTop` with `|`, or use `WindowFlags::None`. `editFlags` replaces the entire mask. A platform error can leave earlier changes applied.

```cpp
Window preview("Preview", 640, 480, WindowFlags::Resizable | WindowFlags::Hidden);
preview.editFlags(preview.flags() & ~WindowFlags::Hidden);
```

Poll once, update once, then repeat the draw block for each target. `beginFrame()` selects the target, updates the viewport and clears to soft blue by default. Pass a custom RGBA clear color if desired. It returns false for closed, hidden, minimized or zero-size windows. `present()` swaps buffers. To select a target without clearing use `preview.select()` or `Window::select(preview)`.

`window.setVSync(true)` selects the window and requests a swap interval of one. Pass `false` to request immediate swaps. The method returns `false` if the driver declines the request. Selecting a closed window throws `std::logic_error`.

`isOpen()` remains true for a hidden window. `close()` permanently retires that instance and releases its input. The close button closes the corresponding window, and application quit closes all windows. `id()` identifies a window in events and input queries.

### Input and events

Call `EventBus::PollEvents()` once per frame, even with multiple windows. It returns true while at least one window remains open. `Window::pollEvents()` is an alias. Calling both clears the first poll's events and advances the clock twice.

```cpp
const auto id = window.id();
if (Input::GetDown(KeyCode::MouseRight, id)) window.setRelativeMouseMode(true);
if (Input::GetUp(KeyCode::MouseRight, id)) window.setRelativeMouseMode(false);
if (Input::GetPressed(KeyCode::W, id))
    camera.transform.position.z -= 3.0f * Engine::GetDeltaTimeF();

const Vector2 motion = Input::GetMouseDelta(id);
const int wheel = Input::GetMouseScroll(id);
```

- `GetDown` reports the press edge, `GetUp` the release edge and `GetPressed` the held state. Omit the window ID or use zero to combine windows. Keyboard codes refer to physical keys. See [event.hpp](https://github.com/CARCADM/Inlay/blob/HEAD/Inlay/Engine/header/event.hpp) for the complete list.
- `GetMouseLeftDown`, `GetMouseMiddleDown`, `GetMouseRightDown`, `GetMouseBackDown` and `GetMouseForwardDown` are press shortcuts. Use `KeyCode::MouseRight` and the other mouse codes with the standard queries for holds and releases.
- `GetMouseDelta` returns summed movement since the last poll. Relative mode hides the pointer and enables continuous motion. `GetMouseScroll` gives the sign of net vertical movement, −1, 0 or +1. Read `MouseWheel` events for fractional or horizontal scrolling.

For individual events, `RetrieveResults()` returns a range in arrival order. Pass an `EventType` to filter. `RetrieveLatest()` accepts the same optional filter and returns a pointer or `nullptr`. `HasEvents(type)` tests presence. Reading events does not consume them.

```cpp
for (const auto& event : EventBus::RetrieveResults(EventType::MouseWheel)) {
    if (event.windowId == window.id())
        std::cout << event.x << ", " << event.y << '\n';
}
```

Events include `type`, `windowId` and `timestampNanoseconds`. Keyboard and button events carry `key`, with `repeat` for keyboard repeats. Window events can carry position or size in `data1` and `data2`. Mouse events use `x`, `y`, `deltaX` and `deltaY`. Enable `window.setTextInput(true)` for UTF-8 `TextInput` events in `event.text`.

Copy an `Event` if you need it after the next poll. Ranges and pointers expire at that poll or `EventBus::Reset()`, which also clears held input. Focus loss, hiding and minimizing release held controls.

### Time

`Engine::GetDeltaTime()` returns elapsed seconds as a double. `Engine::GetDeltaTimeF()` returns the same value as a float. `Engine::elapsedSeconds()` accumulates these intervals across polls. All windows share the sample, and the first poll returns zero elapsed time. Multiply movement speed by this interval for frame-independent motion. Mouse delta already measures movement over the interval.

For an independent timer, keep a `FrameClock` and call `tick()` when that system updates. `deltaTime()` reads the latest sample. The first tick after creation or `reset()` returns zero.

### Physics world

The simulation caps linear speed at 500 units per second and angular speed at about 47.12 radians per second, including at creation. Use finite values in range. The engine rejects values that overflow solver calculations such as squared speed, inverse mass or inertia. Standalone pair queries use local offsets relative to a shared origin. World positions still have single-precision limits.

Include `Inlay.hpp` and keep a `PhysicsWorld` alive across frames. Use each world on a single thread. The engine DLL contains the solver. Include the bundled Jolt license with redistributed builds.

```cpp
PhysicsWorld world;
PhysicsObject floor(Collision{Collisions::AABB{{-5, -1, -5}, {5, 0, 5}}}, 0, 0.6f);
PhysicsObject cube(Collision{Collisions::OBB{{}, Vector(0.5f), {}}}, 1, 0.6f);
cube.lockRotationX = cube.lockRotationZ = true;
cube.angularVelocity = {0, 5, 0};
cube.friction = 0.8f;
cube.transform.position = {0, 3, 0};
const auto ground = world.addBody(floor);
const auto id = world.addBody(cube);

// In the update loop, with a unit cube mesh and <algorithm> included
world.step(std::min(Engine::GetDeltaTimeF(), 0.1f));
mesh.transform = world.body(id).transform;
const bool landed = world.hadContact(id, ground);
```

The world copies each body. Zero mass creates a static collider. Dynamic bodies use gravity of −9.81 scene units/s² along Y. Spheres, capsules and oriented boxes rotate freely by default. AABBs stay axis-aligned. Set `lockRotationX`, `lockRotationY` or `lockRotationZ` to true before adding a body to block spin about those world axes. Locks constrain angular velocity and collision impulses. Set all three to keep the initial orientation.

`angularVelocity` uses world radians per second, initially zero. `friction` defaults to 0.5 and accepts finite nonnegative values. Contacts use the geometric mean of both surfaces, so zero on either surface permits frictionless sliding. These settings apply to simulation. Standalone pair responses retain their linear, frictionless behavior.

A gravity factor of zero lets the player fly. Restitution uses the lower value of each pair. Set it on both surfaces to get a bounce. Simulation requires positive radii and box dimensions. The standalone queries also accept zero dimensions.

Step once per update with elapsed seconds in [0, 1]. Inlay subdivides the interval into steps of at most 1/120 second. The solver handles collision response automatically. Each world accepts up to 1024 bodies and reports an error if it runs out of body or contact capacity. IDs belong to one world and expire on removal. The textured cube tumbles freely. The orange crate slides and spins around Y with X and Z locked. Press **Space** to replay or **G** to toggle crate friction between 0.8 and 0 and restart the comparison.

`addBody(object, gravityFactor)` defaults to a factor of 1. `body(id)` returns a detached PhysicsObject snapshot. Use `setVelocity(id, velocity)` or `resetBody(id, position, velocity)` on dynamic bodies. Reset restores the registered orientation and clears spin. Omitting the reset velocity also clears linear motion. Use `world.setAngularVelocity(id, {0, 5, 0})` to restart spin or `world.setFriction(id, 0.8f)` to change grip on either a static or dynamic body. Read the current orientation from `world.body(id).transform.rotation` and spin from `world.body(id).angularVelocity`. `hadContact(a, b)` reads the last solver substep. Sleeping pairs can disappear from this contact cache. Use `Collision::overlaps` for a geometric test. `removeBody(id)` returns false for an unknown ID. Other ID lookups throw.

### Primitive collision checks

Include `Collisions.hpp` and pass two shapes in the same coordinate space. A check returns `true` when the shapes overlap or touch. It can run before a window exists and only reads its inputs.

```cpp
#include "Collisions.hpp"

const Collisions::AABB wall{{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
const Collisions::OBB crate{{1.25f, 0.0f, 0.0f}, {0.5f, 0.5f, 0.5f}, Quaternion{}};
const bool touching = Collisions::checkAABBAgainstOBB(wall, crate);
```

| Shape | Fields in aggregate order |
| --- | --- |
| `Sphere` | Center and radius |
| `AABB` | Component-wise minimum and maximum corners |
| `OBB` | Center, local half extents and a quaternion that rotates the local axes into world space |
| `Capsule` | Start and end cap centers and radius |

All ten pairings have a named check in [Collisions.hpp](https://github.com/CARCADM/Inlay/blob/HEAD/Inlay/Physics/header/Collisions.hpp). For mixed shapes, pass them in the order named by the function. Zero dimensions are valid, and coincident capsule endpoints describe a sphere. Checks normalize finite nonzero OBB quaternions and throw `std::invalid_argument` for nonfinite values, negative dimensions, inverted AABB bounds or a zero quaternion. The result is an overlap boolean for the supplied positions. It does not resolve contact or check motion between positions.

### Colliders and physics objects

`Collision` owns one of the four primitives by value. Use `type()` to read its `CollisionType`, `overlaps(other)` for a boolean, and `contact(other)` for an optional world-space normal and penetration depth. Both methods accept transforms for the caller and the other collider, with identity defaults. The normal points in the direction the caller can move to separate, and touching produces a depth of zero.

A collider's coordinates are local to its object. AABBs use translation and per-axis scale while remaining axis-aligned. Spheres, OBBs, and capsules use translation, rotation, and uniform scale. Collider scales must be finite and nonnegative. Set OBB half extents directly when you need different dimensions along different axes. A contact may choose any valid separation direction when several are equivalent.

`PhysicsObject` owns a collider, a transform, linear velocity, mass, inverse mass, and restitution. Set mass with `setMass()` to update its reciprocal. A zero mass is immovable. Restitution ranges from 0 (remove the approaching normal velocity) to 1 (elastic response), and the lower of the two values governs the pair. The result splits position correction and velocity changes by inverse mass.

```cpp
#include "PhysicsObject.hpp"
#include "util.hpp"

PhysicsObject player(Collision{Collisions::Capsule{{0, -0.45f, 0}, {0, 0.45f, 0}, 0.28f}});
PhysicsObject wall(Collision{Collisions::AABB{Vector(-0.5f), Vector(0.5f)}}, 0.0f);
player.transform.position = {0.0f, 0.0f, 0.65f};
player.velocity = {0.0f, 0.0f, -3.0f};

if (const auto hit = player.testCollision(wall)) {
    player.transform.position = Math::add(player.transform.position, hit->first.positionCorrection);
    player.velocity = Math::add(player.velocity, hit->first.velocityChange);
}
```

`testCollision()` leaves both objects untouched. Apply `first` to the caller and `second` to the argument when you want both bodies to respond. A renderer can use the resulting transform by assignment in scene code. This is discrete, frictionless, pairwise response. Scene code owns movement, timestep management, and application of the result.
