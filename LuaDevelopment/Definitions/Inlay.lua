---@meta

-- Editor declarations for the Inlay launcher. The game never loads this file.
---@alias InlayVector2 number[] Two numbers in X, Y order.
---@alias InlayVector3 number[] Three numbers in X, Y, Z or RGB order.
---@alias InlayQuaternion number[] Four numbers in W, X, Y, Z order.
---@alias InlayMeshId integer
---@alias InlayLightId integer
---@alias InlayWindowId integer
---@alias InlayKey
---| "A"
---| "B"
---| "C"
---| "D"
---| "E"
---| "F"
---| "G"
---| "H"
---| "I"
---| "J"
---| "K"
---| "L"
---| "M"
---| "N"
---| "O"
---| "P"
---| "Q"
---| "R"
---| "S"
---| "T"
---| "U"
---| "V"
---| "W"
---| "X"
---| "Y"
---| "Z"
---| "Digit0"
---| "Digit1"
---| "Digit2"
---| "Digit3"
---| "Digit4"
---| "Digit5"
---| "Digit6"
---| "Digit7"
---| "Digit8"
---| "Digit9"
---| "Escape"
---| "Enter"
---| "Tab"
---| "Space"
---| "Backspace"
---| "Delete"
---| "Insert"
---| "Home"
---| "End"
---| "PageUp"
---| "PageDown"
---| "Left"
---| "Right"
---| "Up"
---| "Down"
---| "LeftShift"
---| "RightShift"
---| "LeftControl"
---| "RightControl"
---| "LeftAlt"
---| "RightAlt"
---| "LeftSuper"
---| "RightSuper"
---| "CapsLock"
---| "NumLock"
---| "ScrollLock"
---| "F1"
---| "F2"
---| "F3"
---| "F4"
---| "F5"
---| "F6"
---| "F7"
---| "F8"
---| "F9"
---| "F10"
---| "F11"
---| "F12"
---| "Minus"
---| "Equals"
---| "LeftBracket"
---| "RightBracket"
---| "Backslash"
---| "Semicolon"
---| "Apostrophe"
---| "Grave"
---| "Comma"
---| "Period"
---| "Slash"
---| "PrintScreen"
---| "Pause"
---| "Keypad0"
---| "Keypad1"
---| "Keypad2"
---| "Keypad3"
---| "Keypad4"
---| "Keypad5"
---| "Keypad6"
---| "Keypad7"
---| "Keypad8"
---| "Keypad9"
---| "KeypadEnter"
---| "KeypadPlus"
---| "KeypadMinus"
---| "KeypadMultiply"
---| "KeypadDivide"
---| "KeypadDecimal"
---| "MouseLeft"
---| "MouseMiddle"
---| "MouseRight"
---| "MouseBack"
---| "MouseForward"

---@alias InlayEventType
---| "Quit"
---| "WindowClose"
---| "WindowShown"
---| "WindowHidden"
---| "WindowMoved"
---| "WindowResized"
---| "WindowPixelSizeChanged"
---| "WindowMinimized"
---| "WindowMaximized"
---| "WindowRestored"
---| "FocusGained"
---| "FocusLost"
---| "MouseEntered"
---| "MouseLeft"
---| "WindowDestroyed"
---| "KeyDown"
---| "KeyUp"
---| "TextInput"
---| "MouseMoved"
---| "MouseDown"
---| "MouseUp"
---| "MouseWheel"

---@class InlayWindowOptions
---@field title? string
---@field width? integer
---@field height? integer
---@field vsync? boolean
---@field flags? integer Combine WindowFlags values with |.

---@class InlayScript
---@field Start? fun() Called once after window creation.
---@field Update? fun(deltaTime: number) Called once per frame with elapsed seconds.

---@class InlayApplication
---@field window? InlayWindowOptions
---@field scripts InlayScript[] All Start callbacks run in order before the first Update.

---@class InlayTransform
---@field position? InlayVector3 World coordinates. Defaults to the origin.
---@field rotation? InlayVector3 Euler degrees applied X, Y, Z.
---@field quaternion? InlayQuaternion Supply instead of rotation.
---@field scale? InlayVector3 Defaults to {1,1,1}.

---@class InlayCamera : InlayTransform
---@field fov? number Vertical angle in degrees, default 45.
---@field near? number Near clipping plane, default 0.1.
---@field far? number Far clipping plane, default 100.
---@field halfExtent? number Enables orthographic projection with this half-size on the shorter axis.

---@class InlayCubemap
---@field positiveX string
---@field negativeX string
---@field positiveY string
---@field negativeY string
---@field positiveZ string
---@field negativeZ string

---@alias InlayWrap "clamp"|"repeat"|"mirror"
---@alias InlayFilter "linear"|"nearest"
Shader = {}

---Enable disk reads and writes for subsequent shader loads. Defaults to true.
---@param enabled boolean
function Shader.setCacheEnabled(enabled) end

---@return boolean
function Shader.cacheEnabled() end

---Load if necessary and report whether the last link came from disk.
---@param path string
---@return boolean
function Shader.loadedFromCache(path) end

---Load a .inlay asset or a .vert.sisl and .frag.sisl pair by stem.sisl.
---@param path string
---@return string
function Shader.load(path) end

---Recompile a shared program. Use pcall to recover from errors with the previous program still active.
---@param path string
---@return string
function Shader.reload(path) end

---@param path string
---@return boolean
function Shader.isCompute(path) end

---@param path string
---@return boolean
function Shader.hasGeometry(path) end

---Execute a compute shader and return a synchronized copy of the float array at binding 1.
---@param path string
---@param values number[]
---@param groupsX? integer Defaults to 1.
---@param groupsY? integer Defaults to 1.
---@param groupsZ? integer Defaults to 1.
---@return number[]
function Shader.dispatch(path, values, groupsX, groupsY, groupsZ) end

---@alias InlayTextureSlot "texture"|"cubemap"|"normalMap"|"metallicMap"|"roughnessMap"|"occlusionMap"|"emissiveMap"
---@class InlaySpriteSheet
---@field columns? integer Positive column count, default 1.
---@field rows? integer Positive row count, default 1.
---@field padding? integer Outer margin on each edge in pixels.
---@field spacing? integer Gap between cells in pixels.
---@field paddingX? integer Override horizontal padding.
---@field paddingY? integer Override vertical padding.
---@field spacingX? integer Override horizontal spacing.
---@field spacingY? integer Override vertical spacing.
---@field fps? number Frames per second, default 0 (paused).
---@field frame? integer Initial frame, starting at 1 in the top-left corner.

---@class InlayMaterial : InlaySampling
---@field metallic? number Metallic fraction, 0 to 1. Defaults to 0.
---@field roughness? number Perceptual roughness, 0 to 1. Defaults to 0.5.
---@field ambientOcclusion? number Ambient visibility, 0 to 1. Defaults to 1.
---@field normalScale? number Nonnegative normal XY multiplier. Defaults to 1.
---@field emissiveColor? InlayVector3 Linear emission RGB. Defaults to black.
---@field emissiveStrength? number Nonnegative emission multiplier. Defaults to 1.
---@field normalMap? string Tangent-space +Y image.
---@field metallicMap? string Red channel multiplies metallic.
---@field roughnessMap? string Red channel multiplies roughness.
---@field occlusionMap? string Red channel multiplies ambientOcclusion.
---@field emissiveMap? string sRGB image multiplies emissiveColor.
---@field color? InlayVector3 Base RGB color.
---@field ambient? InlayVector3
---@field diffuse? InlayVector3
---@field specular? InlayVector3 Legacy custom shaders.
---@field shininess? number Legacy custom shaders. At least 1.
---@field opacity? number From 0 to 1.
---@field alphaCutoff? number Zero blends normally. Values up to 1 discard lower alpha in color and shadow passes.
---@field castShadows? boolean Allow an opaque or cutout 3D mesh to cast shadows. Defaults to true.
---@field receiveShadows? boolean Apply scene shadows to a 3D mesh. Defaults to true.
---@field shader? string Shader path relative to assets/.
---@field texture? string 2D image path relative to assets/.
---@field spriteSheet? InlaySpriteSheet|false Configure the texture grid or clear it with false.
---@field cubemap? InlayCubemap|false Six square images under assets/. False clears this slot.

---@class InlaySampling
---@field wrap? InlayWrap Default for all axes.
---@field wrapU? InlayWrap
---@field wrapV? InlayWrap
---@field wrapW? InlayWrap
---@field minFilter? InlayFilter
---@field magFilter? InlayFilter
---@field mipmap? "linear"|"nearest"|"disabled"

---@class InlayMeshOptions : InlayTransform, InlayMaterial
---@field frustumCulling? boolean Allow frustum and optional Hi-Z tests. Defaults to true.
---@field width? number Rectangle width.
---@field height? number Rectangle height.
---@field side? number Cube or triangle side.
---@field sides? integer Prism sides, 3 to 4096.
---@field radius? number Prism radius.
---@field depth? number Prism depth.
---@field repeatU? number Horizontal UV scale.
---@field repeatV? number Vertical UV scale.
---@field path? string Asset-relative static OBJ path for kind "model".
---@field points? InlayVector3[] Custom mesh vertices.
---@field indices? integer[] One-based triangle indices.
---@field normals? InlayVector3[] One per vertex.
---@field texCoords? InlayVector2[] One per vertex.
---@field renderType? "2D"|"3D" Custom mesh shading, default 3D.

---@class InlayLightChanges : InlayTransform
---@field type? "directional"|"point"|"spot"
---@field color? InlayVector3
---@field intensity? number
---@field range? number Positive distance for point and spot lights.
---@field inner? number Inner cone half-angle in degrees.
---@field outer? number Outer cone half-angle in degrees.
---@field castShadows? boolean Allow shadow casters to block this light. Defaults to true.
---@field receiveShadows? boolean Apply occlusion to this light on receiving surfaces. Defaults to true.
---@field shadowStrength? number Amount of direct light removed, 0 to 1. Defaults to 1.
---@field shadowBias? number Normalized depth offset, 0 to 1. Defaults to 0.00005.
---@field shadowPriority? integer Higher values get shadow faces first. Ties keep registration order. Defaults to 0.
---@field shadowFilterRadius? integer Filter radius in texels, 0 to 2. Defaults to 1.

---@class InlayLight : InlayLightChanges
---@field type "directional"|"point"|"spot"

---@class InlayFallbackLighting
---@field direction? InlayVector3 World-space direction in which the light travels.
---@field color? InlayVector3
---@field ambient? InlayVector3

---Manage mesh buffers and shared texture images across all windows.
GPUResourceManager = {}

---Set a hard texture limit in bytes. Zero disables the limit. Trim before reducing below usage.
---@param bytes integer
function GPUResourceManager.setBudget(bytes) end

---@return integer bytes Zero for unlimited.
function GPUResourceManager.budget() end

---@return integer bytes Resident RGBA8 payload including all mip levels and cube faces.
function GPUResourceManager.usage() end

---@return integer images Unique resident texture count.
function GPUResourceManager.residentCount() end

---Manually unload the least recently used images down to this byte count.
---@param bytes integer
---@return integer bytesReleased
function GPUResourceManager.trimTo(bytes) end

---Set the vertex and index byte limit. Zero means unlimited.
---@param bytes integer
function GPUResourceManager.setGeometryBudget(bytes) end

---@return integer bytes
function GPUResourceManager.geometryBudget() end

---@return integer bytes Resident vertices and indices.
function GPUResourceManager.geometryUsage() end

---@return integer meshes
function GPUResourceManager.geometryCount() end

---Explicitly unload least recently used geometry down to a byte target.
---@param bytes integer
---@return integer bytesReleased
function GPUResourceManager.trimGeometryTo(bytes) end

---Upload the assigned image or mesh now. Empty slots and failed uploads raise errors.
---@param id integer|"skybox" Renderer or entity ID, or the global skybox.
---@param slot? InlayTextureSlot|"geometry" Defaults to texture. Geometry requires a mesh or object ID.
function GPUResourceManager.load(id, slot) end

---Release an image or mesh until the next load or draw.
---@param id integer|"skybox" Renderer or entity ID, or the global skybox.
---@param slot? InlayTextureSlot|"geometry" Defaults to texture. Geometry requires a mesh or object ID.
---@return boolean released
function GPUResourceManager.unload(id, slot) end

---Inspect residency without requesting an upload.
---@param id integer|"skybox" Renderer or entity ID, or the global skybox.
---@param slot? InlayTextureSlot|"geometry" Defaults to texture. Geometry requires a mesh or object ID.
---@return boolean resident
function GPUResourceManager.isResident(id, slot) end

---Read the last uploaded size, even when unloaded.
---@param id integer|"skybox" Renderer or entity ID, or the global skybox.
---@param slot? InlayTextureSlot|"geometry" Defaults to texture. Geometry requires a mesh or object ID.
---@return integer bytes
function GPUResourceManager.sizeBytes(id, slot) end

Renderer = {}

---Upload a mesh in Start or Update. Keep the returned ID for later draws.
---@param kind "cube"|"prism"|"triangle"|"rectangle"|"mesh"|"model"
---@param options? InlayMeshOptions
---@return InlayMeshId
function Renderer.create(kind, options) end

---Draw once this frame. Omitted transform and color persist.
---@param id InlayMeshId
---@param transform? InlayTransform
---@param color? InlayVector3
function Renderer.draw(id, transform, color) end

---Draw this mesh automatically whenever a drawable window presents. Returns false for a duplicate.
---@param id InlayMeshId
---@return boolean
function Renderer.RegisterRenderable(id) end

---Stop drawing the mesh automatically. Returns true if it was registered.
---@param id InlayMeshId
---@return boolean
function Renderer.RemoveRenderable(id) end

---Remove all registrations without destroying the meshes.
function Renderer.PurgeDrawBuffer() end

---Replace the mesh's transform without drawing it.
---@param id InlayMeshId
---@param transform InlayTransform
function Renderer.setTransform(id, transform) end

---Release an owned mesh. Returns false if the ID no longer exists.
---@param id InlayMeshId
---@return boolean
function Renderer.destroy(id) end

---Replace the material. Pass {} to restore built-in defaults.
---@param id InlayMeshId
---@param options InlayMaterial
function Renderer.material(id, options) end

---Change only RGB base color and keep all other material fields.
---@param id InlayMeshId
---@param color InlayVector3
function Renderer.setColor(id, color) end

---Change only supplied fields. Empty shader or texture paths reset those slots. Use false to clear a cubemap.
---@param id InlayMeshId
---@param changes InlayMaterial
function Renderer.updateMaterial(id, changes) end

---Change only supplied position, rotation or scale.
---@param id InlayMeshId
---@param changes InlayTransform
function Renderer.updateTransform(id, changes) end

---Change sampling for one slot without reloading its image.
---@param id InlayMeshId
---@param slot InlayTextureSlot
---@param changes InlaySampling
function Renderer.setSampling(id, slot, changes) end

---Change only supplied fields on an existing scene light.
---@param id InlayLightId
---@param changes InlayLightChanges
function Renderer.editLight(id, changes) end

---In Update, prepare shadows for all enabled lights before immediate draws. Registered meshes do this automatically.
---@param casters InlayMeshId[]
function Renderer.prepareShadows(casters) end

---@class InlayDirectionalShadowOptions
---@field minimum InlayVector3 Minimum world-space corner covering casters and receivers.
---@field maximum InlayVector3 Maximum world-space corner covering casters and receivers.
---@field resolution? integer Square depth map side in pixels. Defaults to 1024.

---In Update, prepare one directional light's shadows after updating caster transforms and before drawing receivers.
---@param light InlayLightId
---@param options InlayDirectionalShadowOptions
---@param casters InlayMeshId[]
function Renderer.prepareDirectionalShadow(light, options, casters) end

---@class InlayShadowBounds
---@field layerBudget? integer Maximum shadow faces. Defaults to 96. Zero disables shadows.
---@field minimum? InlayVector3 Minimum world-space corner. Defaults to {-10,-5,-10}.
---@field maximum? InlayVector3 Maximum world-space corner. Defaults to {10,10,10}.
---@field resolution? integer Square map size. Defaults to 1024.

---Change the automatic DrawBuffer shadow settings. Omitted fields retain their current values.
---@param options InlayShadowBounds
function Renderer.setShadowBounds(options) end

---Change per-mesh fallback lighting.
---@param id InlayMeshId
---@param changes InlayFallbackLighting
function Renderer.setLighting(id, changes) end

---Read the current one-based frame on a standalone mesh or entity.
---@param id InlayMeshId
---@return integer
function Renderer.spriteFrame(id) end

---Select a frame and restart its interval.
---@param id InlayMeshId
---@param frame integer
function Renderer.setSpriteFrame(id, frame) end

---Advance by one frame with wraparound.
---@param id InlayMeshId
function Renderer.stepSprite(id) end

---Rewind by one frame with wraparound.
---@param id InlayMeshId
function Renderer.backstepSprite(id) end

---Set automatic playback speed. Zero pauses.
---@param id InlayMeshId
---@param fps number
function Renderer.setSpriteFrameRate(id, fps) end

---Set normalized bottom-left UV offset and size without reloading the texture.
---@param id InlayMeshId
---@param offset InlayVector2
---@param scale InlayVector2
function Renderer.uvRegion(id, offset, scale) end

---Return width, height and mip level count, or nil for an empty slot.
---@param id InlayMeshId
---@param slot? InlayTextureSlot
---@return integer? width, integer? height, integer? levels
function Renderer.textureSize(id, slot) end

---Activate the camera for immediate draws and this window's buffered draws this update.
---Set it per view each update. Windows without an override use the shared camera.
---@param options InlayCamera
function Renderer.camera(options) end

---Rotate a 3D vector by Euler degrees.
---@param vector InlayVector3
---@param angles InlayVector3
---@return InlayVector3
function Renderer.rotate(vector, angles) end

---@class InlaySkybox
---@field cubemap? InlayCubemap Required on first use.
---@field tint? InlayVector3 Nonnegative RGB multiplier.
---@field intensity? number Nonnegative brightness, default 1.
---@field yaw? number Rotation about world Y in degrees.
---@field enabled? boolean Hide without releasing the image.

---Update the shared perspective background before drawing. False clears it.
---@param settings InlaySkybox|false
function Renderer.setSkybox(settings) end

---Set the next clear color.
---@param rgb InlayVector3
function Renderer.background(rgb) end

---Disable camera culling for shaders that displace geometry beyond its bounds.
---@param id integer Renderer or entity ID.
---@param enabled boolean
function Renderer.setFrustumCulling(id, enabled) end

---Toggle backface culling for all meshes, including one-sided panels.
---@param enabled boolean
function Renderer.culling(enabled) end

---Set scene ambient light.
---@param rgb InlayVector3
function Renderer.ambient(rgb) end

---Add a scene light. The GPU storage limit applies when drawing.
---@param options InlayLight
---@return InlayLightId
function Renderer.addLight(options) end

---Replace a light while keeping its ID.
---@param id InlayLightId
---@param options InlayLight
function Renderer.updateLight(id, options) end

---Remove a scene light. Returns false for an unknown ID.
---@param id InlayLightId
---@return boolean
function Renderer.removeLight(id) end

---@class InlayGraphics
---@field backfaceCulling? boolean
---@field depthTest? boolean
---@field depthWrite? boolean
---@field frontFace? "ccw"|"cw"
---@field depthComparison? "less"|"lessEqual"
---@field rasterMode? "fill"|"wireframe"

Core = {}

---@class InlayHDR
---@field enabled? boolean Use scene-linear rendering and the requested exposure.
---@field exposure? number Positive linear multiplier, default 1.

---@class InlayBloom
---@field enabled? boolean Enable highlight glow.
---@field threshold? number Nonnegative scene luminance cutoff, default 1.
---@field intensity? number Nonnegative additive strength, default 0.15.
---@field radius? number Blur spacing in (0, 4], default 1.

---Update only supplied fields for subsequent frames.
---@param settings InlayHDR
function Core.setHDR(settings) end

---@return InlayHDR
function Core.hdr() end

---Update only supplied fields for subsequent frames.
---@param settings InlayBloom
function Core.setBloom(settings) end

---@return InlayBloom
function Core.bloom() end

---Request supported scene samples at the next frame start. Zero disables MSAA.
---@param samples 0|2|4|8
function Core.setMSAA(samples) end

---@return integer
function Core.msaa() end

---Enable Hi-Z from the next frame. Draw immediate opaque occluders first.
---@param enabled boolean
function Core.setOcclusionCulling(enabled) end

---Requested Hi-Z setting. Off by default.
---@return boolean
function Core.occlusionCulling() end

---Adjust resolved RGB at the next frame start. Positive, 1 is neutral.
---@param gamma number
function Core.setGamma(gamma) end

---@return number
function Core.gamma() end

---Read a snapshot of shared graphics settings.
---@return InlayGraphics
function Core.graphicsSettings() end

---Change only the supplied fields. Depth and winding affect all windows.
---@param settings InlayGraphics
function Core.setGraphicsSettings(settings) end

---Restore the engine's initial graphics state.
function Core.resetGraphicsSettings() end

---@alias InlayBodyId integer
---@class InlayBody : InlayTransform
---@field angularVelocity? InlayVector3 World radians per second.
---@field friction? number Nonnegative surface coefficient, default 0.5.
---@field lockRotationX? boolean Block spin about world X at registration.
---@field lockRotationY? boolean Block spin about world Y at registration.
---@field lockRotationZ? boolean Block spin about world Z at registration.
---@field gravityFactor? number Simulation gravity multiplier. Defaults to 1.
---@field shape "sphere"|"aabb"|"obb"|"capsule"
---@field mass? number Zero makes a body static.
---@field restitution? number From 0 to 1.
---@field velocity? InlayVector3 World units per second.
---@field center? InlayVector3 Local sphere or OBB center.
---@field start? InlayVector3 First local capsule cap center.
---@field finish? InlayVector3 Second local capsule cap center.
---@field radius? number Sphere or capsule radius.
---@field min? InlayVector3 Local AABB minimum.
---@field max? InlayVector3 Local AABB maximum.
---@field halfExtents? InlayVector3 Local OBB half-extents.

---@class InlayContact
---@field normal InlayVector3 Separation direction for the first body.
---@field penetrationDepth number

---@class InlayResponse
---@field positionCorrection InlayVector3
---@field velocityChange InlayVector3

---@class InlayCollision : InlayContact
---@field first InlayResponse
---@field second InlayResponse

---@alias InlayEntityId integer
Entity = {}

---Create an entity with a transform and optional components. Body pose fields take precedence.
---@param kind? "cube"|"prism"|"triangle"|"rectangle"|"mesh"|"model"
---@param mesh? InlayMeshOptions
---@param body? InlayBody
---@return InlayEntityId
function Entity.create(kind, mesh, body) end

---Unregister and release both components. Returns false for a stale ID.
---@param id InlayEntityId
---@return boolean
function Entity.destroy(id) end

---Test whether this ID still belongs to a live entity.
---@param id InlayEntityId
---@return boolean
function Entity.alive(id) end

---Snapshot entities with every requested component in creation order.
---@param ... "transform"|"mesh"|"rigidBody"
---@return InlayEntityId[]
function Entity.query(...) end

---Attach or replace a visible mesh at the current entity pose.
---@param id InlayEntityId
---@param kind "cube"|"prism"|"triangle"|"rectangle"|"mesh"|"model"
---@param options? InlayMeshOptions
function Entity.setMesh(id, kind, options) end

---Release the mesh and keep the transform and optional body.
---@param id InlayEntityId
---@return boolean removed
function Entity.removeMesh(id) end

---Borrow the attached mesh for Renderer calls. Returns nil if absent.
---@param id InlayEntityId
---@return InlayMeshId?
function Entity.mesh(id) end

---Borrow the live simulation ID for Physics calls until removal.
---@param id InlayEntityId
---@return InlayBodyId?
function Entity.bodyId(id) end

---Show or hide the mesh while simulation continues.
---@param id InlayEntityId
---@param visible boolean
function Entity.setVisible(id, visible) end

---Read a snapshot with position, quaternion and scale.
---@param id InlayEntityId
---@return InlayTransform
function Entity.getTransform(id) end

---Change selected transform fields on both components.
---@param id InlayEntityId
---@param changes InlayTransform
function Entity.setTransform(id, changes) end

---Attach or replace a rigid body at the current entity pose.
---@param id InlayEntityId
---@param body InlayBody
---@return InlayBodyId
function Entity.setBody(id, body) end

---Detach the body and preserve the last transform.
---@param id InlayEntityId
---@return boolean removed
function Entity.removeBody(id) end

---Change the mesh tint.
---@param id InlayEntityId
---@param color InlayVector3
function Entity.setColor(id, color) end

---Patch selected surface properties.
---@param id InlayEntityId
---@param changes InlayMaterial
function Entity.updateMaterial(id, changes) end

---Read a snapshot of the body's current motion.
---@param id InlayEntityId
---@return InlayVector3 position
---@return InlayVector3 velocity
---@return InlayQuaternion quaternion
---@return InlayVector3 angularVelocity
function Entity.bodyMotion(id) end

---Set linear velocity in scene units per second.
---@param id InlayEntityId
---@param velocity InlayVector3
function Entity.setVelocity(id, velocity) end

---Set world spin in radians per second.
---@param id InlayEntityId
---@param spin InlayVector3
function Entity.setAngularVelocity(id, spin) end

---Change contact friction.
---@param id InlayEntityId
---@param friction number
function Entity.setFriction(id, friction) end

---Teleport, restore initial orientation and clear spin.
---@param id InlayEntityId
---@param position InlayVector3
---@param velocity? InlayVector3
function Entity.resetBody(id, position, velocity) end

---Check solver contact between two entities during the last substep.
---@param first InlayEntityId
---@param second InlayEntityId
---@return boolean
function Entity.hadContact(first, second) end

Physics = {}

---Replace a simulated body with a full description, preserving its ID and any entity link.
---@param id InlayBodyId
---@param body InlayBody
function Physics.replaceBody(id, body) end

---Remove every body from this scene and detach entities at their last poses.
function Physics.clear() end

---Copy a positive-volume body into the scene world.
---@param body InlayBody
---@return InlayBodyId
function Physics.addBody(body) end

---Release a body. Returns false for an unknown ID.
---@param id InlayBodyId
---@return boolean
function Physics.removeBody(id) end

---Read a snapshot of world position and linear velocity.
---@param id InlayBodyId
---@return InlayVector3 position
---@return InlayVector3 velocity
---@return InlayQuaternion quaternion
---@return InlayVector3 angularVelocity
function Physics.bodyMotion(id) end

---Set a dynamic body's velocity in scene units per second.
---@param id InlayBodyId
---@param velocity InlayVector3
function Physics.setVelocity(id, velocity) end

---Set world spin in radians per second. Locked axes discard their components.
---@param id InlayBodyId
---@param angularVelocity InlayVector3
function Physics.setAngularVelocity(id, angularVelocity) end

---Change a static or dynamic surface's nonnegative friction.
---@param id InlayBodyId
---@param friction number
function Physics.setFriction(id, friction) end

---Teleport, restore initial orientation and clear spin. Omit velocity to reset to rest.
---@param id InlayBodyId
---@param position InlayVector3
---@param velocity? InlayVector3
function Physics.resetBody(id, position, velocity) end

---Simulate all bodies for 0 to 1 second, using substeps of at most 1/120 second.
---@param seconds number
function Physics.step(seconds) end

---Check for solver contact in the last simulation substep.
---@param first InlayBodyId
---@param second InlayBodyId
---@return boolean
function Physics.hadContact(first, second) end

---Test for overlap or touching without changing either body.
---@param a InlayBody
---@param b InlayBody
---@return boolean
function Physics.overlaps(a, b) end

---Return contact geometry for overlapping bodies, including static bodies.
---@param a InlayBody
---@param b InlayBody
---@return InlayContact?
function Physics.contact(a, b) end

---Compute both responses. Apply the returned changes once in your script.
---@param a InlayBody
---@param b InlayBody
---@return InlayCollision?
function Physics.testCollision(a, b) end

Input = {}

---True on the frame a key or mouse button goes down in the selected window.
---@param key InlayKey
---@return boolean
function Input.GetDown(key) end

---True on the release frame.
---@param key InlayKey
---@return boolean
function Input.GetUp(key) end

---True while held.
---@param key InlayKey
---@return boolean
function Input.GetPressed(key) end

---Relative mouse movement accumulated this frame.
---@return number dx, number dy
function Input.GetMouseDelta() end

---Signed wheel direction this frame.
---@return -1|0|1
function Input.GetMouseScroll() end

---Capture relative mouse motion or release the cursor.
---@param enabled boolean
function Input.capture(enabled) end

---Close the selected window. Closing the main window ends the game.
function Input.close() end

---@class InlayEvent
---@field type InlayEventType
---@field windowId integer Zero for application-wide events.
---@field timestampNanoseconds integer
---@field key InlayKey|"Unknown"
---@field isRepeat boolean
---@field data1 integer Window X, width or mouse click count.
---@field data2 integer Window Y or height.
---@field x number
---@field y number
---@field deltaX number
---@field deltaY number
---@field text string UTF-8 text for TextInput events.

EventBus = {}

---Copy this frame's events in arrival order. The launcher polls once automatically.
---@param eventType? InlayEventType
---@return InlayEvent[]
function EventBus.RetrieveResults(eventType) end

---Copy the most recent matching event from this frame, if present.
---@param eventType? InlayEventType
---@return InlayEvent?
function EventBus.RetrieveLatest(eventType) end

---Check whether a matching event occurred this frame.
---@param eventType InlayEventType
---@return boolean
function EventBus.HasEvents(eventType) end

---Combine these integer flags with Lua's bitwise OR operator.
WindowFlags = {
    None = 0,
    Resizable = 1,
    Borderless = 2,
    Hidden = 4,
    Fullscreen = 8,
    AlwaysOnTop = 16
}

Window = {}

---Get the primary window created from Main.lua.
---@return InlayWindowId
function Window.main() end

---Get the currently selected window ID.
---@return InlayWindowId
function Window.id() end

---Create a secondary window. Select its ID to draw into it.
---@param options InlayWindowOptions
---@return InlayWindowId
function Window.create(options) end

---Select the target for drawing, camera dimensions and input. Each frame starts on the primary.
---@param id InlayWindowId
function Window.select(id) end

---Test the supplied or currently selected window.
---@param id? InlayWindowId
---@return boolean
function Window.isOpen(id) end

---Close the selected window. Closing the primary ends the game.
function Window.close() end

---Read the selected window's framebuffer dimensions in pixels.
---@return integer width, integer height
function Window.pixelSize() end

---Read the current WindowFlags mask.
---@return integer
function Window.flags() end

---Replace the selected window's flags.
---@param mask integer
function Window.editFlags(mask) end

---Request vertical synchronization. Returns false if the driver declines.
---@param enabled boolean
---@return boolean
function Window.setVSync(enabled) end

---Enable or disable TextInput events for the selected window.
---@param enabled boolean
function Window.setTextInput(enabled) end

Engine = {}

---Read the current frame interval in seconds, matching Update's argument.
---@return number
function Engine.GetDeltaTime() end

---Read the frame interval rounded to single precision.
---@return number
function Engine.GetDeltaTimeF() end

Math = {}

---Add two vectors with the same dimension.
---@param a InlayVector2|InlayVector3
---@param b InlayVector2|InlayVector3
---@return InlayVector2|InlayVector3
function Math.add(a, b) end

---Scale a vector without modifying it.
---@param vector InlayVector2|InlayVector3
---@param factor number
---@return InlayVector2|InlayVector3
function Math.multiply(vector, factor) end

---Dot product of two vectors with the same dimension.
---@param a InlayVector2|InlayVector3
---@param b InlayVector2|InlayVector3
---@return number
function Math.dot(a, b) end

---Right-handed cross product.
---@param a InlayVector3
---@param b InlayVector3
---@return InlayVector3
function Math.cross(a, b) end

---Euclidean length.
---@param vector InlayVector2|InlayVector3
---@return number
function Math.length(vector) end

---Return a unit vector or quaternion. A zero input raises an error.
---@param value InlayVector2|InlayVector3|InlayQuaternion
---@return InlayVector2|InlayVector3|InlayQuaternion
function Math.normalize(value) end

---Combine quaternion rotations, applying the right rotation first.
---@param left InlayQuaternion
---@param right InlayQuaternion
---@return InlayQuaternion
function Math.compose(left, right) end

---Rotate an XY vector by degrees or a 3D vector by a quaternion.
---@overload fun(vector: InlayVector2, degrees: number): InlayVector2
---@param vector InlayVector3
---@param rotation InlayQuaternion
---@return InlayVector3
function Math.rotate(vector, rotation) end

---Convert XYZ Euler degrees to a WXYZ quaternion.
---@param degrees InlayVector3
---@return InlayQuaternion
function Math.fromEulerDegrees(degrees) end

---Return equivalent XYZ Euler angles in degrees.
---@param rotation InlayQuaternion
---@return InlayVector3
function Math.toEulerDegrees(rotation) end

---Convert degrees to radians.
---@param degrees number
---@return number
function Math.radians(degrees) end

---Convert radians to degrees.
---@param radians number
---@return number
function Math.degrees(radians) end

---Sine of an angle in radians.
---@param radians number
---@return number
function Math.sin(radians) end

---Cosine of an angle in radians.
---@param radians number
---@return number
function Math.cos(radians) end

---Single-precision square root.
---@param value number
---@return number
function Math.sqrt(value) end
