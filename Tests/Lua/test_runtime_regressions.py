"""Camera, binding and publish regressions for the prebuilt Lua kit."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import packager


ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(os.name == "nt", "The Inlay runtime targets Windows x64")
class RuntimeRegressions(unittest.TestCase):
    def test_window_views_and_recoverable_edits(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "assets").mkdir()
            (root / "Main.lua").write_text("""
                local main, preview, left, right
                local scene, frames = {}, 0
                function scene.Start()
                    main = Window.main()
                    preview = Window.create({width=128, height=128, vsync=false})
                    left = Entity.create("cube", {position={0,0,-3}})
                    right = Entity.create("cube", {position={10,0,-3}})
                    local light = Renderer.addLight({type="point",castShadows=false})
                    assert(not pcall(Renderer.editLight, light, {range=0}))
                    assert(not pcall(Renderer.addLight, {type="spot",inner=40,outer=15}))
                    assert(not pcall(Renderer.ambient, {-1,0,0}))
                    assert(not pcall(Renderer.camera, {scale={1,0,1}}))
                    assert(not pcall(Renderer.camera, {near=1e38, far=1.1e38}))
                    assert(not pcall(Renderer.camera, {halfExtent=1e-39}))
                    Renderer.camera({near=1e22, far=1e23})
                    assert(not pcall(Renderer.draw, left, {position={4,0,-3}}, {}))
                    assert(Entity.getTransform(left).position[1]==0)
                    assert(not pcall(Renderer.create, "mesh", {
                        points={{0,0,0},{1,0,0},{0,1,0}}, indices={1,2,3,[1000]=2}
                    }))
                    GPUResourceManager.trimGeometryTo(0)
                end
                function scene.Update()
                    frames = frames + 1
                    if frames == 2 then
                        assert(GPUResourceManager.isResident(left, "geometry"))
                        assert(GPUResourceManager.isResident(right, "geometry"))
                        Window.close()
                        return
                    end
                    Renderer.camera({position={0,0,0}})
                    Window.select(preview)
                    Renderer.camera({position={10,0,0}})
                    Window.select(main)
                end
                return {window={width=128,height=128,vsync=false},scripts={scene}}
            """, encoding="utf-8")
            result = subprocess.run([ROOT / "Runtime/Launcher.exe", root], cwd=root,
                                    capture_output=True, text=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stderr)

    def test_rollback_restores_archive_even_when_new_game_is_locked(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            game, archive = root / "game", root / "game.zip"
            stage, new_archive = root / "stage", root / "new.zip"
            game.mkdir()
            (game / "old").touch()
            stage.mkdir()
            (stage / "new").touch()
            archive.write_bytes(b"old zip")
            new_archive.write_bytes(b"new zip")
            rename = Path.rename

            def simulate_locks(source, target):
                if source == new_archive or (source == game and target == stage):
                    raise PermissionError("in use")
                return rename(source, target)

            with patch.object(Path, "rename", simulate_locks):
                with self.assertRaisesRegex(packager.PackagingError, "Previous output retained"):
                    packager.publish([(stage, game), (new_archive, archive)], True)
            self.assertEqual(archive.read_bytes(), b"old zip")
            self.assertTrue((game / "new").is_file())
            self.assertEqual(len(list(root.glob(".package-*.previous/old"))), 1)
