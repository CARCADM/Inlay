add_library(SislCompiler STATIC
    source/lexer.cpp
    source/parser.cpp
    source/semantic.cpp
    source/types.cpp
    source/codegen.cpp
    source/compiler.cpp
    source/binary.cpp
)
add_library(SiSL::Compiler ALIAS SislCompiler)
set_target_properties(SislCompiler PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME Compiler)
target_compile_features(SislCompiler PUBLIC cxx_std_17)
target_include_directories(SislCompiler PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/header>"
    "$<INSTALL_INTERFACE:include/sisl>")
if(WIN32)
    target_link_libraries(SislCompiler PRIVATE d3dcompiler)
endif()
install(TARGETS SislCompiler EXPORT SislTargets ARCHIVE DESTINATION lib)
install(DIRECTORY header/ DESTINATION include/sisl PATTERN "private" EXCLUDE)
install(EXPORT SislTargets NAMESPACE SiSL:: FILE SislCompilerConfig.cmake DESTINATION lib/cmake/SislCompiler)
