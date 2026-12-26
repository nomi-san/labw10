find_package(Qt6 6.8 REQUIRED COMPONENTS DBus WaylandClient)

add_executable(labw10-settings
	main.cpp
	controls.cpp controls.h
	page.cpp page.h
	pages.cpp pages.h
	activation.cpp
	fonts.cpp
	search.cpp search.h
	startpage.cpp startpage.h
	store.cpp store.h
	ui.cpp ui.h
	window.cpp window.h)
if(LABW10_TESTS)
	target_sources(labw10-settings PRIVATE ../../tests/settingspage.cpp)
	target_compile_definitions(labw10-settings PRIVATE LABW10_TESTS)
endif()
target_include_directories(labw10-settings PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-settings PRIVATE common Qt6::DBus Qt6::GuiPrivate Qt6::WaylandClientPrivate)
install(TARGETS labw10-settings DESTINATION bin)
install(FILES data/labw10-settings.desktop DESTINATION share/applications)
