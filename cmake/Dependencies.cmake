include(FetchContent)

# Pin source revisions. A runner OS label alone is not a dependency lock.
set(REAMIER_REAPER_SDK_REV "61cc0d4ada1e4d8438186ed8ba5e5f9d72b148b9")
set(REAMIER_CLAP_REV "e0657772aac32bb40ab383d9bc2e342ee77aab6a")
set(REAMIER_WDL_REV "7e9c721bfc2a0bd0a439f9dac60bdd2c66612b41")

function(reamier_source name repo revision local_name)
  set(override "REAMIER_${name}_DIR")
  if(DEFINED ${override} AND NOT "${${override}}" STREQUAL "")
    set(path "${${override}}")
  elseif(EXISTS "${PROJECT_SOURCE_DIR}/.deps/${local_name}/.git")
    set(path "${PROJECT_SOURCE_DIR}/.deps/${local_name}")
  else()
    string(TOLOWER "${name}" dep)
    FetchContent_Declare(${dep}
      GIT_REPOSITORY "${repo}"
      GIT_TAG "${revision}"
      GIT_PROGRESS FALSE
      EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(${dep})
    set(path "${${dep}_SOURCE_DIR}")
  endif()
  set(${override} "${path}" PARENT_SCOPE)
endfunction()

if(REAMIER_BUILD_HOST OR REAMIER_BUILD_BRIDGE)
  reamier_source(REAPER_SDK https://github.com/justinfrankel/reaper-sdk.git
    "${REAMIER_REAPER_SDK_REV}" reaper-sdk)
  reamier_source(WDL https://github.com/justinfrankel/WDL.git
    "${REAMIER_WDL_REV}" WDL)
  # The SDK includes ../WDL/swell/swell.h. Stage unchanged upstream files in
  # that layout, without modifying a fetched source tree or vendoring it.
  set(REAMIER_SDK_STAGE "${PROJECT_BINARY_DIR}/sdk-include")
  file(MAKE_DIRECTORY "${REAMIER_SDK_STAGE}/sdk" "${REAMIER_SDK_STAGE}/WDL")
  file(COPY "${REAMIER_REAPER_SDK_DIR}/sdk/" DESTINATION "${REAMIER_SDK_STAGE}/sdk")
  file(COPY "${REAMIER_WDL_DIR}/WDL/" DESTINATION "${REAMIER_SDK_STAGE}/WDL")
  add_library(reamier_sdk INTERFACE)
  target_compile_definitions(reamier_sdk INTERFACE NOMINMAX)
  target_include_directories(reamier_sdk SYSTEM INTERFACE "${REAMIER_SDK_STAGE}/sdk")
  if(NOT WIN32)
    target_compile_definitions(reamier_sdk INTERFACE SWELL_PROVIDED_BY_APP)
  endif()
endif()

if(REAMIER_BUILD_BRIDGE)
  reamier_source(CLAP https://github.com/free-audio/clap.git
    "${REAMIER_CLAP_REV}" clap)
  add_library(reamier_clap INTERFACE)
  target_include_directories(reamier_clap SYSTEM INTERFACE "${REAMIER_CLAP_DIR}/include")
endif()

if(REAMIER_BUILD_HOST)
  set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
  set(JSON_Install OFF CACHE BOOL "" FORCE)
  reamier_source(JSON https://github.com/nlohmann/json.git
    "55f93686c01528224f448c19128836e7df245f72" json)
  add_library(reamier_json INTERFACE)
  target_include_directories(reamier_json INTERFACE "${REAMIER_JSON_DIR}/single_include")
endif()

