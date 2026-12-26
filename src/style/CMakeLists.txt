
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

add_subdirectory(qt5)
