"""Check the editor declarations against the precompiled Lua host on Windows."""

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
import unittest


ROOT = Path(__file__).resolve().parents[1]
LUA = ROOT / "Runtime/Launcher.exe"


@unittest.skipUnless(os.name == "nt", "The Inlay runtime targets Windows x64")
class InlaySDK(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory(prefix="Inlay SDK ")
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.project = self.root / "Test Scene"
        (self.project / "assets").mkdir(parents=True)

    def run_command(self, *args):
        result = subprocess.run(args, cwd=self.root, text=True, capture_output=True, timeout=18)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def test_definitions_match_the_runtime(self):
        for path in [ROOT / ".luarc.json", *(ROOT / ".vscode").glob("*.json")]:
            json.loads(path.read_text(encoding="utf-8"))
        library = ROOT / "Definitions/Inlay.lua"
        self.run_command(ROOT / "Runtime/luac.exe", "-p", library)
        definitions = library.read_text(encoding="utf-8")
        expected = re.findall(r"^function (\w+\.\w+)\(", definitions, re.MULTILINE)
        self.assertEqual(len(set(expected)), len(expected))
        tables = sorted({name.split(".")[0] for name in expected})
        self.assertEqual(tables, ["Core", "Engine", "EventBus", "GPUResourceManager", "GameObject", "Input", "Math", "Physics", "Renderer", "Shader", "Window"])
        script = """
            for _, name in ipairs(%s) do
                for method, fn in pairs(_G[name]) do
                    assert(type(fn) == "function")
                    print(name .. "." .. method)
                end
            end
            return {window={flags=WindowFlags.Hidden},scripts={{Start=Input.close}}}
        """ % ("{" + ",".join(map(json.dumps, tables)) + "}")
        (self.project / "Main.lua").write_text(script, encoding="utf-8")
        self.assertCountEqual(expected, self.run_command(LUA, self.project).splitlines())

    def test_sisl_runtime_cache(self):
        assets = self.project / "assets"
        cache = self.project / ".shader-cache"
        (assets / "tile.vert.sisl").write_text("""vertex main {
            in vec3 position;
            in vec2 texCoord;
            uniform mat4 model;
            uniform mat4 viewProjection;
            out vec2 uv;
            out vec4 clipPosition;
            uv = texCoord;
            clipPosition = viewProjection * model * vec4(position, 1);
        }""")
        fragment = assets / "tile.frag.sisl"
        source = """fragment main {
            in vec2 uv;
            uniform texture2D albedo;
            uniform sampler surface;
            uniform vec3 baseColor;
            out vec4 color;
            fn vec4 shade(vec4 value, vec3 tint) {
                if (value.a < 0.01) { discard; }
                return value * vec4(tint, 1);
            }
            color = shade(sample(albedo, surface, uv), baseColor) * vec4(baseColor, 1);
        }"""
        fragment.write_text(source)
        (assets / "tile.ppm").write_bytes(b"P6\n1 1\n255\n\xff\x80\x10")
        main = self.project / "Main.lua"
        script = """
            local scene = {}
            function scene.Start()
                local file = Shader.load("tile.sisl")
                print(Shader.loadedFromCache(file) and "cache hit" or "cache miss")
                GameObject.create("cube", {shader=file, texture="tile.ppm"})
            end
            local frame = 0
            function scene.Update()
                frame = frame + 1
                if frame == 2 then Window.close() end
            end
            return {window={width=128,height=128},scripts={scene}}
        """
        disabled = "Shader.setCacheEnabled(false)\nassert(not Shader.cacheEnabled())\n"
        main.write_text(disabled + script)
        self.assertIn("cache miss", self.run_command(LUA, self.project))
        self.assertFalse(cache.exists())
        main.write_text(script)
        self.assertIn("cache miss", self.run_command(LUA, self.project))
        if not list(cache.glob("*.sislc")):
            self.skipTest("Driver has no retrievable program binaries")
        self.assertIn("cache hit", self.run_command(LUA, self.project))
        main.write_text(disabled + script)
        self.assertIn("cache miss", self.run_command(LUA, self.project))
        main.write_text(script)
        # Simulate a different driver fingerprint, then damaged payloads.
        for offset in (32, -1):
            for path in cache.glob("*.sislc"):
                data = bytearray(path.read_bytes())
                data[offset] ^= 1
                path.write_bytes(data)
            self.assertIn("cache miss", self.run_command(LUA, self.project))
            self.assertIn("cache hit", self.run_command(LUA, self.project))
        original = {path: path.read_bytes() for path in cache.glob("*.sislc")}
        fragment.write_text(source.replace("baseColor, 1", "baseColor, 0.5"))
        self.assertIn("cache miss", self.run_command(LUA, self.project))
        self.assertEqual(set(original), set(cache.glob("*.sislc")))
        changed = [path for path, data in original.items() if path.read_bytes() != data]
        self.assertEqual(len(changed), 1)
        entry = changed[0]
        binary = entry.read_bytes()
        self.assertIn(b"sislPair0=surfaceTexture\n", binary)
        self.assertIn(b"sislUbaseColor=material.baseColor\n", binary)
        self.assertIn("cache hit", self.run_command(LUA, self.project))

        # An edit that fails validation must preserve the last working entry.
        vertex = assets / "tile.vert.sisl"
        before = vertex.read_text()
        vertex.write_text("vertex broken {")
        failed = subprocess.run([LUA, self.project], cwd=self.root, capture_output=True,
                                text=True, timeout=18)
        self.assertNotEqual(failed.returncode, 0)
        self.assertIn("tile.vert.sisl", failed.stderr)
        self.assertEqual(binary, entry.read_bytes())
        vertex.write_text(before)
        self.assertIn("cache hit", self.run_command(LUA, self.project))

        # Exercise migration and both eviction budgets in this isolated project.
        payload = b"test-format-and-data"
        legacy = cache / ("f" * 32 + ".bin")
        legacy.write_bytes(hashlib.sha256(payload).digest() + bytes(32) + payload)
        unrelated = cache / ("d" * 32 + ".bin")
        unrelated.write_bytes(b"keep")
        expired = cache / ("v2-" + "e" * 32 + ".bin")
        expired.write_bytes(binary)
        old = time.time() - 31 * 86400
        os.utime(expired, (old, old))
        main.write_text(disabled + script)
        self.assertIn("cache miss", self.run_command(LUA, self.project))
        self.assertTrue(expired.exists() and legacy.exists())
        main.write_text(script)
        self.assertIn("cache hit", self.run_command(LUA, self.project))
        self.assertFalse(expired.exists() or legacy.exists())
        self.assertEqual(unrelated.read_bytes(), b"keep")
        for i in range(260):
            stale = cache / f"v2-{i:032x}.bin"
            stale.write_bytes(binary)
            os.utime(stale, (old + 2 * 86400, old + 2 * 86400))
        self.assertIn("cache hit", self.run_command(LUA, self.project))
        self.assertEqual(len(list(cache.glob("v2-*"))), 256)
        for i in range(3):
            large = cache / f"v2-{i:032x}.bin"
            with large.open("wb") as stream:
                stream.write(binary)
                stream.truncate(48 * 1024 * 1024)
            os.utime(large, (old + 86400, old + 86400))
        self.assertIn("cache hit", self.run_command(LUA, self.project))
        self.assertLessEqual(sum(p.stat().st_size for p in cache.glob("v2-*")), 128 * 1024 * 1024)
        self.assertEqual(entry.read_bytes(), binary)
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertFalse((output / cache.name).exists())
        self.assertIn("cache miss", self.run_command(output / "Test Scene.exe"))
        self.assertIn("cache hit", self.run_command(output / "Test Scene.exe"))

    def test_sisl_scene_resources(self):
        assets = self.project / "assets"
        (assets / "face.ppm").write_bytes(b"P6\n1 1\n255\n\x80\x90\xff")
        vertex = """vertex mesh {
            in vec3 position;
            uniform mat4 model;
            uniform mat4 viewProjection;
            out vec4 clipPosition;
            clipPosition = viewProjection * model * vec4(position, 1);
        }"""
        fragment = """fragment surface {
            struct SceneLight {
                vec4 positionType;
                vec4 directionRange;
                vec4 colorIntensity;
                vec4 spotCosines;
                vec4 shadowSettings;
                mat4 shadowMatrix;
            }
            storage readonly SceneLight lights[] binding(0);
            uniform int sceneLightCount;
            uniform bool receiveShadows;
            uniform bool hasCubemap;
            uniform textureCube surfaceCubemap;
            uniform texture2DArray shadowMaps;
            uniform sampler state;
            out vec4 color;
            color = vec4(1);
            if (hasCubemap) { color *= sample(surfaceCubemap, state, vec3(1, 0, 0)); }
            if (sceneLightCount > 0i) {
                color.rgb *= lights[0i].colorIntensity.rgb;
                if (receiveShadows && lights[0i].shadowSettings.x > 0) {
                    color.rgb *= texelFetch(shadowMaps, state, ivec3(0), 0i).r;
                }
            }
        }"""
        variants = {
            "surface": fragment,
            "slot": fragment.replace("binding(0)", "binding(1)"),
            "layout": fragment.replace("vec4 directionRange", "ivec4 directionRange"),
            "image": fragment.replace("textureCube surfaceCubemap", "texture2DArray surfaceCubemap"),
        }
        for name, source in variants.items():
            (assets / f"{name}.vert.sisl").write_text(vertex)
            (assets / f"{name}.frag.sisl").write_text(source)
        (self.project / "Main.lua").write_text("""
            local scene, frame = {}, 0
            function scene.Start()
                for name, diagnostic in pairs({slot="binding(0)", layout="directionRange", image="textureCube"}) do
                    local ok, message = pcall(Shader.load, name .. ".sisl")
                    assert(not ok and message:find(diagnostic, 1, true), tostring(message))
                end
                Renderer.setShadowBounds({resolution=64})
                Renderer.addLight({type="directional"})
                local faces = {}
                for _, name in ipairs({"positiveX","negativeX","positiveY","negativeY","positiveZ","negativeZ"}) do
                    faces[name] = "face.ppm"
                end
                local path = Shader.load("surface.sisl")
                GameObject.create("cube", {shader=path, cubemap=faces, alphaCutoff=0.5})
                GameObject.create("triangle", {cubemap=faces})
                GameObject.create("cube", {position={0,0,-1}})
            end
            function scene.Update()
                frame = frame + 1
                if frame == 2 then
                    Shader.reload("surface.sisl")
                elseif frame == 3 then
                    print("scene bindings passed")
                    Window.close()
                end
            end
            return {window={width=128,height=128},scripts={scene}}
        """)
        self.assertIn("scene bindings passed", self.run_command(LUA, self.project))
        cache = self.project / ".shader-cache"
        if list(cache.glob("*.sislc")):
            # Custom surface, 2D, 3D and the shadow depth pass all use SiSL.
            entries = [path.read_bytes() for path in cache.glob("*.sislc")]
            self.assertEqual(len(entries), 4)
            self.assertEqual(sum(b"=SceneLights\n" in data for data in entries), 2)
            self.assertFalse(list(cache.glob("*.bin")))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        packaged = self.root / "Builds" / self.project.name / "Test Scene.exe"
        self.assertIn("scene bindings passed", self.run_command(packaged))

    def test_occlusion_culling(self):
        (self.project / "assets/tile.ppm").write_bytes(b"P6\n1 1\n255\n\xff\x00\x00")
        (self.project / "Main.lua").write_text("""
            local gpu, scene, frame = GPUResourceManager, {}, 0
            local hidden, wall, panel
            local function unloaded(id)
                return not gpu.isResident(id,"geometry") and not gpu.isResident(id)
            end
            function scene.Start()
                assert(not Core.occlusionCulling())
                assert(not pcall(Core.setOcclusionCulling,1))
                Core.setOcclusionCulling(true)
                assert(Core.occlusionCulling())
                -- Reverse registration order. Sorting must not reload the surface for alpha inspection.
                hidden = GameObject.create("cube",{position={0,0,-5},texture="tile.ppm"})
                wall = GameObject.create("cube",{position={0,0,-2},castShadows=false})
                panel = Renderer.create("rectangle",{position={0,0,-6},texture="tile.ppm"})
                Renderer.setShadowBounds({minimum={-8,-8,-8},maximum={8,8,8},resolution=64})
                gpu.trimGeometryTo(0)
                gpu.trimTo(0)
                gpu.setBudget(1)
                gpu.setGeometryBudget(gpu.sizeBytes(wall,"geometry"))
            end
            function scene.Update()
                frame = frame + 1
                Renderer.camera({fov=60,near=0.1,far=20})
                if frame == 2 then
                    assert(unloaded(hidden) and gpu.isResident(wall,"geometry"))
                    gpu.setBudget(0)
                    gpu.setGeometryBudget(0)
                    Renderer.addLight({type="directional",rotation={0,45,0}})
                elseif frame == 3 then
                    assert(gpu.isResident(hidden,"geometry") and not gpu.isResident(hidden))
                    gpu.unload(hidden,"geometry")
                    pcall(Core.setMSAA,4)
                elseif frame == 4 then
                    assert(unloaded(hidden)) -- Cached shadow layer needs no second upload.
                    GameObject.updateMaterial(hidden,{alphaCutoff=0.5})
                elseif frame == 5 then
                    assert(gpu.isResident(hidden,"geometry") and gpu.isResident(hidden))
                    GameObject.updateMaterial(hidden,{castShadows=false,alphaCutoff=0})
                    gpu.unload(hidden,"geometry")
                    gpu.trimTo(0)
                elseif frame == 6 then
                    assert(unloaded(hidden))
                    GameObject.setTransform(wall,{position={2,0,-2}})
                elseif frame == 7 then
                    assert(gpu.isResident(hidden,"geometry") and gpu.isResident(hidden))
                    GameObject.setVisible(hidden,false)
                    GameObject.setVisible(wall,false)
                    gpu.trimTo(0)
                    Renderer.draw(wall,{position={0,0,-2}})
                    Renderer.draw(panel)
                    assert(unloaded(panel))
                    Core.resetGraphicsSettings()
                    assert(not Core.occlusionCulling())
                elseif frame == 8 then
                    Renderer.draw(wall)
                    Renderer.draw(panel)
                    assert(gpu.isResident(panel,"geometry") and gpu.isResident(panel))
                    print("Hi-Z passed")
                    Window.close()
                end
            end
            return {window={width=161,height=159},scripts={scene}}
        """)
        self.assertIn("Hi-Z passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        game = self.root / "Builds" / self.project.name / "Test Scene.exe"
        self.assertIn("Hi-Z passed", self.run_command(game))

    def test_frustum_culling(self):
        (self.project / "assets/tile.ppm").write_bytes(b"P6\n1 1\n255\n\xff\x00\x00")
        (self.project / "Main.lua").write_text("""
            local gpu, scene, frame = GPUResourceManager, {}, 0
            local wall, caster, far, panel, receiver
            local function unloaded(id)
                return not gpu.isResident(id,"geometry") and not gpu.isResident(id)
            end
            function scene.Start()
                panel = Renderer.create("rectangle",{position={0,0,3},texture="tile.ppm"})
                wall = GameObject.create("cube",{position={5,0,-3},texture="tile.ppm",castShadows=false})
                far = GameObject.create("cube",{position={100,0,-3},texture="tile.ppm",alphaCutoff=0.5})
                caster = GameObject.create("cube",{position={3,0,-3},texture="tile.ppm"})
                receiver = GameObject.create("cube",{position={0,0,-4},castShadows=false})
                Renderer.setShadowBounds({minimum={-6,-6,-6},maximum={6,6,6},resolution=64})
                gpu.trimGeometryTo(0)
                gpu.trimTo(0)
            end
            function scene.Update()
                frame = frame + 1
                Renderer.camera({fov=45,near=0.1,far=20})
                if frame == 1 then
                    Renderer.draw(panel)
                    assert(unloaded(panel))
                elseif frame == 2 then
                    assert(unloaded(wall) and unloaded(far) and unloaded(caster))
                    assert(gpu.isResident(receiver,"geometry"))
                    Renderer.addLight({type="directional",rotation={0,45,0}})
                elseif frame == 3 then
                    assert(gpu.isResident(caster,"geometry") and not gpu.isResident(caster))
                    assert(unloaded(far) and unloaded(wall))
                    gpu.unload(caster,"geometry")
                elseif frame == 4 then
                    assert(unloaded(caster)) -- The cached depth still matches.
                    GameObject.updateMaterial(caster,{alphaCutoff=0.5})
                elseif frame == 5 then
                    assert(gpu.isResident(caster,"geometry") and gpu.isResident(caster))
                    assert(not gpu.isResident(far,"geometry"))
                    Renderer.camera({position={5,0,0},fov=45})
                elseif frame == 6 then
                    assert(gpu.isResident(wall,"geometry"))
                    Renderer.camera({halfExtent=1,near=0.1,far=10})
                    Renderer.draw(panel,{position={2,0,-2}})
                    assert(not gpu.isResident(panel,"geometry"))
                    Renderer.draw(panel,{position={1.25,0,-2}})
                    assert(gpu.unload(panel,"geometry"))
                    Renderer.setFrustumCulling(panel,false)
                    Renderer.draw(panel,{position={20,0,-2}})
                    assert(gpu.isResident(panel,"geometry"))
                    print("culling passed")
                    Window.close()
                end
            end
            return {window={width=160,height=160},scripts={scene}}
        """)
        self.assertIn("culling passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        game = self.root / "Builds" / self.project.name / "Test Scene.exe"
        self.assertIn("culling passed", self.run_command(game))

    def test_geometry_residency(self):
        (self.project / "Main.lua").write_text("""
            local gpu, scene, frame = GPUResourceManager, {}, 0
            local mesh, box, sun, bytes, total
            function scene.Start()
                assert(gpu.geometryCount()==0 and gpu.geometryBudget()==0)
                mesh = Renderer.create("mesh", {
                    points={{0,0,0},{1,0,0},{0,1,0}}, indices={1,2,3}
                })
                box = GameObject.create("cube")
                GameObject.setVisible(box,false)
                bytes = gpu.sizeBytes(mesh,"geometry")
                total = bytes + gpu.sizeBytes(box,"geometry")
                assert(bytes==108 and gpu.geometryUsage()==total and gpu.geometryCount()==2)
                assert(gpu.usage()==0 and not gpu.unload(mesh))
                gpu.load(mesh,"geometry")
                assert(gpu.trimGeometryTo(bytes)==total-bytes)
                assert(not gpu.isResident(box,"geometry"))
                assert(gpu.unload(mesh,"geometry") and not gpu.unload(mesh,"geometry"))
                assert(gpu.sizeBytes(mesh,"geometry")==bytes)
                gpu.setGeometryBudget(bytes-1)
                assert(not pcall(gpu.load,mesh,"geometry"))
                assert(not pcall(Renderer.create,"triangle"))
                assert(gpu.geometryUsage()==0 and gpu.geometryCount()==0)
                sun = Renderer.addLight({type="directional",rotation={-45,0,0}})
            end
            function scene.Update()
                frame = frame + 1
                if frame == 1 then
                    assert(not pcall(Renderer.draw,mesh))
                    gpu.setGeometryBudget(total)
                    Renderer.draw(mesh)
                    assert(gpu.isResident(mesh,"geometry"))
                    assert(not pcall(gpu.setGeometryBudget,bytes-1))
                    assert(gpu.geometryBudget()==total)
                    local bounds = {minimum={-3,-3,-3},maximum={3,3,3},resolution=64}
                    Renderer.prepareDirectionalShadow(sun,bounds,{box})
                    assert(gpu.isResident(box,"geometry"))
                    assert(gpu.trimGeometryTo(0)==total)
                    assert(Renderer.RegisterRenderable(mesh))
                elseif frame == 2 then
                    assert(gpu.isResident(mesh,"geometry") and not gpu.isResident(box,"geometry"))
                    assert(gpu.unload(mesh,"geometry"))
                    GameObject.setVisible(box,true)
                else
                    assert(gpu.geometryUsage()==total)
                    assert(Renderer.RemoveRenderable(mesh))
                    Renderer.destroy(mesh)
                    GameObject.destroy(box)
                    assert(gpu.geometryUsage()==0 and gpu.geometryCount()==0)
                    print("geometry passed")
                    Window.close()
                end
            end
            return {window={width=128,height=128},scripts={scene}}
        """)
        self.assertIn("geometry passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        game = self.root / "Builds" / self.project.name / "Test Scene.exe"
        self.assertIn("geometry passed", self.run_command(game))

    def test_texture_residency(self):
        assets = self.project / "assets"
        (assets / "wide.ppm").write_bytes(b"P6\n3 2\n255\n" + bytes([80, 60, 20]) * 6)
        (assets / "face.ppm").write_bytes(b"P6\n2 2\n255\n" + bytes([20, 60, 80]) * 4)
        (self.project / "Main.lua").write_text("""
            local gpu = GPUResourceManager
            local scene, frame = {}, 0
            local a, b, obj
            function scene.Start()
                assert(gpu.budget() == 0 and gpu.usage() == 0)
                assert(not pcall(gpu.setBudget,-1))
                gpu.setBudget(48)
                a = Renderer.create("rectangle",{texture="wide.ppm"})
                b = Renderer.create("cube",{texture="./wide.ppm", normalMap="face.ppm"})
                assert(gpu.sizeBytes(a)==28 and gpu.sizeBytes(b,"normalMap")==20)
                assert(gpu.residentCount()==2 and gpu.usage()==48)
                assert(not pcall(gpu.setBudget,47) and gpu.budget()==48)
                assert(gpu.unload(a) and not gpu.unload(b))
                assert(not gpu.isResident(b) and gpu.sizeBytes(a)==28)
                assert(Renderer.textureSize(b)==3 and gpu.usage()==20)
                gpu.setBudget(20)
                assert(not pcall(gpu.load,b) and gpu.usage()==20)
                gpu.setBudget(48)
                gpu.load(a)
                assert(gpu.isResident(b) and gpu.trimTo(28)==20)
                assert(not gpu.isResident(b,"normalMap") and gpu.isResident(a))
                assert(gpu.trimTo(0)==28 and gpu.usage()==0)
                gpu.setBudget(27)
            end
            function scene.Update()
                frame = frame + 1
                if frame == 1 then
                    assert(not pcall(Renderer.draw,a) and gpu.usage()==0)
                    gpu.setBudget(48)
                    Renderer.draw(a)
                    assert(gpu.usage()==28 and gpu.isResident(b))
                    Renderer.draw(b)
                    assert(gpu.usage()==48)
                    Renderer.destroy(a)
                    Renderer.destroy(b)
                    assert(gpu.usage()==0)
                    gpu.setBudget(120)
                    local faces = {}
                    for _,axis in ipairs({"positiveX","negativeX","positiveY","negativeY","positiveZ","negativeZ"}) do
                        faces[axis]="face.ppm"
                    end
                    Renderer.setSkybox({cubemap=faces})
                    obj=GameObject.create("cube",{cubemap=faces})
                    assert(gpu.usage()==120 and gpu.residentCount()==1)
                    assert(gpu.unload("skybox") and not gpu.isResident(obj,"cubemap"))
                elseif frame == 2 then
                    assert(gpu.isResident("skybox"))
                    GameObject.setVisible(obj,false)
                    Renderer.setSkybox(false)
                    assert(gpu.usage()==120)
                    gpu.unload(obj,"cubemap")
                elseif frame == 3 then
                    assert(gpu.usage()==0)
                    GameObject.setVisible(obj,true)
                else
                    assert(gpu.usage()==120)
                    GameObject.destroy(obj)
                    assert(gpu.usage()==0)
                    print("residency passed")
                    Window.close()
                end
            end
            return {window={width=128,height=128},scripts={scene}}
        """)
        self.assertIn("residency passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        game = self.root / "Builds" / self.project.name / "Test Scene.exe"
        self.assertIn("residency passed", self.run_command(game))

    def test_hdr_and_bloom(self):
        (self.project / "Main.lua").write_text("""
            local scene, frame = {}, 0
            function scene.Start()
                assert(not Core.hdr().enabled and not Core.bloom().enabled)
                Core.setHDR({enabled=true, exposure=1.25})
                Core.setBloom({enabled=true, threshold=1.5, intensity=0.5, radius=2})
                assert(not pcall(Core.setHDR, {enabled=false, exposure=0}))
                assert(not pcall(Core.setBloom, {threshold=-1}))
                assert(not pcall(Core.setBloom, {radius=5}))
                assert(not pcall(Core.setBloom, {intensity=-1}))
                assert(Core.hdr().enabled and Core.hdr().exposure == 1.25)
                assert(Core.bloom().radius == 2 and Core.bloom().threshold == 1.5)
                GameObject.create("cube", {emissiveColor={1,0.5,0.25}, emissiveStrength=5})
                GameObject.create("triangle")
            end
            function scene.Update()
                frame = frame + 1
                if frame == 2 then
                    Core.setBloom({intensity=0.25})
                    assert(Core.bloom().enabled and Core.bloom().radius == 2)
                    Core.setHDR({enabled=false})
                elseif frame == 3 then
                    Core.setBloom({enabled=false})
                    Core.setHDR({enabled=true})
                    assert(Core.hdr().exposure == 1.25)
                elseif frame == 4 then
                    Core.resetGraphicsSettings()
                    assert(not Core.bloom().enabled and Core.hdr().exposure == 1)
                elseif frame == 6 then
                    print("HDR passed")
                    Window.close()
                end
            end
            return {window={width=131,height=129},scripts={scene}}
        """)
        self.assertIn("HDR passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        game = self.root / "Builds" / self.project.name / "Test Scene.exe"
        self.assertIn("HDR passed", self.run_command(game))

    def test_frame_output(self):
        (self.project / "Main.lua").write_text("""
            local scene, frame, samples = {}, 0, 0
            function scene.Start()
                assert(Core.msaa() == 0 and Core.gamma() == 1)
                for _, level in ipairs({4, 2, 8}) do
                    if pcall(Core.setMSAA, level) then
                        samples = level
                        break
                    end
                end
                Core.setGamma(1.25)
                assert(not pcall(Core.setMSAA, 3))
                assert(not pcall(Core.setMSAA, 2.5))
                assert(not pcall(Core.setGamma, 0))
                assert(Core.msaa() == samples and Core.gamma() == 1.25)
                GameObject.create("triangle")
            end
            function scene.Update()
                frame = frame + 1
                if frame == 2 then Core.setMSAA(0) end
                if frame == 3 then Core.setGamma(1) end
                if frame == 4 then Core.setMSAA(samples) end
                if frame == 5 then
                    Core.resetGraphicsSettings()
                    assert(Core.msaa() == 0 and Core.gamma() == 1)
                end
                if frame == 6 then
                    print("output passed")
                    Window.close()
                end
            end
            return {window={width=128,height=128},scripts={scene}}
        """)
        self.assertIn("output passed", self.run_command(LUA, self.project))

    def test_global_skybox(self):
        (self.project / "assets/face.ppm").write_bytes(b"P6\n1 1\n255\n\x40\x80\xff")
        (self.project / "Main.lua").write_text("""
            local scene, frame = {}, 0
            function scene.Start()
                local faces = {}
                for _, axis in ipairs({"positiveX","negativeX","positiveY","negativeY","positiveZ","negativeZ"}) do
                    faces[axis] = "face.ppm"
                end
                assert(not pcall(Renderer.setSkybox, {yaw=45}))
                Renderer.setSkybox({cubemap=faces, tint={1,0.8,0.7}})
                faces.negativeZ = "missing.png"
                assert(not pcall(Renderer.setSkybox, {cubemap=faces}))
                assert(not pcall(Renderer.setSkybox, {intensity=-1}))
                Renderer.setSkybox({yaw=30, intensity=0.5})
            end
            function scene.Update()
                frame = frame + 1
                Renderer.camera({position={frame,0,0}, rotation={0,45,0}})
                if frame == 2 then Renderer.setSkybox({enabled=false}) end
                if frame == 3 then Renderer.setSkybox({enabled=true}) end
                if frame == 4 then
                    Renderer.setSkybox(false)
                    assert(not pcall(Renderer.setSkybox, {enabled=true}))
                    print("skybox passed")
                    Window.close()
                end
            end
            return {window={width=128,height=128},scripts={scene}}
        """)
        self.assertIn("skybox passed", self.run_command(LUA, self.project))

    def test_shader_stages_pbr_and_dynamic_lights(self):
        assets = self.project / "assets"
        shaders = ROOT / "project/assets/shaders"
        for name in ["marker.inlay", "roughness.inlay"]:
            (assets / name).write_bytes((shaders / name).read_bytes())
        (assets / "legacy.atlas").write_bytes((shaders / "marker.inlay").read_bytes())
        (assets / "surface.ppm").write_bytes(b"P6\n1 1\n255\n\x80\x80\xff")
        (assets / "mixed.inlay").write_text("#stage compute\\n#stage vertex")
        (assets / "duplicate.inlay").write_text("#stage geometry\\n#stage geometry")
        (assets / "empty.inlay").write_text("#stage compute\\n")
        (assets / "broken.inlay").write_text("#stage compute\\n#version 430 core\\nbad code")
        (self.project / "Main.lua").write_text("""
            local scene, frame = {}, 0
            local mesh, light, marker
            function scene.Start()
                local compute = Shader.load("roughness.inlay")
                marker = Shader.load("marker.inlay")
                assert(Shader.load("legacy.atlas"))
                assert(Shader.isCompute(compute) and not Shader.hasGeometry(compute))
                assert(Shader.hasGeometry(marker) and not Shader.isCompute(marker))
                local data = Shader.dispatch(compute, {0, 0.5, 1}, 1)
                assert(math.abs(data[1]-0.12)<1e-5 and math.abs(data[3]-0.90)<1e-5)
                assert(not pcall(Shader.dispatch, marker, {1}))
                assert(not pcall(Shader.dispatch, compute, {}))
                assert(not pcall(Shader.dispatch, compute, {1}, 0))
                for _, name in ipairs({"mixed", "duplicate", "empty", "broken", "missing"}) do
                    local ok, message = pcall(Shader.load, name .. ".inlay")
                    assert(not ok and message:find(name .. ".inlay", 1, true))
                end
                Renderer.setShadowBounds({layerBudget=1, resolution=128})
                assert(not pcall(Renderer.setShadowBounds, {layerBudget=-1}))
                for i=1,40 do
                    light = Renderer.addLight({type="point",position={0,1,2},intensity=0.1})
                end
                Renderer.addLight({type="directional"})
                mesh = GameObject.create("cube", {metallic=0.6, roughness=data[2], normalScale=0.4,
                    ambientOcclusion=0.8, emissiveColor={1,0,0}, emissiveStrength=0.2})
                assert(not pcall(GameObject.updateMaterial, mesh, {shader=compute}))
                assert(not pcall(GameObject.updateMaterial, mesh, {metallic=1.2}))
                for _, key in ipairs({"normalMap","metallicMap","roughnessMap","occlusionMap","emissiveMap"}) do
                    GameObject.updateMaterial(mesh, {[key]="surface.ppm"})
                    local id = GameObject.renderable(mesh)
                    Renderer.setSampling(id,key,{wrap="repeat"})
                    assert(Renderer.textureSize(id,key)==1)
                end
            end
            function scene.Update()
                frame = frame + 1
                if frame == 2 then
                    assert(Renderer.removeLight(light))
                    GameObject.updateMaterial(mesh, {shader=marker})
                elseif frame == 3 then
                    GameObject.updateMaterial(mesh, {shader="",normalMap="",receiveShadows=false})
                elseif frame == 4 then
                    print("shader checks passed")
                    Window.close()
                end
            end
            return {window={width=240,height=160},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("shader checks passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("shader checks passed", self.run_command(output / "Test Scene.exe"))

    def test_shared_images_cutouts_and_shader_reload(self):
        assets = self.project / "assets"
        (assets / "tile.ppm").write_bytes(b"P6\n1 1\n255\n\xff\xff\xff")
        (assets / "scale.inlay").write_text("""#stage compute
#version 430 core
layout(local_size_x=1) in;
layout(std430,binding=1) buffer Data {float samples[];};
void main() { samples[0] *= 2.0; }
""")
        (self.project / "Main.lua").write_text("""
            local scene, frame = {}, 0
            function scene.Start()
                local file = "scale.inlay"
                local function writeShader(source)
                    local output = assert(io.open("assets/" .. file, "wb"))
                    output:write(source)
                    output:close()
                end
                local input = assert(io.open("assets/" .. file, "rb"))
                local source = input:read("a")
                input:close()
                assert(Shader.dispatch(file, {3})[1] == 6)
                writeShader("#stage compute\\nbroken")
                assert(not pcall(Shader.reload, file))
                assert(Shader.dispatch(file, {3})[1] == 6)
                writeShader((source:gsub("2%.0", "4.0")))
                assert(Shader.reload(file) == file)
                assert(Shader.dispatch(file, {3})[1] == 12)

                Renderer.setShadowBounds({layerBudget=1, resolution=64})
                local sun = Renderer.addLight({type="directional", shadowPriority=-3})
                Renderer.addLight({type="directional", shadowPriority=2})
                Renderer.addLight({type="point", intensity=0})
                assert(not pcall(Renderer.editLight, sun, {shadowPriority=2.5}))
                Renderer.editLight(sun, {shadowPriority=5})
                local mesh = GameObject.create("cube", {texture="tile.ppm", alphaCutoff=0.5})
                assert(not pcall(GameObject.updateMaterial, mesh, {alphaCutoff=1.1}))
                -- Subsequent requests must reuse the live image even after its source disappears.
                assert(os.remove("assets/tile.ppm"))
                GameObject.create("cube", {texture="./tile.ppm", wrap="repeat", opacity=0.4})
                GameObject.updateMaterial(mesh, {roughnessMap="tile.ppm"})
                Renderer.setSampling(GameObject.renderable(mesh), "roughnessMap", {wrap="mirror"})
            end
            function scene.Update()
                frame = frame + 1
                if frame == 3 then
                    print("shared assets passed")
                    Window.close()
                end
            end
            return {window={width=200,height=160},scripts={scene}}
        """, encoding="utf-8")
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("shared assets passed", self.run_command(LUA, self.project))
        self.assertIn("shared assets passed", self.run_command(output / "Test Scene.exe"))

    def test_bindings_in_source_and_packaged_game(self):
        (self.project / "assets/face.ppm").write_bytes(b"P6\n1 1\n255\n\xff\x80\x00")
        (self.project / "Main.lua").write_text("""
            local scene = {}
            local frame, window, mesh, sun, point, caster = 0
            local rotation = Math.fromEulerDegrees({0,0,90})
            assert(math.abs(Math.rotate({1,0,0},rotation)[2] - 1) < 0.0001)
            assert(math.abs(Math.toEulerDegrees(rotation)[3] - 90) < 0.001)
            assert(Math.compose(rotation,{1,0,0,0})[4] > 0.7)
            assert(Math.length({3,4}) == 5 and Math.add({1,2},{0,1})[2] == 3)
            assert(Math.multiply({1,2,3},2)[3] == 6)
            assert(Math.cross({1,0,0},{0,1,0})[3] == 1 and Math.dot({0,1},{0,2}) == 2)
            assert(not pcall(Math.normalize,{0,0,0}))
            assert(not pcall(Math.rotate,{1,2,3},{0,90,0}))
            assert(not pcall(Window.create,{}))

            function scene.Start()
                local main = Window.main()
                assert(Window.id() == main and Window.isOpen(main))
                local w, h = Window.pixelSize()
                assert(w > 0 and h > 0)
                Window.setTextInput(true)
                Window.setTextInput(false)
                assert(type(Window.setVSync(false)) == "boolean")
                window = Window.create({title="Inlay extra", width=240, height=180,
                                        flags=WindowFlags.Hidden | WindowFlags.Resizable})
                assert(Window.id() == main and Window.isOpen(window))
                Window.select(window)
                assert(Window.flags() & WindowFlags.Hidden ~= 0)
                Window.editFlags(WindowFlags.Resizable)
                Window.select(main)
                Core.setGraphicsSettings({depthWrite=false, rasterMode="wireframe",
                    frontFace="cw", depthComparison="lessEqual", backfaceCulling=true})
                local state = Core.graphicsSettings()
                assert(not state.depthWrite and state.frontFace == "cw" and state.rasterMode == "wireframe")
                assert(not pcall(Core.setGraphicsSettings,{frontFace="bad"}))
                Core.resetGraphicsSettings()
                assert(Core.graphicsSettings().depthWrite)
                local light = Renderer.addLight({type="spot"})
                Renderer.updateLight(light, {type="point", position={0,2,1}})
                Renderer.editLight(light, {intensity=0.5})
                assert(Renderer.removeLight(light))
                assert(not pcall(Renderer.updateLight,light,{type="point"}))
                local shape = {points={{0,0,0},{1,0,0},{0,1,0}}, indices={1,2,3},
                    texCoords={{0,0},{1,0},{0,1}}, texture="face.ppm", wrap="mirror",
                    minFilter="nearest", magFilter="linear", mipmap="disabled", renderType="2D"}
                mesh = Renderer.create("mesh",shape)
                shape.indices[1] = 0
                assert(not pcall(Renderer.create,"mesh",shape))
                assert(not pcall(Renderer.material,mesh,{wrap="bad"}))
                assert(Renderer.textureSize(mesh) == 1)
                Renderer.setColor(mesh, {0.4,0.5,0.6})
                assert(not pcall(Renderer.setColor,mesh,{-1,0,0}))
                Renderer.updateMaterial(mesh, {opacity=0.8})
                Renderer.setSampling(mesh, "texture", {mipmap="nearest"})
                assert(not pcall(Renderer.updateMaterial,mesh,{texture="missing.ppm", opacity=0.5}))
                assert(Renderer.textureSize(mesh) == 1)
                Renderer.setTransform(mesh, {quaternion=rotation, scale={0.5,0.5,0.5}})
                Renderer.updateTransform(mesh, {position={0,0,0}})
                Renderer.setLighting(mesh, {ambient={0.3,0.3,0.3}})
                Renderer.uvRegion(mesh,{0.25,0},{0.5,1})
                local faces = {}
                for _, name in ipairs({"positiveX","negativeX","positiveY","negativeY","positiveZ","negativeZ"}) do
                    faces[name] = "face.ppm"
                end
                local cube = Renderer.create("cube",{cubemap=faces})
                local width, height, levels = Renderer.textureSize(cube,"cubemap")
                assert(width == 1 and height == 1 and levels == 1 and Renderer.textureSize(cube) == nil)
                Renderer.updateMaterial(cube, {cubemap=false})
                assert(Renderer.textureSize(cube,"cubemap") == nil)
                Renderer.destroy(cube)
                caster = Renderer.create("cube", {position={0,1,0}})
                sun = Renderer.addLight({type="directional", rotation={-45,0,0}})
                point = Renderer.addLight({type="point", position={0,2,0}})
                assert(not pcall(Renderer.prepareDirectionalShadow,sun,{}, {caster}))
                local hit = Physics.contact({shape="aabb"},{shape="sphere",position={0.75,0,0}})
                assert(hit and hit.penetrationDepth > 0 and hit.normal[1] < 0)
            end

            function scene.Update(dt)
                frame = frame + 1
                assert(dt == Engine.GetDeltaTime() and Engine.GetDeltaTimeF() >= 0)
                assert(Window.id() == Window.main())
                local events = EventBus.RetrieveResults()
                local last = EventBus.RetrieveLatest()
                assert((last == nil) == (#events == 0))
                if last then assert(events[#events].type == last.type) end
                assert(EventBus.HasEvents("KeyUp") == (#EventBus.RetrieveResults("KeyUp") > 0))
                assert(not pcall(EventBus.HasEvents,"bad"))
                Renderer.camera({halfExtent=2, position={0,0,5}, near=0, far=10})
                local bounds = {minimum={-3,-1,-3}, maximum={3,3,3}, resolution=128}
                assert(not pcall(Renderer.prepareDirectionalShadow,point,bounds,{caster}))
                assert(not pcall(Renderer.prepareDirectionalShadow,sun,bounds,{-1}))
                assert(not pcall(Renderer.prepareDirectionalShadow,sun,
                    {minimum={0,0,0},maximum={0,1,1}},{caster}))
                Renderer.updateTransform(caster, {position={frame/4,1,0}})
                Renderer.prepareDirectionalShadow(sun,bounds,{caster})
                Renderer.draw(caster)
                Renderer.draw(mesh)
                if frame < 3 then
                    Window.select(window)
                    Renderer.draw(mesh)
                    Window.select(Window.main())
                    Renderer.draw(mesh)
                else
                    Window.select(window)
                    Window.close()
                    assert(not Window.isOpen(window) and Window.id() == Window.main())
                    assert(not pcall(Window.select,window))
                    assert(Renderer.destroy(mesh))
                    print("finished")
                    Window.close()
                end
            end
            return {window={width=320,height=240,flags=WindowFlags.Resizable},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("finished", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("finished", self.run_command(output / "Test Scene.exe"))

    def test_draw_buffer_lifecycle_and_automatic_draw(self):
        entry = self.project / "Main.lua"
        entry.write_text("""
            local scene = {}
            local frame, mesh = 0
            function scene.Start()
                mesh = Renderer.create("rectangle", {opacity=2})
                local removed = Renderer.create("rectangle", {opacity=2})
                local destroyed = Renderer.create("rectangle", {opacity=2})
                assert(Renderer.RegisterRenderable(mesh))
                assert(not Renderer.RegisterRenderable(mesh))
                assert(Renderer.RegisterRenderable(removed))
                assert(Renderer.RemoveRenderable(removed))
                assert(not Renderer.RemoveRenderable(removed))
                assert(Renderer.RegisterRenderable(destroyed))
                assert(Renderer.destroy(destroyed))
                Renderer.PurgeDrawBuffer()
                assert(not Renderer.RemoveRenderable(mesh))
            end
            function scene.Update()
                frame = frame + 1
                if frame == 2 then
                    Renderer.setTransform(mesh, {position={0.25,0,0}})
                    assert(Renderer.RegisterRenderable(mesh))
                    Renderer.material(mesh, {opacity=1})
                elseif frame == 4 then
                    assert(Renderer.RemoveRenderable(mesh))
                    print("draw buffer lifecycle finished")
                    Window.close()
                end
            end
            return {window={width=320,height=240},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("draw buffer lifecycle finished", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("draw buffer lifecycle finished", self.run_command(output / "Test Scene.exe"))

        # Drawing an invalid registered mesh must fail at presentation even with no explicit draw call.
        entry.write_text("""
            return {window={width=320,height=240},scripts={{Start=function()
                local mesh = Renderer.create("rectangle", {opacity=2})
                assert(Renderer.RegisterRenderable(mesh))
            end}}}
        """, encoding="utf-8")
        result = subprocess.run([LUA, self.project], cwd=self.root, text=True,
                                capture_output=True, timeout=18)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("opacity in [0,1]", result.stderr)

    def test_game_object_lifetime_and_direct_access(self):
        (self.project / "Main.lua").write_text("""
            local scene = {}
            local box, controller, visual
            local frame = 0
            function scene.Start()
                assert(not pcall(GameObject.create))
                assert(not pcall(GameObject.create, "cube", {}, {shape="sphere", radius=-1}))
                box = GameObject.create("cube", {position={0,1,0}}, {shape="obb", gravityFactor=0})
                controller = GameObject.create(nil, nil, {shape="capsule", position={4,0,0}})
                visual = GameObject.create("triangle")
                assert(not GameObject.renderable(controller) and not GameObject.bodyId(visual))
                assert(not Renderer.RegisterRenderable(GameObject.renderable(box)))
                assert(not Renderer.destroy(GameObject.renderable(box)))
                GameObject.setVisible(box,false)
                assert(Renderer.RegisterRenderable(GameObject.renderable(box)))
                GameObject.setColor(box, {1,0,0})
                GameObject.updateMaterial(box, {castShadows=false})
                GameObject.setVelocity(box, {1,0,0})
                GameObject.setAngularVelocity(box, {0,2,0})
            end
            function scene.Update()
                frame = frame + 1
                local id = GameObject.bodyId(box)
                if frame == 1 then
                    Physics.step(0.25)
                    local pose = GameObject.getTransform(box)
                    assert(math.abs(pose.position[1]-0.25)<0.001 and pose.position[2]==1)
                    assert(pose.quaternion[3] > 0.2)
                    GameObject.setTransform(box, {position={2,3,0}})
                    local pos, vel = Physics.bodyMotion(id)
                    assert(pos[2]==3 and vel[1]==1)
                    assert(not pcall(GameObject.setTransform,box,{scale={0,0,0}}))
                    assert(GameObject.bodyId(box)==id and Physics.bodyMotion(id)[2]==3)
                    Physics.resetBody(id, {2,5,0})
                    assert(GameObject.getTransform(box).position[2]==5)
                    Physics.replaceBody(id,{shape="sphere",position={3,0,0}})
                    assert(GameObject.getTransform(box).position[1]==3)
                    assert(not GameObject.hadContact(box,controller))
                else
                    assert(Physics.removeBody(id) and not GameObject.bodyId(box))
                    GameObject.setPhysicsObject(box,{shape="sphere"})
                    assert(GameObject.getTransform(box).position[1]==3)
                    local newId = GameObject.bodyId(box)
                    local mesh = GameObject.renderable(box)
                    assert(GameObject.destroy(box) and not GameObject.destroy(box))
                    assert(not Physics.removeBody(newId) and not pcall(Renderer.draw,mesh))
                    GameObject.setPhysicsObject(visual,{shape="aabb",mass=0})
                    Physics.clear()
                    assert(not GameObject.bodyId(controller) and not GameObject.bodyId(visual))
                    Renderer.PurgeDrawBuffer()
                    GameObject.setVisible(visual,true)
                    assert(Renderer.RemoveRenderable(GameObject.renderable(visual)))
                    print("object lifecycle passed")
                    Input.close()
                end
            end
            return {window={width=320,height=240},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("object lifecycle passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("object lifecycle passed", self.run_command(output / "Test Scene.exe"))

    def test_simulation_and_collision_queries(self):
        (self.project / "Main.lua").write_text("""
            local scene = {}
            function scene.Start()
                local floor = Physics.addBody({shape="aabb", mass=0, scale={10,1,10},
                                               position={0,-0.5,0}, restitution=0.8})
                local ball = Physics.addBody({shape="sphere", position={0,2,0}, restitution=0.6})
                local bounced = false
                for i=1,120 do
                    Physics.step(1/120)
                    local p,v = Physics.bodyMotion(ball)
                    assert(p[2] > 0.44)
                    if Physics.hadContact(ball, floor) and v[2] > 1 then bounced = true end
                end
                assert(bounced)
                Physics.resetBody(ball, {0,3,0})
                local p,v = Physics.bodyMotion(ball)
                assert(p[2] == 3 and v[2] == 0)
                assert(Physics.removeBody(ball) and not Physics.removeBody(ball))
                assert(not pcall(Physics.bodyMotion, ball))
                assert(not pcall(Physics.setVelocity, floor, {1,0,0}))
                assert(not pcall(Physics.step, -1))
                local point = {shape="sphere", radius=0, position={0.5,0,0}}
                assert(Physics.overlaps(point, {shape="aabb"}))
                assert(not pcall(Physics.addBody, point))
                local player = Physics.addBody({shape="capsule", start={0,-0.3,0}, finish={0,0.3,0},
                                                position={-2,2,0}, gravityFactor=0})
                local wall = Physics.addBody({shape="obb", mass=0, position={0,2,0}, rotation={0,0,90}})
                Physics.setVelocity(player, {4,0,0})
                Physics.step(0.5)
                local pos = Physics.bodyMotion(player)
                assert(pos[1] < -0.95 and math.abs(pos[2]-2) < 0.01)
                assert(Physics.removeBody(wall))
                for axis, key in ipairs({"lockRotationX", "lockRotationY", "lockRotationZ"}) do
                    local spin = Physics.addBody({shape="obb", position={0,5,0}, gravityFactor=0,
                                                  [key]=true, angularVelocity={2,2,2}})
                    Physics.step(0.1)
                    local _,_,q,w = Physics.bodyMotion(spin)
                    assert(w[axis] == 0 and w[axis % 3 + 1] > 1 and q[1] < 0.999)
                    Physics.resetBody(spin, {0,5,0})
                    _,_,q,w = Physics.bodyMotion(spin)
                    assert(q[1] == 1 and w[1] == 0 and w[2] == 0 and w[3] == 0)
                    Physics.setAngularVelocity(spin, {3,3,3})
                    _,_,q,w = Physics.bodyMotion(spin)
                    assert(w[axis] == 0)
                    Physics.removeBody(spin)
                end
                local slider = Physics.addBody({shape="aabb", position={0,0.5,0}, velocity={2,0,0}, friction=0})
                Physics.step(0.25)
                local _,v = Physics.bodyMotion(slider)
                assert(v[1] > 1.99)
                assert(not pcall(Physics.setFriction, slider, -1))
                Physics.setFriction(slider, 1)
                Physics.step(0.5)
                _,v = Physics.bodyMotion(slider)
                assert(math.abs(v[1]) < 0.1)
                print("simulation passed")
                Input.close()
            end
            return {window={flags=WindowFlags.Hidden},scripts={scene}}
        """, encoding="utf-8")
        self.assertIn("simulation passed", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("simulation passed", self.run_command(output / "Test Scene.exe"))
        self.assertTrue((output / "Licenses/Jolt.txt").exists())

    def test_draw_buffer_automatic_shadows(self):
        entry = self.project / "Main.lua"
        script = """
            local scene = {}
            local caster, receiver, sun, point, spot
            local frame = 0
            function scene.Start()
                assert(not pcall(Renderer.setShadowBounds, {minimum={11,0,0}}))
                assert(not pcall(Renderer.setShadowBounds, {resolution=0}))
                Renderer.setShadowBounds({resolution=1073741824})
                sun = Renderer.addLight({type="directional"})
                point = Renderer.addLight({type="point", position={0, 0, 3}, shadowStrength=0.6})
                spot = Renderer.addLight({type="spot", position={0, 0, 3}, shadowFilterRadius=2})
                assert(not pcall(Renderer.prepareShadows, {}))
                assert(not pcall(Renderer.editLight, point, {shadowStrength=2}))
                assert(not pcall(Renderer.editLight, point, {shadowBias=-1}))
                assert(not pcall(Renderer.editLight, spot, {shadowFilterRadius=3}))
                caster = Renderer.create("cube", {castShadows=false, receiveShadows=false})
                receiver = Renderer.create("cube", {castShadows=false, receiveShadows=false})
                assert(Renderer.RegisterRenderable(caster))
                assert(Renderer.RegisterRenderable(receiver))
            end
            function scene.Update()
                frame = frame + 1
                Renderer.camera({position={0,0,5}})
                if frame == 2 then
                    -- A caster without any receivers needs no map.
                    Renderer.updateMaterial(caster, {castShadows=true})
                elseif frame == 3 then
                    Renderer.setShadowBounds({resolution=64})
                    Renderer.updateMaterial(receiver, {receiveShadows=true})
                    Renderer.updateTransform(caster, {position={0,0,0.75}})
                elseif frame == 4 then
                    Renderer.editLight(sun, {castShadows=false})
                    Renderer.editLight(point, {receiveShadows=false})
                    Renderer.editLight(spot, {shadowStrength=0})
                    -- No participating lights. Neither preparation path should allocate.
                    Renderer.setShadowBounds({resolution=1073741824})
                    assert(not pcall(Renderer.prepareShadows, {-1}))
                    Renderer.prepareShadows({caster})
                elseif frame == 5 then
                    Renderer.setShadowBounds({resolution=64})
                    Renderer.editLight(point, {receiveShadows=true, shadowBias=0.00001})
                    Renderer.editLight(spot, {shadowStrength=1, outer=90})
                    Renderer.prepareShadows({caster})
                    Renderer.draw(receiver)
                    %s
                elseif frame == 6 then
                    print("automatic shadows finished")
                    Window.close()
                end
            end
            return {window={width=320,height=240},scripts={scene}}
        """
        entry.write_text(script % "", encoding="utf-8")
        self.assertIn("automatic shadows finished", self.run_command(LUA, self.project))
        self.run_command(sys.executable, ROOT / "packager.py", self.project)
        output = self.root / "Builds" / self.project.name
        self.assertIn("automatic shadows finished", self.run_command(output / "Test Scene.exe"))

        # Restore the oversized map while both flags are in use to prove that
        # present actually requests a depth pass with the configured settings.
        entry.write_text(script % "Renderer.setShadowBounds({resolution=1073741824})", encoding="utf-8")
        result = subprocess.run([LUA, self.project], cwd=self.root, text=True,
                                capture_output=True, timeout=18)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Shadow resolution exceeds supported texture dimensions", result.stderr)
