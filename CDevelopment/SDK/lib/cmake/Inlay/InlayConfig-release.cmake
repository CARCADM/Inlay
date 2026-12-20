#----------------------------------------------------------------
# Generated CMake target import file for configuration "Release".
#----------------------------------------------------------------

# Commands may need to know the format version.
set(CMAKE_IMPORT_FILE_VERSION 1)

# Import target "Inlay::Inlay" for configuration "Release"
set_property(TARGET Inlay::Inlay APPEND PROPERTY IMPORTED_CONFIGURATIONS RELEASE)
set_target_properties(Inlay::Inlay PROPERTIES
  IMPORTED_IMPLIB_RELEASE "${_IMPORT_PREFIX}/lib/Inlay.lib"
  IMPORTED_LOCATION_RELEASE "${_IMPORT_PREFIX}/bin/Inlay.dll"
  )

list(APPEND _cmake_import_check_targets Inlay::Inlay )
list(APPEND _cmake_import_check_files_for_Inlay::Inlay "${_IMPORT_PREFIX}/lib/Inlay.lib" "${_IMPORT_PREFIX}/bin/Inlay.dll" )

# Commands beyond this point should not need to know the version.
set(CMAKE_IMPORT_FILE_VERSION)
