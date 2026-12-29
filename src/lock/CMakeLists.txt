find_package(Qt6 6.8 REQUIRED COMPONENTS DBus WaylandClient)
find_package(Qt6 6.8 QUIET OPTIONAL_COMPONENTS WaylandClientPrivate)

add_executable(labw10-lock
	main.cpp
	../common/battery.cpp ../common/battery.h
	../common/bluetoothswitch.cpp ../common/bluetoothswitch.h
	../common/capslock.cpp ../common/capslock.h
	../common/users.cpp ../common/users.h
	check.cpp check.h
	desktops.cpp desktops.h
	greetd.cpp greetd.h
	lockscreen.cpp lockscreen.h
	lockwindow.cpp lockwindow.h
	networkstate.cpp networkstate.h
	secret.h
	sessionlock.cpp sessionlock.h)
target_compile_definitions(labw10-lock PRIVATE LABW10_SESSION="${CMAKE_INSTALL_FULL_BINDIR}/labw10-session"
	LABW10_START_DESKTOP="${CMAKE_INSTALL_PREFIX}/libexec/labw10-start-desktop")
use_protocols(labw10-lock ${PROTOCOLS}/staging/ext-session-lock/ext-session-lock-v1.xml)
target_link_libraries(labw10-lock PRIVATE idle nightlight screens Qt6::DBus Qt6::GuiPrivate Qt6::WaylandClientPrivate pam)
install(TARGETS labw10-lock DESTINATION bin)
add_library(pam_labw10 MODULE pam_labw10.c)
set_target_properties(pam_labw10 PROPERTIES PREFIX "" AUTOMOC OFF)
target_compile_definitions(pam_labw10 PRIVATE LABW10_START_SERVICES="${CMAKE_INSTALL_PREFIX}/libexec/labw10-start-services")
target_link_libraries(pam_labw10 PRIVATE pam)
install(TARGETS pam_labw10 DESTINATION lib/security)
install(PROGRAMS labw10-start-desktop labw10-start-services DESTINATION libexec)
