cmake_minimum_required(VERSION 3.21)
project(pelihalli VERSION 0.39.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Qml Quick QuickControls2 Sql Network DBus)
find_package(SDL3 REQUIRED)
qt_standard_project_setup(REQUIRES 6.5)

set(core_sources
    src/game.h
    src/vdf.h src/vdf.cpp
    src/steam.h src/steam.cpp
    src/steamlines.h src/steamlines.cpp
    src/minecraft.h src/minecraft.cpp
    src/windows.h src/windows.cpp
    src/reports.h src/reports.cpp
    src/states.h src/states.cpp
    src/padlayout.h src/padlayout.cpp
    src/remapper.h src/remapper.cpp
    src/layouts.h src/layouts.cpp
    src/trouble.h src/trouble.cpp
    src/appinfo.h src/appinfo.cpp
    src/calibration.h src/calibration.cpp
    src/proton.h src/proton.cpp
    src/database.h src/database.cpp
    src/processes.h src/processes.cpp
    src/library.h src/library.cpp
    src/collections.h src/collections.cpp
    src/gamemode.h src/gamemode.cpp
    src/extras.h src/extras.cpp
    src/compat.h src/compat.cpp
    src/beats.h src/beats.cpp
    src/pace.h src/pace.cpp
    src/relay.h src/relay.cpp
    src/host.h src/host.cpp
    src/news.h src/news.cpp
    src/galaxy.h src/galaxy.cpp
    src/chime.h src/chime.cpp
    src/media.h src/media.cpp
    src/volume.h src/volume.cpp
    src/hotkey.h src/hotkey.cpp
    src/notes.h src/notes.cpp
    src/performance.h src/performance.cpp
    src/batteries.h src/batteries.cpp
    src/specs.h src/specs.cpp
    src/archive.h src/archive.cpp
    src/recorder.h src/recorder.cpp
    src/captures.h src/captures.cpp
    src/deals.h src/deals.cpp
    src/gamedisplay.h src/gamedisplay.cpp
    src/direct.h src/direct.cpp
    src/online.h src/online.cpp src/secrets.h
    src/stores.h src/stores.cpp
    src/saves.h src/saves.cpp
    src/importer.h src/importer.cpp
    src/yaml.h src/yaml.cpp
    src/emulators.h src/emulators.cpp
    src/desktop.h src/desktop.cpp
    src/windowwatch.h src/windowwatch.cpp
    src/portal.h src/portal.cpp
    src/saveplaces.h src/saveplaces.cpp
    src/backups.h src/backups.cpp
    src/shortcuts.h src/shortcuts.cpp
    src/stats.h src/stats.cpp
    src/achievements.h src/achievements.cpp
    src/launchers.h src/launchers.cpp
    src/modfiles.h src/modfiles.cpp
    src/storage.h src/storage.cpp
    src/mods.h src/mods.cpp
    src/nav.h src/nav.cpp
)

qt_add_executable(pelihalli
    src/main.cpp
    ${core_sources}
    src/input.h src/input.cpp
    src/layer.h src/layer.cpp
    src/filebrowser.h src/filebrowser.cpp
    src/settings.h
    src/artprovider.h
    src/colorscheme.h src/colorscheme.cpp
    src/shellstate.h src/scaledload.h
)
target_include_directories(pelihalli PRIVATE src)

file(GLOB qml_files RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS qml/*.qml)
set_source_files_properties(qml/Theme.qml qml/Icons.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()
qt_add_qml_module(pelihalli URI Pelihalli VERSION 1.0 RESOURCE_PREFIX / QML_FILES ${qml_files})

# The app icon, built in for the window icon (installed to the icon theme below)
qt_add_resources(pelihalli "pelihalli_icon" PREFIX "/" FILES data/pelihalli.svg)
qt_add_resources(pelihalli "pelihalli_arcade" PREFIX "/" FILES data/arcade.txt)
qt_add_resources(pelihalli "pelihalli_sounds" PREFIX "/" FILES data/sounds/unlocked.flac data/sounds/rare.flac)

target_compile_definitions(pelihalli PRIVATE PROJECT_VERSION_STRING="${PROJECT_VERSION}")
option(PELIHALLI_TRYING "For development: more steps in PELIHALLI_KEYS" OFF)
if(PELIHALLI_TRYING)
    target_compile_definitions(pelihalli PRIVATE PELIHALLI_TRYING)
endif()
target_link_libraries(pelihalli PRIVATE ${CMAKE_DL_LIBS}
    Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Sql Qt6::Network Qt6::DBus SDL3::SDL3)

# Windows on top of a game in full screen. Without it achievements are notifications.
find_package(LayerShellQt QUIET)
find_library(WAYLAND_CLIENT wayland-client)
if(TARGET LayerShellQt::Interface AND WAYLAND_CLIENT)
    target_link_libraries(pelihalli PRIVATE LayerShellQt::Interface ${WAYLAND_CLIENT})
    target_compile_definitions(pelihalli PRIVATE HAVE_LAYER_SHELL)
    if(LayerShellQt_VERSION VERSION_GREATER_EQUAL 6.6)
        target_compile_definitions(pelihalli PRIVATE LAYER_SHELL_ACTIVE_SCREEN)
    endif()
    message(STATUS "layer-shell-qt ${LayerShellQt_VERSION}: achievements are shown as cards")
else()
    message(STATUS "layer-shell-qt not found: achievements are shown as notifications only")
endif()

include(GNUInstallDirs)
install(TARGETS pelihalli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/pelihalli.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/pelihalli.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

option(BUILD_TESTING "Build the tests" OFF)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    qt_add_executable(tst_core tests/tst_core.cpp ${core_sources})
    qt_add_resources(tst_core "core_arcade" PREFIX "/" FILES data/arcade.txt)
    target_link_libraries(tst_core PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Sql Qt6::Network Qt6::DBus Qt6::Test ${CMAKE_DL_LIBS})
    add_test(NAME core COMMAND tst_core)
    qt_add_executable(tst_input tests/tst_input.cpp src/input.h src/input.cpp src/calibration.h src/calibration.cpp src/padlayout.h src/padlayout.cpp src/remapper.h src/remapper.cpp src/layouts.h src/layouts.cpp)
    target_link_libraries(tst_input PRIVATE Qt6::Gui Qt6::Qml Qt6::Test SDL3::SDL3)
    add_test(NAME input COMMAND tst_input)
    qt_add_executable(tst_stores tests/tst_stores.cpp ${core_sources})
    qt_add_resources(tst_stores "stores_arcade" PREFIX "/" FILES data/arcade.txt)
    target_link_libraries(tst_stores PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Sql Qt6::Network Qt6::DBus Qt6::Test ${CMAKE_DL_LIBS})
    target_compile_definitions(tst_stores PRIVATE STAND_INS="${CMAKE_CURRENT_SOURCE_DIR}/tests/stand-ins")
    add_test(NAME stores COMMAND tst_stores)
    set_tests_properties(core input stores PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
