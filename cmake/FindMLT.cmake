find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(PC_MLT QUIET mlt-framework-7)
endif()

find_path(MLT_INCLUDE_DIR framework/mlt_factory.h
  HINTS "${MLT_ROOT}/include/mlt-7" "${MLT_ROOT}/src"
        ${PC_MLT_INCLUDE_DIRS} "${PROJECT_SOURCE_DIR}/.deps/mlt/src"
  PATH_SUFFIXES mlt-7)
find_library(MLT_LIBRARY NAMES mlt-7 libmlt-7.so.7
  HINTS "${MLT_ROOT}/lib" "${MLT_ROOT}/bin" ${PC_MLT_LIBRARY_DIRS})

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(MLT REQUIRED_VARS MLT_LIBRARY MLT_INCLUDE_DIR)
if(MLT_FOUND AND NOT TARGET MLT::MLT)
  add_library(MLT::MLT UNKNOWN IMPORTED)
  set_target_properties(MLT::MLT PROPERTIES
    IMPORTED_LOCATION "${MLT_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${MLT_INCLUDE_DIR}")
  if(MLT_DEPENDENCY_INCLUDE_DIR)
    set_property(TARGET MLT::MLT APPEND PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${MLT_DEPENDENCY_INCLUDE_DIR}")
  endif()
endif()

