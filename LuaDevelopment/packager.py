"""Build a Windows game from a Lua project and a prebuilt runtime kit."""

from __future__ import annotations

import argparse
import hashlib
import logging
import os
from pathlib import Path
import re
import shutil
import stat
import struct
import subprocess
import tempfile
import uuid
import zipfile


RUNTIME = Path(__file__).resolve().parent / "Runtime"
LUA_VERSION = "Lua 5.4.8"
# Stock Lua 5.4 binary header, 32-bit instructions, x64 integer and double markers.
BYTECODE_HEADER = b"\x1bLua\x54\x00\x19\x93\r\n\x1a\n\x04\x08\x08" + struct.pack("<qd", 0x5678, 370.5)
ENGINE_DLL = "Inlay.dll"
# Existing exports can be replaced by --overwrite after an SDK upgrade.
DISTRIBUTION_DLLS = (ENGINE_DLL, "AtlasEngine.dll")
RUNTIME_FILES = (
    "Launcher.exe", "luac.exe", ENGINE_DLL, "msvcp140.dll", "msvcp140_2.dll",
    "vcruntime140.dll", "vcruntime140_1.dll", "Licenses/Lua.txt", "Licenses/SDL.txt",
    "Licenses/GLM.txt", "Licenses/GLAD.txt", "Licenses/Jolt.txt", "Licenses/Assimp.txt",
)
OUTPUT_DIRECTORIES = {"build", "builds", "dist", "out", "debug", "release"}
SKIP_DIRECTORIES = {"node_modules", "__pycache__", "cache", "cmakefiles", "temp", "tmp"}
SKIP_FILES = {
    "cmakelists.txt", "cmakecache.txt", "makefile", "build.ninja", "compile_commands.json",
    "install_manifest.txt", "thumbs.db", "desktop.ini", "packager.py",
}
SKIP_EXTENSIONS = {
    ".luac", ".exe", ".dll", ".lib", ".pdb", ".ilk", ".exp", ".o", ".a", ".so",
    ".cpp", ".c", ".hpp", ".h", ".py", ".pyc", ".bat", ".cmd", ".ps1", ".sh",
    ".cmake", ".sln", ".slnx", ".vcxproj", ".user", ".code-workspace", ".suo", ".log",
    ".tmp", ".temp", ".bak", ".swp", ".swo", ".cache", ".md",
}


class PackagingError(Exception):
    """An actionable project, runtime or distribution error."""


def digest(path: Path) -> str:
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(block)
    return result.hexdigest()


def reject_link(path: Path) -> None:
    try:
        info = path.lstat()
    except FileNotFoundError:
        return
    attributes = getattr(info, "st_file_attributes", 0)
    if stat.S_ISLNK(info.st_mode) or attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise PackagingError(f"Links and junctions are unsupported: {path}")


def checked_path(path: Path) -> Path:
    absolute = Path(os.path.abspath(path))
    for component in (*reversed(absolute.parents), absolute):
        reject_link(component)
    return absolute.resolve()


def validate_name(name: str) -> None:
    device = re.fullmatch(r"CON|PRN|AUX|NUL|(?:COM|LPT)[1-9¹²³]", name.split(".")[0].rstrip(), re.I)
    if (not name or name.endswith((" ", ".")) or device or
            re.search(r'[<>:"/\\|?*\x00-\x1f]', name)):
        raise PackagingError(f"Invalid Windows filename: {name!r}")


def is_distribution(folder: Path) -> bool:
    for name in (*DISTRIBUTION_DLLS, "Main.lua", "Main.luac"):
        reject_link(folder / name)
    return (any((folder / dll).is_file() for dll in DISTRIBUTION_DLLS) and
            any((folder / entry).is_file() for entry in ("Main.lua", "Main.luac")))


def is_game_archive(path: Path, project_name: str | None = None) -> bool:
    # Distinguish previous game builds from ZIP assets without extracting either.
    try:
        with zipfile.ZipFile(path) as archive:
            names = set(archive.namelist())
    except zipfile.BadZipFile:
        return False
    for name in names:
        folder, _, filename = name.rpartition("/")
        if filename not in DISTRIBUTION_DLLS or (project_name is not None and folder != project_name):
            continue
        prefix = folder + "/" if folder else ""
        if prefix + "Main.lua" in names or prefix + "Main.luac" in names:
            return True
    return False


def validate_output(project: Path, output: Path, targets: list[Path], overwrite: bool) -> None:
    if output.is_relative_to(project) or output.is_relative_to(RUNTIME):
        raise PackagingError("Choose an output root outside the project and Runtime directories")
    if output.exists() and not output.is_dir():
        raise PackagingError(f"Output root must be a directory: {output}")
    for target in targets:
        resolved = checked_path(target)
        if any(path.is_relative_to(resolved) for path in (project, RUNTIME, Path(__file__).resolve())):
            raise PackagingError(f"Output would replace the project or packaging tools: {target}")
        if not target.exists():
            continue
        if not overwrite:
            raise PackagingError(f"{target} already exists. Use --overwrite to replace it")
        if target == targets[0]:
            if not target.is_dir() or (any(target.iterdir()) and not is_distribution(target)):
                raise PackagingError(f"Refusing to replace an unrelated directory or file: {target}")
        elif not target.is_file() or not is_game_archive(target, project.name):
            raise PackagingError(f"Refusing to replace an unrelated ZIP archive: {target}")


def run_compiler(arguments: list[str], directory: Path, label: str) -> str:
    result = subprocess.run(
        [str(RUNTIME / "luac.exe"), *arguments], cwd=directory, stdin=subprocess.DEVNULL,
        capture_output=True, text=True, errors="replace", check=False,
    )
    if result.returncode:
        detail = (result.stderr or result.stdout).strip() or f"exit code {result.returncode}"
        raise PackagingError(f"Lua compiler failed for {label}: {detail}")
    return result.stdout


def validate_runtime() -> dict[Path, str]:
    checked_path(RUNTIME)
    manifest = RUNTIME / "runtime.sha256"
    reject_link(manifest)
    if not manifest.is_file():
        raise PackagingError(f"Missing {manifest}. Place the complete runtime kit beside packager.py")
    hashes = {}
    for line in manifest.read_text(encoding="utf-8").splitlines():
        checksum, _, name = line.partition("  ")
        if name not in RUNTIME_FILES or name in hashes:
            raise PackagingError(f"Unexpected runtime manifest entry {name!r}. Refresh the Runtime kit")
        hashes[name] = checksum
    for name in RUNTIME_FILES:
        path = checked_path(RUNTIME / name)
        if not path.is_file():
            raise PackagingError(f"Missing required runtime file: {path}")
        if digest(path) != hashes.get(name):
            raise PackagingError(f"Mismatched {path}. Restore the matching launcher and compiler kit")
    version = run_compiler(["-v"], RUNTIME, "version check")
    if not version.startswith(LUA_VERSION + " "):
        raise PackagingError(f"Expected {LUA_VERSION} compiler, got {version.strip()!r}")
    return {Path(name): checksum for name, checksum in hashes.items() if name != "luac.exe"}


def discover(project: Path) -> tuple[list[Path], list[Path], list[Path]]:
    scripts, assets, folders = [], [], []

    def visit(folder: Path) -> None:
        for path in sorted(folder.iterdir()):
            reject_link(path)
            name = path.name.casefold()
            if name.startswith(".") or name.endswith(("~", ".vcxproj.filters")):
                continue
            relative = path.relative_to(project)
            validate_name(path.name)
            if path.is_dir():
                in_assets = relative.parts[0].casefold() == "assets"
                if not in_assets and (name in SKIP_DIRECTORIES or name.startswith("cmake-build-")):
                    continue
                if (folder == project and name in OUTPUT_DIRECTORIES) or is_distribution(path):
                    continue
                folders.append(relative)
                visit(path)
                continue
            if not path.is_file():
                raise PackagingError(f"Expected a regular file: {path}")
            extension = path.suffix.casefold()
            if extension == ".zip" and is_game_archive(path):
                continue
            if extension == ".lua":
                with path.open("rb") as stream:
                    prefix = stream.read(1)
                if prefix == b"\x1b":
                    raise PackagingError(f"Expected Lua source, found binary data in {relative}")
                if relative == Path("Main.lua") and not prefix:
                    raise PackagingError("Main.lua is empty. Supply a Lua application configuration")
                scripts.append(relative)
            elif name not in SKIP_FILES and extension not in SKIP_EXTENSIONS:
                assets.append(relative)

    visit(project)
    if Path("Main.lua") not in scripts:
        raise PackagingError(f"Missing Main.lua entry point in {project}")
    return scripts, assets, folders


def validate_layout(files: list[Path], folders: list[Path]) -> None:
    # Check file/directory conflicts and case-only collisions before writing anything.
    seen = set()
    for path in folders + files:
        key = str(path).casefold()
        if key in seen:
            raise PackagingError(f"Conflicting distribution path: {path}")
        seen.add(key)
    file_keys = {str(path).casefold() for path in files}
    for path in files:
        if any(str(parent).casefold() in file_keys for parent in path.parents):
            raise PackagingError(f"A file blocks the output directory for {path}")


def compile_scripts(project: Path, scripts: dict[Path, Path], work: Path, stage: Path, debug: bool) -> None:
    logging.info("Checking Lua source" if debug else "Compiling stripped Lua bytecode")
    # Fixed scratch names keep the Windows compiler's narrow argv independent of project paths.
    source = work / "input.lua"
    compiled = work / "output.luac"
    for relative, destination in scripts.items():
        shutil.copyfile(project / relative, source)
        target = stage / destination
        if debug:
            run_compiler(["-p", source.name], work, relative.as_posix())
            source.rename(target)
        else:
            run_compiler(["-s", "-o", compiled.name, source.name], work, relative.as_posix())
            with compiled.open("rb") as stream:
                if stream.read(len(BYTECODE_HEADER)) != BYTECODE_HEADER:
                    raise PackagingError(f"Incompatible Lua bytecode for {relative}. Refresh the Runtime kit")
            compiled.rename(target)
        logging.info("%s %s", "Checked" if debug else "Compiled", relative.as_posix())


def copy_runtime(stage: Path, runtime: dict[Path, str], executable: Path) -> None:
    logging.info("Copying runtime dependencies")
    for relative in runtime:
        target = stage / (executable if relative == Path("Launcher.exe") else relative)
        target.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(RUNTIME / relative, target)


def validate_distribution(stage: Path, expected: set[Path], debug: bool) -> None:
    logging.info("Validating distribution")
    actual = {path.relative_to(stage) for path in stage.rglob("*") if path.is_file()}
    if actual != expected:
        raise PackagingError(f"Missing or unexpected distribution files: {actual ^ expected}")
    if not debug and any(path.suffix.lower() == ".lua" for path in actual):
        raise PackagingError("Raw Lua source found in release")


def create_archive(stage: Path, archive: Path, name: str) -> None:
    logging.info("Creating ZIP archive")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, strict_timestamps=False) as output:
        for path in sorted(stage.rglob("*")):
            output.write(path, (Path(name) / path.relative_to(stage)).as_posix())
    with zipfile.ZipFile(archive) as check:
        bad_file = check.testzip()
        if bad_file:
            raise PackagingError(f"ZIP validation failed for {bad_file}")


def publish(items: list[tuple[Path, Path]], overwrite: bool) -> None:
    # Use same-volume renames. Keep backups outside the temporary directory so
    # even a failed rollback cannot cause cleanup to delete the last good build.
    backups = []
    installed = []
    try:
        for staged, final in items:
            reject_link(final)
            if final.exists():
                if not overwrite:
                    raise PackagingError(f"Output appeared during the build: {final}")
                backup = final.with_name(f".package-{uuid.uuid4().hex}.previous")
                final.rename(backup)
                backups.append((backup, final))
            staged.rename(final)
            installed.append((staged, final))
    except BaseException as error:
        # A locked game must not prevent restoration of its previous ZIP (or vice versa).
        failures = []
        for staged, final in reversed(installed):
            try:
                final.rename(staged)
            except OSError as failure:
                failures.append(f"Could not move new output {final}: {failure}")
        for backup, final in reversed(backups):
            try:
                backup.rename(final)
            except OSError as failure:
                failures.append(f"Previous output retained at {backup}: {failure}")
        if failures:
            raise PackagingError(f"Publish failed: {error}\n" + "\n".join(failures)) from error
        raise
    for backup, _ in backups:
        try:
            if backup.is_dir():
                shutil.rmtree(backup)
            else:
                backup.unlink()
        except OSError as error:
            logging.warning("Build published. Could not finish removing backup %s: %s", backup, error)


def package(args: argparse.Namespace) -> None:
    project = checked_path(args.project)
    output = checked_path(args.output)
    if not project.is_dir():
        raise PackagingError(f"Project directory does not exist: {project}")
    validate_name(project.name)
    name = args.name if args.name is not None else project.name
    validate_name(name)
    if name.casefold() == "luac":
        raise PackagingError("The name luac is reserved for the compiler. Choose a different --name")
    executable = Path(name + ".exe")
    destination = output / project.name
    targets = [destination]
    if args.zip:
        targets.append(output / (project.name + ".zip"))

    logging.info("Packaging %s (%s)", project, "Debug" if args.debug else "Release")
    logging.info("Validating project and runtime")
    validate_output(project, output, targets, args.overwrite)
    sources, assets, folders = discover(project)
    runtime = validate_runtime()
    # Validate the entry before creating output. -p parses without executing the chunk.
    run_compiler(["-p", "Main.lua"], project, "Main.lua")
    scripts = {path: path if args.debug else path.with_suffix(".luac") for path in sources}
    native = {executable if path == Path("Launcher.exe") else path: sha for path, sha in runtime.items()}
    files = [*scripts.values(), *native, *assets]
    validate_layout(files, folders)

    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".package-", dir=output) as temporary:
        work = Path(temporary)
        stage = work / "game"
        stage.mkdir()
        for folder in folders:
            (stage / folder).mkdir()
        compile_scripts(project, scripts, work, stage, args.debug)
        copy_runtime(stage, runtime, executable)
        logging.info("Copying assets")
        for relative in assets:
            shutil.copyfile(project / relative, stage / relative)
        validate_distribution(stage, set(files), args.debug)
        for relative, checksum in native.items():
            if digest(stage / relative) != checksum:
                raise PackagingError(f"Runtime copy failed validation: {relative}")
        for relative in assets + (sources if args.debug else []):
            if digest(stage / relative) != digest(project / relative):
                raise PackagingError(f"Resource copy failed validation: {relative}")

        items = [(stage, destination)]
        if args.zip:
            archive = work / "game.zip"
            create_archive(stage, archive, project.name)
            items.append((archive, targets[1]))
        validate_output(project, output, targets, args.overwrite)
        publish(items, args.overwrite)

    print("[SUCCESS] Build completed")
    for path in targets:
        print(f"[INFO] Output: {path}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path, help="Game directory containing Main.lua")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--release", action="store_true", help="Compile stripped bytecode (default)")
    mode.add_argument("--debug", action="store_true", help="Check syntax and preserve source files")
    parser.add_argument("--output", type=Path, default=Path("Builds"), help="Output root (default: Builds)")
    parser.add_argument("--name", help="Executable name without .exe (defaults to the project folder name)")
    parser.add_argument("--zip", action="store_true", help="Also create a ZIP of the game folder")
    parser.add_argument("--overwrite", action="store_true", help="Replace an existing distribution after validation")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="[%(levelname)s] %(message)s")
    try:
        package(args)
    except (PackagingError, OSError, ValueError, zipfile.BadZipFile) as error:
        logging.error("%s", error)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
