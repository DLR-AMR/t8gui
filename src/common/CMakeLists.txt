# Code shared by the server and the worker (no t8code dependency).
add_library (t8gui_common STATIC t8gui_process.cxx t8gui_protocol.cxx t8gui_socket.cxx)
target_include_directories (t8gui_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions (t8gui_common PUBLIC T8GUI_VERSION="${PROJECT_VERSION}")
target_link_libraries (t8gui_common PRIVATE t8gui_warnings)
