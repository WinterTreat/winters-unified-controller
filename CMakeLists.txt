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
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBEVDEV REQUIRED IMPORTED_TARGET libevdev)   # includes libevdev-uinput
find_package(Qt6 6.4 REQUIRED COMPONENTS Network)
# The executable also runs as root: it must never look for libraries in a folder of the build.
set(CMAKE_SKIP_RPATH ON)
qt_standard_project_setup()
set(CMAKE_AUTORCC ON)

qt_add_executable(winters-unified-controller-gui
  src/app/main.cpp
  src/dialogs/AboutDialog.cpp  src/dialogs/AboutDialog.h
  src/core/I18n.cpp         src/core/I18n.h
  src/app/MainWindow.cpp   src/app/MainWindow.h
  src/pages/EditorPage.cpp   src/pages/EditorPage.h
  src/pages/OptionsPage.cpp  src/pages/OptionsPage.h
  src/pages/ShortcutsPage.cpp src/pages/ShortcutsPage.h
  src/pages/TestPage.cpp     src/pages/TestPage.h
  src/widgets/GamepadView.cpp src/widgets/GamepadView.h
  src/widgets/CaptureField.cpp src/widgets/CaptureField.h
  src/input/KeyboardInhibitor.cpp src/input/KeyboardInhibitor.h
  src/input/ControllerMonitor.cpp src/input/ControllerMonitor.h
  src/core/AppSettings.cpp  src/core/AppSettings.h
  src/widgets/DeviceCard.cpp   src/widgets/DeviceCard.h
  src/widgets/ToggleSwitch.cpp src/widgets/ToggleSwitch.h
  src/widgets/Icons.cpp        src/widgets/Icons.h
  src/core/ConfigStore.cpp  src/core/ConfigStore.h
  src/theme/BlurBehind.cpp src/theme/BlurBehind.h
  src/theme/Theme.cpp        src/theme/Theme.h
  src/widgets/ThemedComboBox.cpp src/widgets/ThemedComboBox.h
  src/theme/Ui.cpp           src/theme/Ui.h
  src/input/InputProbe.cpp   src/input/InputProbe.h
  src/core/CaptureController.cpp src/core/CaptureController.h
  src/app/Tray.cpp           src/app/Tray.h
  src/app/SingleInstance.cpp src/app/SingleInstance.h
  # The --daemon and --install modes of the same executable (they run as root)
  src/daemon/Entry.cpp       src/daemon/Entry.h
  src/daemon/Install.cpp     src/daemon/Install.h
  src/daemon/LinuxBackend.cpp src/daemon/LinuxBackend.h
  src/daemon/Daemon.cpp      src/daemon/Daemon.h
  src/daemon/Mapping.cpp     src/daemon/Mapping.h
  src/daemon/Settings.cpp    src/daemon/Settings.h
  src/daemon/ControllerFilter.cpp src/daemon/ControllerFilter.h
  src/daemon/Log.cpp         src/daemon/Log.h
  src/daemon/Io.h            src/daemon/Paths.h
  src/dialogs/LogWindow.cpp    src/dialogs/LogWindow.h
  src/input/SdlProbe.cpp     src/input/SdlProbe.h
  src/input/AutoMap.cpp      src/input/AutoMap.h
  src/core/Profile.h
  resources/resources.qrc
)
# Includes are written from src/ (e.g. "widgets/Icons.h"), so each one says which part of the app it comes from.
target_include_directories(winters-unified-controller-gui PRIVATE src)
target_link_libraries(winters-unified-controller-gui PRIVATE Qt6::Widgets Qt6::Svg Qt6::DBus Qt6::Network SDL3::SDL3 PkgConfig::LIBEVDEV)
# The version shown in Settings > About and by --version: the one of project() above.
target_compile_definitions(winters-unified-controller-gui PRIVATE WINTERS_VERSION="${PROJECT_VERSION}")

# Optional: blur behind the cards and buttons when the background is translucent (KDE Plasma, through
# KWindowSystem). Without it the app still builds, and makes those elements more solid instead.
find_package(KF6WindowSystem QUIET)
if(KF6WindowSystem_FOUND)
  target_link_libraries(winters-unified-controller-gui PRIVATE KF6::WindowSystem)
  target_compile_definitions(winters-unified-controller-gui PRIVATE WINTERS_BLUR)
  message(STATUS "Blur behind elements: enabled")
else()
  message(STATUS "Blur behind elements: disabled (needs KWindowSystem, package kwindowsystem)")
endif()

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
