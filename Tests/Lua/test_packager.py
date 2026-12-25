"""End-to-end Windows checks using the same precompiled kit as Lua developers."""

import ctypes
from ctypes import wintypes
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch
import zipfile

import packager


ROOT = Path(__file__).resolve().parents[1]


def snapshot(directory):
    return {
        path.relative_to(directory): hashlib.sha256(path.read_bytes()).digest() if path.is_file() else None
        for path in directory.rglob("*")
    }


@unittest.skipUnless(os.name == "nt", "The Inlay runtime targets Windows x64")
class GamePackaging(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="Inlay packaging ")
        self.addCleanup(temporary.cleanup)
        self.workspace = Path(temporary.name)
        self.project = self.workspace / "Tiny Game"
        self.build = self.workspace / "Builds" / self.project.name
        self.archive = self.build.with_suffix(".zip")
        self.title = self.workspace.name
        self.write("Main.lua", '''
            return {
                window = { title = "%s", width = 360, height = 240, vsync = false },
                scripts = { require("Scripts.World"), require("Scripts.Characters.Player") }
            }
        ''' % self.title)
        self.write("Scripts/World.lua", '''
            local info = require("Assets.Meta")
            local shared = require("Scripts.Shared")
            return {
                Start = function()
                    local file = assert(io.open("Assets/Maps/level one.txt", "r"))
                    assert(file:read("*a") == info.name)
                    file:close()
                    shared.order = "world"
                end,
                Update = function(dt)
                    assert(type(dt) == "number" and dt >= 0 and shared.order == "world player")
                    shared.updated = true
                end
            }
        ''')
        self.write("Scripts/Shared/init.lua", "return {}")
        self.write("Scripts/Characters/Player.lua", '''
            local shared = require("Scripts.Shared")
            local frames = 0
            return {
                Start = function()
                    shared.order = shared.order .. " player"
                end,
                Update = function(dt)
                    assert(shared.updated)
                    shared.updated = false
                    frames = frames + 1
                    if frames == 3 then
                        local log = assert(io.open("started.txt", "w"))
                        log:write(shared.order)
                        log:close()
                    end
                end
            }
        ''')
        self.write("Assets/Meta.lua", 'return {name = "first level"}')
        self.write("Assets/Maps/level one.txt", "first level")
        self.write("Assets/Models/tree.obj", "v 0 1 2")
        self.write(".git/config", "private")
        self.write("Builds/Old/Main.lua", "this must be ignored")
        self.write("cache/thumbnail.tmp", "discard")
        self.write("Assets/Maps/save.bak", "discard")
        (self.project / "Assets/Audio").mkdir()

    def write(self, relative, contents):
        path = self.project / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents, encoding="utf-8")

    def package(self, *args, error=None, tool=ROOT / "packager.py"):
        result = subprocess.run(
            [sys.executable, tool, self.project.name, *args], cwd=self.workspace,
            capture_output=True, text=True, timeout=30,
        )
        if error is None:
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("[SUCCESS]", result.stdout)
        else:
            self.assertNotEqual(result.returncode, 0)
            self.assertNotIn("[SUCCESS]", result.stdout)
            self.assertIn(error, result.stderr)

    def launch(self, directory, *command):
        # Verify multiple frames then close the actual Inlay window via its normal close event.
        user32 = ctypes.WinDLL("user32")
        find_window = user32.FindWindowW
        find_window.argtypes = [wintypes.LPCWSTR, wintypes.LPCWSTR]
        find_window.restype = wintypes.HWND
        post_message = user32.PostMessageW
        post_message.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
        post_message.restype = wintypes.BOOL
        unrelated = self.workspace / "Other working directory"
        unrelated.mkdir(exist_ok=True)
        env = dict(os.environ, LUA_PATH="Z:/missing/?.lua", PATH=os.environ["SystemRoot"] + r"\System32")
        with subprocess.Popen(command, cwd=unrelated, env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True) as game:
            try:
                deadline = time.monotonic() + 12
                marker = directory / "started.txt"
                while time.monotonic() < deadline:
                    if game.poll() is not None:
                        self.fail(f"Launcher exited during startup: {game.communicate()}")
                    if marker.is_file() and marker.stat().st_size:
                        break
                    time.sleep(0.04)
                self.assertEqual(marker.read_text(), "world player")
                self.assertFalse((unrelated / marker.name).exists())
                window = find_window(None, self.title)
                self.assertTrue(window)
                self.assertTrue(post_message(window, 0x0010, 0, 0))  # WM_CLOSE
                _, errors = game.communicate(timeout=8)
                self.assertEqual(game.returncode, 0, errors)
            finally:
                if game.poll() is None:
                    game.kill()
                    game.wait()

    def test_release_zip_and_relocated_launch(self):
        before = snapshot(self.project)
        self.package("--zip")
        self.assertEqual(snapshot(self.project), before)
        self.assertFalse(list(self.build.rglob("*.lua")))
        self.assertFalse((self.build / "luac.exe").exists())
        self.assertFalse((self.build / "Builds").exists())
        self.assertFalse((self.build / ".git").exists())
        self.assertFalse((self.build / "Assets/Maps/save.bak").exists())
        self.assertTrue((self.build / "Assets/Audio").is_dir())
        self.assertEqual((self.build / "Assets/Models/tree.obj").read_bytes(), b"v 0 1 2")
        chunks = list(self.build.rglob("*.luac"))
        self.assertEqual(len(chunks), 5)
        for chunk in chunks:
            data = chunk.read_bytes()
            self.assertTrue(data.startswith(packager.BYTECODE_HEADER))
            self.assertNotIn(b"input.lua", data)
        with zipfile.ZipFile(self.archive) as archive:
            self.assertIsNone(archive.testzip())
            archive.extractall(self.workspace / "Extracted")
        extracted = self.workspace / "Extracted" / self.build.name
        self.assertEqual(snapshot(self.build), snapshot(extracted))
        self.project.rename(self.workspace / "Source moved away")
        self.build.rename(self.workspace / "Distribution moved away")
        self.launch(extracted, extracted / "Tiny Game.exe")

    def test_debug_and_direct_development(self):
        before = snapshot(self.project)
        self.package("--debug", "--output", "New Dist", "--name", "Custom Title")
        debug = self.workspace / "New Dist" / self.project.name
        self.assertFalse(list(debug.rglob("*.luac")))
        for relative, expected in before.items():
            if relative.suffix == ".lua" and "Builds" not in relative.parts:
                self.assertEqual(hashlib.sha256((debug / relative).read_bytes()).digest(), expected)
        self.assertEqual(snapshot(self.project), before)
        self.launch(debug, debug / "Custom Title.exe")
        self.launch(self.project, ROOT / "Runtime/Launcher.exe", self.project)

    def test_failed_build_preserves_existing_distribution(self):
        self.package("--release", "--zip")
        original = snapshot(self.build.parent)
        self.package(error="--overwrite")
        self.write("Scripts/Characters/Player.lua", "local = 3")
        self.package("--zip", "--overwrite", error="Scripts/Characters/Player.lua")
        self.assertEqual(snapshot(self.build.parent), original)
        self.write("Scripts/Characters/Player.lua", "return {}")
        self.package("--debug", "--zip", "--overwrite")
        self.assertTrue((self.build / "Main.lua").is_file())
        self.assertFalse((self.build / "Main.luac").exists())
        with zipfile.ZipFile(self.archive) as archive:
            self.assertIn("Tiny Game/Main.lua", archive.namelist())

    def test_no_gameplay_execution_during_packaging(self):
        self.write("Main.lua", 'error("entry must only run at launch")')
        self.write("Scripts/World.lua", 'os.exit(42)')
        self.package("--release")
        self.package("--debug", "--overwrite")

    def test_default_command_and_config_validation(self):
        self.write("Scripts/Debug/Overlay.lua", "return {}")
        self.write("Old Game/Main.luac", "stale")
        self.write("Old Game/AtlasEngine.dll", "stale")
        self.write("Old Game/Assets/private.txt", "stale")
        with zipfile.ZipFile(self.project / "Old Game.zip", "w") as archive:
            archive.writestr("Old Game/AtlasEngine.dll", "stale")
            archive.writestr("Old Game/Main.lua", "private")
        maps = Path("Assets/Maps/levels.zip")
        with zipfile.ZipFile(self.project / maps, "w") as archive:
            archive.writestr("1.txt", "level one")
        self.write("Main.lua", "return { scripts = { 42 } }")
        self.package()
        self.assertTrue((self.build / "Scripts/Debug/Overlay.luac").is_file())
        self.assertFalse((self.build / "Old Game").exists())
        self.assertFalse((self.build / "Old Game.zip").exists())
        self.assertEqual((self.project / maps).read_bytes(), (self.build / maps).read_bytes())
        self.assertFalse(self.archive.exists())
        # Syntax is valid. Only launching the game can check the returned configuration.
        result = subprocess.run([self.build / "Tiny Game.exe"], cwd=self.workspace,
                                capture_output=True, text=True, timeout=10)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("scripts[1] must be a table", result.stderr)

    def test_invalid_entry_rejected_before_staging(self):
        self.write("Main.lua", "return {")
        self.package(error="Main.lua")
        self.assertFalse(self.build.parent.exists())

    def test_lua_bindings_and_custom_asset_paths(self):
        source = ROOT / "project/assets"
        self.write("assets/levels/Room.lua", 'return {name="Room"}')
        self.write("assets/levels/paint.inlay", (source / "shaders/example.inlay").read_text())
        shutil.copyfile(source / "TextTexture.jpg", self.project / "assets/levels/wall.jpg")
        self.write("Main.lua", r"""
            assert(require("levels.Room").name == "Room")
            local mesh
            local count = 0
            return {scripts = {{
                Start = function()
                    assert(not pcall(Renderer.create, "cube", {texture="../Main.lua"}))
                    mesh = Renderer.create("cube", {texture=[[levels\wall.jpg]], shader="levels/paint.inlay"})
                    Renderer.culling(true)
                    Renderer.ambient({0.3,0.3,0.3})
                    local light = Renderer.addLight({type="point"})
                    assert(Renderer.removeLight(light))
                    local box = {shape="aabb", mass=0}
                    for _,shape in ipairs({"sphere","obb","aabb","capsule"}) do
                        local body = {shape=shape,position={0.75,0,0},velocity={-1,0,0}}
                        assert(Physics.overlaps(body,box))
                        local hit = Physics.testCollision(body,box)
                        assert(hit.penetrationDepth > 0 and hit.first.positionCorrection[1] > 0)
                        assert(hit.first.velocityChange[1] > 0 and hit.second.velocityChange[1] == 0)
                        body.position[1] = 4
                        assert(not Physics.overlaps(body,box) and Physics.testCollision(body,box) == nil)
                    end
                end,
                Update = function()
                    assert(type(Input.GetPressed("W")) == "boolean")
                    assert(type(Input.GetDown("MouseRight")) == "boolean")
                    assert(type(Input.GetUp("Space")) == "boolean")
                    assert(not pcall(Input.GetDown, "Invalid"))
                    assert(select("#", Input.GetMouseDelta()) == 2)
                    assert(math.abs(Input.GetMouseScroll()) <= 1)
                    Renderer.camera({position={0,0,4}})
                    Renderer.draw(mesh)
                    count = count + 1
                    if count == 3 then
                        assert(Renderer.destroy(mesh) and not pcall(Renderer.draw, mesh))
                        Input.close()
                    end
                end
            }}}
        """)
        self.package()
        result = subprocess.run([self.build / "Tiny Game.exe"], cwd=self.workspace,
                                capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_missing_entry_or_runtime(self):
        moved = self.project.rename(self.workspace / "Renamed")
        self.package(error="does not exist")
        moved.rename(self.project)
        kit = self.workspace / "Copied tools"
        shutil.copytree(ROOT / "Runtime", kit / "Runtime")
        tool = Path(shutil.copy(ROOT / "packager.py", kit))
        for name in ("Launcher.exe", "Inlay.dll", "vcruntime140.dll", "luac.exe"):
            binary = kit / "Runtime" / name
            moved = binary.rename(kit / "missing")
            self.package(tool=tool, error=name)
            moved.rename(binary)
        (kit / "Runtime/luac.exe").write_bytes(b"wrong compiler")
        self.package(tool=tool, error="luac.exe")
        (self.project / "Main.lua").rename(self.project / "not-main.lua")
        self.package(error="Main.lua")
        self.assertFalse(self.build.exists())

    def test_external_junction_is_rejected(self):
        outside = self.workspace / "Other files"
        outside.mkdir()
        (outside / "private.txt").write_text("outside the game")
        junction = self.project / "Assets/Link"
        # Windows mount points are reparse points even without symlink privileges.
        subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                        "New-Item -ItemType Junction -Path $env:ENGINE_LINK -Target $env:ENGINE_TARGET"],
                       env=dict(os.environ, ENGINE_LINK=str(junction), ENGINE_TARGET=str(outside)),
                       check=True, capture_output=True)
        self.package(error="junctions")
        self.assertFalse(self.build.exists())

    def test_output_overlap_and_conflicts(self):
        self.package("--output", self.project / "Builds", error="outside")
        self.package("--output", ".", "--overwrite", error="replace the project")
        self.package("--name", "../escape", error="filename")
        self.write("Main.luac/file.txt", "conflict")
        self.package(error="Conflicting distribution path")
        self.assertFalse(self.build.exists())

    def test_overwrite_refuses_unrelated_outputs(self):
        self.build.parent.mkdir()
        with zipfile.ZipFile(self.archive, "w") as archive:
            archive.writestr("private.txt", "keep")
        before = snapshot(self.build.parent)
        self.package("--overwrite", "--zip", error="unrelated ZIP")
        self.assertEqual(snapshot(self.build.parent), before)
        self.build.mkdir()
        (self.build / "Inlay.dll").write_bytes(b"keep")
        before = snapshot(self.build.parent)
        self.package("--overwrite", error="unrelated directory")
        self.assertEqual(snapshot(self.build.parent), before)

    def test_publish_rollback_after_zip_rename_failure(self):
        self.package("--zip")
        original = snapshot(self.build.parent)
        stage = self.workspace / "stage"
        stage.mkdir()
        archive = self.workspace / "new.zip"
        archive.write_bytes(b"temporary test data")
        rename = Path.rename

        def simulate_locked_zip(path, target):
            if path == archive:
                raise PermissionError("locked archive")
            return rename(path, target)

        with patch.object(Path, "rename", simulate_locked_zip):
            with self.assertRaises(PermissionError):
                packager.publish([(stage, self.build), (archive, self.archive)], True)
        self.assertEqual(snapshot(self.build.parent), original)
