find_package(Qt6 6.8 REQUIRED COMPONENTS DBus Svg)
find_package(LayerShellQt REQUIRED)
find_package(KF6NetworkManagerQt REQUIRED)
find_package(KF6PulseAudioQt REQUIRED)
find_package(dbusmenu-lxqt REQUIRED)

add_executable(labw10-shell
	main.cpp
	../common/battery.cpp ../common/battery.h
	apps.cpp apps.h
	audio.cpp audio.h
	background.cpp background.h
	../common/backlight.cpp ../common/backlight.h battery.cpp battery.h bluetooth.cpp bluetooth.h
	calendar.cpp calendar.h
	daily.cpp daily.h
	desktop.cpp desktop.h
	flyout.cpp flyout.h
	loginshare.cpp loginshare.h
	look.cpp look.h
	network.cpp network.h
	notifications.cpp notifications.h
	power.cpp power.h
	preview.cpp preview.h
	search.cpp search.h searchbox.cpp searchbox.h
	shell.cpp shell.h
	start.cpp start.h
	taskbar.cpp taskbar.h
	tasklist.cpp tasklist.h
	toplevels.cpp toplevels.h
	tray.cpp tray.h)
use_protocols(labw10-shell
	${PROJECT_SOURCE_DIR}/../protocols/wlr-foreign-toplevel-management-unstable-v1.xml
	${PROTOCOLS}/staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1.xml
	${PROTOCOLS}/staging/ext-image-capture-source/ext-image-capture-source-v1.xml
	${PROTOCOLS}/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml)
target_include_directories(labw10-shell PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-shell PRIVATE screens Qt6::DBus Qt6::Svg LayerShellQt::Interface
	KF6::NetworkManagerQt KF6::PulseAudioQt dbusmenu-lxqt)
install(TARGETS labw10-shell DESTINATION bin)
