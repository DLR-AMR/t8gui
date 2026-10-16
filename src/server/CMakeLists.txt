find_package (Threads REQUIRED)

add_executable (t8gui
  t8gui_events.cxx
  t8gui_files.cxx
  t8gui_http.cxx
  t8gui_process.cxx
  t8gui_report.cxx
  t8gui_server_main.cxx
  t8gui_session.cxx)
target_link_libraries (t8gui PRIVATE t8gui_common httplib::httplib nlohmann_json::nlohmann_json Threads::Threads
                                     t8gui_warnings)
target_compile_definitions (t8gui PRIVATE T8GUI_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
# The server is the executable users start, so it goes directly into the build directory, not into build/src/server.
set_target_properties (t8gui PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})

# The git revision the server was built from, for crash reports (see cmake/T8guiRevision.cmake).
find_package (Git QUIET)
add_custom_target (t8gui_revision
  COMMAND ${CMAKE_COMMAND} -DGIT_EXECUTABLE=${GIT_EXECUTABLE} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
          -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/t8gui_revision.hxx -P ${PROJECT_SOURCE_DIR}/cmake/T8guiRevision.cmake
  BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/t8gui_revision.hxx
  VERBATIM)
add_dependencies (t8gui t8gui_revision)
target_include_directories (t8gui PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
install (TARGETS t8gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT t8gui)
# Start the worker with the launcher of the MPI it is linked with, not with whichever mpirun is first on the PATH.
if (T8GUI_BUILD_WORKER AND MPIEXEC_EXECUTABLE)
  target_compile_definitions (t8gui PRIVATE T8GUI_MPIEXEC="${MPIEXEC_EXECUTABLE}")
endif ()
