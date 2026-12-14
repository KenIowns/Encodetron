cmake_minimum_required(VERSION 3.28...3.30)

add_library(obs-filters MODULE)
add_library(OBS::filters ALIAS obs-filters)

target_sources(
  obs-filters
  PRIVATE
    async-delay-filter.c
    background-removal-filter.c
    chroma-key-filter.c
    color-correction-filter.c
    color-grade-filter.c
    color-key-filter.c
    compressor-filter.c
    crop-filter.c
    eq-filter.c
    expander-filter.c
    gain-filter.c
    gpu-delay.c
    hdr-tonemap-filter.c
    invert-audio-polarity.c
    limiter-filter.c
    luma-key-filter.c
    mask-filter.c
    noise-gate-filter.c
    obs-filters.c
    scale-filter.c
    scroll-filter.c
    sdr-on-hdr-filter.c
    sharpness-filter.c
    encodetron-3d-tilt.c
    encodetron-3d-cube.c
)

target_link_libraries(obs-filters PRIVATE OBS::libobs $<$<PLATFORM_ID:Windows>:OBS::w32-pthreads>)

include(cmake/speexdsp.cmake)
include(cmake/rnnoise.cmake)

if(OS_WINDOWS)
  configure_file(cmake/windows/obs-module.rc.in obs-filters.rc)
  target_sources(obs-filters PRIVATE obs-filters.rc)
endif()

set_target_properties_obs(obs-filters PROPERTIES FOLDER plugins PREFIX "")

# === ENCODETRON_AI_DEPS_INTEGRATED ===
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ai-assets/onnxruntime.dll")
  add_custom_command(
    TARGET obs-filters
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/ai-assets/onnxruntime.dll" "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/bin/64bit/onnxruntime.dll"
  )
  install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/ai-assets/onnxruntime.dll" DESTINATION "${OBS_EXECUTABLE_DESTINATION}")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ai-assets/modnet_photographic_portrait_matting.onnx")
  add_custom_command(
    TARGET obs-filters
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/data/obs-plugins/obs-filters"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/ai-assets/modnet_photographic_portrait_matting.onnx" "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/data/obs-plugins/obs-filters/modnet_photographic_portrait_matting.onnx"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/background_removal.effect" "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/data/obs-plugins/obs-filters/background_removal.effect"
  )
  install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/ai-assets/modnet_photographic_portrait_matting.onnx" "${CMAKE_CURRENT_SOURCE_DIR}/data/background_removal.effect" DESTINATION "${OBS_DATA_DESTINATION}/obs-plugins/obs-filters")
endif()


add_custom_command(
  TARGET obs-filters
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/data/obs-plugins/obs-filters"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/encodetron_3d_tilt.effect" "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/data/obs-plugins/obs-filters/encodetron_3d_tilt.effect"
)
if(UNIX AND NOT APPLE)
  add_custom_command(
    TARGET obs-filters
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/share/obs/obs-modules/core/obs-filters"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/encodetron_3d_tilt.effect" "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/share/obs/obs-modules/core/obs-filters/encodetron_3d_tilt.effect"
  )
  install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/encodetron_3d_tilt.effect" DESTINATION "share/obs/obs-modules/core/obs-filters")
endif()
if(UNIX AND NOT APPLE)
  add_custom_command(
    TARGET obs-filters
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/share/obs/obs-modules/core/obs-filters"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/encodetron_3d_tilt.effect" "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/share/obs/obs-modules/core/obs-filters/encodetron_3d_tilt.effect"
  )
  install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/encodetron_3d_tilt.effect" DESTINATION "share/obs/obs-modules/core/obs-filters")
endif()
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/encodetron_3d_tilt.effect" DESTINATION "${OBS_DATA_DESTINATION}/obs-plugins/obs-filters")

add_custom_command(
  TARGET obs-filters
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/data/obs-plugins/obs-filters"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/data/encodetron_3d_cube.effect" "${CMAKE_BINARY_DIR}/rundir/$<CONFIG>/data/obs-plugins/obs-filters/encodetron_3d_cube.effect"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/data/encodetron_3d_cube.effect" DESTINATION "${OBS_DATA_DESTINATION}/obs-plugins/obs-filters")

if(APPLE)
  target_sources(
    obs-filters
    PRIVATE
      data/encodetron_3d_tilt.effect
      data/encodetron_3d_cube.effect
  )
  set_source_files_properties(
    data/encodetron_3d_tilt.effect
    data/encodetron_3d_cube.effect
    PROPERTIES MACOSX_PACKAGE_LOCATION Resources
  )
endif()
