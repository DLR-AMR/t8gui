find_package (Python3 REQUIRED COMPONENTS Interpreter)
find_package (Threads REQUIRED)

add_executable (t8gui_test_protocol protocol/t8gui_test_protocol.cxx)
target_link_libraries (t8gui_test_protocol PRIVATE t8gui_common t8gui_warnings Threads::Threads)
add_test (NAME protocol COMMAND t8gui_test_protocol)

if (T8GUI_BUILD_WORKER)
  # Open MPI refuses to start more processes than there are slots unless asked to oversubscribe.
  execute_process (COMMAND ${MPIEXEC_EXECUTABLE} --version OUTPUT_VARIABLE mpiexec_version ERROR_QUIET)
  set (t8gui_mpiexec_flags "${MPIEXEC_PREFLAGS}")
  if (mpiexec_version MATCHES "Open MPI|OpenRTE")
    string (STRIP "--oversubscribe ${t8gui_mpiexec_flags}" t8gui_mpiexec_flags)
  endif ()
  set (T8GUI_TEST_MPIEXEC_FLAGS "${t8gui_mpiexec_flags}" CACHE STRING "Extra flags for mpiexec in the tests")

  foreach (np 1 2 4)
    add_test (NAME worker_script_np${np}
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/worker/run_script_test.py
              --worker $<TARGET_FILE:t8gui-worker>
              --script ${CMAKE_CURRENT_SOURCE_DIR}/scripts/basic.json
              --expected ${CMAKE_CURRENT_SOURCE_DIR}/scripts/basic_expected.json
              --data ${CMAKE_CURRENT_SOURCE_DIR}/data
              --np ${np} --mpiexec ${MPIEXEC_EXECUTABLE} "--mpiexec-flags=${T8GUI_TEST_MPIEXEC_FLAGS}"
              --python ${Python3_EXECUTABLE})
    set_tests_properties (worker_script_np${np} PROPERTIES PROCESSORS ${np} TIMEOUT 600)
  endforeach ()
endif ()

if (T8GUI_BUILD_WORKER AND T8GUI_BUILD_SERVER)
  add_test (NAME server_api
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/integration/test_api.py
            --server $<TARGET_FILE:t8gui> --worker $<TARGET_FILE:t8gui-worker> --data ${CMAKE_CURRENT_SOURCE_DIR}/data)
  set_tests_properties (server_api PROPERTIES PROCESSORS 3 TIMEOUT 600)
endif ()

# Browser test of the whole application (needs npm and `npx playwright install chromium`; skipped otherwise).
find_program (T8GUI_NPX npx)
if (T8GUI_BUILD_FRONTEND AND T8GUI_BUILD_SERVER AND T8GUI_NPX AND TARGET t8gui_frontend)
  get_filename_component (t8gui_node_dir "${T8GUI_NPX}" DIRECTORY)
  add_test (NAME ui_e2e
    COMMAND ${CMAKE_COMMAND} -E env "PATH=${t8gui_node_dir}:$ENV{PATH}" T8GUI_SERVER=$<TARGET_FILE:t8gui>
            ${T8GUI_NPX} playwright test
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}/frontend)
  set_tests_properties (ui_e2e PROPERTIES PROCESSORS 2 TIMEOUT 600
    SKIP_REGULAR_EXPRESSION "Executable doesn't exist;playwright install")
endif ()
