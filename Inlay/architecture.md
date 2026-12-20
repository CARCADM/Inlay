# Inlay architecture and C++ standards

This is the user-controlled architectural contract for Inlay. Read the current file before every development task. Apply it to new and changed code. Existing conventions listed here preserve compatibility, and unrelated code stays outside the scope of a change. Only change this file when the user explicitly requests an edit to it. If a task conflicts with a requirement, identify the specific conflict and ask the user how to proceed before implementing the conflicting change.

## Project layout and dependencies

| Directory | Responsibilities |
| --- | --- |
| `Engine/` | Window and application lifecycle, input and events, time, shared vectors, transforms and math |
| `Renderer/` | Renderers and viewers, GPU resources, shaders, textures, material properties and graphics state |
| `Physics/` | Physics and collision detection. The current collision files are placeholders. |
| `project/` | Playground, scene code, assets and the public API guide |
| `_dependencies/` | Vendored third-party code |
| `build/` | Generated files |

- Keep module headers in `<Module>/header/` and implementations in `<Module>/source/`. Every module owns its `CMakeLists.txt`.
- The playground links Engine, Renderer and Physics. Renderer depends on Engine for shared types and math. Engine has no dependency on Renderer or Physics. Physics currently has no module dependencies. Keep the graph acyclic. Where a new dependency crosses a boundary, put shared code in the module that owns its purpose and declare the dependency explicitly in CMake.
- Engine's window implementation owns the platform window, context creation and selection, framebuffer viewport and clears, and buffer swaps. Keep this platform integration private. Renderer owns draw policy and graphics state exposed through `Core`, along with GPU resources and drawing operations.
- Keep scene decisions such as input bindings, camera controls and draw order in `project/`. Avoid exposing SDL and OpenGL handles in public headers. Public math types may use GLM where the current API already does.

## Names and formatting

- Use PascalCase for module directories, classes, structs, enum types and enum values. Keep existing filenames and public names stable. Match the module's established filename casing. Engine and Renderer use lowercase filenames, and Physics starts with the `Collisions` basename. Pair implementation and header basenames when both exist.
- Use lowerCamelCase for new functions, methods, parameters, locals and fields. Preserve existing PascalCase entry points such as `PollEvents` and `GetDeltaTime`. Use a trailing underscore for private data members of classes. Use uppercase names with underscores for macros and build definitions.
- Use four spaces per indent and no tabs. Place function definition braces on the next line and type and control-flow braces on the declaration line. Write multi-statement bodies on separate lines. Keep lines short enough to review comfortably and wrap long signatures or expressions at natural boundaries.
- Match the surrounding formatting when editing existing code. Keep mechanical reformatting out of functional changes.

## Headers, source and encapsulation

- Use `#pragma once` and make headers self-contained. Include what a file uses directly. Put a source file's matching header first, followed by other project and external headers. Use quoted includes for project headers and angle brackets for standard and third-party headers. Use forward declarations when an incomplete type is sufficient and appropriate.
- Declare the public interface in headers. Place nontrivial implementations in source files. Keep file-local helpers and state in an anonymous namespace. Avoid using directives in headers.
- Use each dependency's declared include directories. Keep public header basenames unique across modules so existing flat includes remain unambiguous. Avoid relative includes into neighboring modules and private implementation directories.
- Expose only the data and operations callers need. Keep responsibilities focused, validate at public boundaries, and avoid public interfaces for hypothetical features. Prefer a direct implementation until repetition or a concrete boundary justifies an abstraction.

## C++17, ownership and errors

- Use portable C++17 for first-party targets. Prefer standard containers, value semantics and existing project types. Use scoped enums for finite choices and explicit conversions for lossy or semantically distinct types. Preserve units and coordinate conventions at API boundaries.
- Make read-only operations `const` and initialize state at declaration or construction. Use `noexcept` only where the implementation can honor it. Use references for required borrowed objects and pointers for optional borrowed objects. Document the lifetime of borrowed values that survive the call.
- Use RAII for memory, native handles and GPU resources. Prefer automatic storage and `std::unique_ptr` for exclusive ownership. Use `std::shared_ptr` only for genuinely shared lifetimes. Pair acquisition with release, including partial construction and failures. Release GPU resources before destroying the last window and keep windowing and rendering on the main thread.
- Use exceptions for invalid API arguments or failed operations that cannot produce a usable result, following the existing `std::invalid_argument`, `std::logic_error` and `std::runtime_error` conventions. Use documented return values for expected conditions such as an unavailable framebuffer. Include enough context to diagnose a failure. Catch at boundaries that can recover or report the failure. Report fatal playground errors once to standard error with a nonzero exit code.

## Performance and dependencies

- Start with readable data structures and algorithms. Measure representative workloads before optimizing. Prefer reducing avoidable work, copies and allocations in proven hot paths. Preserve error handling and resource cleanup when optimizing.
- Add sources to their owning CMake target. The root sets the language standard, provides third-party targets and links the executable. Use target-scoped settings. Use `PUBLIC` for requirements needed by consumers of public headers and `PRIVATE` for implementation details. Keep project dependencies explicit and avoid global include directories or compiler flags.
- Reuse existing code and dependencies where practical. Introduce a dependency only for a concrete requirement and document why it belongs in the owning module. Avoid general-purpose frameworks, extension points and speculative interfaces without a current use.

## Documentation and verification

- Put caller-facing behavior in public header comments, including units, preconditions, ownership, thread constraints and failure behavior when relevant. Use implementation comments for decisions and invariants that the code alone cannot explain.
- Update the API guide when public behavior changes and the README when build, layout or runtime instructions change. Keep examples aligned with the actual API.
- Configure and build with the existing toolchain after changes. Exercise affected behavior through its normal entry point where practical. Add focused regression coverage when existing checks would miss a concrete failure.
