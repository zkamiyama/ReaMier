# The generated C++ includes this compiler's prelude. Never mix SDK versions.
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
set(REAMIER_SLANG_ROOT "" CACHE PATH "Unpacked Slang 2026.24.2 SDK for the build host")
set(slang_version 2026.24.2)
if(NOT REAMIER_SLANG_ROOT)
  if(CMAKE_HOST_WIN32 AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$")
    set(asset windows-x86_64.zip)
    set(digest fb138ece3d9d67ecd34006a19cd08e60e089e3bbe2fab6949f6ae7f09bada757)
  elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$")
    set(asset linux-x86_64-glibc-2.28.tar.gz)
    set(digest 043e3a4e6ad9a22354e4eb7f4ee4738557f65c49bf6174d22b5369d45707c633)
  else()
    message(FATAL_ERROR "Set REAMIER_SLANG_ROOT to the Slang ${slang_version} SDK")
  endif()
  FetchContent_Declare(reamier_slang
    URL "https://github.com/shader-slang/slang/releases/download/v${slang_version}/slang-${slang_version}-${asset}"
    URL_HASH "SHA256=${digest}" DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(reamier_slang)
  set(REAMIER_SLANG_ROOT "${reamier_slang_SOURCE_DIR}")
endif()
find_program(REAMIER_SLANGC slangc PATHS "${REAMIER_SLANG_ROOT}/bin" NO_DEFAULT_PATH NO_CACHE REQUIRED)
execute_process(COMMAND "${REAMIER_SLANGC}" -version OUTPUT_VARIABLE ver ERROR_VARIABLE err
                COMMAND_ERROR_IS_FATAL ANY)
string(STRIP "${ver}${err}" version)
if(NOT version STREQUAL slang_version)
  message(FATAL_ERROR "Expected Slang ${slang_version}, got ${version}")
endif()
file(GLOB package_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/effects/*/*.slang")
set(kernels "${CMAKE_CURRENT_SOURCE_DIR}/src/render/slang")
set(generated "${CMAKE_CURRENT_BINARY_DIR}/kernels")
set(outputs "${generated}/compute_spv.h" "${generated}/yuv_spv.h" "${generated}/kernel_layout.hpp" "${generated}/host.cpp")
add_custom_command(OUTPUT ${outputs}
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/compile_kernels.py"
          "${REAMIER_SLANGC}" "${kernels}/composite.slang" "${generated}"
  DEPENDS ${package_sources} tools/compile_kernels.py "${REAMIER_SLANGC}" "${kernels}/composite.slang"
          "${kernels}/pixel.slang" "${kernels}/storage.slang" "${kernels}/yuv420.slang" "${kernels}/overlay.slang"
          "${kernels}/packages.slang" "${kernels}/spatial_packages.slang" "${kernels}/point_effects.slang" "${kernels}/point_ids.slang" "${kernels}/spatial_effects.slang"
          "${kernels}/ramp_v2.slang" "${kernels}/procedural.slang" "${kernels}/warp.slang" "${kernels}/generate.slang" "${kernels}/extended.slang" "${kernels}/temporal.slang" "${kernels}/time_packages.slang"
  BYPRODUCTS "${generated}/device.slang-module" "${generated}/host.slang-module"
             "${generated}/device.spv" "${generated}/reflection.json"
             "${generated}/yuv.spv" "${generated}/yuv_reflection.json"
  VERBATIM)
set_source_files_properties("${generated}/host.cpp" PROPERTIES HEADER_FILE_ONLY TRUE)
target_sources(reamier_render PRIVATE src/render/slang_cpu.cpp ${outputs})
target_include_directories(reamier_render PRIVATE "${generated}")
target_include_directories(reamier_render SYSTEM PRIVATE "${REAMIER_SLANG_ROOT}/include")
install(FILES "${REAMIER_SLANG_ROOT}/LICENSE" DESTINATION licenses/Slang)
install(DIRECTORY "${REAMIER_SLANG_ROOT}/include/" DESTINATION licenses/Slang/include
        FILES_MATCHING PATTERN "slang-cpp-*.h")
