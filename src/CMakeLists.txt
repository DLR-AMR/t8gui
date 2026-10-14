if (T8GUI_BUILD_SERVER OR T8GUI_BUILD_WORKER)
  add_subdirectory (common)
endif ()

if (T8GUI_BUILD_WORKER)
  add_subdirectory (worker)
endif ()

if (T8GUI_BUILD_SERVER)
  add_subdirectory (server)
endif ()
