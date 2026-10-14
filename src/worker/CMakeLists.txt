add_executable (t8gui-worker t8gui_worker_main.cxx)
target_link_libraries (t8gui-worker PRIVATE t8gui_t8code t8gui_warnings)
install (TARGETS t8gui-worker RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
