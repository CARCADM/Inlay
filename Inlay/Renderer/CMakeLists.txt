# Track edits to shader sources even in an already configured Ninja build.
function(embedStage variable filename)
    set(path "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${filename}.sisl")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    file(READ "${path}" source)
    set(${variable} "${source}" PARENT_SCOPE)
endfunction()

set(skinSource "${CMAKE_CURRENT_SOURCE_DIR}/shaders/skin.comp.glsl")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${skinSource}")
file(READ "${skinSource}" skinCompute)
embedStage(unlitVertex unlit.vert)
embedStage(litVertex lit.vert)
embedStage(unlitFragment unlit.frag)
embedStage(litFragment lit.frag)
embedStage(shadowFragment shadow.frag)
embedStage(outputVertex output.vert)
embedStage(outputFragment output.frag)
embedStage(bloomFragment bloom.frag)
configure_file(header/private/builtinShaders.hpp.in generated/builtinShaders.hpp @ONLY)
configure_file(header/private/opengl/skinShader.hpp.in generated/opengl/skinShader.hpp @ONLY)

add_library(EngineRenderer OBJECT
    source/assets.cpp
    source/backend.cpp
    source/binaryCache.cpp
    source/core.cpp
    source/framebuffer.cpp
    source/light.cpp
    source/model.cpp
    source/occlusion.cpp
    source/renderer.cpp
    source/shader.cpp
    source/sislShader.cpp
    source/texture.cpp
)
add_library(Engine::Renderer ALIAS EngineRenderer)
# Keep file-format compatibility at the build boundary.
string(TOLOWER "${PROJECT_NAME}" shaderExtension)
target_compile_definitions(EngineRenderer PRIVATE
    ENGINE_BUILD
    ENGINE_SHADER_EXTENSION=".${shaderExtension}"
    LEGACY_SHADER_EXTENSION=".atlas"
)
set_target_properties(EngineRenderer PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

target_include_directories(EngineRenderer
    PUBLIC header
    PRIVATE "${ENGINE_DEPENDENCIES_DIR}/stb" "${CMAKE_CURRENT_BINARY_DIR}/generated"
)
target_link_libraries(EngineRenderer
    PUBLIC Engine::Core
    PRIVATE assimp::assimp bcrypt SiSL::Compiler
)

# Keep native graphics headers and device libraries private to each backend.
add_library(EngineOpenGL OBJECT
    source/opengl/depthSource.cpp
    source/opengl/draw.cpp
    source/opengl/geometry.cpp
    source/opengl/image.cpp
    source/opengl/program.cpp
    source/opengl/settings.cpp
    source/opengl/shaderCache.cpp
    source/opengl/storageBuffer.cpp
    source/opengl/target.cpp
)
add_library(Engine::OpenGL ALIAS EngineOpenGL)
target_compile_definitions(EngineOpenGL PRIVATE ENGINE_BUILD LEGACY_LIGHT_BLOCK="AtlasLights")
set_target_properties(EngineOpenGL PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(EngineOpenGL PRIVATE
    header "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_BINARY_DIR}/generated/opengl"
)
target_link_libraries(EngineOpenGL PRIVATE Engine::Core glad OpenGL::GL)

add_library(EngineDX11 OBJECT
    source/dx11/program.cpp
    source/dx11/resources.cpp
    source/dx11/draw.cpp
    source/dx11/target.cpp
)
add_library(Engine::DX11 ALIAS EngineDX11)
target_compile_definitions(EngineDX11 PRIVATE ENGINE_BUILD NOMINMAX)
target_include_directories(EngineDX11 PRIVATE header "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(EngineDX11 PRIVATE Engine::Core d3d11 dxgi d3dcompiler dxguid)
