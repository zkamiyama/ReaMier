add_library(reamier_bridge_objects OBJECT clap_plugin.cpp video_bridge.cpp)
target_link_libraries(reamier_bridge_objects PUBLIC reamier_sdk reamier_clap)
target_include_directories(reamier_bridge_objects PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_include_directories(reamier_bridge_objects SYSTEM PUBLIC "${REAMIER_SDK_STAGE}/WDL")
target_compile_definitions(reamier_bridge_objects PUBLIC NOMINMAX PRIVATE REAMIER_CLAP_VERSION="${PROJECT_VERSION}")
set_target_properties(reamier_bridge_objects PROPERTIES
  CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)

add_library(reamier_bridge MODULE $<TARGET_OBJECTS:reamier_bridge_objects>)
set_target_properties(reamier_bridge PROPERTIES PREFIX "" OUTPUT_NAME "ReaMier")
if(APPLE)
  set_target_properties(reamier_bridge PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION clap)
else()
  set_target_properties(reamier_bridge PROPERTIES SUFFIX ".clap")
endif()
install(TARGETS reamier_bridge
  LIBRARY DESTINATION UserPlugins/FX BUNDLE DESTINATION UserPlugins/FX
  RUNTIME DESTINATION UserPlugins/FX)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/tools/jsfx/"
  DESTINATION Effects/ReaMier FILES_MATCHING PATTERN "*.jsfx")

if(REAMIER_BUILD_TESTS)
  add_executable(reamier_bridge_tests "${PROJECT_SOURCE_DIR}/tests/bridge/bridge_tests.cpp")
  target_link_libraries(reamier_bridge_tests PRIVATE reamier_bridge_objects)
  add_test(NAME bridge COMMAND reamier_bridge_tests)
endif()
