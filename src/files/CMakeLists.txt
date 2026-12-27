find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)

add_executable(labw10-files
	main.cpp
	../common/appscope.cpp ../common/appscope.h
	../common/filemanager.cpp ../common/filemanager.h
	about.cpp about.h
	bins.cpp bins.h
	browse.cpp browse.h
	comparewindow.cpp comparewindow.h
	deletequestion.cpp deletequestion.h
	filejob.cpp filejob.h
	iconchoice.cpp iconchoice.h
	jobwindow.cpp jobwindow.h
	messages.cpp messages.h
	openwith.cpp openwith.h
	renaming.cpp renaming.h
	runquestion.cpp runquestion.h
	shortcutwindow.cpp shortcutwindow.h
	wizard.cpp wizard.h)
target_link_libraries(labw10-files PRIVATE controls Qt6::DBus)
install(TARGETS labw10-files DESTINATION bin)
install(FILES data/labw10-files.desktop data/labw10-progress.desktop DESTINATION share/applications)
