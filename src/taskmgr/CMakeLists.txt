find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)

add_executable(labw10-taskmgr
	main.cpp
	commandbar.cpp commandbar.h
	page.h
	rowlist.cpp rowlist.h
	smallview.cpp smallview.h
	state.h
	ui.cpp ui.h
	window.cpp window.h)
target_include_directories(labw10-taskmgr PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-taskmgr PRIVATE toplevels Qt6::DBus)
install(TARGETS labw10-taskmgr DESTINATION bin)
install(FILES data/labw10-taskmgr.desktop DESTINATION share/applications)
