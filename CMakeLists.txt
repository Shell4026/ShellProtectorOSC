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