# The worker logic as a library, so tests can drive it without the server.
add_library (t8gui_worker_core STATIC
  t8gui_commands.cxx
  t8gui_element_data.cxx
  t8gui_extract.cxx
  t8gui_forest_ops.cxx
  t8gui_info.cxx
  t8gui_mpi_utils.cxx
  t8gui_params.cxx
  t8gui_python.cxx
  t8gui_sources.cxx
  t8gui_worker.cxx)
target_include_directories (t8gui_worker_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries (t8gui_worker_core
  PUBLIC t8gui_t8code nlohmann_json::nlohmann_json t8gui_common
  PRIVATE t8gui_warnings)

add_executable (t8gui-worker t8gui_worker_main.cxx)
target_link_libraries (t8gui-worker PRIVATE t8gui_worker_core t8gui_warnings)
install (TARGETS t8gui-worker RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT t8gui)
