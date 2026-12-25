# Engine regression tests

The C++ and Lua regression sources are versioned here. Run them on Windows x64 with OpenGL 4.3 core and Direct3D 11 feature level 11.0 using the external `Inlay Testing` workspaces, which contain the playgrounds, fixtures, SDK and runtime. The Hub's starter kits are for new projects.

When a versioned test changes, copy the files from `Tests/Cpp/` to `CDevelopment/tests/` and from `Tests/Lua/` to `LuaDevelopment/tests/` inside the external workspace. Merge any local test edits you want to keep. Then run the checks from `Inlay Testing/`.

```powershell
$env:INLAY_TEST_BACKEND = "OpenGL"
python -B run_checks.py --refresh-from ../Inlay/Inlay/build
$env:INLAY_TEST_BACKEND = "DX11"
python -B run_checks.py --suite lua
Remove-Item Env:INLAY_TEST_BACKEND
```

The runner refreshes binaries from the last engine build, runs both suites and keeps timestamped logs. Copy updated fixtures and Lua definitions into the testing workspace alongside matching test changes.


The C++ check target runs three processes with a test-only settings file. The first runs OpenGL and saves DX11, the second runs DX11 and saves OpenGL, and the third confirms the return to OpenGL. The equivalent arguments for `InlayChecks.exe` are `OpenGL DX11`, `DX11 OpenGL` and `OpenGL`. Start with no preference in the test's `sdk-checks/backend` folder. The suite reads rendered pixels to verify window isolation, lighting and shadows, shader derivatives, skinning, sprite reloads and MSAA.

The Lua SDK tests use `INLAY_TEST_BACKEND` to write settings inside temporary test projects. This variable only affects the tests. The restart test exercises both the source and packaged game, checking that they save independently. The packaging tests also run on each invocation.
