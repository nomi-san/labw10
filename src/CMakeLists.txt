cmake_minimum_required(VERSION 3.25)
project(labw10 VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(GNUInstallDirs)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets)
# Newer versions of Qt have packages of their own for the internal parts that the style and the lock screen use.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.8 QUIET OPTIONAL_COMPONENTS CorePrivate GuiPrivate WidgetsPrivate)

add_library(common STATIC common/accent.cpp common/accent.h common/apps.cpp common/apps.h common/autostart.cpp common/autostart.h common/backdrop.cpp common/backdrop.h common/bins.cpp common/bins.h common/clockwatch.cpp common/clockwatch.h common/data.cpp common/data.h common/desktopfile.cpp common/desktopfile.h common/effects.cpp common/effects.h common/fieldbutton.h common/fileclip.cpp common/fileclip.h common/fileops.cpp common/fileops.h common/filetype.cpp common/filetype.h common/frames.cpp common/frames.h common/graphics.cpp common/graphics.h common/hardware.cpp common/hardware.h common/labwcrule.cpp common/labwcrule.h common/login.h common/mimeapps.cpp common/mimeapps.h common/pipes.cpp common/pipes.h common/runnable.cpp common/runnable.h common/scroll.cpp common/scroll.h common/shortcut.cpp common/shortcut.h common/spotlight.cpp common/spotlight.h common/thumbs.cpp common/thumbs.h common/undo.cpp common/undo.h common/webdrop.cpp common/webdrop.h common/ui.cpp common/ui.h)
target_link_libraries(common PUBLIC Qt6::Widgets)
target_include_directories(common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(common PUBLIC LABW10_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/labw10" QT_NO_CAST_TO_ASCII PRIVATE LABW10_LIBEXEC="${CMAKE_INSTALL_PREFIX}/libexec")

find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(WAYLAND_SCANNER wayland-scanner wayland_scanner)
pkg_get_variable(PROTOCOLS wayland-protocols pkgdatadir)

# Adds the C code of Wayland protocols that Qt does not cover to a program.
function(use_protocols target)
	foreach(xml ${ARGN})
		get_filename_component(name ${xml} NAME_WE)
		set(out ${CMAKE_CURRENT_BINARY_DIR}/${name})
		add_custom_command(OUTPUT ${out}.c ${out}.h DEPENDS ${xml}
			COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${out}.c
			COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${out}.h)
		target_sources(${target} PRIVATE ${out}.c ${out}.h)
	endforeach()
	target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
	target_link_libraries(${target} PRIVATE PkgConfig::WAYLAND)
endfunction()

# The controls of modern Windows apps
add_library(controls STATIC common/controls.cpp common/controls.h)
target_link_libraries(controls PUBLIC common)

# Changing the resolution and so on. A part of its own, because the style for other programs has no use for it.
add_library(screens STATIC common/arrange.cpp common/arrange.h common/displays.cpp common/displays.h common/outputs.cpp common/outputs.h common/screenfacts.cpp common/screenfacts.h common/screens.cpp common/screens.h)
use_protocols(screens ${PROJECT_SOURCE_DIR}/../protocols/wlr-output-management-unstable-v1.xml)
target_link_libraries(screens PUBLIC common)

# Questions in the middle of a screen. For the Settings app and the shell.
find_package(LayerShellQt REQUIRED)
add_library(question STATIC common/changescreens.cpp common/changescreens.h common/dialog.cpp common/dialog.h)
target_link_libraries(question PUBLIC controls screens PRIVATE LayerShellQt::Interface)

# The night light. For the shell, the login screen and the Settings app.
add_library(nightlight STATIC common/nightlight.cpp common/nightlight.h common/sun.cpp common/sun.h common/warmscreens.cpp common/warmscreens.h)
use_protocols(nightlight ${PROJECT_SOURCE_DIR}/../protocols/wlr-gamma-control-unstable-v1.xml)
target_link_libraries(nightlight PUBLIC screens)

# How long nobody has used the computer, and dark screens. For the shell and the lock screen.
find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)
add_library(idle STATIC common/idle.cpp common/idle.h)
use_protocols(idle
	${PROJECT_SOURCE_DIR}/../protocols/wlr-output-power-management-unstable-v1.xml
	${PROTOCOLS}/staging/ext-idle-notify/ext-idle-notify-v1.xml)
target_link_libraries(idle PUBLIC common PRIVATE screens Qt6::DBus)

# The open windows. Used by the taskbar and by Task Manager.
add_library(toplevels STATIC common/capture.cpp common/capture.h common/toplevels.cpp common/toplevels.h)
use_protocols(toplevels
	${PROJECT_SOURCE_DIR}/../protocols/labw10-show-desktop-v1.xml
	${PROJECT_SOURCE_DIR}/../protocols/labw10-window-places-v1.xml
	${PROJECT_SOURCE_DIR}/../protocols/labw10-window-process-v1.xml
	${PROJECT_SOURCE_DIR}/../protocols/wlr-foreign-toplevel-management-unstable-v1.xml
	${PROTOCOLS}/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml
	${PROTOCOLS}/staging/ext-image-capture-source/ext-image-capture-source-v1.xml
	${PROTOCOLS}/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml)
target_link_libraries(toplevels PUBLIC common)

option(LABW10_TESTS "Build the test programs" OFF)
add_subdirectory(style)
add_subdirectory(shell)
add_subdirectory(files)
add_subdirectory(settings)
add_subdirectory(taskmgr)
add_subdirectory(lock)
add_subdirectory(photos)
add_subdirectory(security)
add_subdirectory(session)
add_subdirectory(spotlight)
add_subdirectory(thumbnailer)

if(LABW10_TESTS)
	foreach(name gallery trayicon)
		add_executable(${name} ../tests/${name}.cpp)
		target_link_libraries(${name} PRIVATE Qt6::Widgets)
	endforeach()
	add_executable(test-accent ../tests/accent.cpp)
	add_executable(test-apps ../tests/apps.cpp)
	add_executable(test-arrange ../tests/arrange.cpp common/arrange.cpp)
	add_executable(test-backdrop ../tests/backdrop.cpp)
	add_executable(test-bins ../tests/bins.cpp)
	add_executable(test-capture ../tests/capture.cpp)
	target_link_libraries(test-capture PRIVATE toplevels)
	add_executable(test-cliphistory ../tests/cliphistory.cpp shell/cliphistory.cpp shell/cliphistory.h)
	add_executable(test-desktop ../tests/desktop.cpp shell/deskgrid.cpp shell/deskplaces.cpp)
	add_executable(test-fileclip ../tests/fileclip.cpp)
	add_executable(test-files ../tests/files.cpp)
	add_executable(test-runnable ../tests/runnable.cpp)
	add_executable(test-sheet ../tests/sheet.cpp photos/sheet.cpp photos/stroke.cpp)
	add_executable(test-shortcut ../tests/shortcut.cpp)
	add_executable(test-turn ../tests/turn.cpp photos/replace.cpp photos/turn.cpp)
	add_executable(test-undo ../tests/undo.cpp)
	add_executable(test-webdrop ../tests/webdrop.cpp)
	add_executable(test-filejob ../tests/filejob.cpp files/filejob.cpp files/filejob.h)
	add_executable(test-nightlight ../tests/nightlight.cpp)
	target_link_libraries(test-nightlight PRIVATE nightlight)
	add_executable(test-warmscreens ../tests/warmscreens.cpp)
	target_link_libraries(test-warmscreens PRIVATE nightlight)
	add_executable(test-screenfacts ../tests/screenfacts.cpp)
	target_link_libraries(test-screenfacts PRIVATE screens)
	add_executable(test-displays ../tests/displays.cpp)
	target_link_libraries(test-displays PRIVATE screens)
	foreach(name accent apps arrange backdrop bins cliphistory desktop fileclip filejob files runnable sheet shortcut turn undo webdrop)
		target_link_libraries(test-${name} PRIVATE common)
	endforeach()
endif()
