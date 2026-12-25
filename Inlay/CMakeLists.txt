cmake_minimum_required(VERSION 3.20)
project(Inlay LANGUAGES C CXX)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
find_package(OpenGL REQUIRED)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(_dependencies/SDL EXCLUDE_FROM_ALL)

set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)
add_subdirectory(_dependencies/glm EXCLUDE_FROM_ALL)

add_library(glad STATIC _dependencies/glad/src/gl.c)
target_include_directories(glad PUBLIC _dependencies/glad/include)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(ENGINE_DEPENDENCIES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/_dependencies")

# Scope Jolt's generic build options to its own directory. Keep the x64 baseline
# and use the same dynamic MSVC runtime as the engine DLL.
function(addEngineJolt)
    foreach(option IN ITEMS BUILD_SHARED_LIBS USE_STATIC_MSVC_RUNTIME_LIBRARY ENABLE_INSTALL
            INTERPROCEDURAL_OPTIMIZATION OVERRIDE_CXX_FLAGS ENABLE_ALL_WARNINGS GENERATE_DEBUG_SYMBOLS
            DEBUG_RENDERER_IN_DEBUG_AND_RELEASE PROFILER_IN_DEBUG_AND_RELEASE FLOATING_POINT_EXCEPTIONS_ENABLED
            USE_SSE4_1 USE_SSE4_2 USE_AVX USE_AVX2 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
        set(${option} OFF)
    endforeach()
    set(CPP_RTTI_ENABLED ON)
    set(CPP_EXCEPTIONS_ENABLED ON)
    add_subdirectory(_dependencies/JoltPhysics/Build EXCLUDE_FROM_ALL)
endfunction()
addEngineJolt()

set(ENGINE_SISL_COMPILER_DIR "${ENGINE_DEPENDENCIES_DIR}/SiSL"
    CACHE PATH "SiSL Compiler module, optionally pointing at the standalone checkout")
add_subdirectory("${ENGINE_SISL_COMPILER_DIR}" sisl EXCLUDE_FROM_ALL)

# Assimp 5.4.3 is private to the renderer. Build the OBJ and glTF importers.
function(addEngineAssimp)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    foreach(option IN ITEMS BUILD_SHARED_LIBS ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT
            ASSIMP_BUILD_TESTS ASSIMP_BUILD_ASSIMP_TOOLS ASSIMP_INSTALL ASSIMP_WARNINGS_AS_ERRORS)
        set(${option} OFF)
    endforeach()
    set(ASSIMP_NO_EXPORT ON)
    set(ASSIMP_BUILD_OBJ_IMPORTER ON)
    set(ASSIMP_BUILD_GLTF_IMPORTER ON)
    set(ASSIMP_BUILD_ZLIB ON)
    add_subdirectory(_dependencies/assimp EXCLUDE_FROM_ALL)
endfunction()
addEngineAssimp()

add_subdirectory(Engine)
add_subdirectory(Renderer)
add_subdirectory(Physics)
add_subdirectory(Gameplay)

add_library(${PROJECT_NAME} SHARED)
target_link_libraries(${PROJECT_NAME} PRIVATE
    Engine::Core Engine::Renderer Engine::OpenGL Engine::DX11 Engine::Physics Engine::Gameplay
)
target_compile_features(${PROJECT_NAME} PUBLIC cxx_std_17)
target_include_directories(${PROJECT_NAME} PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Engine/header>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Renderer/header>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Physics/header>"
    "$<BUILD_INTERFACE:${ENGINE_DEPENDENCIES_DIR}/glm>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Gameplay/header>"
    "$<INSTALL_INTERFACE:include>"
)
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

install(TARGETS ${PROJECT_NAME} EXPORT ${PROJECT_NAME}Targets
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)
install(DIRECTORY include/ Engine/header/ Renderer/header/ Physics/header/ Gameplay/header/
    DESTINATION include FILES_MATCHING PATTERN "*.hpp" PATTERN "windowpresentation.hpp" EXCLUDE
    PATTERN "private" EXCLUDE
)
install(DIRECTORY _dependencies/glm/glm DESTINATION include
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.inl" PATTERN "*.h"
)
install(FILES _dependencies/glm/copying.txt DESTINATION share/${PROJECT_NAME}/licenses RENAME GLM.txt)
install(FILES _dependencies/SDL/LICENSE.txt DESTINATION share/${PROJECT_NAME}/licenses RENAME SDL.txt)
install(FILES _dependencies/JoltPhysics/LICENSE DESTINATION share/${PROJECT_NAME}/licenses RENAME Jolt.txt)
install(EXPORT ${PROJECT_NAME}Targets NAMESPACE ${PROJECT_NAME}:: FILE ${PROJECT_NAME}Config.cmake
    DESTINATION lib/cmake/${PROJECT_NAME}
)
