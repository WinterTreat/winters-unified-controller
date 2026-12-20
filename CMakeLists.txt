cmake_minimum_required(VERSION 3.21)
project(winters-unified-controller-gui VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Svg Gui DBus LinguistTools)
find_package(Qt6 6.4 QUIET OPTIONAL_COMPONENTS GuiPrivate)
find_package(SDL3 REQUIRED CONFIG)
qt_standard_project_setup()
set(CMAKE_AUTORCC ON)

qt_add_executable(winters-unified-controller-gui
  src/main.cpp
  src/AboutDialog.cpp  src/AboutDialog.h
  src/I18n.cpp         src/I18n.h
  src/MainWindow.cpp   src/MainWindow.h
  src/EditorPage.cpp   src/EditorPage.h
  src/OptionsPage.cpp  src/OptionsPage.h
  src/ShortcutsPage.cpp src/ShortcutsPage.h
  src/CaptureField.cpp src/CaptureField.h
  src/KeyboardInhibitor.cpp src/KeyboardInhibitor.h
  src/ControllerMonitor.cpp src/ControllerMonitor.h
  src/AppSettings.cpp  src/AppSettings.h
  src/DeviceCard.cpp   src/DeviceCard.h
  src/ToggleSwitch.cpp src/ToggleSwitch.h
  src/Icons.cpp        src/Icons.h
  src/ConfigStore.cpp  src/ConfigStore.h
  src/Theme.cpp        src/Theme.h
  src/ThemedComboBox.cpp src/ThemedComboBox.h
  src/Zoom.cpp         src/Zoom.h
  src/InputProbe.cpp   src/InputProbe.h
  src/ServiceController.cpp src/ServiceController.h
  src/LogWindow.cpp    src/LogWindow.h
  src/SdlProbe.cpp     src/SdlProbe.h
  src/Profile.h
  resources/resources.qrc
)
target_link_libraries(winters-unified-controller-gui PRIVATE Qt6::Widgets Qt6::Svg Qt6::DBus SDL3::SDL3)
# The version shown in Settings > About and by --version: the one of project() above.
target_compile_definitions(winters-unified-controller-gui PRIVATE WINTERS_VERSION="${PROJECT_VERSION}")

# Translations. English is the language of the strings in the code; every other language is a .ts file here, compiled
# to .qm and embedded in the executable under :/i18n. To add a language: create its .ts (see translations/README.md)
# and add it to this list, nothing else. Build the target `update_translations` to refresh the .ts files after
# changing strings in the code.
qt_add_translations(winters-unified-controller-gui
  TS_FILES
    translations/winters-unified-controller_es.ts
  RESOURCE_PREFIX /i18n
)

# Optional: Wayland "keyboard shortcuts inhibit" protocol, so that while a key combination is being captured the
# desktop's own shortcuts (e.g. META + W in KDE Plasma) do not fire. Needs the Wayland client library, the protocol
# XML (package wayland-protocols), wayland-scanner and Qt >= 6.5 (QNativeInterface::QWaylandApplication and the
# private QNativeInterface::Private::QWaylandWindow, which is why Qt6::GuiPrivate is needed; Arch ships those headers
# inside qt6-base).
# If anything is missing the app still builds; outside KDE Plasma (which is also handled
# through D-Bus) it just cannot suppress those shortcuts on Wayland.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
  pkg_check_modules(WAYLAND_PROTOCOLS QUIET wayland-protocols)
endif()
find_program(WAYLAND_SCANNER wayland-scanner)
if(WAYLAND_CLIENT_FOUND AND WAYLAND_PROTOCOLS_FOUND AND WAYLAND_SCANNER AND TARGET Qt6::GuiPrivate)
  pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
  set(INHIBIT_XML "${WAYLAND_PROTOCOLS_DIR}/unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml")
  if(EXISTS "${INHIBIT_XML}")
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_LIBRARIES Qt6::Gui Qt6::GuiPrivate PkgConfig::WAYLAND_CLIENT)
    check_cxx_source_compiles("
      #include <QGuiApplication>
      #include <QWindow>
      #include <QtGui/qguiapplication_platform.h>
      #include <QtGui/qpa/qplatformwindow_p.h>
      #include <wayland-client.h>
      int main(int argc, char **argv) {
        QGuiApplication a(argc, argv);
        auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
        QWindow w;
        auto *win = w.nativeInterface<QNativeInterface::Private::QWaylandWindow>();
        wl_display *d = app ? app->display() : nullptr;
        wl_seat *s = app ? app->lastInputSeat() : nullptr;
        wl_surface *f = win ? win->surface() : nullptr;
        return (d && s && f) ? 0 : 1;
      }" WINTERS_WAYLAND_PRIVATE_OK)
    unset(CMAKE_REQUIRED_LIBRARIES)
    if(WINTERS_WAYLAND_PRIVATE_OK)
      set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/wayland-gen")
      file(MAKE_DIRECTORY "${GEN_DIR}")
      add_custom_command(
        OUTPUT "${GEN_DIR}/keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
        COMMAND "${WAYLAND_SCANNER}" client-header "${INHIBIT_XML}"
                "${GEN_DIR}/keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
        DEPENDS "${INHIBIT_XML}")
      add_custom_command(
        OUTPUT "${GEN_DIR}/keyboard-shortcuts-inhibit-unstable-v1-protocol.c"
        COMMAND "${WAYLAND_SCANNER}" private-code "${INHIBIT_XML}"
                "${GEN_DIR}/keyboard-shortcuts-inhibit-unstable-v1-protocol.c"
        DEPENDS "${INHIBIT_XML}")
      target_sources(winters-unified-controller-gui PRIVATE
        "${GEN_DIR}/keyboard-shortcuts-inhibit-unstable-v1-client-protocol.h"
        "${GEN_DIR}/keyboard-shortcuts-inhibit-unstable-v1-protocol.c")
      target_include_directories(winters-unified-controller-gui PRIVATE "${GEN_DIR}")
      target_link_libraries(winters-unified-controller-gui PRIVATE PkgConfig::WAYLAND_CLIENT Qt6::GuiPrivate)
      target_compile_definitions(winters-unified-controller-gui PRIVATE WINTERS_WAYLAND_INHIBIT)
      message(STATUS "Wayland keyboard-shortcuts-inhibit: enabled")
    endif()
  endif()
endif()
if(NOT WINTERS_WAYLAND_PRIVATE_OK)
  message(STATUS "Wayland keyboard-shortcuts-inhibit: disabled (needs wayland-client, wayland-protocols, wayland-scanner, Qt >= 6.5 and Qt6::GuiPrivate; see CMakeConfigureLog.yaml for the failed test)")
endif()
