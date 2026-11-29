cmake_minimum_required(VERSION 3.24)
project(IsoGrowingPlayer VERSION 0.3.0 LANGUAGES CXX)
set(APP_VERSION_SHORT "0.3")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

# GStreamer (MSVC x64) z biblioteki FFmpeg i dav1d, ktore sa w tym samym pakiecie; sciezki jawnie, bez pkg-config.
set(GST_ROOT "$ENV{GSTREAMER_1_0_ROOT_MSVC_X86_64}" CACHE PATH "Katalog GStreamera MSVC x86_64")
file(TO_CMAKE_PATH "${GST_ROOT}" GST_ROOT)
string(REGEX REPLACE "/$" "" GST_ROOT "${GST_ROOT}")
if(NOT EXISTS "${GST_ROOT}/include/gstreamer-1.0/gst/gst.h")
    message(FATAL_ERROR "Nie znaleziono GStreamera (pakiet development) w '${GST_ROOT}'. Ustaw GST_ROOT lub GSTREAMER_1_0_ROOT_MSVC_X86_64.")
endif()

file(GLOB_RECURSE SRC CONFIGURE_DEPENDS src/*.cpp src/*.h)
# Ikona: res/app.rc daje ikone pliku EXE (Eksplorator, pasek zadan), zasob Qt - ikone okien programu.
qt_add_executable(IsoGrowingPlayer WIN32 ${SRC} res/app.rc)
qt_add_resources(IsoGrowingPlayer "appicon" PREFIX "/" BASE res FILES res/icon.png res/splash.png)

target_include_directories(IsoGrowingPlayer PRIVATE
    src
    "${GST_ROOT}/include"
    "${GST_ROOT}/include/gstreamer-1.0"
    "${GST_ROOT}/include/glib-2.0"
    "${GST_ROOT}/lib/glib-2.0/include")
target_link_directories(IsoGrowingPlayer PRIVATE "${GST_ROOT}/lib")
target_link_libraries(IsoGrowingPlayer PRIVATE
    Qt6::Widgets Qt6::Network
    gstreamer-1.0 gstapp-1.0 gobject-2.0 glib-2.0
    avcodec avutil swresample swscale dav1d
    dwmapi user32 winmm)
target_compile_definitions(IsoGrowingPlayer PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
    APP_VERSION="${APP_VERSION_SHORT}")
# naglowki bibliotek zewnetrznych zglaszaja mnostwo ostrzezen - sa traktowane jako "external"
target_compile_options(IsoGrowingPlayer PRIVATE /W4 /permissive- /utf-8 /MP /external:W0 "/external:I${GST_ROOT}/include")
