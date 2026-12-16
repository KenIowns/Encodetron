cmake_minimum_required(VERSION 3.20...3.30)
project(x264c C)

set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${GEN_DIR}")

set(X264_BIT_DEPTH_VAL 8)
set(X264_HIGH_BIT_DEPTH_VAL 0)
set(X264_CHROMA_FORMAT_VAL 0)

if(WIN32)
  set(X264_HAVE_WIN32THREAD 1)
  set(X264_HAVE_PTHREAD 0)
  set(X264_HAVE_POSIXTHREAD 0)
  set(X264_HAVE_MALLOC_H 1)
  set(X264_HAVE_BEOSTHREAD 0)
  set(X264_HAVE_STRTOK_R 0)
  set(X264_HAVE_CLOCK_GETTIME 0)
  set(X264_HAVE_LOG2F 1)
  set(X264_HAVE_THP 0)
else()
  set(X264_HAVE_WIN32THREAD 0)
  set(X264_HAVE_PTHREAD 1)
  set(X264_HAVE_POSIXTHREAD 1)
  set(X264_HAVE_MALLOC_H 1)
  set(X264_HAVE_BEOSTHREAD 0)
  set(X264_HAVE_STRTOK_R 1)
  set(X264_HAVE_CLOCK_GETTIME 1)
  set(X264_HAVE_LOG2F 1)
  set(X264_HAVE_THP 0)
endif()

file(WRITE "${GEN_DIR}/x264_config.h"
"#define X264_BIT_DEPTH ${X264_BIT_DEPTH_VAL}\n"
"#define X264_MODULES 0\n"
"#define X264_VERSION \"custom\"\n"
"#define X264_POINTVER \"0.164.x custom\"\n"
"#define X264_API_IMPORTS 0\n"
)

file(WRITE "${GEN_DIR}/config.h"
"#define HAVE_MALLOC_H ${X264_HAVE_MALLOC_H}\n"
"#define HAVE_LOG2F ${X264_HAVE_LOG2F}\n"
"#define HAVE_THP ${X264_HAVE_THP}\n"
"#define HAVE_THREAD 1\n"
"#define HAVE_WIN32THREAD ${X264_HAVE_WIN32THREAD}\n"
"#define HAVE_PTHREAD ${X264_HAVE_PTHREAD}\n"
"#define HAVE_POSIXTHREAD ${X264_HAVE_POSIXTHREAD}\n"
"#define HAVE_BEOSTHREAD ${X264_HAVE_BEOSTHREAD}\n"
"#define HAVE_STRTOK_R ${X264_HAVE_STRTOK_R}\n"
"#define HAVE_CLOCK_GETTIME ${X264_HAVE_CLOCK_GETTIME}\n"
"#define HAVE_GETTIMEOFDAY 0\n"
"#define SYS_WINDOWS 1\n"
"#define HAVE_MMX 0\n"
"#define HAVE_ARMV6 0\n"
"#define HAVE_NEON 0\n"
"#define HAVE_AARCH64 0\n"
"#define HAVE_MSA 0\n"
"#define HAVE_LSX 0\n"
"#define HAVE_LASX 0\n"
"#define HAVE_ALTIVEC 0\n"
"#define HAVE_AS_FUNC 0\n"
"#define HAVE_STACK_ALIGNMENT 0\n"
"#define HAVE_OPENCL 0\n"
"#define HAVE_GPL 1\n"
"#define HAVE_INTERLACED 1\n"
"#define HAVE_COMPLEX_FMA 0\n"
"#define HAVE_CPU_COUNT 1\n"
"#define HAVE_VECTOREXT 0\n"
"#define HIGH_BIT_DEPTH ${X264_HIGH_BIT_DEPTH_VAL}\n"
"#define BIT_DEPTH ${X264_BIT_DEPTH_VAL}\n"
"#define HAVE_BITDEPTH8 1\n"
"#define HAVE_BITDEPTH10 0\n"
"#define X264_CHROMA_FORMAT ${X264_CHROMA_FORMAT_VAL}\n"
"#define fseek _fseeki64\n"
"#define ftell _ftelli64\n"
)

set(X264_SRCS
  common/osdep.c
  common/base.c
  common/cpu.c
  common/tables.c
  encoder/api.c
  common/mc.c
  common/predict.c
  common/pixel.c
  common/macroblock.c
  common/frame.c
  common/dct.c
  common/cabac.c
  common/common.c
  common/rectangle.c
  common/set.c
  common/quant.c
  common/deblock.c
  common/vlc.c
  common/mvpred.c
  common/bitstream.c
  common/threadpool.c
  encoder/analyse.c
  encoder/me.c
  encoder/ratecontrol.c
  encoder/set.c
  encoder/macroblock.c
  encoder/cabac.c
  encoder/cavlc.c
  encoder/encoder.c
  encoder/lookahead.c
)

if(WIN32)
  list(APPEND X264_SRCS common/win32thread.c)
endif()

add_library(x264 STATIC ${X264_SRCS})
set_target_properties(x264 PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(x264
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${GEN_DIR}"
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/common"
)

if(MSVC)
  target_compile_options(x264 PRIVATE /W0 /O2)
  target_compile_definitions(x264 PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(x264 PRIVATE -w -O3)
endif()

install(TARGETS x264 ARCHIVE DESTINATION lib)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/x264.h" "${GEN_DIR}/x264_config.h" DESTINATION include)
