cmake_minimum_required(VERSION 3.20)
project(Game LANGUAGES CXX)

find_package(Inlay CONFIG REQUIRED)

add_executable(Game main.cpp)
target_link_libraries(Game PRIVATE Inlay::Inlay)
target_include_directories(Game PRIVATE include)
target_compile_definitions(Game PRIVATE GAME_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
set_target_properties(Game PROPERTIES CXX_EXTENSIONS OFF)

# Keep the DLL next to the executable even after an SDK-only update.
add_custom_target(CopyInlayRuntime
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Inlay::Inlay>" "${CMAKE_CURRENT_BINARY_DIR}"
    VERBATIM
)
add_dependencies(Game CopyInlayRuntime)
