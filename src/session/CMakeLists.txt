add_executable(labw10-vmware-wake vmware-wake.c)
install(TARGETS labw10-vmware-wake)

pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
add_executable(labw10-xwayland xwayland.c)
target_link_libraries(labw10-xwayland PRIVATE PkgConfig::XCB)
install(TARGETS labw10-xwayland DESTINATION libexec)
