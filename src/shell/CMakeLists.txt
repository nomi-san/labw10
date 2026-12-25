find_package(Qt6 6.8 REQUIRED COMPONENTS DBus Svg)
find_package(LayerShellQt REQUIRED)
find_package(KF6NetworkManagerQt REQUIRED)
find_package(KF6PulseAudioQt REQUIRED)
find_package(dbusmenu-lxqt REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
pkg_get_variable(WAYLAND_SCANNER wayland-scanner wayland_scanner)
pkg_get_variable(PROTOCOLS wayland-protocols pkgdatadir)

# C code for the Wayland protocols that Qt does not cover
set(PROTOCOL_CODE)
foreach(xml
	${PROJECT_SOURCE_DIR}/../protocols/wlr-foreign-toplevel-management-unstable-v1.xml
	${PROTOCOLS}/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml
	${PROTOCOLS}/staging/ext-image-capture-source/ext-image-capture-source-v1.xml
	${PROTOCOLS}/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml)
	get_filename_component(name ${xml} NAME_WE)
	set(out ${CMAKE_CURRENT_BINARY_DIR}/${name})
	add_custom_command(OUTPUT ${out}.c ${out}.h DEPENDS ${xml}
		COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${out}.c
		COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${out}.h)
	list(APPEND PROTOCOL_CODE ${out}.c ${out}.h)
endforeach()

add_executable(labw10-shell
	main.cpp
	apps.cpp apps.h
	audio.cpp audio.h
	backlight.cpp backlight.h battery.cpp battery.h bluetooth.cpp bluetooth.h
	calendar.cpp calendar.h
	desktop.cpp desktop.h
	flyout.cpp flyout.h
	look.cpp look.h
	network.cpp network.h
	notifications.cpp notifications.h
	power.cpp power.h
	preview.cpp preview.h
	scroll.cpp scroll.h
	search.cpp search.h
	shell.cpp shell.h
	start.cpp start.h
	taskbar.cpp taskbar.h
	tasklist.cpp tasklist.h
	toplevels.cpp toplevels.h
	tray.cpp tray.h
	${PROTOCOL_CODE})
target_include_directories(labw10-shell PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-shell PRIVATE common Qt6::DBus Qt6::Svg LayerShellQt::Interface PkgConfig::WAYLAND
	KF6::NetworkManagerQt KF6::PulseAudioQt dbusmenu-lxqt)
install(TARGETS labw10-shell DESTINATION bin)
