cmake_minimum_required(VERSION 3.16)
project(fsnr C CXX)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  enable_language(OBJC)
endif()
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(TP ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # iOS needs the main target to be an app bundle, but vendored command-line
  # tools (for example libwebp's webpmux) must remain ordinary executables.
  # Set the default OFF before adding third-party subdirectories; fsnr is
  # explicitly marked MACOSX_BUNDLE below.
  set(CMAKE_MACOSX_BUNDLE OFF)
  set(SDL_OPENGL OFF CACHE BOOL "" FORCE)
  set(SDL_OPENGLES ON CACHE BOOL "" FORCE)
endif()
if(VITA)
  include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
  set(VIDEO_VITA_PVR OFF CACHE BOOL "" FORCE)     # rendering goes through vitaGL; the SDL window only provides input
  set(SDL_OPENGL OFF CACHE BOOL "" FORCE)
  set(CMAKE_POSITION_INDEPENDENT_CODE OFF CACHE BOOL "" FORCE)   # SDL2_mixer turns it on; vita-elf-create rejects GOT relocs
endif()
if(NOT EXISTS ${TP}/SDL2/CMakeLists.txt)
  message(FATAL_ERROR "third_party missing: run tools/fetch_deps.sh")
endif()

# ---- SDL2 (shared) + satellites (static, vendored deps) ----
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
add_subdirectory(${TP}/SDL2 sdl2 EXCLUDE_FROM_ALL)

foreach(opt AVIF JXL TIF JPG LBM PCX PNM QOI SVG TGA XCF XPM XV GIF)
  set(SDL2IMAGE_${opt} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL2IMAGE_PNG ON CACHE BOOL "" FORCE)
set(SDL2IMAGE_WEBP ON CACHE BOOL "" FORCE)
set(SDL2IMAGE_BACKEND_STB ON CACHE BOOL "" FORCE)
set(SDL2IMAGE_VENDORED ON CACHE BOOL "" FORCE)
foreach(opt ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO WEBPMUX EXTRAS)
  set(WEBP_BUILD_${opt} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL2IMAGE_DEPS_SHARED OFF CACHE BOOL "" FORCE)
set(SDL2IMAGE_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2IMAGE_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${TP}/SDL2_image sdl2_image EXCLUDE_FROM_ALL)
# Older vendored libwebp builds its webp archive entirely from OBJECT targets.
# Xcode can skip archiving an object-only target (no Libtool step / libwebp.a).
# A real C translation unit forces the archive step, retaining all WebP objects.
if(CMAKE_SYSTEM_NAME STREQUAL "iOS" AND CMAKE_GENERATOR STREQUAL "Xcode")
  if(TARGET webp)
    get_target_property(_webp_type webp TYPE)
    if(_webp_type STREQUAL "STATIC_LIBRARY")
      set(_webp_stub "${CMAKE_CURRENT_BINARY_DIR}/fsnr_webp_xcode_stub.c")
      if(NOT EXISTS "${_webp_stub}")
        file(WRITE "${_webp_stub}" "void fsnr_webp_xcode_archive_anchor(void) {}\n")
      endif()
      target_sources(webp PRIVATE "${_webp_stub}")
      message(STATUS "iOS: enabled WebP Xcode static archive workaround")
    endif()
  endif()
endif()
if(VITA)   # libwebp forces PIC on its object libs; Vita executables can't take GOT relocations
  foreach(t webpdecode webpdspdecode webputilsdecode webpencode webpdsp webputils webp webpdemux sharpyuv)
    if(TARGET ${t})
      set_target_properties(${t} PROPERTIES POSITION_INDEPENDENT_CODE OFF)
    endif()
  endforeach()
endif()

foreach(opt OPUS MOD MIDI FLAC WAVPACK GME MP3)
  set(SDL2MIXER_${opt} OFF CACHE BOOL "" FORCE)
endforeach()
set(SDL2MIXER_VORBIS STB CACHE STRING "" FORCE)
set(SDL2MIXER_VENDORED ON CACHE BOOL "" FORCE)
set(SDL2MIXER_DEPS_SHARED OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${TP}/SDL2_mixer sdl2_mixer EXCLUDE_FROM_ALL)

set(SDL2TTF_VENDORED ON CACHE BOOL "" FORCE)
set(SDL2TTF_HARFBUZZ OFF CACHE BOOL "" FORCE)
set(SDL2TTF_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2TTF_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${TP}/SDL2_ttf sdl2_ttf EXCLUDE_FROM_ALL)

# Theora video (OP movies): libogg from SDL_mixer's vendored tree + the libtheora decoder
set(OGG ${TP}/SDL2_mixer/external/ogg)
set(INCLUDE_INTTYPES_H 1)
set(INCLUDE_STDINT_H 1)
set(INCLUDE_SYS_TYPES_H 1)
set(SIZE16 int16_t)
set(USIZE16 uint16_t)
set(SIZE32 int32_t)
set(USIZE32 uint32_t)
set(SIZE64 int64_t)
set(USIZE64 uint64_t)
configure_file(${OGG}/include/ogg/config_types.h.in ${CMAKE_BINARY_DIR}/oggcfg/ogg/config_types.h @ONLY)
set(TH ${TP}/theora/lib)
add_library(theoradec STATIC ${OGG}/src/bitwise.c ${OGG}/src/framing.c
  ${TH}/apiwrapper.c ${TH}/bitpack.c ${TH}/decapiwrapper.c ${TH}/decinfo.c ${TH}/decode.c ${TH}/dequant.c
  ${TH}/fragment.c ${TH}/huffdec.c ${TH}/idct.c ${TH}/info.c ${TH}/internal.c ${TH}/quant.c ${TH}/state.c)
target_include_directories(theoradec PUBLIC ${OGG}/include ${CMAKE_BINARY_DIR}/oggcfg ${TP}/theora/include)

find_package(ZLIB REQUIRED)

set(SRC src/main.cpp src/keys.cpp src/fpd.cpp src/vfs.cpp src/epk.cpp src/kag.cpp
        src/flow.cpp src/gfx.cpp src/audio.cpp src/text.cpp src/json.cpp src/gut.cpp src/game_ui.cpp src/game_extra.cpp src/game_fx.cpp src/game_pad.cpp src/game.cpp src/util.cpp src/md5.cpp src/movie.cpp)
if(ANDROID)
  add_library(main SHARED ${SRC})
  set(APP main)
elseif(VITA)
  add_executable(fsnr ${SRC} src/vita.cpp)
  set(APP fsnr)
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  list(REMOVE_ITEM SRC src/main.cpp)
  add_executable(fsnr MACOSX_BUNDLE ${SRC} src/fha_main.cpp src/fha_probe.cpp ios/ios_paths.m ios/ios_import.m)
  set(APP fsnr)
  set_source_files_properties(ios/ios_import.m PROPERTIES COMPILE_FLAGS "-fobjc-arc")
  set_target_properties(fsnr PROPERTIES
    OUTPUT_NAME "SmashPlayer"
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.smashplayer.fha.probe"
    MACOSX_BUNDLE_BUNDLE_NAME "SmashPlayer FHA"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "0.1.0"
    MACOSX_BUNDLE_BUNDLE_VERSION "1"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "org.smashplayer.fha.probe"
    XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
    XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO"
  )
else()
  add_executable(fsnr ${SRC})
  set(APP fsnr)
endif()
target_link_libraries(${APP} PRIVATE SDL2_image::SDL2_image-static SDL2_mixer::SDL2_mixer-static
                      SDL2_ttf::SDL2_ttf-static ZLIB::ZLIB theoradec)
if(ANDROID)
  # keep SDL's JNI entry points (JNI_OnLoad, Java_org_libsdl_app_*) in libmain.so
  target_link_libraries(${APP} PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,SDL2::SDL2-static>" log android GLESv2 OpenSLES)
elseif(VITA)
  target_link_libraries(${APP} PRIVATE SDL2::SDL2main SDL2::SDL2-static
    vitaGL vitashark SceShaccCgExt taihen_stub SceShaccCg_stub mathneon
    SceAvPlayer_stub SceKernelDmacMgr_stub SceAppMgr_stub SceAppUtil_stub SceCommonDialog_stub SceIme_stub
    SceSysmodule_stub ScePower_stub SceTouch_stub SceMotion_stub SceHid_stub SceAudio_stub SceAudioIn_stub
    SceCtrl_stub SceDisplay_stub SceGxm_stub SceIofilemgr_stub SceKernelThreadMgr_stub pthread m)
  set(VITA_APP_NAME "fsnr-native")
  set(VITA_TITLEID "FSNR00001")
  set(VITA_VERSION "00.10")
  vita_create_self(eboot.bin fsnr UNSAFE)
  vita_create_vpk(fsnr.vpk ${VITA_TITLEID} eboot.bin
    VERSION ${VITA_VERSION} NAME ${VITA_APP_NAME}
    FILE ${CMAKE_CURRENT_SOURCE_DIR}/vita/sce_sys sce_sys)
elseif(CMAKE_SYSTEM_NAME STREQUAL "iOS")
  # SDL2_image's iOS ImageIO backend references CGImageSource* and legacy
  # UTType symbols. Link the owning Apple frameworks explicitly.
  target_link_libraries(${APP} PRIVATE
    SDL2::SDL2main
    SDL2::SDL2-static
    "-framework OpenGLES"
    "-framework Foundation"
    "-framework UIKit"
    "-framework UniformTypeIdentifiers"
    "-framework ImageIO"
    "-framework MobileCoreServices"
  )
else()
  target_link_libraries(${APP} PRIVATE SDL2::SDL2main SDL2::SDL2-static GLESv2)
endif()
