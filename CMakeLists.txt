cmake_minimum_required(VERSION 3.21)

project(voicecontroller VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(VOICECONTROLLER_WITH_PIPEWIRE "Build the native PipeWire backend (needs libpipewire-0.3 headers)" ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets LinguistTools)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PULSE REQUIRED IMPORTED_TARGET libpulse)
if(VOICECONTROLLER_WITH_PIPEWIRE)
    pkg_check_modules(PIPEWIRE IMPORTED_TARGET libpipewire-0.3)
endif()

qt_standard_project_setup()
set(CMAKE_AUTORCC ON)

set(VOICECONTROLLER_SOURCES
    src/main.cpp
    src/core/AudioTypes.h
    src/core/AudioBackend.h src/core/AudioBackend.cpp
    src/core/AppSettings.h src/core/AppSettings.cpp
    src/core/BackendFactory.h src/core/BackendFactory.cpp
    src/core/RouteManager.h src/core/RouteManager.cpp
    src/backends/pulse/PulseBackend.h src/backends/pulse/PulseBackend.cpp
    src/ui/BlueprintView.h src/ui/BlueprintView.cpp
    src/ui/ChannelStrip.h src/ui/ChannelStrip.cpp
    src/ui/I18n.h src/ui/I18n.cpp
    src/ui/ListView.h src/ui/ListView.cpp
    src/ui/MainWindow.h src/ui/MainWindow.cpp
    src/ui/Mixer.h src/ui/Mixer.cpp
    src/ui/SettingsDialog.h src/ui/SettingsDialog.cpp
    src/ui/StripView.h src/ui/StripView.cpp
    src/ui/ThemeManager.h src/ui/ThemeManager.cpp
    src/ui/TitleBar.h src/ui/TitleBar.cpp
    src/ui/VirtualDeviceDialog.h src/ui/VirtualDeviceDialog.cpp
    src/ui/VuMeter.h src/ui/VuMeter.cpp
    resources/resources.qrc
)

# Decide the backend sources before the target is created so AUTOMOC always
# sees every QObject header, also when an existing build dir is reconfigured.
if(PIPEWIRE_FOUND)
    list(APPEND VOICECONTROLLER_SOURCES
        src/backends/pipewire/PipeWireBackend.h src/backends/pipewire/PipeWireBackend.cpp)
endif()

qt_add_executable(voicecontroller ${VOICECONTROLLER_SOURCES})

target_include_directories(voicecontroller PRIVATE src)
target_compile_definitions(voicecontroller PRIVATE VOICECONTROLLER_VERSION="${PROJECT_VERSION}")
target_link_libraries(voicecontroller PRIVATE Qt6::Widgets PkgConfig::PULSE)

if(PIPEWIRE_FOUND)
    message(STATUS "voicecontroller: native PipeWire backend enabled (libpipewire ${PIPEWIRE_VERSION})")
    target_compile_definitions(voicecontroller PRIVATE HAVE_PIPEWIRE)
    target_link_libraries(voicecontroller PRIVATE PkgConfig::PIPEWIRE)
else()
    message(WARNING "voicecontroller: libpipewire-0.3 not found, only the PulseAudio backend will be built "
                    "(it also works on PipeWire through pipewire-pulse). Install pipewire-devel to enable it.")
endif()

qt_add_translations(voicecontroller
    TS_FILES translations/voicecontroller_tr.ts
    RESOURCE_PREFIX /i18n
    LUPDATE_OPTIONS -no-obsolete -locations none
)

include(GNUInstallDirs)
install(TARGETS voicecontroller RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES resources/voicecontroller.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/icons/voicecontroller.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
