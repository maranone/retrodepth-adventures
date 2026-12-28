# rdscumm: ScummVM games in 6DoF. Toolchain: MSYS2 MinGW64 (see build.bat). ScummVM itself: build_scummvm.sh first.
cmake_minimum_required(VERSION 3.20)
project(rdscumm LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/output/bin)
set(SV ${CMAKE_SOURCE_DIR}/third_party/scummvm)
set(SVB ${CMAKE_SOURCE_DIR}/build/scummvm-all)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED sdl2)

# --- the bridge: the only code that sees ScummVM headers
add_library(rds_bridge OBJECT src/bridge/host.cpp src/bridge/capture.cpp src/bridge/capture_sci.cpp src/bridge/capture_sci32.cpp src/bridge/capture_gob.cpp src/bridge/capture_kyra.cpp src/bridge/capture_sky.cpp src/bridge/capture_sword1.cpp src/bridge/capture_saga.cpp src/bridge/capture_blade.cpp src/bridge/capture_grim.cpp src/bridge/capture_ags.cpp src/bridge/capture_wme.cpp src/bridge/shelf.cpp src/bridge/update.cpp ${SV}/backends/platform/sdl/win32/win32_wrapper.cpp)
target_include_directories(rds_bridge PUBLIC src/bridge ${SDL2_INCLUDE_DIRS} PRIVATE src ${SVB} ${SV} ${SV}/engines)
target_compile_definitions(rds_bridge PRIVATE HAVE_CONFIG_H RELEASE_BUILD WIN32 UNICODE _UNICODE
  ENABLE_SCUMM=STATIC_PLUGIN ENABLE_SCUMM_7_8 ENABLE_SCI=STATIC_PLUGIN ENABLE_SCI32 ENABLE_FOXTAIL ENABLE_HEROCRAFT ENABLE_SAGA=STATIC_PLUGIN ENABLE_IHNM) # must equal the flags ScummVM was built with: they change class layouts
target_compile_options(rds_bridge PRIVATE -w -fno-operator-names)
set(SVLIBS engines/scumm/libscumm engines/sci/libsci engines/sky/libsky engines/agos/libagos engines/sword1/libsword1 engines/saga/libsaga engines/mohawk/libmohawk engines/gob/libgob engines/kyra/libkyra engines/bladerunner/libbladerunner engines/grim/libgrim engines/ags/libags engines/wintermute/libwintermute engines/libengines gui/libgui backends/libbackends video/libvideo image/libimage
  graphics/libgraphics audio/libaudio audio/softsynth/mt32/libmt32 math/libmath common/libcommon
  common/formats/libformats common/compression/libcompression base/libbase)
list(TRANSFORM SVLIBS PREPEND ${SVB}/)
list(TRANSFORM SVLIBS APPEND .a)
# Everything static: the programs need no DLLs of ours. FLAC and libmad: see build_scummvm.sh.
set(DEPS ${CMAKE_SOURCE_DIR}/build/deps/mingw64/lib)
target_link_libraries(rds_bridge PUBLIC -static -Wl,--start-group ${SVLIBS} -Wl,--end-group
  ${CMAKE_SOURCE_DIR}/build/deps/ft/lib/libfreetype.a ${DEPS}/libFLAC.a ${DEPS}/libmad.a ${DEPS}/libtheoradec.a ${DEPS}/libmpeg2.a ${DEPS}/libjpeg.a vorbisfile vorbis ogg png16 z ${SDL2_STATIC_LIBRARIES} winmm gdi32 ws2_32 ole32 uuid winspool winhttp shell32)

# Game detection tables; ScummVM links these objects directly (written by build_scummvm.sh).
file(STRINGS ${SVB}/detect_objs.txt SVDETECT)
list(TRANSFORM SVDETECT PREPEND ${SVB}/)

function(rds_app name)
  add_executable(${name} ${ARGN} ${SVDETECT})
  target_include_directories(${name} PRIVATE src third_party/stb)
  target_link_libraries(${name} PRIVATE rds_bridge)
  target_compile_definitions(${name} PRIVATE SDL_MAIN_HANDLED)
endfunction()
rds_app(rds_flat src/app/flat_main.cpp)
rds_app(rds_roomdump src/app/roomdump_main.cpp)
rds_app(rds_probe src/app/probe_main.cpp)
add_library(rds_scene STATIC src/scene/room_scene.cpp src/scene/deep_scene.cpp src/scene/fill.cpp src/scene/adjust.cpp src/render/renderer.cpp third_party/glad/src/glad.c)
target_include_directories(rds_scene PUBLIC src src/bridge third_party/glad/include)
rds_app(rds_view src/app/view_main.cpp)
target_link_libraries(rds_view PRIVATE rds_scene opengl32)
rds_app(rds_trailer src/app/trailer_main.cpp)
target_link_libraries(rds_trailer PRIVATE rds_scene opengl32)
rds_app(rds_play src/app/play_main.cpp)
target_link_libraries(rds_play PRIVATE rds_scene opengl32 -mwindows)
rds_app(rds_vr src/app/vr_main.cpp)
target_include_directories(rds_vr PRIVATE third_party/openxr/include)
target_link_libraries(rds_vr PRIVATE rds_scene opengl32 advapi32 -mwindows)
# Simulated headset for tests (RDS_XR_RUNTIME=output/bin/xrmock.json)
add_library(rds_xrmock SHARED third_party/xrmock/xr_mock.cpp)
target_include_directories(rds_xrmock PRIVATE third_party/openxr/include)
target_compile_options(rds_xrmock PRIVATE -w)
target_link_libraries(rds_xrmock PRIVATE opengl32 -static)
file(WRITE ${CMAKE_SOURCE_DIR}/output/bin/xrmock.json "{\"file_format_version\":\"1.0.0\",\"runtime\":{\"name\":\"rdscumm mock\",\"library_path\":\"librds_xrmock.dll\"}}\n")
