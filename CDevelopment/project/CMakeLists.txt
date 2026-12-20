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
endif()
