# The style and the theme once more, for programs that still use Qt 5. It is the same code as for Qt 6.
# This has a folder of its own because CMake keeps one version of Qt per folder.
find_package(Qt5 5.15 QUIET COMPONENTS Core Gui Widgets DBus)
find_package(Qt5ThemeSupport 5.15 QUIET)
if(NOT TARGET Qt5::WidgetsPrivate OR NOT TARGET Qt5::ThemeSupportPrivate)
	message(NOTICE "Qt 5 was not found, so programs that use it will not look like labw10. The step \"packages\" of install.sh adds it.")
	return()
endif()

add_library(common5 STATIC ../../common/accent.cpp ../../common/accent.h ../../common/data.cpp ../../common/data.h ../../common/effects.cpp ../../common/effects.h)
target_link_libraries(common5 PUBLIC Qt5::Widgets)
target_include_directories(common5 PUBLIC ${PROJECT_SOURCE_DIR})
target_compile_definitions(common5 PUBLIC LABW10_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/labw10" QT_NO_CAST_TO_ASCII)

add_library(labw10style5 MODULE
	../labw10style.cpp ../labw10style.h ../labw10.json
	../uxtheme.cpp ../uxtheme.h ../vssym.h
	../vistastyle.cpp ../vistastyle_p.h ../vistaanimation_p.h)
target_link_libraries(labw10style5 PRIVATE common5 Qt5::CorePrivate Qt5::GuiPrivate Qt5::WidgetsPrivate)
set_target_properties(labw10style5 PROPERTIES OUTPUT_NAME labw10style)
install(TARGETS labw10style5 LIBRARY DESTINATION lib/qt5/plugins/styles)

add_library(labw10theme5 MODULE ../labw10theme.cpp ../labw10.json)
target_link_libraries(labw10theme5 PRIVATE common5 Qt5::ThemeSupportPrivate Qt5::DBus Qt5::CorePrivate Qt5::GuiPrivate)
set_target_properties(labw10theme5 PROPERTIES OUTPUT_NAME labw10theme)
install(TARGETS labw10theme5 LIBRARY DESTINATION lib/qt5/plugins/platformthemes)

if(LABW10_TESTS)
	add_executable(gallery5 ../../../tests/gallery.cpp)
	target_link_libraries(gallery5 PRIVATE Qt5::Widgets)
endif()
