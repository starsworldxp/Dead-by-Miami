cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK")
  endif()
endif()

project(DeadNite C CXX)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "DeadNite")
set(VITA_TITLEID  "DEADNITE1")
set(VITA_VERSION  "01.00")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -O2 -std=gnu11")

add_executable(${PROJECT_NAME} src/main.c)

set_target_properties(${PROJECT_NAME} PROPERTIES LINKER_LANGUAGE CXX)

target_link_libraries(${PROJECT_NAME}
  vitaGL
  vitashark
  SceShaccCgExt
  mathneon
  taihen_stub
  SceShaccCg_stub
  SceGxm_stub
  SceDisplay_stub
  SceCtrl_stub
  SceAudio_stub
  ScePower_stub
  SceTouch_stub
  SceMotion_stub
  SceCommonDialog_stub
  SceAppMgr_stub
  SceAppUtil_stub
  SceKernelDmacMgr_stub
  SceSysmodule_stub
  m
)

vita_create_self(eboot.bin ${PROJECT_NAME} UNSAFE)

# Lighting, people and sounds are worked out ahead of time by tools/bake (see tools/bake/run.sh) and packed as they are.
# Without them the game still runs, but plainer and slower to start.
file(GLOB BAKED "${CMAKE_SOURCE_DIR}/maps/*.bin")
if(NOT BAKED)
  message(WARNING "maps/ is empty: run tools/bake/run.sh first for baked lighting and quick loading")
endif()
set(PACK "")
foreach(f ${BAKED})
  get_filename_component(n ${f} NAME)
  list(APPEND PACK FILE ${f} maps/${n})
endforeach()
file(GLOB PICS "${CMAKE_SOURCE_DIR}/art/menu/*.bin")            # map picker pictures, made by tools/preview/menu.sh
foreach(f ${PICS})
  get_filename_component(n ${f} NAME)
  list(APPEND PACK FILE ${f} maps/${n})
endforeach()
list(APPEND PACK FILE ${CMAKE_SOURCE_DIR}/tools/bake/voices/CREDITS.txt CREDITS.txt)

vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  ${PACK}
)
