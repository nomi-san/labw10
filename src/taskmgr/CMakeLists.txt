find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)

add_executable(labw10-taskmgr
	main.cpp
	commandbar.cpp commandbar.h
	ending.cpp ending.h
	filemanager.cpp filemanager.h
	page.h
	processes.cpp processes.h
	processpage.cpp processpage.h
	programs.cpp programs.h
	rowlist.cpp rowlist.h
	smallview.cpp smallview.h
	state.h
	ui.cpp ui.h
	units.cpp units.h
	window.cpp window.h)
target_include_directories(labw10-taskmgr PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-taskmgr PRIVATE toplevels Qt6::DBus)
if(LABW10_TESTS)
	add_executable(test-programs ../../tests/programs.cpp ../common/appscope.cpp processes.cpp programs.cpp units.cpp)
	target_include_directories(test-programs PRIVATE ..)
	target_link_libraries(test-programs PRIVATE toplevels Qt6::DBus)
endif()
install(TARGETS labw10-taskmgr DESTINATION bin)
install(FILES data/labw10-taskmgr.desktop DESTINATION share/applications)
