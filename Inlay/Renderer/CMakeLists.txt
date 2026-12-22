# Track edits to shader sources even in an already configured Ninja build.
function(embedStage variable filename)
    set(path "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${filename}.sisl")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    file(READ "${path}" source)
    set(${variable} "${source}" PARENT_SCOPE)
endfunction()

embedStage(unlitVertex unlit.vert)
embedStage(litVertex lit.vert)
embedStage(unlitFragment unlit.frag)
embedStage(litFragment lit.frag)
embedStage(shadowFragment shadow.frag)
embedStage(outputVertex output.vert)
embedStage(outputFragment output.frag)
embedStage(bloomFragment bloom.frag)
configure_file(header/private/builtinShaders.hpp.in generated/builtinShaders.hpp @ONLY)

add_library(EngineRenderer OBJECT
    source/assets.cpp
    source/core.cpp
    source/framebuffer.cpp
    source/light.cpp
    source/model.cpp
    source/occlusion.cpp
    source/renderer.cpp
    source/shader.cpp
    source/shaderCache.cpp
    source/sislShader.cpp
    source/storageBuffer.cpp
    source/texture.cpp
)
add_library(Engine::Renderer ALIAS EngineRenderer)
# Keep file-format compatibility at the build boundary.
string(TOLOWER "${PROJECT_NAME}" shaderExtension)
target_compile_definitions(EngineRenderer PRIVATE
    ENGINE_BUILD
    ENGINE_SHADER_EXTENSION=".${shaderExtension}"
    LEGACY_SHADER_EXTENSION=".atlas"
    LEGACY_LIGHT_BLOCK="AtlasLights"
)
set_target_properties(EngineRenderer PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

target_include_directories(EngineRenderer
    PUBLIC header
    PRIVATE "${ENGINE_DEPENDENCIES_DIR}/stb" "${CMAKE_CURRENT_BINARY_DIR}/generated"
)
target_link_libraries(EngineRenderer
    PUBLIC Engine::Core
    PRIVATE glad OpenGL::GL SiSL::Compiler assimp::assimp
)
if(WIN32)
    target_link_libraries(EngineRenderer PRIVATE bcrypt)
endif()

