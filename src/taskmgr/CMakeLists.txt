find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)

add_executable(labw10-taskmgr
	main.cpp
	commandbar.cpp commandbar.h
	ending.cpp ending.h
	filemanager.cpp filemanager.h
	machine.cpp machine.h
	page.h
	processes.cpp processes.h
	processpage.cpp processpage.h
	programs.cpp programs.h
	rowlist.cpp rowlist.h
	scanner.cpp scanner.h
	smallview.cpp smallview.h
	state.h
	ui.cpp ui.h
	units.cpp units.h
	usagereader.cpp usagereader.h
	window.cpp window.h)
target_include_directories(labw10-taskmgr PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-taskmgr PRIVATE toplevels Qt6::DBus)
# Reads for Task Manager what only root may read. It runs as root, so it is small and has no part of Qt in it.
pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
add_executable(labw10-taskmgr-helper helper/main.cpp helper/netcount.cpp helper/netcount.h scanner.cpp scanner.h)
set_target_properties(labw10-taskmgr-helper PROPERTIES AUTOMOC OFF)
target_link_libraries(labw10-taskmgr-helper PRIVATE PkgConfig::SYSTEMD)
install(TARGETS labw10-taskmgr-helper DESTINATION libexec)

if(LABW10_TESTS)
	add_executable(test-programs ../../tests/programs.cpp ../common/appscope.cpp machine.cpp processes.cpp programs.cpp scanner.cpp units.cpp usagereader.cpp)
	target_include_directories(test-programs PRIVATE ..)
	target_link_libraries(test-programs PRIVATE toplevels Qt6::DBus)
endif()
install(TARGETS labw10-taskmgr DESTINATION bin)
install(FILES data/labw10-taskmgr.desktop DESTINATION share/applications)
