find_package(Qt6 6.8 REQUIRED COMPONENTS Network)

add_executable(labw10-spotlight main.cpp)
target_link_libraries(labw10-spotlight PRIVATE common Qt6::Network)
install(TARGETS labw10-spotlight DESTINATION bin)
