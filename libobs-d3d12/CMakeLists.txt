cmake_minimum_required(VERSION 3.28...3.30)
add_library(libobs-d3d12 SHARED)
add_library(OBS::libobs-d3d12 ALIAS libobs-d3d12)
target_sources(libobs-d3d12 PRIVATE
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-duplicator.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-indexbuffer.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-rebuild.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-samplerstate.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-shader.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-shaderprocessor.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-shaderprocessor.hpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-stagesurf.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-subsystem.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-subsystem.hpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-texture2d.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-texture3d.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-vertexbuffer.cpp
  ${CMAKE_SOURCE_DIR}/libobs-d3d11/d3d11-zstencilbuffer.cpp
)
target_compile_definitions(libobs-d3d12 PRIVATE GS_USE_D3D12=1 GPU_PRIORITY_VAL=0)
target_link_libraries(libobs-d3d12 PRIVATE OBS::libobs d3d9 d3d11 d3dcompiler dxgi shcore)
set_target_properties_obs(libobs-d3d12 PROPERTIES FOLDER core PREFIX "" OUTPUT_NAME "libobs-d3d12" VERSION 0 SOVERSION ${OBS_VERSION_MAJOR} COMPILE_WARNING_AS_ERROR FALSE)