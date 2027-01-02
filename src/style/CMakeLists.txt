
add_library(labw10style MODULE
	labw10style.cpp labw10style.h labw10.json
	uxtheme.cpp uxtheme.h vssym.h
	vistastyle.cpp vistastyle_p.h vistaanimation_p.h)
target_link_libraries(labw10style PRIVATE common Qt6::CorePrivate Qt6::GuiPrivate Qt6::WidgetsPrivate)
set_target_properties(labw10style PROPERTIES PREFIX "lib")
install(TARGETS labw10style LIBRARY DESTINATION lib/qt6/plugins/styles)

add_library(labw10theme MODULE labw10theme.cpp labw10.json)
target_link_libraries(labw10theme PRIVATE common Qt6::CorePrivate Qt6::GuiPrivate)
install(TARGETS labw10theme LIBRARY DESTINATION lib/qt6/plugins/platformthemes)

# For programs that are written in QML and draw everything themselves
find_package(Qt6 6.8 QUIET OPTIONAL_COMPONENTS Quick QuickPrivate)
if(TARGET Qt6::QuickPrivate)
	add_library(labw10quick MODULE labw10quick.cpp labw10.json)
	target_link_libraries(labw10quick PRIVATE Qt6::QuickPrivate)
	install(TARGETS labw10quick LIBRARY DESTINATION lib/qt6/plugins/scenegraph)
	target_compile_definitions(labw10theme PRIVATE HAS_QUICK)
else()
	message(NOTICE "Qt Quick was not found, so CachyOS Package Installer keeps its round corners. The step \"packages\" of install.sh adds it.")
	# An old plugin that lacks Qt Quick would make labw10-rebuild build everything again at every start.
	install(CODE "file(REMOVE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/lib/qt6/plugins/scenegraph/liblabw10quick.so\")")
endif()

add_subdirectory(qt5)
