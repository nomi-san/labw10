find_package(Qt6 6.8 REQUIRED COMPONENTS DBus Svg)
find_package(LayerShellQt REQUIRED)
find_package(KF6NetworkManagerQt REQUIRED)
find_package(KF6PulseAudioQt REQUIRED)
find_package(dbusmenu-lxqt REQUIRED)

add_executable(labw10-shell
	main.cpp
	../common/appscope.cpp ../common/appscope.h
	../common/filemanager.cpp ../common/filemanager.h
	../common/battery.cpp ../common/battery.h
	../common/powermode.cpp ../common/powermode.h
	../common/powerslider.cpp ../common/powerslider.h
	../common/bluetoothswitch.cpp ../common/bluetoothswitch.h
	audio.cpp audio.h
	awake.cpp awake.h
	background.cpp background.h
	../common/backlight.cpp ../common/backlight.h battery.cpp battery.h bluetooth.cpp bluetooth.h
	calendar.cpp calendar.h
	clipboard.cpp clipboard.h copy.h
	cliphistory.cpp cliphistory.h
	clippanel.cpp clippanel.h pasting.cpp pasting.h
	beside.h canvas.cpp canvas.h
	daily.cpp daily.h
	deskactions.cpp deskactions.h
	deskdrag.cpp deskdrag.h
	deskgrid.cpp deskgrid.h
	deskitems.cpp deskitems.h
	deskplaces.cpp deskplaces.h
	desktop.cpp desktop.h
	desktopicons.cpp desktopicons.h
	deskview.cpp deskview.h
	dragpicture.cpp dragpicture.h
	entrance.cpp entrance.h
	flyout.cpp flyout.h
	folderwatch.cpp folderwatch.h
	loginshare.cpp loginshare.h
	look.cpp look.h
	network.cpp network.h
	notifications.cpp notifications.h
	power.cpp power.h
	powercare.cpp powercare.h
	preview.cpp preview.h
	project.cpp project.h
	renamefield.cpp renamefield.h
	search.cpp search.h searchbox.cpp searchbox.h
	shell.cpp shell.h
	snips.cpp snips.h
	sniptool.cpp sniptool.h
	standby.cpp standby.h
	start.cpp start.h
	startup.cpp startup.h
	taskbar.cpp taskbar.h
	tasklist.cpp tasklist.h
	thumbnails.cpp thumbnails.h
	tray.cpp tray.h
	virtualdisplays.cpp virtualdisplays.h
	../common/users.cpp ../common/users.h)
target_include_directories(labw10-shell PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-shell PRIVATE idle nightlight question screens toplevels Qt6::DBus Qt6::GuiPrivate Qt6::Svg LayerShellQt::Interface
	KF6::NetworkManagerQt KF6::PulseAudioQt dbusmenu-lxqt PkgConfig::WAYLAND)
use_protocols(labw10-shell ${PROTOCOLS}/staging/ext-data-control/ext-data-control-v1.xml
	${PROJECT_SOURCE_DIR}/../protocols/labw10-text-cursor-v1.xml
	${PROJECT_SOURCE_DIR}/../protocols/virtual-keyboard-unstable-v1.xml)
install(TARGETS labw10-shell DESTINATION bin)
install(FILES data/labw10-snip.desktop DESTINATION share/applications)
