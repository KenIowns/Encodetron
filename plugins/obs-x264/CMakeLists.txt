cmake_minimum_required(VERSION 3.28...3.30)

include(ExternalProject)

set(CUSTOM_X264_SRC "${CMAKE_SOURCE_DIR}/x264c")
set(CUSTOM_X264_PREFIX "${CMAKE_CURRENT_BINARY_DIR}/x264-install")

if(UNIX)
  set(X264_CONFIGURE_ARGS
    "--prefix=${CUSTOM_X264_PREFIX}"
    "--enable-static"
    "--enable-pic"
    "--disable-cli"
  )

  find_program(NASM_EXECUTABLE nasm)
  if(NOT NASM_EXECUTABLE)
    list(APPEND X264_CONFIGURE_ARGS "--disable-asm")
  endif()

  if(APPLE AND CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
    list(APPEND X264_CONFIGURE_ARGS
      "--host=x86_64-apple-darwin"
      "--extra-cflags=-arch x86_64"
      "--extra-ldflags=-arch x86_64"
    )
  endif()

  ExternalProject_Add(custom_x264
    SOURCE_DIR "${CUSTOM_X264_SRC}"
    CONFIGURE_COMMAND "${CUSTOM_X264_SRC}/configure" ${X264_CONFIGURE_ARGS}
    BUILD_COMMAND make -j8
    INSTALL_COMMAND make install
    BUILD_IN_SOURCE 0
    BUILD_ALWAYS 1
    BUILD_BYPRODUCTS "${CUSTOM_X264_PREFIX}/lib/libx264.a"
  )

  add_library(Libx264::Libx264 STATIC IMPORTED GLOBAL)
  set_target_properties(Libx264::Libx264 PROPERTIES
    IMPORTED_LOCATION "${CUSTOM_X264_PREFIX}/lib/libx264.a"
    INTERFACE_INCLUDE_DIRECTORIES "${CUSTOM_X264_PREFIX}/include"
  )
  file(MAKE_DIRECTORY "${CUSTOM_X264_PREFIX}/include")
  add_dependencies(Libx264::Libx264 custom_x264)
elseif(WIN32)
  find_program(MSYS2_SH NAMES sh.exe PATHS
    "C:/Program Files/Git/usr/bin"
    "C:/Program Files/Git/bin"
    "C:/msys64/usr/bin"
    "C:/msys32/usr/bin"
  )
  if(EXISTS "${CUSTOM_X264_SRC}/CMakeLists.txt")
    ExternalProject_Add(custom_x264
      SOURCE_DIR "${CUSTOM_X264_SRC}"
      CMAKE_ARGS
        "-DCMAKE_INSTALL_PREFIX=${CUSTOM_X264_PREFIX}"
        "-DCMAKE_BUILD_TYPE=$<CONFIG>"
      BUILD_IN_SOURCE 0
      BUILD_ALWAYS 1
      BUILD_BYPRODUCTS "${CUSTOM_X264_PREFIX}/lib/x264.lib" "${CUSTOM_X264_PREFIX}/lib/libx264.a"
    )
    add_library(Libx264::Libx264 STATIC IMPORTED GLOBAL)
    if(MSVC)
      set_target_properties(Libx264::Libx264 PROPERTIES
        IMPORTED_LOCATION "${CUSTOM_X264_PREFIX}/lib/x264.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${CUSTOM_X264_PREFIX}/include"
      )
    else()
      set_target_properties(Libx264::Libx264 PROPERTIES
        IMPORTED_LOCATION "${CUSTOM_X264_PREFIX}/lib/libx264.a"
        INTERFACE_INCLUDE_DIRECTORIES "${CUSTOM_X264_PREFIX}/include"
      )
    endif()
    file(MAKE_DIRECTORY "${CUSTOM_X264_PREFIX}/include")
    add_dependencies(Libx264::Libx264 custom_x264)
  elseif(MSYS2_SH)
    set(WIN_X264_FLAGS "--enable-static --disable-cli --disable-asm")
    if(MSVC)
      set(WIN_X264_FLAGS "CC=cl ${WIN_X264_FLAGS}")
    endif()
    ExternalProject_Add(custom_x264
      SOURCE_DIR "${CUSTOM_X264_SRC}"
      CONFIGURE_COMMAND "${MSYS2_SH}" -lc "cd '${CUSTOM_X264_SRC}' && ${WIN_X264_FLAGS} ./configure --prefix='${CUSTOM_X264_PREFIX}'"
      BUILD_COMMAND "${MSYS2_SH}" -lc "cd '${CUSTOM_X264_SRC}' && make -j8"
      INSTALL_COMMAND "${MSYS2_SH}" -lc "cd '${CUSTOM_X264_SRC}' && make install"
      BUILD_IN_SOURCE 0
      BUILD_ALWAYS 1
      BUILD_BYPRODUCTS "${CUSTOM_X264_PREFIX}/lib/libx264.a"
    )
    add_library(Libx264::Libx264 STATIC IMPORTED GLOBAL)
    set_target_properties(Libx264::Libx264 PROPERTIES
      IMPORTED_LOCATION "${CUSTOM_X264_PREFIX}/lib/libx264.a"
      INTERFACE_INCLUDE_DIRECTORIES "${CUSTOM_X264_PREFIX}/include"
    )
    file(MAKE_DIRECTORY "${CUSTOM_X264_PREFIX}/include")
    add_dependencies(Libx264::Libx264 custom_x264)
  else()
    message(FATAL_ERROR "Unter Windows wird fuer x264c entweder eine x264c/CMakeLists.txt oder sh.exe (Git Bash / MSYS2) benoetigt.")
  endif()
endif()

if(NOT TARGET OBS::opts-parser)
  add_subdirectory("${CMAKE_SOURCE_DIR}/shared/opts-parser" "${CMAKE_BINARY_DIR}/shared/opts-parser")
endif()

add_library(obs-x264 MODULE)
add_library(OBS::x264 ALIAS obs-x264)

target_sources(obs-x264 PRIVATE obs-x264.c obs-x264-plugin-main.c)
target_include_directories(obs-x264 BEFORE PRIVATE "${CUSTOM_X264_PREFIX}/include" "${CUSTOM_X264_SRC}")
target_link_libraries(obs-x264 PRIVATE OBS::opts-parser Libx264::Libx264)

if(UNIX AND NOT APPLE)
  target_link_libraries(obs-x264 PRIVATE m pthread dl)
endif()

if(OS_WINDOWS)
  configure_file(cmake/windows/obs-module.rc.in obs-x264.rc)
  target_sources(obs-x264 PRIVATE obs-x264.rc)
endif()

set_target_properties_obs(obs-x264 PROPERTIES FOLDER plugins/obs-x264 PREFIX "")
