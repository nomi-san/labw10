find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)

add_executable(labw10-taskmgr
	main.cpp
	../common/appscope.cpp ../common/appscope.h
	../common/filemanager.cpp ../common/filemanager.h
	ask.cpp ask.h
	checkdialog.cpp checkdialog.h
	commandbar.cpp commandbar.h
	detailspage.cpp detailspage.h
	ending.cpp ending.h
	frame.cpp frame.h
	graph.cpp graph.h
	machine.cpp machine.h
	ontop.cpp ontop.h
	page.h
	performancepage.cpp performancepage.h
	processes.cpp processes.h
	processpage.cpp processpage.h
	programs.cpp programs.h
	rowlist.cpp rowlist.h
	rundialog.cpp rundialog.h
	scanner.cpp scanner.h
	scheduling.cpp scheduling.h
	servicespage.cpp servicespage.h
	smallview.cpp smallview.h
	startuppage.cpp startuppage.h
	state.h
	table.cpp table.h
	traymeter.cpp traymeter.h
	typing.h
	ui.cpp ui.h
	units.cpp units.h
	usagereader.cpp usagereader.h
	wifi.cpp wifi.h
	window.cpp window.h)
target_include_directories(labw10-taskmgr PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
use_protocols(labw10-taskmgr ${PROJECT_SOURCE_DIR}/../protocols/server-decoration.xml)
target_link_libraries(labw10-taskmgr PRIVATE toplevels Qt6::DBus Qt6::GuiPrivate)
target_compile_definitions(labw10-taskmgr PRIVATE LABW10_LIBEXEC="${CMAKE_INSTALL_PREFIX}/libexec" LABW10_BIN="${CMAKE_INSTALL_PREFIX}/bin")
# Reads for Task Manager what only root may read. It runs as root, so it is small and has no part of Qt in it.
pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)
add_executable(labw10-taskmgr-helper helper/main.cpp helper/netcount.cpp helper/netcount.h scanner.cpp scanner.h)
set_target_properties(labw10-taskmgr-helper PROPERTIES AUTOMOC OFF)
target_link_libraries(labw10-taskmgr-helper PRIVATE PkgConfig::SYSTEMD)
install(TARGETS labw10-taskmgr-helper DESTINATION libexec)
set(prefix ${CMAKE_INSTALL_PREFIX})
configure_file(helper/labw10-as-root labw10-as-root @ONLY)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/labw10-as-root DESTINATION libexec)

if(LABW10_TESTS)
	add_executable(test-programs ../../tests/programs.cpp ../common/appscope.cpp machine.cpp processes.cpp programs.cpp scanner.cpp units.cpp usagereader.cpp wifi.cpp)
	target_include_directories(test-programs PRIVATE ..)
	target_link_libraries(test-programs PRIVATE toplevels Qt6::DBus)
endif()
install(TARGETS labw10-taskmgr DESTINATION bin)
install(FILES data/labw10-taskmgr.desktop data/labw10-run.desktop DESTINATION share/applications)
