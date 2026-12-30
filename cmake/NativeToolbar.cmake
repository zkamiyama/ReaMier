# SPDX-License-Identifier: GPL-3.0-or-later
# Generate resources for the native toolbar. No runtime SVG or Python dependency.
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(toolbar_out "${PROJECT_BINARY_DIR}/native-toolbar")
set(toolbar_src "${PROJECT_SOURCE_DIR}/assets/ui")
set(toolbar_preset "UserPlugins/ReaMier/toolbar/ReaMier.ReaperMenu")
file(GLOB toolbar_art CONFIGURE_DEPENDS "${toolbar_src}/toolbar/*.svg")
set(toolbar_outputs "${toolbar_out}/${toolbar_preset}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${toolbar_src}/toolbar/ReaMier.ReaperMenu")
file(STRINGS "${toolbar_src}/toolbar/ReaMier.ReaperMenu" toolbar_icons REGEX "^icon_[0-9]+=")
foreach(line IN LISTS toolbar_icons)
  string(REGEX REPLACE "^icon_[0-9]+=" "" icon "${line}")
  foreach(size IN ITEMS "" "150/" "200/")
    list(APPEND toolbar_outputs "${toolbar_out}/Data/toolbar_icons/${size}${icon}")
  endforeach()
endforeach()
add_custom_command(OUTPUT ${toolbar_outputs}
  COMMAND "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/tools/generate_toolbar.py" "${toolbar_out}"
  DEPENDS tools/generate_toolbar.py tools/generate_viewer_icons.py
    "${toolbar_src}/toolbar/ReaMier.ReaperMenu" "${toolbar_src}/icons/lock.svg"
    "${toolbar_src}/icons/display.svg" ${toolbar_art} VERBATIM)
add_custom_target(reamier_toolbar_assets DEPENDS ${toolbar_outputs})
add_dependencies(reaper_reamier reamier_toolbar_assets)
install(DIRECTORY "${toolbar_out}/" DESTINATION .)

add_executable(reamier_toolbar tools/install_toolbar.cpp)
target_include_directories(reamier_toolbar PRIVATE src/host)
if(MSVC)
  set_target_properties(reamier_toolbar PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
install(TARGETS reamier_toolbar RUNTIME DESTINATION UserPlugins/ReaMier)
if(REAMIER_BUILD_TESTS)
  add_test(NAME native_toolbar COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/host/native_toolbar.py" "${toolbar_out}")
  add_test(NAME toolbar_install COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tests/host/toolbar_install.py"
    "$<TARGET_FILE:reamier_toolbar>" "${toolbar_out}/${toolbar_preset}")
endif()
