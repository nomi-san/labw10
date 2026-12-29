find_package(Qt6 6.8 REQUIRED COMPONENTS DBus WaylandClient)
find_package(Qt6 6.8 QUIET OPTIONAL_COMPONENTS WaylandClientPrivate)
find_package(LayerShellQt REQUIRED)

add_executable(labw10-settings
	main.cpp
	../common/backlight.cpp ../common/backlight.h
	../common/battery.cpp ../common/battery.h
	../common/powermode.cpp ../common/powermode.h
	../common/powerslider.cpp ../common/powerslider.h
	background.cpp
	battery.cpp
	clipboard.cpp
	colorpicker.cpp colorpicker.h
	colors.cpp
	deskicons.cpp deskicons.h
	display.cpp
	displayfacts.cpp displayfacts.h
	effects.cpp
	page.cpp page.h
	pages.cpp pages.h
	picturechoice.cpp picturechoice.h
	pictures.cpp pictures.h
	power.cpp
	preview.cpp preview.h
	activation.cpp
	arrangement.cpp arrangement.h
	fonts.cpp
	graphics.cpp
	lockscreen.cpp
	nightlight.cpp nightlight.h
	search.cpp search.h
	startmenu.cpp
	startpage.cpp startpage.h
	store.cpp store.h
	taskbar.cpp
	tiles.cpp tiles.h
	timebox.cpp timebox.h
	virtualentry.cpp virtualentry.h
	window.cpp window.h)
if(LABW10_TESTS)
	target_sources(labw10-settings PRIVATE ../../tests/settingspage.cpp)
	target_compile_definitions(labw10-settings PRIVATE LABW10_TESTS)
endif()
target_include_directories(labw10-settings PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-settings PRIVATE controls nightlight question screens Qt6::DBus Qt6::GuiPrivate Qt6::WaylandClientPrivate LayerShellQt::Interface)
install(TARGETS labw10-settings DESTINATION bin)
install(FILES data/labw10-settings.desktop DESTINATION share/applications)
