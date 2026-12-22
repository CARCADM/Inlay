cmake_minimum_required(VERSION 3.16)
project(GameLauncher LANGUAGES C CXX)

find_package(Inlay CONFIG REQUIRED)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build the Windows x64 runtime from a Visual Studio x64 developer shell")
endif()

# Compile the VM and the packaging compiler from exactly the same stock Lua sources.
set(dependencies "${CMAKE_CURRENT_SOURCE_DIR}/../_dependencies")
set(lua "${dependencies}/lua-5.4.8")
add_library(LuaRuntime STATIC
    ${lua}/src/lapi.c       ${lua}/src/lauxlib.c   ${lua}/src/lbaselib.c
    ${lua}/src/lcode.c      ${lua}/src/lcorolib.c  ${lua}/src/lctype.c
    ${lua}/src/ldblib.c     ${lua}/src/ldebug.c    ${lua}/src/ldo.c
    ${lua}/src/ldump.c      ${lua}/src/lfunc.c     ${lua}/src/lgc.c
    ${lua}/src/linit.c      ${lua}/src/liolib.c    ${lua}/src/llex.c
    ${lua}/src/lmathlib.c   ${lua}/src/lmem.c      ${lua}/src/loadlib.c
    ${lua}/src/lobject.c    ${lua}/src/lopcodes.c  ${lua}/src/loslib.c
    ${lua}/src/lparser.c    ${lua}/src/lstate.c    ${lua}/src/lstring.c
    ${lua}/src/lstrlib.c    ${lua}/src/ltable.c    ${lua}/src/ltablib.c
    ${lua}/src/ltm.c        ${lua}/src/lundump.c   ${lua}/src/lutf8lib.c
    ${lua}/src/lvm.c        ${lua}/src/lzio.c
)
target_include_directories(LuaRuntime PUBLIC "${lua}/src")
add_executable(luac "${lua}/src/luac.c")
target_link_libraries(luac PRIVATE LuaRuntime)

add_executable(Launcher
    source/main.cpp
    source/bindings.cpp
    source/bindingValues.cpp
    source/engineBindings.cpp
)
target_include_directories(Launcher PRIVATE header)
target_link_libraries(Launcher PRIVATE Inlay::Inlay LuaRuntime)
target_compile_features(Launcher PRIVATE cxx_std_17)
set_target_properties(Launcher PROPERTIES CXX_EXTENSIONS OFF)
install(TARGETS Launcher luac RUNTIME DESTINATION .)
install(FILES "$<TARGET_FILE:Inlay::Inlay>" DESTINATION .)

# App-local x64 release dependencies of Inlay.dll, Launcher.exe and luac.exe.
file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" redist)
file(GLOB crt "${redist}/x64/Microsoft.VC*.CRT")
foreach(dll msvcp140.dll msvcp140_2.dll vcruntime140.dll vcruntime140_1.dll)
    if(NOT EXISTS "${crt}/${dll}")
        message(FATAL_ERROR "Missing ${dll}. Check the x64 VC++ redistributables under ${redist}")
    endif()
    install(FILES "${crt}/${dll}" DESTINATION .)
endforeach()

# Bundle the importer and supporting library notices as one manifest entry.
set(assimpNotices "")
foreach(notice IN ITEMS LICENSE contrib/zlib/LICENSE contrib/openddlparser/LICENSE
                        contrib/utf8cpp/doc/LICENSE contrib/clipper/License.txt)
    file(READ "${dependencies}/assimp/${notice}" contents)
    string(APPEND assimpNotices "${notice}\n\n${contents}\n\n")
endforeach()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/Assimp.txt" "${assimpNotices}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/Assimp.txt" DESTINATION Licenses)
install(FILES "${dependencies}/JoltPhysics/LICENSE" DESTINATION Licenses RENAME Jolt.txt)
install(FILES "${lua}/LICENSE.txt" DESTINATION Licenses RENAME Lua.txt)
install(FILES "${dependencies}/SDL/LICENSE.txt" DESTINATION Licenses RENAME SDL.txt)
install(FILES "${dependencies}/glm/copying.txt" DESTINATION Licenses RENAME GLM.txt)
install(FILES "${dependencies}/glad/LICENSE" DESTINATION Licenses RENAME GLAD.txt)

# Bind this compiler to this launcher and reject partial or mixed runtime kits.
install(CODE [[
    set(manifest "")
    foreach(path IN LISTS CMAKE_INSTALL_MANIFEST_FILES)
        file(RELATIVE_PATH name "${CMAKE_INSTALL_PREFIX}" "${path}")
        file(SHA256 "${path}" hash)
        string(APPEND manifest "${hash}  ${name}\n")
    endforeach()
    file(WRITE "${CMAKE_INSTALL_PREFIX}/runtime.sha256" "${manifest}")
]])
