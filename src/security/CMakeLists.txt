# Runs all the time and has no part of Qt in it
pkg_check_modules(POLKIT REQUIRED IMPORTED_TARGET polkit-agent-1)
add_executable(labw10-polkit agent.cpp)
set_target_properties(labw10-polkit PROPERTIES AUTOMOC OFF)
target_link_libraries(labw10-polkit PRIVATE PkgConfig::POLKIT)

# The window that asks for a password
add_executable(labw10-security
	main.cpp
	../common/capslock.cpp ../common/capslock.h
	../common/users.cpp ../common/users.h
	check.cpp check.h
	passwordbox.cpp passwordbox.h
	question.cpp question.h
	window.cpp window.h)
target_link_libraries(labw10-security PRIVATE controls PkgConfig::POLKIT PkgConfig::WAYLAND)
target_compile_definitions(labw10-security PRIVATE LABW10_LIBEXEC="${CMAKE_INSTALL_PREFIX}/libexec")
install(TARGETS labw10-polkit labw10-security DESTINATION bin)
install(FILES data/labw10-security.desktop DESTINATION share/applications)
