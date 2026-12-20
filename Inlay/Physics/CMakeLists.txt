add_library(EnginePhysics OBJECT
    source/Collisions.cpp
    source/PhysicsObject.cpp
    source/PhysicsWorld.cpp
)
add_library(Engine::Physics ALIAS EnginePhysics)
target_compile_definitions(EnginePhysics PRIVATE ENGINE_BUILD)
set_target_properties(EnginePhysics PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

target_include_directories(EnginePhysics PUBLIC header)
target_link_libraries(EnginePhysics PUBLIC Engine::MathTypes PRIVATE Jolt)
