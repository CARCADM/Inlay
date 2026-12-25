# Inlay Lua API

Lua is the primary scene-authoring language for Inlay. A Lua project includes the Lua 5.4 launcher, packager and optional VS Code support. Start in `project/Main.lua`. The starter opens an empty window.

## Start a workspace

1. Create a **Lua** project in [Inlay Hub](https://github.com/CARCADM/Inlay/releases) on Windows x64. Packaging also requires Python 3.10 or newer on PATH.
2. Use **Open in VS Code** in the Hub. Install the recommended LuaLS extension (`sumneko.lua`) if you want Lua editor completions.
3. Keep the **workspace root** open so the tasks, module paths and `Definitions/Inlay.lua` declarations are active. In Lua, type `Renderer.` to see its methods.
4. Choose **Tasks → Run Task**, then **Inlay: Run Lua scene** to start the game. Press Escape to exit.

**Ctrl+Shift+B** runs **Inlay: Rebuild release and ZIP**. It replaces the generated `Builds/project/` and `Builds/project.zip` after validation. **Inlay: Rebuild debug** writes source files to `Builds/Debug/project/`. Close the previous game before rebuilding. Keep saves outside these folders.

```text
Your project folder/
    .vscode/
    .luarc.json
    Definitions/Inlay.lua
    api.md
    packager.py
    Runtime/
    project/
        Main.lua
        inlay.renderer
        assets/
            scripts/
            shaders/
            textures/
```

These subfolders are suggestions. Put your own files anywhere under `assets/` and reference their paths from that root. Examples using images assume you supply them.

Settings are local to the workspace. Keep definitions outside `project/` and never import them in game code. The launcher provides the functions at runtime.

For a different game folder, replace `project` in `.luarc.json` and `.vscode/tasks.json` with its name. You can also run these commands directly from the kit root.

~~~powershell
.\Runtime\Launcher.exe project
python packager.py project --zip
.\Builds\project\project.exe
~~~

Release builds compile Lua to stripped bytecode. Add `--debug` to preserve Lua source, `--name "My Game"` to rename the executable or `--overwrite` to replace an existing build. Ship the whole output folder or its ZIP. The game runs without Python or VS Code.

### Graphics backend

Choose **OpenGL** or **DX11** under **Graphics backend** when creating a project. To change an existing project, select its row in the Hub and use **Next launch**. Restart the game to apply a change. All windows in a process share one backend.

The Hub and game share `project/inlay.renderer` beside `assets/`. It contains one value, `OpenGL` or `DX11`. Projects without the file use OpenGL. An invalid value stops startup with a diagnostic. Correct it in the Hub or edit the file. Saving requires write access to that folder. Press **F5** in the Hub to reread a change made by the game. A project created with an older runtime needs the updated kit to use DX11.

OpenGL requires a 4.3 core driver. DX11 requests Direct3D feature level 11.0 and can fall back to the Windows software renderer (WARP) when hardware initialization fails. Software rendering can be considerably slower.

The launcher sets the project location before evaluating `Main.lua`. These calls are available before the window opens and inside script callbacks.

```lua
local active = Core.backend()
local nextLaunch = Core.preferredBackend()

-- Call this when the player selects a new renderer.
local function chooseRenderer(name)
    Core.setBackend(name) -- "DX11" or "OpenGL"
    return Core.backend() ~= Core.preferredBackend() -- restart needed
end
```

`Core.setBackend("DX11")` and `Core.setBackend("OpenGL")` save the choice. Invalid values and file errors raise Lua errors. Use `pcall` to handle a read-only install directory. The packager includes the project's setting. Each packaged copy keeps its own changes next to its executable. A rebuild replaces that copy with the source project's preference.

The launcher and C++ SDK use the same renderer, physics and input code. Lua uses IDs and tables where C++ uses typed objects and references.

| Task | Lua scene | Native C++ scene |
| --- | --- | --- |
| Frame lifecycle | Start() initializes the scene and Update(dt) draws after the launcher clears. | Create a Window, poll EventBus, call beginFrame(), draw, then present(). |
| Entities | Entity.create returns an ID owned by the launcher scene. | Scene::create returns an Entity owned by that scene. |
| Transforms | Use tables with position, Euler rotation in degrees and scale. | Edit a Transform and convert Euler angles with Math::fromEulerDegrees(). |
| Materials and assets | Set texture and shader paths on Renderer.create or Renderer.material. | Use Texture::load2D and ShaderCompiler::registerShader, then assign them to mesh.material. |
| Input | Input.GetPressed("W") reads the launcher window. | Input::GetPressed(KeyCode::W, window.id()) can select a window. |
| Physics | Physics.addBody registers tables for Physics.step. Physics.testCollision queries a pair. | PhysicsWorld stores PhysicsObject copies for step(). PhysicsObject::testCollision queries a pair. |

## Lua API

Lua uses the launcher's window and frame loop. Use a C++ project for manual event polling and buffer swaps, standalone native resources, or draw calls that take explicit view-projection matrices and a caller-owned light collection. The Lua setters below work with launcher-owned meshes and lights.

### Lua First scene

Keep `Main.lua` in the project root. It returns a configuration with an ordered `scripts` array. Each script is a table. A module can return the same table as the inline example below.

```lua
local scene = {}
local cube
local angle = 0

function scene.Start()
    Renderer.background({0.075, 0.115, 0.17})
    cube = Entity.create("cube", {color = {0.8, 0.35, 0.15}, metallic = 0.6, roughness = 0.35})
end

function scene.Update(dt)
    if Input.GetDown("Escape") then
        Input.close()
        return
    end
    angle = angle + 30 * dt
    Renderer.camera({position = {0, 0, 4}})
    Entity.setTransform(cube, {rotation = {15, angle, 0}})
end

return {
    window = {title = "First scene", width = 960, height = 640, vsync = true},
    scripts = {scene}
}
```

One Lua state runs every `Start()` before the first frame. Create GPU resources in `Start` or later, after the launcher creates the window. Each frame the launcher polls input, clears the window, calls `Update(dt)` in script order and presents once. Time is in seconds. Minimized windows still update and skip drawing. Native errors become Lua errors. Use `pcall` to handle an expected failure.

### Entities and components

All scripts share the launcher scene. Replace `GameObject.create` with `Entity.create`, `GameObject.renderable` with `Entity.mesh` and `GameObject.setPhysicsObject` with `Entity.setBody` or `Entity.removeBody`. Update the launcher, runtime, packager and editor definitions together and repackage your scripts.

```lua
local scene = {}
local crate

function scene.Start()
    crate = Entity.create()
    Entity.setTransform(crate, {position={0,2,0}})
    Entity.setMesh(crate, "cube", {color={1,0.5,0.1}})
    Entity.setBody(crate, {shape="obb", friction=0.7})
    Entity.setAngularVelocity(crate, {0,2,0})
    Entity.create("cube", {scale={10,1,10}, position={0,-0.5,0}}, {shape="aabb", mass=0})
end

function scene.Update(dt)
    Renderer.camera({position={0,1,6}})
    Physics.step(math.min(dt, 0.1))
    for _, id in ipairs(Entity.query("mesh", "rigidBody")) do
        if Entity.getTransform(id).position[2] < -20 then Entity.destroy(id) end
    end
end

return {scripts={scene}}
```

| Entity call | Behavior |
| --- | --- |
| `create()` | Create an ID with an identity world transform. |
| `create(kind, meshOptions, bodyOptions)` | Create a visible mesh and optional body. Body pose fields override matching mesh fields at creation. Use `create(nil, nil, bodyOptions)` for a physics-only entity. |
| `alive(id)`, `destroy(id)` | Test or release an entity. Both return false for a retired ID. |
| `query(...)` | Get a creation-ordered snapshot of IDs matching all listed components. Valid names are `"transform"`, `"mesh"`, `"rigidBody"` and `"animator"`. An empty query returns all entities. |
| `getTransform(id)`, `setTransform(id, changes)` | Read a table with position, quaternion and scale or patch selected fields. Moving a rigid body rebuilds its collider while preserving motion and gravity. |
| `setMesh(id, kind, options)`, `removeMesh(id)` | Attach or replace a visible mesh using [renderer options](#lua-renderer), or detach it. |
| `setBody(id, options)`, `removeBody(id)` | Attach or replace a rigid body using [physics options](#lua-physics), or detach it. Replacement preserves the returned body ID. |
| `mesh(id)`, `bodyId(id)` | Borrow a handle for Renderer or Physics calls. An absent component returns nil. |
| `setVisible(id, visible)`, `setColor(id, rgb)`, `updateMaterial(id, changes)` | Toggle draw registration, set a tint or patch a material. Hidden meshes stay attached and simulation continues. |
| `bodyMotion`, `setVelocity`, `setAngularVelocity`, `setFriction`, `resetBody`, `hadContact` | Use the matching Physics arguments and return values with entity IDs in place of body IDs. |

Attachments use the current entity pose. Set position, rotation and scale with `Entity.setTransform`. Match mesh and collider local dimensions. Removing either component keeps the last pose and returns false if already absent. `Physics.clear()` removes all rigid bodies in the scene. A query snapshot can outlive its entities, so check `Entity.alive` if earlier actions could have destroyed later results.

Step physics once per update across all scripts and windows. Each step publishes poses before automatic drawing. Mesh operations on an entity ID refer to its current mesh, including after replacement. Use `Entity.destroy` to release the whole entity.

### Scene hierarchies

```lua
-- Inside Start
local pivot = Entity.create()
local marker = Entity.create("cube", {side = 0.15})
Entity.setParent(marker, pivot)
Entity.setLocalTransform(marker, {position = {0, 2, 0}})
local children = Entity.children(pivot)
local offset = Entity.getLocalTransform(marker)
Entity.setParent(marker, nil) -- Detach at the current world pose
```

`Entity.parent(id)` returns `nil` for a root. Use `Entity.getTransform(id)` and `Entity.setTransform(id, changes)` for world space. Both getters return snapshots. Both setters patch only the supplied fields.

Each entity has at most one parent. Children inherit translation, quaternion rotation and component-wise scale. Parent scale applies to the local offset before rotation. Shear is unsupported. Use nonzero scale on every parent axis and respect each collider's world-scale restrictions.

Reparenting keeps the world pose by default. Pass `false` as the third argument to keep the local pose instead. Destroying a parent detaches its direct children at their current world poses. Their descendants stay attached. Children are returned as a snapshot in attachment order.

**One dynamic body per root-to-leaf path.** Positive-mass siblings are fine. A dynamic ancestor and descendant are forbidden even with several empty entities between them. Cycles and conflicting reparenting, body attachments or direct solver replacements raise errors before the edit takes effect.

Jolt owns dynamic world poses. Moving, rotating or scaling an ancestor or reparenting a dynamic body (even with `false`) updates the body's local transform while preserving its world pose and velocity. Explicit local or world edits on that body teleport it. After simulation or a reset, visual children and static colliders follow. Static descendants remain separate colliders, so avoid overlapping them with their dynamic parent.

### Lua windows and events

`Main.lua` accepts an optional `window.flags` integer. Combine `WindowFlags.Resizable`, `Borderless`, `Hidden`, `Fullscreen` and `AlwaysOnTop` with bitwise OR. `WindowFlags.None` clears all flags. The default is resizable. `Window.editFlags(mask)` replaces all flags, so read `Window.flags()` first to preserve the existing bits. Hidden windows keep updating.

```lua
-- In Start, keep the returned ID in a module-local variable.
preview = Window.create({title = "Preview", width = 640, height = 480,
                         flags = WindowFlags.Resizable | WindowFlags.Borderless})

-- In Update, after drawing the main view.
if Window.isOpen(preview) then
    Window.select(preview)
    Renderer.camera({position = {0, 0, 5}, halfExtent = 2})
    Renderer.draw(cube)
    Window.select(Window.main())
end
```

The primary window is selected at the start of each frame. `Window.create` keeps the current selection. `Window.select` switches the input and draw target. The launcher clears each target on its first use and presents each drawable target once. For separate views, select each window and call `Renderer.camera(options)` in each update. Immediate draws use the active camera. Buffered draws use the last camera set for that window during this update, falling back to the shared camera if none was set. Camera scale must be nonzero and projection values must fit in single precision. Other graphics settings are shared. `Window.id()` and `Window.pixelSize()` return the selected ID and framebuffer dimensions respectively. `Window.setVSync(enabled)` returns false if the driver declines. `Window.close()` closes the selected window. Closing the main window ends the game.

The launcher polls once. `EventBus.RetrieveResults("KeyDown")` returns an ordered array of event copies. `EventBus.RetrieveLatest("KeyDown")` returns one event or `nil`. Omit the type for all events. `EventBus.HasEvents(type)` checks the current frame. Use `event.windowId` to filter windows, `event.key` and `event.isRepeat` for keys, and `Window.setTextInput(true)` with `TextInput` events for UTF-8 text.

### Lua time and math

`Engine.GetDeltaTime()` returns the same seconds as `Update(dt)`, initially zero. `Engine.GetDeltaTimeF()` rounds to float. Vectors are two- or three-number arrays. `Math.add`, `multiply`, `dot`, `length` and `normalize` work with either dimension. `Math.cross` takes 3D vectors. `Math.radians`, `degrees`, `sin`, `cos` and `sqrt` use engine float math.

`Math.rotate({1, 0}, 90)` rotates an XY vector by degrees. For 3D, use `local q = Math.fromEulerDegrees({0, 90, 0})` and `Math.rotate({0, 0, -1}, q)`. Quaternions use W, X, Y, Z order. `Math.compose(left, right)` applies the right rotation first. `Math.toEulerDegrees(q)` returns equivalent angles. A transform accepts either `rotation` in Euler degrees or `quaternion`, never both.

### Lua Files

Choose any subdirectories within `assets/`. Asset paths include the extension and omit the `assets/` prefix. Use forward slashes or Lua long strings for literal backslashes.

| File relative to the project | Lua usage |
| --- | --- |
| `assets/textures/tex.png` | `Renderer.create("cube", {texture = [[textures\tex.png]]})` |
| `assets/effects/warm.inlay` | `Renderer.material(id, {shader = "effects/warm.inlay"})` |
| `assets/levels/Forest.lua` | `require("levels.Forest")` |
| `assets/levels/Forest/init.lua` | `require("levels.Forest")` when there is no matching file |
| `assets/config/map.txt` | `io.open("assets/config/map.txt", "r")` |

The shader and texture loaders reject absolute paths and escapes. Lua imports search assets first, then the project directory for compatibility. The packager compiles modules recursively and preserves relative paths. Standard Lua file I/O uses the game directory. Run trusted code only.

### Lua Renderer

Use three-number arrays for positions, scales, Euler angles in degrees and RGB colors. A transform table accepts `position`, `rotation` and `scale`. Defaults are zero translation, zero rotation and unit scale. The camera faces local −Z with +Y up.

| Call | Behavior |
| --- | --- |
| `Renderer.create(kind, options)` | Returns an integer mesh ID. Options are optional and may include transform fields, material fields and dimensions. |
| `Renderer.draw(id, transform, color)` | Draw once this frame. Omit either optional argument or pass `nil` to keep its last value. A supplied transform replaces all three transform fields. On an entity this also updates its body. |
| `Renderer.material(id, options)` | Replace the material. An empty table restores built-in defaults. Live textures are shared by resolved path. |
| `Renderer.setColor(id, rgb)` | Set the base color without drawing or changing other material fields. RGB components must be finite and nonnegative. |
| `Renderer.updateMaterial(id, changes)` | Apply only the supplied material fields. Omitted textures and shader stay attached. |
| `Renderer.updateTransform(id, changes)` | Apply only the supplied position, rotation or scale. Entity IDs update all attached components. `setTransform` replaces the entire transform. |
| `Renderer.setSampling(id, slot, changes)` | Edit sampling for `"texture"`, `"cubemap"` or any PBR map without reloading it. |
| `Renderer.setLighting(id, changes)` | Edit the mesh's fallback directional lighting using `direction`, `color` or `ambient`. Direction is the world-space direction in which light travels. |
| `Renderer.destroy(id)` | Release a standalone mesh early. Returns false for missing or entity IDs. For attached meshes, call `Entity.removeMesh(id)`. |
| `Renderer.camera(transform)` | Set the active camera. Perspective `fov` defaults to 45 vertical degrees. Set `halfExtent` for orthographic projection. `near` and `far` default to 0.1 and 100. Reapply after resizes. |
| `Renderer.rotate(vector, angles)` | Return a new vector rotated by Euler degrees using engine math. |
| `Renderer.background(rgb)` | Set the next clear color. |
| `Renderer.culling(enabled)` | Toggle backface culling, including one-sided panels. |

`"triangle"` and `"cube"` accept `side` (1). `"rectangle"` accepts `width` and `height` (1 each). `"prism"` accepts `radius` (0.5), `depth` (1) and `sides` (3 to 4096, default 3). Triangles and rectangles default to unlit materials. Cubes and prisms use lighting. Set `repeatU` and `repeatV` at creation for UV scale.

### Model hierarchies

Call `Entity.loadModel` in `Start` or `Update` for glTF 2.0, GLB or OBJ. Missing names return `nil`.

```lua
local turbine = Entity.loadModel("models/turbine.glb")
Entity.setTransform(turbine, {position = {1, 0, -2}})
local rotor = Entity.findChild(turbine, "Rotor")
if rotor then
    Entity.setLocalTransform(rotor, {rotation = {0, 0, 45}})
end
-- When finished, call Entity.destroyTree(turbine).
```

The returned entity is an identity placement root named after the file stem. It contains the source hierarchy, including empty pivots. A single triangle mesh attaches directly to its node. Multiple primitives become separate mesh children, each with its own material. Edit a pivot in local space to move its whole branch. Loading adds no physics bodies.

- `name(id)` reads a label and `setName(id, label)` changes it. Names can repeat. `findChild(id, label, recursive)` searches descendants in breadth-first order, matching case exactly. Pass `false` for immediate children only.
- `destroyTree(root)` removes the entire current subtree, including any children added later. Detach anything you want to keep first. Ordinary `destroy(root)` preserves the children.
- Put the model under `assets/`. Keep external buffers, images and OBJ material files at the relative paths referenced by the asset, within the asset root. GLB and embedded PNG/JPEG images are supported. Missing required data raises an error and leaves no partial hierarchy.
- The lit shader uses base color, opacity, metallic and roughness factors, normal scale, emission, and available base color, normal, metallic, roughness, occlusion and emissive maps. `packedMetalRough` selects glTF blue metallic and green roughness channels. Clear it when replacing these maps with red-channel images. `ignoreTextureAlpha` controls opaque base textures. Imported wrap modes are applied.
- Live instances share geometry per resolved model path and mesh index. External images share by path and embedded images by model path and image index. Manual GPU unloading affects every instance using the resource. The next required draw restores it. Material edits, visibility and transforms remain independent. Release all instances before replacing files on disk.

Use triangle models with one UV set and decomposable translation, rotation and scale. See [skeletal animation](#skeletal-animation) for skins and clips. Morph animation, imported cameras and lights, vertex colors, additional UV sets, texture transforms, advanced material extensions and per-material double-sided rendering are outside this importer. Use uniform scale above rotated children to avoid shear. The physics playground demonstrates a turbine driven by script rotation.

#### Flattened OBJ models

Create models in `Start` or `Update`. Use `Entity.create` for automatic drawing or `Renderer.create("model", options)` with `Renderer.draw(id)` for immediate drawing.

```lua
local crate = Entity.create("model", {
    path = "models/crate.obj",
    color = {0.8, 0.5, 0.2},
    position = {0, 0, -3}
})
```

Supply your own `assets/models/crate.obj` or choose any path under `assets/`. The importer preserves the source origin, coordinates and units. It combines object and group nodes into one lit 3D mesh, triangulates polygons and reads normals and the first UV set. Missing normals are generated. If the entire file lacks UVs, the renderer generates planar coordinates. In mixed files, groups without UVs use (0, 0).

Apply one material and any textures through the existing mesh options. The loader ignores MTL sidecars, points and lines. This single-mesh loader accepts static OBJ only. Unreadable files, unsupported extensions and files without usable faces raise errors. The model has one transform and no physics by default. Attach a primitive collider through the Entity API if needed.

### Skeletal animation

Load a glTF 2.0 or GLB file with skins or node animation. Pass the placement root to `Animator` functions. `Animator.has(root)` checks for a controller and `Entity.query("animator")` finds all animated roots.

```lua
local demo = {}
local flower

function demo.Start()
    flower = Entity.loadModel("models/flower.glb")
    Animator.play(flower, "Sway")
end

function demo.Update(dt)
    if Input.GetDown("B") then Animator.crossFade(flower, "Bow", 0.4) end
    Animator.update(dt)
end

return demo
```

Advance once per frame across all scripts and windows. `Physics.step(dt)` already updates all animators after simulation. Use `Animator.update(dt)` only when you are handling animation separately. Calling both advances playback twice.

| Call | Behavior |
| --- | --- |
| `Animator.clips(root)` | Names in file order. A skin without clips returns an empty list. |
| `Animator.play(root, name)` | Start or restart at time zero. Clip names are case sensitive. |
| `Animator.crossFade(root, name, seconds)` | Blend into a new clip over real seconds. Zero switches immediately. Interrupting a transition starts from the blended pose. |
| `Animator.pause(root)` | Freeze playback and any transition. |
| `Animator.resume(root)` | Continue the selected clip. |
| `Animator.stop(root)` | Clear playback and restore the imported pose on animated nodes. |
| `Animator.seek(root, seconds)` | Sample now, clamped to the clip length. Cancels a transition and preserves pause state. |
| `Animator.setSpeed(root, rate)` | Nonnegative multiplier, initially 1. Zero holds the playhead. Use pause to freeze fades too. |
| `Animator.setLooping(root, enabled)` | Default true. When false, hold the last frame and finish playback. |
| `Animator.current(root)` | Current name or an empty string. |
| `Animator.time(root)` | Playhead in seconds. |
| `Animator.duration(root)` | Length of the current clip in seconds, or zero when stopped. |
| `Animator.playing(root)` | Whether playback is enabled. |
| `Animator.speed(root)` | Playback multiplier. |
| `Animator.looping(root)` | Whether playback repeats. |

The physics playground includes `models/flower.glb`. Press **B** to crossfade between `Sway` and `Bow` or **P** to pause and resume. The stem uses blended skin weights. The petals are ordinary children of the `Bloom` joint. The release starter is empty, so supply your own file and clip names there.

Controllers start stopped. Unknown clips, missing controllers, negative or nonfinite speed or time, and seeking or resuming without a selected clip raise errors. Unnamed clips receive names such as `Clip1`. Duplicate names receive numeric suffixes.

Attach props to named joint entities using the hierarchy API. Keep joints and skinned meshes under their placement root and use `destroyTree` for cleanup. Removing a required joint causes a pose update error. After manual joint edits, call `Animator.update(0)` before drawing. Active playback overwrites tracked nodes. Put a dynamic character collider on the placement root so Jolt owns world motion while the skeleton animates locally.

**Import limits.** Use unique joint and animated node names, nonzero scale, and uniform scale above rotating children. The four strongest influences per vertex are normalized. STEP and LINEAR keys are supported, with shortest-path spherical interpolation for rotation. Cubic spline keys use their values without tangent interpolation. No morph targets, extracted root motion, IK or ragdolls. Custom vertex shaders receive already deformed positions and normals using the usual mesh layout.

#### Draw buffer

Changes made with the setters apply to both immediate draws and registered meshes. For example, after registration you can tint and move a mesh without issuing an extra draw.

```lua
Renderer.setColor(mesh, {1, 0.45, 0.2})
Renderer.updateMaterial(mesh, {opacity = 0.8})
Renderer.updateTransform(mesh, {position = {0.25, 0, 0}})
```

Use `Renderer.RegisterRenderable(id)` once in `Start` or `Update`. The launcher draws the mesh just before each drawable window it presents. Buffered draws follow immediate draws. Each presentation draws opaque and cutout 3D meshes first, then blended 3D meshes from far to near using the transformed center of each mesh’s bounds. Equal depths keep registration order. 2D meshes keep their original slots. For immediate rendering, submit opaque meshes first and blended meshes back to front. Intersecting translucent meshes may need to be split for accurate sorting. Setting the scene ambient light or adding a light enables scene lighting for buffered 3D meshes.

```lua
local mesh = Renderer.create("rectangle")
Renderer.RegisterRenderable(mesh)

-- In Update, change the transform without issuing a second draw.
Renderer.setTransform(mesh, {position = {0.25, 0, 0}})

-- When done, remove a registration or clear the entire buffer.
Renderer.RemoveRenderable(mesh)
Renderer.PurgeDrawBuffer()
```

Duplicate registration returns `false`, and removal returns whether the live mesh was registered. Purging leaves mesh IDs usable. Destroying a mesh also unregisters it. Use immediate `Renderer.draw` for per-window control.

#### Custom geometry and textures

Use one-based triangle indices in Lua. Each optional `normals` and `texCoords` array must match the vertex count. The engine generates missing attributes. `renderType` defaults to `"3D"`.

```lua
local panel = Renderer.create("mesh", {
    renderType = "2D",
    points = {{-1, -1, 0}, {1, -1, 0}, {0, 1, 0}},
    indices = {1, 2, 3},
    texCoords = {{0, 0}, {1, 0}, {0.5, 1}},
    texture = "textures/brick.jpg", minFilter = "linear", magFilter = "nearest"
})
Renderer.uvRegion(panel, {0, 0}, {0.5, 1})  -- Left half of the image.
```

`alphaCutoff` defaults to 0, which allows translucent surfaces to blend with depth writes temporarily disabled. Set a value in (0, 1] for fences, leaves or other cutouts. Built-in shaders discard pixels where opacity times the sampled base texture and cubemap alpha falls below the threshold. Surviving pixels are opaque and follow the configured depth settings. The shadow pass uses the same mask and UV region. Custom fragment shaders should implement the same comparison with `material.alphaCutoff` and `discard`.

Repeated loads of a resolved path or an ordered set of cubemap faces share the live GPU image. Each slot keeps independent wrapping, filtering and mipmap settings. The cache holds weak references, so a later request reloads from disk once the last owner releases the image.

Use `Entity.updateMaterial(id, {alphaCutoff = 0.5})` to enable a cutout.

Material fields include `color`, `ambient`, `diffuse`, `specular`, `shininess`, `opacity`, `texture` (2D), `cubemap` and `shader`. A cubemap table supplies six equally sized square image paths named `positiveX`, `negativeX`, `positiveY`, `negativeY`, `positiveZ` and `negativeZ`. `Renderer.textureSize(id, "cubemap")` returns width, height and mip count or `nil` for an empty slot. Omit the slot for the 2D texture.

`wrap` sets all axes to `"clamp"`, `"repeat"` or `"mirror"`. Override individual axes with `wrapU`, `wrapV` or `wrapW`. `minFilter` and `magFilter` accept `"linear"` or `"nearest"`. `mipmap` also accepts `"disabled"`. Sampling passed to `material` or `updateMaterial` applies to all slots. Use `setSampling` to configure them independently. In `updateMaterial`, pass `texture = ""` or `cubemap = false` to clear that image slot, or `shader = ""` to use the built-in shader. UV regions use a normalized bottom-left offset and scale, independent of the material.

`Core.graphicsSettings()` returns a snapshot. `Core.setGraphicsSettings({rasterMode = "wireframe"})` changes only the specified fields. Other options include `"fill"`, `frontFace` (`"ccw"` or `"cw"`), `depthComparison` (`"less"` or `"lessEqual"`), and the booleans `depthTest`, `depthWrite` and `backfaceCulling`. These affect every window. Disabling depth or reversing face winding can hide objects or make draw order visible. `Core.resetGraphicsSettings()` restores defaults.

#### Sprite sheets

Use one 2D image with equal-sized frames. Frames run left to right from the top row down. Padding is the margin on **each** outer edge. Spacing is the gap **between** neighboring frames. Both use whole pixels and default to zero.

For example, four columns and two rows of 32×32 sprites with two pixels of padding and one pixel of spacing require a **135×69** image. The engine subtracts both margins and all gaps before dividing each axis. Empty or fractional cells, negative margins or gaps, and nonpositive counts raise errors.

Lua indices start at **1**. Create the sprite once in `Start` and keep its ID for the input handler. The launcher polls events automatically.

```lua
actor = Entity.create("rectangle", {
    texture = "textures/walk.png",
    spriteSheet = {columns = 4, rows = 2, padding = 2, spacing = 1, fps = 12}
})
```

Pass either an entity ID or a standalone renderer ID to the playback functions.

```lua
Renderer.setSpriteFrameRate(actor, 0)
Renderer.setSpriteFrame(actor, 4)  -- Fourth frame
Renderer.stepSprite(actor)
Renderer.backstepSprite(actor)
local current = Renderer.spriteFrame(actor)
Renderer.setSpriteFrameRate(actor, 12)
```

Set `frame` to choose an initial frame. Rows, columns and frame default to 1. Use `paddingX`, `paddingY`, `spacingX` and `spacingY` to override individual axes. Each material plays independently. `Renderer.updateMaterial(actor, {spriteSheet = false})` restores the whole image. Supplying a new texture resets the grid unless you supply a sheet in the same call. Other partial material edits preserve playback. Frame controls require an active sheet.

Playback loops at the specified frames per second. The default rate of zero holds the current frame. Negative or nonfinite rates and out-of-range frame indices raise errors. Stepping wraps in both directions. Selecting a frame, stepping or changing speed restarts the interval on the selected frame. Manual changes during playback keep the rate.

Time advances with event polling, even while the sprite is hidden or its texture is unloaded. Multiple draws and windows share a single time sample. Frame controls never upload the image. The next visible draw or cutout shadow pass can restore it.

Sheet setup defaults to nearest filtering with mip filtering disabled. Linear filtering and whole-image mipmaps can blend neighboring cells. Use extruded edge pixels if you enable them. The renderable’s UV offset and scale apply **inside** the cell, so keep the resulting local UVs within 0–1. All maps using those UVs should share the same grid. Custom shaders should apply the standard UV offset and scale.

#### Frustum culling

Camera culling is automatic for immediate draws, registered meshes and entity meshes. Inlay tests the transformed mesh bounds against all six camera planes before requesting geometry or material textures. A box that touches or crosses a plane stays eligible. The skybox always uses its background pass.

Moving out of view keeps current allocations and registration intact. Manually unloaded resources stay unloaded until needed. A shadow redraw can request off-screen geometry inside the light view and the alpha mask for a cutout. A cached shadow can be reused while the mesh is unloaded.

For shaders that displace vertices beyond the original bounds, pass `frustumCulling = false` in the mesh options or call `Renderer.setFrustumCulling(id, false)`. Use a renderer or entity ID. Pass `true` to restore camera culling. `Renderer.culling` controls triangle back faces separately.

#### Hi-Z occlusion culling

Enable hierarchical depth testing in `Start()`. The setting defaults to off. It applies to each window at its next frame start. Each window keeps its own depth.

```lua
Core.setOcclusionCulling(true)
local enabled = Core.occlusionCulling()
```

Pass `false` to disable it. `Core.resetGraphicsSettings()` also turns it off. The getter reports the requested setting.

- **Draw solid walls first** when drawing manually. Only depth already written this frame can hide later draws. With depth testing and writes enabled, the buffer sorts solid and cutout 3D meshes near to far. Blended meshes keep their far-to-near order and 2D meshes keep their slots.
- **Hidden meshes stay registered.** The camera draw skips geometry and texture requests when depth covers the whole projected bounding box. Existing allocations stay resident until unloaded. A shadow redraw can still request geometry and a cutout mask. Other visible users of a shared texture can also load it.
- **Visibility is conservative.** A gap, an uncovered MSAA sample, a near-plane intersection or a partly covered edge tile can keep the draw. Blended surfaces do not write depth. Disabling depth testing or using wireframe bypasses Hi-Z. Use `Renderer.setFrustumCulling(id, false)` for shaders that extend the mesh bounds or write custom depth. This disables both camera tests for that mesh.

Profile with your scene. Reading reduced depth back from the GPU can outweigh the saved draws in open scenes. The scene framebuffer and Hi-Z storage are separate from the texture and geometry budgets.

#### GPU geometry residency

After opening a window, use `GPUResourceManager` on the main thread. A mesh starts resident. Hide it or stop drawing it before unloading if you want it to stay out of GPU memory.

```lua
local gpu = GPUResourceManager
gpu.setGeometryBudget(64 * 1024 * 1024)
local wall = Entity.create("cube")
Entity.setVisible(wall, false)
gpu.unload(wall, "geometry")

-- Later, preload before showing it or let the next draw upload it.
gpu.load(wall, "geometry")
Entity.setVisible(wall, true)
```

Pass a renderer or entity ID and `"geometry"` to `load`, `unload`, `isResident` or `sizeBytes`. Omitting the slot selects the base texture. Use `pcall(gpu.load, wall, "geometry")` to handle a failed upload before presentation.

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

```lua
local gpu = GPUResourceManager
gpu.setBudget(256 * 1024 * 1024) -- 256 MiB
local wall = Entity.create("cube", {texture = "textures/brick.png"})
Entity.setVisible(wall, false)
gpu.unload(wall)

-- Later, preload before showing it to avoid a synchronous load during drawing.
gpu.load(wall)
Entity.setVisible(wall, true)
```

Use an entity or renderer ID for `load`, `unload`, `isResident` and `sizeBytes`. The optional second argument defaults to `"texture"` and accepts every material slot, including `"normalMap"` and `"cubemap"`. Use `gpu.unload("skybox")` for the global sky. Use `pcall(gpu.load, wall)` to catch errors before the automatic draw at presentation.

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

```lua
-- In Start
Core.setHDR({enabled = true, exposure = 1.2})
Core.setBloom({enabled = true, threshold = 1, intensity = 0.2, radius = 1})

-- During Update, change only the supplied fields.
Core.setBloom({intensity = 0.35})
Core.setHDR({exposure = 0.9})
```

Read a copy with `Core.hdr()` or `Core.bloom()`. Pass `{enabled = false}` to the corresponding setter to disable an effect.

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

```lua
-- In Start, keep the default if the GPU declines 4x.
local supported = pcall(Core.setMSAA, 4)
Core.setGamma(1.1)
-- Use Core.setMSAA(0) and Core.setGamma(1) to restore neutral output.
```

Settings apply across windows at the start of each frame. Changes during a frame take effect on the next one. Read the requested values with `Core.msaa()` and `Core.gamma()`. These controls are separate from the raster settings snapshot. `Core.resetGraphicsSettings()` resets both groups.

MSAA accepts 0 (default, off), 2, 4 or 8 samples per pixel. Unsupported counts raise an error and preserve the current setting. Higher sample counts increase GPU memory use and bandwidth. MSAA smooths geometry edges before the display pass.

Gamma is a positive, finite adjustment to the completed image. The default 1 preserves existing colors. Values above 1 brighten midtones and values below 1 darken them. The display pass computes `pow(max(rgb, 0), 1 / gamma)` and preserves alpha. Built-in PBR shading already applies sRGB encoding, so start near 1.

#### Skybox

Call `Renderer.setSkybox` in `Start` with a cubemap. Subsequent calls update just the supplied fields. Set the view with `Renderer.camera` during `Update`.

```lua
Renderer.setSkybox({
    cubemap = {
        positiveX = "sky/px.png", negativeX = "sky/nx.png",
        positiveY = "sky/py.png", negativeY = "sky/ny.png",
        positiveZ = "sky/pz.png", negativeZ = "sky/nz.png"
    },
    intensity = 0.85
})

-- Later, rotate and tint the existing sky.
Renderer.setSkybox({yaw = 45, tint = {0.9, 0.95, 1}})
```

Use `Renderer.setSkybox({enabled = false})` to hide the sky and `Renderer.setSkybox({enabled = true})` to show it again. Use `Renderer.setSkybox(false)` to release it and reveal the `Renderer.background` color.

Inlay shares one unlit skybox across windows. Load six equally sized square images under `assets/` in the existing cubemap orientation. Set a perspective camera before the first draw. The sky follows camera rotation and field of view, ignores translation, and leaves depth, lighting and shadows alone. Orthographic views and windows without an active viewer use the clear color.

The sky draws once per cleared frame, before the first immediate or buffered mesh, including frames with no meshes. Changes after the first draw take effect on the next frame. Tint defaults to white, intensity to 1, yaw to 0 degrees about world Y, and enabled to true. Tint and intensity are nonnegative multipliers. Closing the last window releases the global skybox.

#### Physically based materials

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

```lua
local ball = Entity.create("cube", {color = {1, 0.52, 0.18}, metallic = 1, roughness = 0.24})
Entity.updateMaterial(ball, {roughness = 0.7, normalMap = "textures/normal.png"})
Renderer.setSampling(Entity.mesh(ball), "normalMap", {wrap = "repeat"})
```

Each map accepts an asset-relative path. Set its field to `""` to clear it. `Renderer.textureSize` and `Renderer.setSampling` accept all map names. The old `specular` and `shininess` values remain available for custom shaders. Use `metallic` and `roughness` for the built-in shader.

#### Shader programs

##### SiSL and disk caching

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

Call the switch at the top of Main.lua to control startup caching. Load assets in Start.

```lua
Shader.setCacheEnabled(false) -- Optional. Omit to use the disk cache.
local scene = {}
function scene.Start()
    local path = Shader.load("shaders/surface.sisl")
    Entity.create("cube", {shader = path, texture = "TextTexture.jpg"})
    print(Shader.cacheEnabled(), Shader.loadedFromCache(path))
end
return {scripts = {scene}}
```

The packager includes the SiSL stages and excludes the local cache. Each packaged copy builds its own binaries.

##### Native DX11 shaders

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

##### Custom GLSL programs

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

```lua
local program = Shader.load("shaders/example.inlay")
assert(Shader.hasGeometry(program))
local panel = Entity.create("rectangle", {shader = program, color = {1, 0.4, 0.2}})

local kernel = Shader.load("shaders/double.inlay")
assert(Shader.isCompute(kernel))
local values = Shader.dispatch(kernel, {1, 2, 3})  -- {2, 4, 6}
```

In `Start` or `Update`, `Shader.load(path)` compiles and caches an asset and returns its path. The other methods also accept paths directly. Use `Shader.hasGeometry(path)` to inspect a graphics shader and `Entity.updateMaterial(id, {shader = path})` to select it per object. Call `pcall(Shader.load, path)` to handle failures.

`Shader.reload(path)` recompiles a cached program and returns its path. All materials sharing that program pick up the change on their next draw. An uncached asset loads on first use. Failures, including changes between graphics and compute, preserve the previous program.

```lua
if Input.GetDown("R") then
    local ok, message = pcall(Shader.reload, "shaders/example.inlay")
    if not ok then print(message) end
end
```

Graphics stages receive position, normal and UV attributes at locations 0, 1 and 2. Use `uniform mat4 model, viewProjection;` and `uniform mat3 normalMatrix;`. For a tint declare `struct Material { vec3 baseColor; };` and `uniform Material material;`. The numeric PBR fields above have the same names under `material` in GLSL. Maps are top-level sampler2D uniforms with matching presence flags such as `hasNormalMap`.

#### Lights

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

`Renderer.editLight(id, {intensity = 0.5})` changes only the intensity. Omitted fields keep their current values. `Renderer.updateLight` still replaces the full light and requires its type. Buffered and immediate 3D draws use scene lighting once it has been enabled through `addLight` or `ambient`.

`Renderer.ambient(rgb)` sets the global ambient color. `Renderer.addLight(options)` returns a light ID. Use `Renderer.removeLight(id)` to remove it and get a boolean success value. Scene light storage grows dynamically. Calling either ambient or addLight enables scene lighting. Removing the last light leaves ambient lighting active.

```lua
local sun = Renderer.addLight({
    type = "directional", rotation = {-36, 22, 0}, intensity = 0.85
})
```

Light types are `"directional"`, `"point"` and `"spot"`. All take `color` and `intensity`. Directional and spot lights aim down rotated local −Z. Point and spot lights use `position` and positive `range`. Spot half angles in degrees satisfy `0 <= inner < outer <= 90`. `Renderer.updateLight(id, options)` replaces a light and retains its ID. Supply the full description including its type.

#### Scene shadows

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

Set material flags with `Renderer.create`, `Renderer.material` or `Renderer.updateMaterial`. Set light options when creating the light or change selected fields with `Renderer.editLight`.

```lua
Renderer.addLight({type = "directional", rotation = {-36, 22, 0}})
local lamp = Renderer.addLight({type = "point", position = {2, 3, 1}})
Renderer.editLight(lamp, {shadowStrength = 0.8, shadowFilterRadius = 2, shadowPriority = 10})
Renderer.setShadowBounds({minimum = {-7, -0.3, -8}, maximum = {7, 3.5, 8}, resolution = 1024})
Renderer.updateMaterial(floorMesh, {castShadows = false})
Renderer.RegisterRenderable(floorMesh)
Renderer.RegisterRenderable(cubeMesh)
```

The default budget is 96 shadow faces, capped by the GPU array-layer limit. Inlay considers eligible lights by descending `shadowPriority` with insertion order breaking ties. If a light needs more faces than remain, Inlay tries the next light. Zero-intensity lights keep their scene indices and skip built-in shading and shadow allocation. Lights outside the budget still illuminate the scene. A budget of zero disables shadow maps. Use `Renderer.setShadowBounds({layerBudget = 24})` to adjust it.

Directional bounds default to `{-10, -5, -10}` through `{10, 10, 10}` in world units. Local lights use their own position and range, with a near plane at 0.1% of range. A spotlight also uses its rotation and outer half angle. Resolution defaults to 1024 × 1024 per view. Point lights and spotlights with an outer half angle of at least 85° use six views each. Other lights use one. Lower resolution or disable shadows on fill lights to reduce GPU memory use.

Each scene caches its depth layers across frames and windows. Moving a light refreshes its affected views. Moving a caster, changing the caster set, resizing the maps or changing the layer count can refresh all views. Moving only the camera or a receiver, changing light color, adjusting a positive strength, or editing bias or filtering reuses cached depth.

`Renderer.setShadowBounds` preserves omitted fields. Its resolution applies to every light. For immediate draws, call `Renderer.prepareShadows` in `Update` after editing transforms. It applies to subsequent immediate draws in that update. Supply the caster mesh IDs, including any receivers that should also cast.

```lua
Renderer.prepareShadows({cubeMesh})
Renderer.draw(floorMesh)
Renderer.draw(cubeMesh)
```

The existing `Renderer.prepareDirectionalShadow(sunId, options, casters)` selects one directional light for immediate draws. Pass `minimum`, `maximum` and optional `resolution` in the options table. DrawBuffer registrations and immediate caster lists are independent.

### Lua Input

Use the case-sensitive `KeyCode names` as strings, including `"W"`, `"Digit1"`, `"Space"`, `"Left"` and `"MouseRight"`.

- `Input.GetDown(key)` and `Input.GetUp(key)` report press and release edges this frame. `Input.GetPressed(key)` reports held state.
- `local dx, dy = Input.GetMouseDelta()` reads relative motion. `Input.GetMouseScroll()` returns −1, 0 or 1.
- `Input.capture(true)` hides the cursor and enables relative mouse motion. Pass `false` to release it.
- `Input.close()` closes the selected window. Return from the callback after closing the main window.

### Lua Physics

Bodies are plain tables. Queries read the current values and leave the tables unchanged. Set `shape` and any transform fields, plus `velocity` in units per second, `mass` (default 1, zero is static) and `restitution` (0 to 1, default 0).

| Shape | Local geometry |
| --- | --- |
| `"sphere"` | `center` and `radius` (0.5) |
| `"aabb"` | `min` and `max` default to opposite corners of the centered unit cube. Stays axis aligned. |
| `"obb"` | `center` and `halfExtents` (0.5 per axis). Use `rotation` for orientation. |
| `"capsule"` | `start` and `finish` are hemisphere centers. `radius` defaults to 0.5. |

`Physics.overlaps(a, b)` returns a boolean. `Physics.contact(a, b)` returns `nil` for separation or just the separation `normal` for the first body and `penetrationDepth`. `Physics.testCollision(a, b)` also computes `first` and `second` responses in argument order. It returns `nil` for separated bodies or a self query. Apply each body's correction and velocity change once if you want resolution.

```lua
local ball = {shape = "sphere", position = {0, 0.9, 0}, velocity = {0, -1, 0}}
local floor = {shape = "aabb", mass = 0}
local hit = Physics.testCollision(ball, floor)
if hit then
    for i = 1, 3 do
        ball.position[i] = ball.position[i] + hit.first.positionCorrection[i]
        ball.velocity[i] = ball.velocity[i] + hit.first.velocityChange[i]
    end
end
```

#### Scene simulation

Every Lua scene has one physics world. [Entities](#entities-and-components) synchronize poses automatically. The following example controls standalone bodies and meshes directly. The engine DLL contains the solver and the packager includes its license.

```lua
local scene = {}
local cubeId, mesh

function scene.Start()
    Physics.addBody({shape="aabb", mass=0, scale={10,1,10}, position={0,-0.5,0}, restitution=0.6})
    cubeId = Physics.addBody({
        shape="obb", position={0,3,0}, restitution=0.6, friction=0.8,
        lockRotationX=true, lockRotationZ=true, angularVelocity={0,5,0}
    })
    mesh = Renderer.create("cube")
    Renderer.RegisterRenderable(mesh)
end

function scene.Update(dt)
    if Input.GetDown("Space") then Physics.resetBody(cubeId, {0,3,0}) end
    Physics.step(math.min(dt, 0.1))
    local position, _, quaternion = Physics.bodyMotion(cubeId)
    Renderer.updateTransform(mesh, {position=position, quaternion=quaternion})
end
```

The simulation caps linear speed at 500 units per second and angular speed at about 47.12 radians per second, including at creation. Use finite values in range. The engine rejects values that overflow solver calculations such as squared speed, inverse mass or inertia. Standalone pair queries use local offsets relative to a shared origin. World positions still have single-precision limits.

The world copies each body. Zero mass creates a static collider. Dynamic bodies use gravity of −9.81 scene units/s² along Y. Spheres, capsules and oriented boxes rotate freely by default. AABBs stay axis-aligned. Set `lockRotationX`, `lockRotationY` or `lockRotationZ` to true before adding a body to block spin about those world axes. Locks constrain angular velocity and collision impulses. Set all three to keep the initial orientation.

`angularVelocity` uses world radians per second, initially zero. `friction` defaults to 0.5 and accepts finite nonnegative values. Contacts use the geometric mean of both surfaces, so zero on either surface permits frictionless sliding. These settings apply to simulation. Standalone pair responses retain their linear, frictionless behavior.

A gravity factor of zero lets the player fly. Restitution uses the lower value of each pair. Set it on both surfaces to get a bounce. Simulation requires positive radii and box dimensions. The standalone queries also accept zero dimensions.

Step once per update with elapsed seconds in [0, 1]. Inlay subdivides the interval into steps of at most 1/120 second. The solver handles collision response automatically. Each world accepts up to 1024 bodies and reports an error if it runs out of body or contact capacity. IDs belong to one world and expire on removal. The textured cube tumbles freely. The orange crate slides and spins around Y with X and Z locked. Press **Space** to replay or **G** to toggle crate friction between 0.8 and 0 and restart the comparison.

| Function | Behavior |
| --- | --- |
| `Physics.addBody(options)` | Returns a scene-local ID. The optional `gravityFactor` field defaults to 1. |
| `Physics.bodyMotion(id)` | Returns position, linear velocity, quaternion (W, X, Y, Z) and angular velocity as four tables, in order. |
| `Physics.setAngularVelocity(id, vector)` | Sets a dynamic body’s world spin in radians per second, respecting locks. |
| `Physics.setFriction(id, coefficient)` | Updates a static or dynamic surface. |
| `Physics.setVelocity(id, velocity)` | Replaces a dynamic body's world velocity. |
| `Physics.resetBody(id, position, velocity)` | Teleports, restores initial orientation and clears spin. Omit velocity to start at rest. |
| `Physics.hadContact(a, b)` | Reads the last solver substep for two IDs. Sleeping pairs may leave the contact cache. |
| `Physics.removeBody(id)` | Releases the body and returns false for an unknown ID. Other lookups raise an error. |

AABBs accept per-axis scale. Use uniform scale for spheres, capsules and OBBs. Keep your own scale and orientation when updating a mesh position.
