# Writes the git revision of the source tree ("git describe --always --dirty") to a header. Runs on every build
# (target t8gui_revision) but only touches the header when the revision changed, so crash reports name the commit a
# binary was built from without recompiling anything else.
#
# Variables: GIT_EXECUTABLE (may be empty), SOURCE_DIR, OUTPUT.

set (revision "unknown")
if (GIT_EXECUTABLE)
  execute_process (COMMAND ${GIT_EXECUTABLE} describe --always --dirty --abbrev=10
                   WORKING_DIRECTORY ${SOURCE_DIR}
                   OUTPUT_VARIABLE described
                   OUTPUT_STRIP_TRAILING_WHITESPACE
                   ERROR_QUIET
                   RESULT_VARIABLE failed)
  if (NOT failed AND described)
    set (revision "${described}")
  endif ()
endif ()

set (content "#pragma once\n#define T8GUI_REVISION \"${revision}\"\n")
set (old "")
if (EXISTS ${OUTPUT})
  file (READ ${OUTPUT} old)
endif ()
if (NOT content STREQUAL old)
  file (WRITE ${OUTPUT} "${content}")
endif ()
