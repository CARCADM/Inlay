add_library(EngineRuntime OBJECT
    source/event.cpp
    source/transform.cpp
    source/util.cpp
    source/window.cpp
)
add_library(Engine::Core ALIAS EngineRuntime)
target_compile_definitions(EngineRuntime PRIVATE ENGINE_BUILD)
set_target_properties(EngineRuntime PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

# Share the public math data types independently of the engine runtime.
add_library(EngineMathTypes INTERFACE)
add_library(Engine::MathTypes ALIAS EngineMathTypes)
target_include_directories(EngineMathTypes INTERFACE header "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(EngineMathTypes INTERFACE glm::glm)

target_link_libraries(EngineRuntime
    PUBLIC Engine::MathTypes
    PRIVATE SDL3::SDL3-static glad
)
