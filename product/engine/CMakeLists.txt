# Copyright (c) 2026 Henry Frodsham
#
# the engine, as engine.vcxproj builds it: the reusable half of the game,
# which knows nothing of the game. only its own src/ is on its include path,
# so a game header doesn't build here. the settings, packages and
# add_shaders come from the CMakeLists.txt above
add_shaders(engine_shaders ${CMAKE_CURRENT_SOURCE_DIR}/shaders)

file(GLOB_RECURSE ENGINE_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_library(engine STATIC ${ENGINE_SOURCES})
target_include_directories(engine
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${ENET_INCLUDE_DIR}
  PRIVATE ${CGLTF_INCLUDE_DIR})
target_link_libraries(engine PUBLIC
  nlohmann_json::nlohmann_json EnTT::EnTT fmt::fmt SDL3::SDL3 RmlUi::RmlUi
  bgfx::bgfx bgfx::bimg bgfx::bx Threads::Threads ${ENET_LIBRARY})
if(WIN32)
  target_link_libraries(engine PUBLIC ws2_32 winmm)
endif()
add_dependencies(engine engine_shaders)
