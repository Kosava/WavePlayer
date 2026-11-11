cmake_minimum_required(VERSION 3.16)
project(waveplayer VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network DBus)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)
pkg_check_modules(LIBTORRENT REQUIRED IMPORTED_TARGET libtorrent-rasterbar)

# Jezgro bez UI-a (koristi ga i test)
find_package(ZLIB REQUIRED)
add_library(wavecore STATIC src/config.cpp src/resumestore.cpp src/mediautil.cpp src/gamepaddecoder.cpp src/youtube.cpp src/medialibrary.cpp)
target_include_directories(wavecore PUBLIC src)
target_link_libraries(wavecore PUBLIC Qt6::Core ZLIB::ZLIB)

add_executable(waveplayer
    src/main.cpp
    src/mpvengine.cpp
    src/themes.cpp
    src/singleinstance.cpp
    src/titlebar.cpp
    src/welcomewidget.cpp
    src/videowidget.cpp
    src/controls.cpp
    src/playlistpanel.cpp
    src/overlay.cpp
    src/settingsdialog.cpp
    src/aboutdialog.cpp
    src/mainwindow.cpp
    src/torrentengine.cpp
    src/torrentoverlay.cpp
    src/subtitlesearch.cpp
    src/subtitledialog.cpp
    src/tmdb.cpp
    src/tmdbdialog.cpp
    src/gamepad.cpp
    src/mpris.cpp
    src/youtubedialog.cpp
    src/librarydialog.cpp
    src/pluginmanager.cpp
    include/waveplugin.h
    resources/resources.qrc
)
include(GNUInstallDirs)
set(WAVE_PLUGIN_DIR "${CMAKE_INSTALL_FULL_LIBDIR}/waveplayer/plugins")
target_include_directories(waveplayer PRIVATE include)
target_compile_definitions(waveplayer PRIVATE APP_VERSION="${PROJECT_VERSION}" WAVE_PLUGIN_DIR="${WAVE_PLUGIN_DIR}")
# Plugini zovu simbole iz Qt-a, ne iz plejera — export nije potreban
target_link_libraries(waveplayer PRIVATE wavecore Qt6::Widgets Qt6::Network Qt6::DBus PkgConfig::MPV PkgConfig::LIBTORRENT)

install(TARGETS waveplayer DESTINATION bin)
install(FILES packaging/waveplayer.desktop DESTINATION share/applications)
install(FILES packaging/waveplayer.svg DESTINATION share/icons/hicolor/scalable/apps)
install(FILES include/waveplugin.h DESTINATION include/waveplayer)

# Primer plugina (-DWAVE_BUILD_EXAMPLE_PLUGIN=OFF da se preskoči)
option(WAVE_BUILD_EXAMPLE_PLUGIN "Build hello primer plugin" ON)
if(WAVE_BUILD_EXAMPLE_PLUGIN)
    add_library(hello_plugin MODULE examples/hello-plugin/helloplugin.cpp)
    target_include_directories(hello_plugin PRIVATE include)
    target_link_libraries(hello_plugin PRIVATE Qt6::Widgets)
    install(TARGETS hello_plugin DESTINATION ${WAVE_PLUGIN_DIR})
endif()

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE wavecore)
add_test(NAME test_core COMMAND test_core)
