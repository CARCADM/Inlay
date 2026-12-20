"""Assemble clean developer kits without copying either local scene or its build output."""

from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
KITS = {
    "CDevelopment": {
        "files": ["README.md", "LICENSE", "api.md", "SDK/bin/Inlay.dll", "SDK/lib/Inlay.lib",
                  "SDK/include", "SDK/lib/cmake/Inlay"],
        "starter": ["build.bat", "project/CMakeLists.txt", "project/main.cpp"],
        "folders": ["include", "src"],
    },
    "LuaDevelopment": {
        "files": ["README.md", "LICENSE", "api.md", "packager.py", "setup.bat", ".luarc.json", "Definitions/Inlay.lua",
                  ".vscode/extensions.json", ".vscode/settings.json", ".vscode/tasks.json",
                  "Runtime/runtime.sha256"],
        "starter": ["project/Main.lua"],
        "folders": ["assets/scripts"],
    },
}


def runtime_files():
    runtime = ROOT / "LuaDevelopment/Runtime"
    for line in (runtime / "runtime.sha256").read_text(encoding="utf-8").splitlines():
        digest, name = line.split(maxsplit=1)
        if sha256((runtime / name).read_bytes()).hexdigest() != digest:
            raise ValueError(f"Lua runtime checksum mismatch for {name}")
        yield name


def build_archive(destination, kit, options, runtime):
    source = ROOT / kit
    with ZipFile(destination, "w", compression=ZIP_DEFLATED) as archive:
        for name in options["files"]:
            item = source / name
            if item.is_dir():
                for path in sorted(item.rglob("*")):
                    if path.is_file() and path.suffix in {".h", ".hpp", ".inl", ".cmake"}:
                        archive.write(path, path.relative_to(ROOT))
            else:
                archive.write(item, item.relative_to(ROOT))
        archive.write(ROOT / "LICENSE", f"{kit}/LICENSE-MPL-2.0")
        for name in runtime:
            if kit == "CDevelopment" and name in {"Launcher.exe", "luac.exe", "Inlay.dll", "Licenses/Lua.txt"}:
                continue
            path = source / "Runtime" / name
            if path.read_bytes() != (ROOT / "LuaDevelopment/Runtime" / name).read_bytes():
                raise ValueError(f"Runtime mismatch for {path}")
            archive.write(path, path.relative_to(ROOT))
        for name in options["starter"]:
            archive.write(source / "starter" / name, f"{kit}/{name}")
        for folder in ["assets/shaders", "assets/textures", *options["folders"]]:
            archive.writestr(f"{kit}/project/{folder}/", b"")

    with ZipFile(destination) as archive:
        damaged = archive.testzip()
        if damaged:
            raise ValueError(f"Corrupt archive entry {damaged}")


def main():
    runtime = list(runtime_files())
    if (ROOT / "CDevelopment/SDK/bin/Inlay.dll").read_bytes() != (
            ROOT / "LuaDevelopment/Runtime/Inlay.dll").read_bytes():
        raise ValueError("Refresh both developer runtimes from the same Inlay build")
    with TemporaryDirectory(dir=ROOT) as directory:
        for kit, options in KITS.items():
            build_archive(Path(directory) / f"{kit}.zip", kit, options, runtime)
        for kit in KITS:
            output = ROOT / f"{kit}.zip"
            (Path(directory) / output.name).replace(output)
            print(output)


if __name__ == "__main__":
    main()
