find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)

add_executable(labw10-photos
	main.cpp
	../common/appscope.cpp ../common/appscope.h
	../common/filemanager.cpp ../common/filemanager.h
	album.cpp album.h
	bar.cpp bar.h
	editor.cpp editor.h
	reader.cpp reader.h
	replace.cpp replace.h
	save.cpp save.h
	sheet.cpp sheet.h
	snips.cpp snips.h
	stroke.cpp stroke.h
	tools.cpp tools.h
	turn.cpp turn.h
	view.cpp view.h
	window.cpp window.h)
target_include_directories(labw10-photos PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(labw10-photos PRIVATE controls question Qt6::DBus)
install(TARGETS labw10-photos DESTINATION bin)
install(FILES data/labw10-photos.desktop DESTINATION share/applications)
