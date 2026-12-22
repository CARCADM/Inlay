cmake_minimum_required(VERSION 3.16)
project(Playground LANGUAGES CXX)

find_package(Inlay CONFIG REQUIRED)

add_executable(Playground main.cpp lighting.cpp)
target_link_libraries(Playground PRIVATE Inlay::Inlay)
target_compile_definitions(Playground PRIVATE PLAYGROUND_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
set_target_properties(Playground PROPERTIES
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>"
)

if(WIN32)
    # Refresh the runtime even if only the SDK's DLL changed between builds.
    set(playground_runtime_dir "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
    add_custom_target(CopyInlayRuntime
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${playground_runtime_dir}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:Inlay::Inlay>" "${playground_runtime_dir}"
        VERBATIM
    )
    add_dependencies(Playground CopyInlayRuntime)

    # The optional SDK checks use pixel readback and write a test image in the build tree.
    add_executable(InlayChecks EXCLUDE_FROM_ALL ../tests/regression.cpp)
    target_link_libraries(InlayChecks PRIVATE Inlay::Inlay opengl32)
    set_target_properties(InlayChecks PROPERTIES
        CXX_EXTENSIONS OFF
        RUNTIME_OUTPUT_DIRECTORY "${playground_runtime_dir}"
    )
    target_compile_definitions(InlayChecks PRIVATE SDK_CHECK_DIR="${CMAKE_CURRENT_BINARY_DIR}/sdk-checks")
    add_dependencies(InlayChecks CopyInlayRuntime)
    add_custom_target(check
        COMMAND "${CMAKE_COMMAND}" -E make_directory sdk-checks
        COMMAND InlayChecks
        DEPENDS InlayChecks
        VERBATIM
    )
endif()
