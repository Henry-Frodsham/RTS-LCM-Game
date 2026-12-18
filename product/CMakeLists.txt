# Copyright (c) 2026 Henry Frodsham
#
# the game, its library and its tests, for building outside Visual Studio:
# on Linux (with GCC or Clang) and, if wanted, on Windows. product.sln stays
# the Windows build; this one builds the same sources with the same vcpkg
# manifest (vcpkg.json) and the same settings (msvc/Common.props: change the
# two together), and lays the output out the same way, with
# resources/, config/ and the compiled shaders beside the executables, which
# is where the game and the tests expect to be run from.
#
#   cmake --preset linux-debug
#   cmake --build --preset linux-debug
#   ctest --preset linux-debug
#
# the presets (CMakePresets.json) take vcpkg from $VCPKG_ROOT. see
# docs/LinuxBuild.md for the packages a Linux machine needs first
cmake_minimum_required(VERSION 3.25)
project(product LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# everything runnable lands in the build folder itself, next to the
# resources it reads by relative path
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
foreach(Config IN ITEMS DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${Config} ${CMAKE_BINARY_DIR})
endforeach()

# the settings msvc/Common.props gives the Visual Studio build. warnings are
# off, as there. the simulation must round floats the same way on every
# platform for lockstep, so nothing may fuse or reorder its arithmetic
add_compile_definitions(ENTT_USE_ATOMIC NOMINMAX _CRT_SECURE_NO_WARNINGS)
if(MSVC)
  add_compile_options(/W0 /fp:precise /utf-8)
else()
  add_compile_options(-w -ffp-contract=off -fno-fast-math)
endif()

# a ThreadSanitizer build (the linux-tsan preset, tools/tsan.sh)
option(PRODUCT_TSAN "build with ThreadSanitizer" OFF)
if(PRODUCT_TSAN)
  add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
  add_link_options(-fsanitize=thread)
endif()

# an AddressSanitizer build (the linux-asan preset): bad memory use anywhere,
# as the stability sweep (tools/sweep.py, --fuzz) plays the game
option(PRODUCT_ASAN "build with AddressSanitizer and UBSan" OFF)
if(PRODUCT_ASAN)
  # a float cast to an integer it doesn't fit gives a different number from
  # build to build, and isn't part of undefined
  set(SANITIZERS -fsanitize=address,undefined,float-cast-overflow)
  add_compile_options(${SANITIZERS} -fno-omit-frame-pointer)
  add_link_options(${SANITIZERS})
endif()

find_package(nlohmann_json CONFIG REQUIRED)
find_package(EnTT CONFIG REQUIRED)
find_package(doctest CONFIG REQUIRED)
find_package(fmt CONFIG REQUIRED)
find_package(Eigen3 CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(RmlUi CONFIG REQUIRED)
find_package(bgfx CONFIG REQUIRED)
find_package(Tracy CONFIG REQUIRED)
find_path(CGLTF_INCLUDE_DIR cgltf.h REQUIRED)
# the enet port has no CMake config of its own
find_path(ENET_INCLUDE_DIR enet/enet.h REQUIRED)
find_library(ENET_LIBRARY enet REQUIRED)
find_path(THREAD_POOL_INCLUDE_DIR BS_thread_pool.hpp REQUIRED)
find_package(Threads REQUIRED)

# ---------------------------------------------------------------- shaders

# shaderc is a host tool from bgfx[tools], as in shaders/shaders.targets
find_program(BGFX_SHADERC shaderc
  HINTS "${VCPKG_INSTALLED_DIR}/${VCPKG_HOST_TRIPLET}/tools/bgfx"
  REQUIRED)
set(BGFX_SHADER_INCLUDE
    "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/include/bgfx")

# the backend ShaderLibrary::NativeBackend draws with on this platform
if(WIN32)
  set(SHADER_DIR dx11)
  set(SHADER_FLAGS --platform windows -p s_5_0 -O 3)
else()
  set(SHADER_DIR glsl)
  set(SHADER_FLAGS --platform linux -p 150)
endif()

set(SHADER_SOURCE_DIR ${CMAKE_SOURCE_DIR}/shaders)
set(SHADER_OUT_DIR ${CMAKE_BINARY_DIR}/resources/shaders/${SHADER_DIR})
file(GLOB VERTEX_SHADERS CONFIGURE_DEPENDS ${SHADER_SOURCE_DIR}/vs_*.sc)
file(GLOB FRAGMENT_SHADERS CONFIGURE_DEPENDS ${SHADER_SOURCE_DIR}/fs_*.sc)
set(COMPILED_SHADERS)
foreach(Source IN LISTS VERTEX_SHADERS FRAGMENT_SHADERS)
  get_filename_component(Name ${Source} NAME_WE)
  if(Name MATCHES "^vs_")
    set(Type vertex)
  else()
    set(Type fragment)
  endif()
  set(Output ${SHADER_OUT_DIR}/${Name}.bin)
  add_custom_command(
    OUTPUT ${Output}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${SHADER_OUT_DIR}
    COMMAND ${BGFX_SHADERC} -f ${Source} -o ${Output} --type ${Type}
            ${SHADER_FLAGS} -i ${BGFX_SHADER_INCLUDE}
            --varyingdef ${SHADER_SOURCE_DIR}/varying.def.sc
    DEPENDS ${Source} ${SHADER_SOURCE_DIR}/varying.def.sc
    COMMENT "shaderc ${Name}"
    VERBATIM)
  list(APPEND COMPILED_SHADERS ${Output})
endforeach()
add_custom_target(shaders DEPENDS ${COMPILED_SHADERS})

# ------------------------------------------------- files read at run time

# resources/ and config/default/ as they are in the source tree, and the
# vendored files that live under resources/ once built
# (msvc/RuntimeFiles.targets does the same for Visual Studio). config/custom is the player's, so it is
# made by the game, never copied over
add_custom_target(runtime_files
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/resources ${CMAKE_BINARY_DIR}/resources
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_SOURCE_DIR}/config/default
          ${CMAKE_BINARY_DIR}/config/default
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/resources/font
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_SOURCE_DIR}/Vendor/DejaVuFonts/DejaVuSans.ttf
          ${CMAKE_BINARY_DIR}/resources/font/DejaVuSans.ttf
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_SOURCE_DIR}/Vendor/MarcellusFont/Marcellus-Regular.ttf
          ${CMAKE_BINARY_DIR}/resources/font/Marcellus-Regular.ttf
  COMMENT "copying resources and config beside the executables")

# ---------------------------------------------------------------- product

# the game itself, as product.vcxproj builds it: every source under src/
file(GLOB_RECURSE PRODUCT_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)
add_library(product STATIC ${PRODUCT_SOURCES})
target_include_directories(product PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/Vendor/FastNoiseLite
  ${CGLTF_INCLUDE_DIR}
  ${ENET_INCLUDE_DIR}
  ${THREAD_POOL_INCLUDE_DIR})
target_compile_definitions(product PRIVATE DOCTEST_CONFIG_DISABLE)
target_link_libraries(product PUBLIC
  nlohmann_json::nlohmann_json EnTT::EnTT fmt::fmt Eigen3::Eigen
  SDL3::SDL3 RmlUi::RmlUi bgfx::bgfx bgfx::bimg bgfx::bx Threads::Threads
  ${ENET_LIBRARY})
if(WIN32)
  target_link_libraries(product PUBLIC ws2_32 winmm)
endif()
add_dependencies(product shaders runtime_files)

# --------------------------------------------------------------- the game

file(GLOB APPLICATION_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_SOURCE_DIR}/application/*.cpp)
add_executable(application ${APPLICATION_SOURCES})
target_include_directories(application PRIVATE ${CMAKE_SOURCE_DIR}/application)
target_compile_definitions(application PRIVATE DOCTEST_CONFIG_DISABLE)
target_link_libraries(application PRIVATE product doctest::doctest)
# Tracy (docs/Profiling.md) profiles the game in Debug only, as
# application.vcxproj does. its header is seen in every build, where its
# macros expand to nothing. the tests never link it, so Valgrind never meets it
target_include_directories(application PRIVATE
  $<TARGET_PROPERTY:Tracy::TracyClient,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(application PRIVATE
  $<$<CONFIG:Debug>:Tracy::TracyClient>)

# -------------------------------------------------------------- the tests

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/*.cpp)
add_executable(tests ${TEST_SOURCES})
target_include_directories(tests PRIVATE ${CMAKE_SOURCE_DIR}/tests)
target_link_libraries(tests PRIVATE product doctest::doctest)

enable_testing()
add_test(NAME tests COMMAND tests WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

# ------------------------------------------------------------- lint

# the same check the Visual Studio build runs before compiling (rule 7 of
# AGENTS.md): cpplint with its defaults over every source. a separate target,
# as it is there, so a lint finding doesn't stop a build
find_program(CPPLINT cpplint)
if(CPPLINT)
  file(GLOB_RECURSE LINT_SOURCES CONFIGURE_DEPENDS
       ${CMAKE_SOURCE_DIR}/*.cpp ${CMAKE_SOURCE_DIR}/*.h)
  list(FILTER LINT_SOURCES EXCLUDE REGEX "/(vcpkg_installed|x64|build|Vendor)/")
  add_custom_target(lint
    COMMAND ${CPPLINT} --quiet ${LINT_SOURCES}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "cpplint")
endif()
