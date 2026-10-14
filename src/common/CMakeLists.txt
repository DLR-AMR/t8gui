# Code shared by the server and the worker (no t8code dependency).
add_library (t8gui_common INTERFACE)
target_include_directories (t8gui_common INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
