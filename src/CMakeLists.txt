cmake_minimum_required(VERSION 3.25)
project(labw10 VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(GNUInstallDirs)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets)

add_library(common STATIC common/data.cpp common/data.h)
target_link_libraries(common PUBLIC Qt6::Widgets)
target_include_directories(common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(common PUBLIC LABW10_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/labw10" QT_NO_CAST_TO_ASCII)

add_subdirectory(style)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/shell/CMakeLists.txt)
	add_subdirectory(shell)
endif()

option(LABW10_TESTS "Build the test programs" OFF)
if(LABW10_TESTS)
	foreach(name gallery trayicon)
		add_executable(${name} ../tests/${name}.cpp)
		target_link_libraries(${name} PRIVATE Qt6::Widgets)
	endforeach()
endif()
