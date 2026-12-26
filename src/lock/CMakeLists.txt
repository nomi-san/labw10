find_package(Qt6 6.8 REQUIRED COMPONENTS DBus WaylandClient)
find_package(Qt6 6.8 QUIET OPTIONAL_COMPONENTS WaylandClientPrivate)

add_executable(labw10-lock
	main.cpp
	../common/battery.cpp ../common/battery.h
	../common/capslock.cpp ../common/capslock.h
	../common/users.cpp ../common/users.h
	check.cpp check.h
	greetd.cpp greetd.h
	lockscreen.cpp lockscreen.h
	lockwindow.cpp lockwindow.h
	networkstate.cpp networkstate.h
	secret.h
	sessionlock.cpp sessionlock.h)
target_compile_definitions(labw10-lock PRIVATE LABW10_SESSION="${CMAKE_INSTALL_FULL_BINDIR}/labw10-session")
use_protocols(labw10-lock ${PROTOCOLS}/staging/ext-session-lock/ext-session-lock-v1.xml)
target_link_libraries(labw10-lock PRIVATE screens Qt6::DBus Qt6::GuiPrivate Qt6::WaylandClientPrivate pam)
install(TARGETS labw10-lock DESTINATION bin)
