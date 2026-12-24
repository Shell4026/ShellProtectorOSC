cmake_minimum_required (VERSION 3.8)

project ("ShellProtectorOSC" LANGUAGES CXX)
file(GLOB ShellSRC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*.cpp)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED true)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

add_executable (ShellProtectorOSC WIN32 ${ShellSRC})
target_precompile_headers(ShellProtectorOSC PUBLIC "${CMAKE_SOURCE_DIR}/include/PCH.h")
target_include_directories(ShellProtectorOSC PRIVATE "${CMAKE_SOURCE_DIR}/include")
message(STATUS "Include directories: ${CMAKE_SOURCE_DIR}/include")
message(STATUS "SRC: ${ShellSRC}")

include(FetchContent)
FetchContent_Declare(
  sfml
  GIT_REPOSITORY "https://github.com/SFML/SFML"
  GIT_TAG "2.6.2"
)
# Not used, and on Linux it would need the OpenAL, FLAC and Vorbis headers
set(SFML_BUILD_AUDIO OFF CACHE BOOL "" FORCE)
if (NOT WIN32)
  # Linux doesn't look for libraries next to the executable, so link SFML in and ship a single file
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
endif()
FetchContent_MakeAvailable(sfml)
target_link_libraries(ShellProtectorOSC PUBLIC sfml-system sfml-graphics sfml-window sfml-network)

if (UNIX AND NOT APPLE)
  # traypp includes libappindicator's header and links it. Distributions ship either libappindicator or its fork
  # Ayatana AppIndicator, so instead traypp gets a stand-in header without a library, and AppIndicatorLoader.cpp
  # loads whichever is installed at run time.
  set(APPINDICATOR_SHIM_DIR "${CMAKE_SOURCE_DIR}/external/appindicator")
  file(WRITE "${CMAKE_BINARY_DIR}/appindicator-shim/appindicator3-0.1.pc"
    "Name: appindicator3-0.1\nDescription: Loads AppIndicator at run time\nVersion: 0.1\n"
    "Cflags: -I${APPINDICATOR_SHIM_DIR}\n")
  set(ENV{PKG_CONFIG_PATH} "${CMAKE_BINARY_DIR}/appindicator-shim:$ENV{PKG_CONFIG_PATH}")
  # pkg_check_modules keeps an earlier result, which may be the real library
  unset(__pkg_config_checked_APPINDICATOR CACHE)
  target_include_directories(ShellProtectorOSC PRIVATE "${APPINDICATOR_SHIM_DIR}")
  target_link_libraries(ShellProtectorOSC PRIVATE ${CMAKE_DL_LIBS})
endif()

FetchContent_Declare(
  traypp
  GIT_REPOSITORY "https://github.com/Soundux/traypp"
  GIT_TAG "698db7d58dd450cc9e30dc12d3bd0c5ca4d6a5b1"
)
FetchContent_MakeAvailable(traypp)
if (UNIX)
  # traypp turns warnings into errors in Debug builds, which newer compilers and GTK versions trip over
  target_compile_options(tray PRIVATE -Wno-error)
endif()
target_link_libraries(ShellProtectorOSC PUBLIC tray)

add_subdirectory(${CMAKE_SOURCE_DIR}/external/imgui)
target_link_libraries(ShellProtectorOSC PUBLIC ImGUI)

# Pin the single-header dependencies and reuse verified downloads for offline builds.
set(QUERY_HEADERS "${CMAKE_BINARY_DIR}/oscquery")
function(query_header name url checksum)
  file(DOWNLOAD "${url}" "${QUERY_HEADERS}/${name}"
       EXPECTED_HASH SHA256=${checksum} TLS_VERIFY ON TIMEOUT 60)
endfunction()
query_header(mdns.h https://raw.githubusercontent.com/mjansson/mdns/a569c4759bd47e0f2a7bfc4d4c19620445782806/mdns.h
  e4ea21d627178f6b5501a608aceccd0cd6ac4e9f20922d42c0de140468479405)
query_header(json.hpp https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp
  aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63)
# OSCQuery needs the bare ?HOST_INFO flag. Versions that append '=' break strict servers.
query_header(httplib.h https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.20.1/httplib.h
  7d3f813d05dad23b9c66eb6d9c1ff3d66f6acfaf6e5900ce960f7990e78079ea)

# Winsock2 has to precede windows.h in the application's PCH.
set_source_files_properties(src/OscQuery.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_include_directories(ShellProtectorOSC PRIVATE "${QUERY_HEADERS}")
if(WIN32)
  target_link_libraries(ShellProtectorOSC PRIVATE ws2_32 iphlpapi)
endif()
