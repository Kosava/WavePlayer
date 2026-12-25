cmake_minimum_required(VERSION 3.16)
project(waveplayer VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)   # [=, this] u lambdama
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Concurrent Widgets Network DBus OpenGLWidgets Svg)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)
pkg_check_modules(LIBTORRENT REQUIRED IMPORTED_TARGET libtorrent-rasterbar)

# Jezgro bez UI-a (koristi ga i test)
find_package(ZLIB REQUIRED)
add_library(wavecore STATIC src/playerlogic.cpp src/i18n.cpp src/config.cpp src/resumestore.cpp src/mediautil.cpp src/gamepaddecoder.cpp src/youtube.cpp src/medialibrary.cpp)
target_include_directories(wavecore PUBLIC src)
target_link_libraries(wavecore PUBLIC Qt6::Core ZLIB::ZLIB)

add_executable(waveplayer
    src/main.cpp
    src/mpvengine.cpp
    src/themes.cpp
    src/singleinstance.cpp
    src/titlebar.cpp
    src/frameless.cpp
    src/mpvsurface.cpp
    src/welcomewidget.cpp
    src/videowidget.cpp
    src/controls.cpp
    src/cinema.cpp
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
target_link_libraries(waveplayer PRIVATE Qt6::Concurrent wavecore Qt6::Widgets Qt6::OpenGLWidgets Qt6::Svg Qt6::Network Qt6::DBus PkgConfig::MPV PkgConfig::LIBTORRENT)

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

# Jezičar: prevod hrvatskih titlova. Jezgro je u Rust-u, pa se bez cargo-a preskače.
find_program(CARGO cargo)
option(WAVE_BUILD_JEZICAR_PLUGIN "Build Jezičar subtitle plugin (needs Rust)" ON)
if(WAVE_BUILD_JEZICAR_PLUGIN AND NOT CARGO)
    message(WARNING "cargo nije pronađen: dodatak Jezičar se ne gradi")
elseif(WAVE_BUILD_JEZICAR_PLUGIN)
    set(JEZICAR_LIB "${CMAKE_BINARY_DIR}/jezicar/release/libjezicar_ffi.a")
    add_custom_target(jezicar_core
        COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${CMAKE_BINARY_DIR}/jezicar" ${CARGO} build --quiet --release --locked -p jezicar-ffi
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/plugins/jezicar"
        BYPRODUCTS "${JEZICAR_LIB}"
        VERBATIM)
    add_library(jezicar_plugin MODULE plugins/jezicar/jezicarplugin.cpp)
    add_dependencies(jezicar_plugin jezicar_core)
    target_include_directories(jezicar_plugin PRIVATE include)
    target_link_libraries(jezicar_plugin PRIVATE Qt6::Widgets "${JEZICAR_LIB}")
    # Rad sa arhivama iz jezgra ovde se ne koristi: gc-sections ga izbacuje, pa libarchive ne treba.
    target_link_options(jezicar_plugin PRIVATE "LINKER:--exclude-libs,ALL" "LINKER:--gc-sections" "LINKER:--no-undefined")
    set_target_properties(jezicar_plugin PROPERTIES CXX_VISIBILITY_PRESET hidden)
    install(TARGETS jezicar_plugin DESTINATION ${WAVE_PLUGIN_DIR})
endif()

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE wavecore)
add_test(NAME test_core COMMAND test_core)

find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(test_windows tests/test_windows.cpp src/frameless.cpp src/titlebar.cpp src/welcomewidget.cpp src/themes.cpp resources/resources.qrc)
target_include_directories(test_windows PRIVATE src)
target_link_libraries(test_windows PRIVATE wavecore Qt6::Widgets Qt6::Test)
add_test(NAME test_windows COMMAND test_windows -platform offscreen)
add_executable(test_cinema tests/test_cinema.cpp src/playlistpanel.cpp src/mpvengine.cpp src/cinema.cpp src/themes.cpp resources/resources.qrc)
target_link_libraries(test_cinema PRIVATE PkgConfig::MPV wavecore Qt6::Widgets Qt6::Svg Qt6::Test)
add_test(NAME test_cinema COMMAND test_cinema -platform offscreen)
add_executable(test_subtitles tests/test_subtitles.cpp src/subtitlesearch.cpp src/subtitledialog.cpp src/themes.cpp resources/resources.qrc)
target_link_libraries(test_subtitles PRIVATE Qt6::Widgets wavecore Qt6::Network Qt6::Test)
add_test(NAME test_subtitles COMMAND test_subtitles -platform offscreen)
add_executable(test_i18n tests/test_i18n.cpp src/settingsdialog.cpp src/frameless.cpp src/themes.cpp src/welcomewidget.cpp resources/resources.qrc)
target_compile_definitions(test_i18n PRIVATE SOURCE_DIR="${CMAKE_SOURCE_DIR}" APP_VERSION="${PROJECT_VERSION}")
target_link_libraries(test_i18n PRIVATE wavecore Qt6::Widgets Qt6::Test)
add_test(NAME test_i18n COMMAND test_i18n -platform offscreen)
if(TARGET jezicar_plugin)
    add_executable(test_jezicar tests/test_jezicar.cpp)
    add_dependencies(test_jezicar jezicar_plugin)
    target_include_directories(test_jezicar PRIVATE include)
    target_compile_definitions(test_jezicar PRIVATE JEZICAR_PLUGIN="$<TARGET_FILE:jezicar_plugin>")
    target_link_libraries(test_jezicar PRIVATE Qt6::Widgets Qt6::Test)
    add_test(NAME test_jezicar COMMAND test_jezicar -platform offscreen)
endif()
