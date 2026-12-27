add_executable(labw10-thumbnailer main.cpp ../common/thumbs.cpp ../common/thumbs.h)
target_include_directories(labw10-thumbnailer PRIVATE ..)
target_link_libraries(labw10-thumbnailer PRIVATE Qt6::Gui)
install(TARGETS labw10-thumbnailer DESTINATION libexec)
