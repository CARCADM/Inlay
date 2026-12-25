# Inlay

Inlay is a lightweight game engine shipped as a C++17 shared library for windowing, input, rendering, collision queries and physics simulation. Lua is the primary language for authoring scenes. A separate launcher embeds Lua and calls the same public library used by native C++ applications. The [documentation website](Documentation/index.html) covers setup and API references for both runtimes. Projects created through the Hub include copies of the [Lua](Documentation/lua.md) or [C++](Documentation/cpp.md) guide.

On Windows, use **Inlay Hub** to create Lua and C++ projects and open them in VS Code. See [Inlay release downloads](https://github.com/CARCADM/Inlay/releases) for the standalone Hub.

## License

The first-party engine source in `Inlay/` is licensed under the **Mozilla Public License 2.0**. The Lua launcher source, kit packaging script and first-party development kit files are available under the **MIT License**. The kits ship the compiled engine under their MIT terms, with the engine source and SDK headers available under MPL 2.0. Vendored libraries and bundled dependencies carry their own notices. See [MPL 2.0](LICENSE). Generated projects include the kit license and third-party notices.

> This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.

This notice applies to the first-party engine source, with the exceptions described above.

## AI transparency statement

Inlay was develop with significant AI assistiance. Much of the code review, management, and marketing are strictly human made. However, much of the source code was initially written entirely by or through the help of AI.

## Source layout

| Path | Responsibility |
| --- | --- |
| [Engine/](Inlay/Engine/) | Platform windows, graphics device and context lifetime, input and frame time, transforms and shared math |
| [Renderer/](Inlay/Renderer/) | Meshes, cameras, shaders, materials, lighting, textures and draw state |
| [Gameplay/](Inlay/Gameplay/) | Scene registry, entity queries, transform, mesh and rigid-body components |
| [Physics/](Inlay/Physics/) | Jolt simulation, primitive intersections and pairwise collision responses |
| [include/](Inlay/include/) | Public umbrella header and DLL export declarations |
| [Launcher/](Inlay/Launcher/) | Lua VM host, script bindings and runtime installation |
| [_dependencies/](Inlay/_dependencies/) | Vendored SDL, GLAD, GLM, stb_image, Lua, Jolt, Assimp and SiSL |
| [CMakeLists.txt](Inlay/CMakeLists.txt) | Composes the modules into the DLL and installs the native SDK |

Each module owns its source and headers. Renderer uses Engine for shared functionality and types. Physics uses the shared math types and is independent of rendering. SDL, OpenGL and Direct3D stay behind the library interfaces. The launcher links the installed SDK and builds Lua and luac from the same vendored Lua sources. Renderer behavior and scene assets are exercised by the two playgrounds in the external testing workspace.

Follow the [architecture contract](Inlay/architecture.md) for source changes. Windows x64 games can use **OpenGL 4.3 core** or **Direct3D 11** at feature level 11.0. Build both with the Windows SDK supplied by Visual Studio’s Desktop development with C++ workload. Native clients must rebuild against the matching SDK when the public material or scene layout changes.

## Graphics backend

[EngineRenderer](Inlay/Renderer/CMakeLists.txt) prepares draws without including graphics API headers. It owns visibility tests, ordering, materials, sprite UVs, light selection, shadow invalidation and resource budgets. The [private backend interface](Inlay/Renderer/header/private/backend.hpp) takes resolved draw inputs and returns opaque, owned resources. Draw calls borrow their inputs for one submission. The renderer retains the data needed to restore an unloaded mesh or image.

Both [OpenGL](Inlay/Renderer/source/opengl/) and [Direct3D 11](Inlay/Renderer/source/dx11/) ship in the same DLL. The Engine module creates the [shared OpenGL context](Inlay/Engine/source/opengl/windowGraphics.cpp) or a [Direct3D device and immediate context](Inlay/Engine/source/dx11/windowGraphics.cpp) with one DXGI swap chain per SDL window. DX11 tries hardware first and falls back to WARP if needed. The renderer uses the same [process selection](Inlay/Engine/source/backendSelection.cpp) as the window layer. Each backend owns its buffers, images, draw states, shadow layers, compute passes and presentation targets.

Choose **Graphics backend** when creating a Hub project or change **Next launch** on a selected project. The Hub, C++ `Core::setBackend(GraphicsBackend::DX11)` and Lua `Core.setBackend("DX11")` all save `inlay.renderer` beside `assets/`. The file contains `DX11` or `OpenGL`. Missing settings default to OpenGL. Call `Assets::setRoot` before any graphics operation in C++. The Lua launcher does this automatically. The first graphics selection is fixed for all windows until the game restarts. Compare `backend()` to `preferredBackend()` to check for a pending change. See the [C++ guide](Documentation/cpp.md#graphics-backend) and [Lua guide](Documentation/lua.md#graphics-backend).

Inlay uses right-handed views and homogeneous clip coordinates from `-w` to `+w` on all axes. The DX11 SiSL adapter maps clip depth to `0..w`, corrects the vertical screen derivative, and flips the offscreen shadow and fullscreen pass coordinates. Both depth reduction paths return bottom-left tiles with depth increasing from zero to one. Native HLSL stages must perform their own clip depth conversion.

## Frame output

With Hi-Z, MSAA, HDR, bloom or output gamma enabled, each window owns a scene framebuffer sized in drawable pixels. The renderer allocates RGBA16F color and depth attachments (24-bit on OpenGL, 32-bit float on DX11) and replaces them on resize or sample-count changes. The sky, immediate draws and buffered meshes share this target. Multisampled frames resolve into single-sample color textures before the fullscreen SiSL display pass. The default settings bypass these allocations. [Frame settings](Inlay/Renderer/source/framebuffer.cpp) · [OpenGL targets](Inlay/Renderer/source/opengl/target.cpp) · [DX11 targets](Inlay/Renderer/source/dx11/target.cpp)

HDR and bloom opt into scene-linear rendering. After MSAA resolve, bloom extracts luminance above the threshold and blurs highlights horizontally and vertically through two half-resolution RGBA16F targets. The display pass adds the glow, applies exposure, maps the result with Reinhard, encodes sRGB and adjusts gamma. This produces SDR output from HDR scene values. [C++ controls](Documentation/cpp.md#hdr-and-bloom) · [Lua controls](Documentation/lua.md#hdr-and-bloom)

## Skyboxes

Both playgrounds load the six dusk faces in `project/assets/sky/`. The renderer draws a shared cubemap with the unlit SiSL shader before the first mesh or at presentation for an empty frame. It uses the active perspective camera’s rotation, temporarily disables depth and culling, and restores the previous graphics settings. See the [C++ skybox API](Documentation/cpp.md#skybox) and [Lua skybox API](Documentation/lua.md#skybox).

## Test the local scenes

Use the sibling `Inlay Testing` workspace for the C++ and Lua playgrounds. From that workspace, build and run the scenes with the following commands.

```powershell
.\CDevelopment\buildPlayground.bat
.\CDevelopment\build\playground\Release\Playground.exe
.\LuaDevelopment\Runtime\Launcher.exe LuaDevelopment\project
```

The default galleries show roughness and metallic lighting on 18 spheres. Press **Space** to isolate the directional light. To try the physics and input scene, launch the C++ playground with `--physics` or set `local physics = true` in the external Lua playground's `Main.lua`. Escape exits either scene.

## Use Lua in the Hub

Create a Lua project in Inlay Hub and open the workspace in VS Code. Use the included tasks to run from source or package a debug or release build. `Definitions/Inlay.lua` supplies editor declarations and stays outside the game directory. See the [Lua guide](Documentation/lua.md).

The launcher owns the primary window and a list of secondary windows. It polls once per frame, starts on the primary window and presents each drawn target once. Lua sees integer IDs and plain tables. The bindings copy event and collision values. Meshes and secondary windows are released while the primary context still exists.

### Lua lifecycle and bindings

The host chooses `Main.luac` for a release or `Main.lua` for a source project. The entry chunk returns a configuration table containing window options and an ordered list of scripts. The launcher creates the window, invokes each `Start` once, then polls events and calls each `Update(dt)` in order. Resource creation belongs in those callbacks because the entry chunk runs before the window exists. Lua's module search checks the asset directory first and then the project root. Binding calls use the same native renderer and physics interfaces as C++ and translate C++ exceptions to Lua errors with tracebacks at the host boundary. The physics world advances when a script calls `Physics.step`. [Launcher implementation](Inlay/Launcher/source/main.cpp) · [Binding implementation](Inlay/Launcher/source/bindings.cpp)

## Entities and components

A [Scene](Inlay/Gameplay/header/Scene.hpp) owns entity lifetimes, transform, mesh, rigid body and animator stores and a physics world. Every live ID has a world transform. Meshes and rigid bodies attach independently. A query snapshots IDs with the requested components in creation order. Removing a component preserves the entity and its other data. Destroying the entity releases both registrations and retires the ID.

The renderer borrows a stable address from each registered mesh. The simulation publishes poses to the transform store and mirrors them to attached meshes after stepping, replacing or resetting a body. Pose publication looks up the current mesh by entity ID so replacement and removal leave no stale mesh pointer. Each scene has its own solver. Visible meshes from live scenes share the renderer's draw buffer.

During an update, apply gameplay commands, step physics once and then present. Lua scripts share one scene through the `Entity` table. C++ callers keep a `Scene` alive across frames and destroy it before the last window. For migration from `GameObject`, see the [Lua guide](Documentation/lua.md#entities-and-components) and [C++ guide](Documentation/cpp.md#entities-and-components).

### Scene hierarchies

Each transform stores a parent ID, ordered child IDs and local and world poses. The scene checks ancestry and the affected subtree before accepting an edit. One positive-mass body can occupy each root-to-leaf path. Sibling bodies simulate independently. Moving a parent updates the local pose of a dynamic child while Jolt retains its world pose. Solver updates propagate to visual descendants and reposition static colliders after each step. Removing a parent preserves its children at their world poses.

Both playgrounds group lamp markers under a single entity. In the physics demo, a gold marker follows the rotating cube while its sibling slides independently. See the [C++ examples](Documentation/cpp.md#scene-hierarchies) and [Lua examples](Documentation/lua.md#scene-hierarchies).

## Physics

Inlay exposes three levels of physics. The primitive checks are stateless geometry queries. `PhysicsObject::testCollision` computes a two-body response for the caller to apply. `PhysicsWorld` owns the live rigid-body simulation and updates registered transforms.

### Primitive queries and pair responses

Sphere tests compare squared distances. AABB pairs compare interval overlap, and oriented box pairs use separating axes from the box faces and edge cross products. Capsule tests treat each capsule as a line segment swept by a sphere. Segment-to-box checks first reject distant bounds and then compare the closest distance in box-local space. Segment-to-segment and point-to-segment distances cover capsule pairs and capsule–sphere pairs. Touching counts as overlap. The explicit response splits penetration correction by inverse mass and computes a normal velocity change only while the objects approach. The smaller of the two restitution values controls that rebound. [Pairwise response](Inlay/Physics/source/PhysicsObject.cpp) · [Primitive implementation](Inlay/Physics/source/Collisions.cpp)

### Rigid-body simulation

The engine vendors the library sources, build script and MIT license from Jolt Physics 5.3.0 in `_dependencies/JoltPhysics/`. CMake compiles Jolt statically as a private dependency of EnginePhysics with the shared MSVC runtime. The SDK exposes Inlay value types and world-local IDs. The DLL initializes Jolt's allocator and type registry once. Each `PhysicsWorld` owns its own solver, collision layers, scratch allocator and single-threaded job system. Lua creates one world per scene.

`Collisions.cpp` transforms Inlay primitives into centered boxes, spheres and capsules. A capsule rotates from the local Y axis onto the line between its cap centers. The world stores the center offset so snapshots and resets use the original Inlay transform origin. Jolt handles simulation contacts. Pair queries and the ten standalone checks use analytical primitive tests. Pair queries work relative to one origin so a large common translation does not swallow small collider offsets. Touching and degenerate shapes are supported for queries. `PhysicsObject::testCollision` preserves the explicit two-body response for code that applies its own corrections.

A mass of zero creates a static body. Dynamic bodies receive mass, restitution, friction, allowed motion axes, and initial linear and angular velocity. A world step requests one Jolt collision step per 1/120 second of elapsed time, rounded up, delegates integration and contact solving to Jolt, and then copies the latest poses into linked transforms. The contact query asks Jolt whether the two native bodies touched in the last simulation substep. [World implementation](Inlay/Physics/source/PhysicsWorld.cpp)

The physics playgrounds step a shared world once per update. Jolt handles angular motion and combines friction using the geometric mean. World-axis locks use the solver’s allowed degrees of freedom. AABBs lock all rotations. The snapshot applies the simulated rotation delta to the original object orientation and center offset, preserving local capsule and box alignment. The textured cube tumbles freely. The orange crate slides and spins around Y with X and Z locked. Press **Space** to replay or **G** to toggle crate friction between 0.8 and 0 and restart the comparison. See the [Lua guide](Documentation/lua.md#lua-physics) and [C++ guide](Documentation/cpp.md#physics-world).

## Build the engine and runtime

Install Visual Studio or Build Tools with the x64 C++ workload, CMake 3.20 or newer and Ninja. The scripts reuse an x64 developer prompt or locate the installed C++ tools with `vswhere`. Run the all-in-one build from the repository root.

~~~powershell
.\Inlay\buildRuntime.bat
~~~

The script runs [buildInlay.bat](Inlay/buildInlay.bat) with `--runtime` to build `Inlay.dll` and install the native SDK in `Inlay/build/inlay-sdk/`. It then builds the launcher and Lua compiler and installs them in `Inlay/build/runtime/` with the DLLs, licenses and runtime checksum manifest. Run `buildInlay.bat` on its own when you only need the native SDK.

When upgrading a C++ project, include [Inlay.hpp](Inlay/include/Inlay.hpp), use `find_package(Inlay CONFIG REQUIRED)` and link `Inlay::Inlay`. Reconfigure in a fresh build directory and ship the matching `Inlay.dll` beside your executable. Lua projects can replace the runtime and editor definitions together without changing their script calls.

To update a Hub release, place the staged SDK and runtime from the same build in the Hub's versioned dependency snapshot. Bring over the API guides and license notices. The Hub builds its own executable and creates starter projects from that snapshot.

The [regression sources](Tests/README.md) run in the external testing workspace. After building the engine, run these commands from the repository root to refresh that workspace and test both runtimes.

```powershell
Push-Location '../Inlay Testing'
python -B run_checks.py --refresh-from ../Inlay/Inlay/build
Pop-Location
```

## Frame and ownership model

- **Startup.** On the main thread, the first `Window` initializes the selected backend and enables depth testing. OpenGL loads GLAD. Later windows reuse the graphics device and context. Selection changes the target and viewport. Viewer selection and graphics settings persist across windows. Inlay translates the public flags for resizing, borders, visibility, fullscreen and always-on-top into SDL window settings. Relative mouse mode and text input target a selected window.
- **Poll once.** `EventBus::PollEvents()` ticks the shared clock, clears transient input, translates events and handles close requests. The bus stores events in arrival order. Per-type first, latest, count and next indices allow filtered traversal without copying payloads. Views and pointers expire on the next poll or reset.
- **Update once.** Read input and advance the scene before drawing any window. Each window has separate input, and ID zero combines windows. Losing focus releases held inputs. The first frame has zero elapsed time.
- **Draw per window.** `beginFrame()` skips unavailable targets, selects the window and clears color and depth. The window temporarily enables depth writes if necessary. Set the projection from framebuffer pixels, draw each visible mesh, then call `present()`. Immediate draws submit triangles on demand. Buffered draws follow immediate draws. Each presentation draws opaque and cutout 3D meshes first, then blended 3D meshes from far to near using the transformed center of each mesh’s bounds. Equal depths keep registration order. 2D meshes keep their original slots. For immediate rendering, submit opaque meshes first and blended meshes back to front. Intersecting translucent meshes may need to be split for accurate sorting.
- **Shutdown.** Declare windows before GPU resources. A renderer owns its mesh resources and can share imported geometry between instances. Shader and texture copies share GPU state until the last reference dies. A compiler also retains registered shaders. Release all of them before the last window destroys the context. `close()` hides and retires a window while C++ destruction frees its resources.

### Input and math

SDL key codes, buttons and window events are translated at the platform boundary. Input exposes down and up transitions for the current poll and a pressed state that persists until release or focus loss. Mouse motion accumulates within one poll. The wheel reports its direction for that poll. Polling advances a monotonic frame clock and makes the same elapsed time available to all windows in either float or double precision. [Event and input implementation](Inlay/Engine/source/event.cpp) · [Clock and math implementation](Inlay/Engine/source/util.cpp)

Transforms store position and scale as vectors and rotation as a quaternion. The conversion functions explicitly map Euler angles in degrees to and from quaternions. The matrix path normalizes rotation and composes translation, rotation and scale. The active viewer supplies the inverse of its world transform and a caller-supplied projection matrix. The viewport helpers use the framebuffer aspect ratio to derive the orthographic bounds. [Transform implementation](Inlay/Engine/source/transform.cpp)

## Following a draw

The DrawBuffer prepares one depth texture array per active scene. Directional lights use orthographic projections fitted to the scene bounds. Spotlights use their outer cone and range. Point lights and spotlights with half angles of 85° or more use six overlapping perspective views. Each participating light shades only its own direct contribution. The built-in shader chooses a face from the light-relative offset when needed, projects the receiver into the depth layer, and averages neighboring depth comparisons. Projected screen-space position derivatives compensate for the receiver's slope. Each light controls depth bias, filter radius and shadow strength.

Both light shadow flags gate participation. Materials independently control casting and receiving. A change to one projection refreshes its layers. Caster changes or array resizing invalidate all layers. Camera movement and filter changes reuse existing depth. Both physics playgrounds register the falling cube and textured floor. Press **Space** to repeat the drop and **1**, **2**, or **3** to toggle each light. See the [C++ shadow API](Documentation/cpp.md#scene-shadows) and [Lua shadow API](Documentation/lua.md#scene-shadows).

Renderer owns a static draw buffer of borrowed meshes. A private Engine callback draws them at the end of a drawable window's frame, before the buffer swap. Both the native application and the Lua launcher use this same path through `Window::present()`.

### Sprite sheets

Materials store a grid and a playback position alongside the shared 2D image. The renderer derives the current frame from elapsed event time and composes its normalized rectangle with the mesh UV transform. This keeps animation independent of draw counts and GPU residency. The cutout shadow cache includes the resulting UV region, so a frame change updates the shadow mask. [Lua sprite sheets](Documentation/lua.md#sprite-sheets) · [C++ sprite sheets](Documentation/cpp.md#sprite-sheets)

### Model hierarchies

The renderer links the OBJ and glTF importers from the vendored Assimp 5.4.3 subset. [model.cpp](Inlay/Renderer/source/model.cpp) resolves external resources under the asset root, decodes node transforms, and returns parent-first records to Gameplay. `Scene::loadModel` and `Entity.loadModel` create a placement root, preserve named pivots and split multi-primitive nodes into mesh children. No physics bodies are added. The flattened OBJ path remains available through `Renderer::loadModel` and Lua's `"model"` mesh type.

Each load parses the file. Live instances share vertex and index buffers by resolved file and mesh index through weak references. Draw registration, culling, materials and transforms belong to each instance. Embedded images retain encoded bytes for GPU reload. External images use the existing path cache. The lit shader supports glTF packed metallic and roughness channels alongside separate scalar maps.

The C++ and Lua physics playgrounds rotate a named turbine pivot with three blades sharing one mesh. See the [C++ model guide](Documentation/cpp.md#model-hierarchies) and [Lua model guide](Documentation/lua.md#model-hierarchies) for supported materials, asset layout, limitations and subtree cleanup.

### Skeletal animation

In the physics playgrounds, press **B** to blend between the flower's two clips and **P** to pause. The stem bends through skinning while the petals follow a joint through the ordinary scene hierarchy. [C++ controls](Documentation/cpp.md#skeletal-animation) · [Lua controls](Documentation/lua.md#skeletal-animation)

The importer shares immutable rest poses, inverse bind matrices and clip keys between live instances. Local changes to Assimp 5.4.3 handle optional inverse binds, unnamed joints, normalized integer weights and STEP channels. [Animator.cpp](Inlay/Gameplay/source/Animator.cpp) samples vector keys linearly and quaternion keys with SLERP. A transition blends local poses before one hierarchy traversal. Physics runs first. Each instance builds its own mesh-relative palette from the inverse mesh transform, joint world transforms and inverse binds.

GPU skinning uses embedded [GLSL](Inlay/Renderer/shaders/skin.comp.glsl) and [HLSL](Inlay/Renderer/source/dx11/resources.cpp) compute kernels with buffers for rest vertices, the four strongest normalized influences, joint matrices and output vertices. The renderer dispatches when a draw needs a different pose in the shared vertex buffer. Material shaders, including custom shaders, and all shadow passes consume the same vertex layout. Changing the pose invalidates cached caster depth. The geometry budget includes skin storage and unloading retains CPU data for restoration.

The CPU transforms the bounds of vertices influenced by each joint and encloses the results in one mesh-local box. Because the weights are nonnegative and normalized, the box also contains the blended positions. Frustum, Hi-Z and shadow culling use this conservative bound before requesting GPU residency.

### Geometry and visibility

The renderer stores local bounds during mesh construction. It uses the rows of the combined projection, view and model matrix to test the box against the six clip planes before transparency sorting and GPU uploads. The test includes rotation and nonuniform or mirrored scale. Intersecting bounds stay in the draw list, including meshes partly behind the near plane.

Optional [Hi-Z occlusion culling](Inlay/Renderer/source/occlusion.cpp) uses each window’s current scene depth after frustum testing. The buffer sorts opaque 3D draws front to back and reads cached alpha metadata so sorting cannot reload an image. Immediate draws use submission order. When a later box might be hidden, a backend compute shader reduces the affected depth region to the farthest sample in each 4×4 pixel tile, including all MSAA samples. The CPU reads those tiles and updates a pyramid of 2×2 maxima. It checks the nearest projected box depth against the covered tiles before requesting mesh buffers or material textures. Ambiguous bounds stay visible.

Depth only gets nearer during the frame, so a proven occlusion stays valid as more draws arrive. Clearing the window invalidates the hierarchy. This avoids stale results when a wall or camera moves. The readback can stall the CPU, so the feature defaults to off. [C++ controls](Documentation/cpp.md#hi-z-occlusion-culling) · [Lua controls](Documentation/lua.md#hi-z-occlusion-culling)

Automatic shadow preparation requires a receiver inside the camera frustum. It considers the full set of registered casters, tests each dirty light view separately and requests geometry only for intersecting casters. Opaque depth draws use cached alpha metadata. Cutouts can reload the mask. [C++ culling](Documentation/cpp.md#frustum-culling) · [Lua culling](Documentation/lua.md#frustum-culling)

The mesh constructor validates triangle indices and uploads interleaved position, normal and UV data at attribute locations 0, 1 and 2. Missing normals come from accumulated triangle cross products. Missing UVs come from the XY bounds for 2D or the two widest axes for 3D. Primitive factories supply UVs directly and duplicate vertices across hard edges and UV seams.

`Mesh::face` builds a fan from ordered corners. List corners counterclockwise as viewed from outside so the face normal and default winding agree. The triangle and rectangle each have one side facing +Z. Both use the same rasterizer state as 3D meshes. Backface culling depends on projected vertex order, independent of UVs, normals and the choice of lighting shader.

The model matrix applies scale, rotation and translation in that order. A viewer contributes `projection * inverse(viewer.transform.matrix())`. Shaders using `normalMatrix` receive the inverse transpose of the model's linear part. A singular scale cannot supply this matrix.

### Mesh residency

Each renderer retains packed vertices and indices in CPU memory. Its GPU allocation owns the vertex array and both buffers. A move transfers the allocation and its place in the usage list. Manual unloading frees all three GPU objects. A later draw rebuilds the buffers and attributes from the retained copy. Shadow snapshots compare stable geometry IDs, so cached depth can be reused without uploading geometry until a redraw is necessary.

The resource manager tracks resident mesh bytes separately from texture bytes. Both budgets default to unlimited. Eviction occurs on explicit unload or trim requests, and resource destruction releases any remaining allocations. [C++ geometry API](Documentation/cpp.md#gpu-geometry-residency) · [Lua geometry API](Documentation/lua.md#gpu-geometry-residency)

### Surface and shader state

The [built-in shader sources](Inlay/Renderer/shaders) are SiSL. The unlit vertex stage feeds both the [2D color pass](Inlay/Renderer/shaders/unlit.frag.sisl) and the [depth pass](Inlay/Renderer/shaders/shadow.frag.sisl). The [lit pass](Inlay/Renderer/shaders/lit.frag.sisl) uses world-space positions and normals. CMake tracks these files and embeds their source in the DLL. Rebuild the DLL after editing a built-in. Packaged games need no separate built-in shader files. OpenGL reads native GLSL from `.inlay` files. DX11 prefers an adjacent `.dx11.inlay` companion for the same logical asset path and expects HLSL in the selected file. Both support an optional triangle geometry stage and standalone compute programs.

The renderer links a private snapshot of the standalone SiSL compiler from `Inlay/_dependencies/SiSL`. To develop against the separate compiler, set the CMake path `ENGINE_SISL_COMPILER_DIR` to its `Compiler/` directory. Before replacing the snapshot, compare the private checked-stage implementation and signed index checks with the incoming compiler. Run the compiler tests against the updated snapshot and bump the SiSL cache version when semantics or generated code change. The development kits need only the engine DLL. A material using `shaders/surface.sisl` loads two assets, `surface.vert.sisl` and `surface.frag.sisl`. The [SiSL adapter](Inlay/Renderer/source/sislShader.cpp) validates the pair, emits GLSL 430 or HLSL, maps mesh inputs and associates the generated uniform names with engine fields. See the [C++ example](Documentation/cpp.md#sisl-and-disk-caching) and [Lua example](Documentation/lua.md#sisl-and-disk-caching).

The [Windows shader cache](Inlay/Renderer/source/binaryCache.cpp) uses one stable slot per backend and normalized asset path or built-in label. SiSL entries use `.sislc` and native entries use `.bin`. It fingerprints all original sources and the target revision. [OpenGL](Inlay/Renderer/source/opengl/shaderCache.cpp) additionally fingerprints GPU, driver and shading language details for its driver-specific linked binaries. [DX11](Inlay/Renderer/source/dx11/program.cpp) stores Shader Model 5 bytecode for each stage. It reflects the active constant-buffer layout, input semantics and resource slots when creating device shaders, including on cache hits. A hit skips SiSL validation and translation. Rejected binaries are rebuilt from source. Failed compilations preserve the previous entry. Bump the target revision when changing compiler output or bindings.

The versioned binary includes a SHA-256 checksum, a source and target fingerprint, the native format, binding names and up to 64 MiB of program bytes. On first use, daily and after writes, Inlay removes verified legacy entries and programs unused for 30 days, then evicts the least recently used entries until the cache fits 256 programs and 128 MiB. Access timestamps refresh at most once a day. Cleanup is best effort if files are locked or read-only. Disable disk access and cleanup with `Shader::setCacheEnabled(false)` or Lua’s `Shader.setCacheEnabled(false)`.

[Shader](Inlay/Renderer/header/shader.hpp) is the managed program type. [shader.cpp](Inlay/Renderer/source/shader.cpp) parses a vertex and fragment pair with optional triangle-input geometry, or a single compute stage. It preserves stage line numbers. The [OpenGL program implementation](Inlay/Renderer/source/opengl/program.cpp) checks active graphics uniforms against expected types. A `ShaderCompiler` caches programs by resolved path. `Shader::reload()` and Lua’s `Shader.reload(path)` validate a temporary replacement, swap the program and reflection data into shared state and invalidate cached uniform locations. A failed reload leaves the current program usable. Built-ins use weak references so unused programs can expire. Materials select graphics programs independently. Dispatch binds a temporary float buffer at index 1, issues the compute groups and waits for readback. Keep dispatch outside hot loops when possible.

The built-in 3D path uses a metallic-roughness Cook–Torrance model, GGX, Smith visibility and Schlick Fresnel. It supports base color, tangent-space normals, metallic, roughness, occlusion and emission maps. Shading and point/spot distance falloff operate in linear space. With HDR and bloom disabled, Reinhard tone mapping and sRGB encoding finish each lit draw. Ambient light is an approximation. The built-in 2D shader stays unlit. Update uniform validation, binding code, Lua definitions and both API guides when adding material fields.

[renderer.cpp](Inlay/Renderer/source/renderer.cpp) packs a scene once per buffered presentation. Immediate draws recheck mutable light values. Each scene caches its previous records and storage buffer. An unchanged byte sequence skips the upload. Keep `LightRecord` aligned with the std430 `SceneLights` layout in the [shader contract](Documentation/cpp.md#shader-contract). The adapter checks the SiSL field names, types, order and stride, then uses the reflected block identifier to bind the scene on both new links and cache hits. OpenGL uses an SSBO at binding 0. DX11 binds a structured buffer to the reflected shader resource slot. Both store 144 bytes per light. `sceneLightCount` controls iteration, including empty and fallback draws. The hardware block size limits scene capacity. GLSL 330 assets using the original uniform arrays receive their bounded subset.

Shadow metadata travels in the same records. The separate `shadowLayerBudget` defaults to 96 faces and is capped by the device limit. The renderer considers lights in descending `shadowPriority`, using registration order for ties. Lights that cannot fit remain active without shadows. Views return to light ID order before matching the light records. Zero-intensity lights keep their indices and skip shadow allocation and built-in lighting work. The shadow receiver flag is per draw so switching materials does not change the rest of the scene.

`Texture::load2D` decodes RGBA pixels, reverses rows to match bottom-left UVs, uploads level zero and generates the mip chain. Cubemaps preserve native face orientation. Decoded memory is released after upload. Materials own sampling choices and image references. Each texture binding selects wrap modes, minification and magnification filters, and a mipmap filter. The shader transforms UVs by the mesh's offset and scale to select a region of a shared image. Renderers own the UV region, so two objects can use different parts of one image.

Textures share storage through a weak cache keyed by the resolved asset path or six ordered face paths. `GPUResourceManager` tracks the RGBA8 payload of all resident file-backed textures, including mip levels. It checks the byte budget before upload. Manual unloading releases the image and samplers while keeping the paths and metadata. The next request rebuilds the shared allocation. Explicit `trimTo` calls use least-recently-used order. Shadow masks track unload revisions so a reloaded cutout can change cached depth. [C++ API](Documentation/cpp.md#gpu-texture-residency) · [Lua API](Documentation/lua.md#gpu-texture-residency)

Sampler objects are keyed by wrap and filter settings so the same image can use different settings on multiple units in one draw. Scoped bindings restore the previous textures and samplers.

With `alphaCutoff` at zero, translucent base textures or opacity below one enable straight-alpha blending and temporarily suspend depth writes. With a positive cutoff, the built-in surface and shadow shaders discard pixels below the combined alpha threshold and retain opaque depth for the rest. The shadow cache compares cutoff, opacity, UV region, images and sampling state for cutouts.

### Asset resolution and graphics settings

The native asset resolver normalizes path separators and resolves paths beneath the configured root. It rejects absolute paths and paths that escape the root. Shader and image loading share that policy. The Lua host sets the root to the project's `assets/` directory at startup. [Asset resolver](Inlay/Renderer/source/assets.cpp)

The `Core` interface owns the persistent culling, winding, depth and rasterization settings. The window applies the target viewport in framebuffer pixels. Shadow passes temporarily override state and restore it on exit. Swapping render targets keeps the same context resources and graphics settings. [Graphics settings](Inlay/Renderer/source/core.cpp) · [Window implementation](Inlay/Engine/source/window.cpp)

## How packaging works

The Lua packager validates the selected project and the checksums of the launcher and its dependencies. It walks source and asset paths, checks for output path collisions, and builds into a staging directory. Release builds compile each script with the bundled Lua compiler and check the resulting bytecode header. Debug builds use the compiler to check syntax and keep Lua source. It copies assets and the checked native runtime, validates the staged output, then publishes the game directory and optional ZIP. The Hub includes the Lua packager in every new Lua project.

## Diagnosing a change

| Symptom | First check |
| --- | --- |
| Old scene or no F/C hints in the title | Check the last successful build's printed path and the executable selected in VS Code. |
| The image is missing or tinted | Use the built-in 2D material, white base color and a full UV region. Check that a later material assignment did not clear the image. Custom shaders must sample it explicitly. |
| Shapes disappear after a transform | Disable culling temporarily, then inspect winding, mirrored scale and camera direction. Check the projection's near and far planes. |
| Transparent surfaces hide one another incorrectly | Check immediate draw order and depth settings. Split intersecting surfaces if their centers give the wrong order. |
| An error appears only briefly | Launch from PowerShell to retain the filename, shader stage or driver log printed by `main`. |

In the physics scene, repeat the F/C sequence, resize the window, switch materials and inspect the moving cube. This checks the same texture through both built-in shaders and exercises state changes between adjacent draws.
