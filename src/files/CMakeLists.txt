find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)

add_executable(labw10-files
	main.cpp
	../common/appscope.cpp ../common/appscope.h
	browse.cpp browse.h
	messages.cpp messages.h
	openwith.cpp openwith.h
	renaming.cpp renaming.h
	runquestion.cpp runquestion.h
	wizard.cpp wizard.h)
target_link_libraries(labw10-files PRIVATE controls Qt6::DBus)
install(TARGETS labw10-files DESTINATION bin)
install(FILES data/labw10-files.desktop DESTINATION share/applications)
