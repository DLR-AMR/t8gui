# Builds the web UI with npm. The server finds it in <prefix>/share/t8gui/www (installed) or frontend/dist
# (source tree). Without it, the server only shows a notice, so configuring stops if the UI cannot be built.

# Stops configuring with an error that names the problem and how to go on. T8GUI_NPM is searched for again on the
# next configure, e.g. after a newer Node.js has been installed.
function (t8gui_frontend_error problem)
  unset (T8GUI_NPM CACHE)
  message (FATAL_ERROR "t8gui: ${problem}. The web interface needs Node.js >= 18 with npm. Either\n"
                       "  - install it (see \"Node.js\" in INSTALL.md) and configure again,\n"
                       "  - pass the npm of a Node.js >= 18: -DT8GUI_NPM=<path to npm>, or\n"
                       "  - configure with -DT8GUI_BUILD_FRONTEND=OFF to build t8gui without its web interface.")
endfunction ()

find_program (T8GUI_NPM npm)
if (NOT T8GUI_NPM)
  t8gui_frontend_error ("npm was not found")
endif ()
if (NOT EXISTS "${T8GUI_NPM}")
  t8gui_frontend_error ("T8GUI_NPM is ${T8GUI_NPM}, which does not exist")
endif ()

# npm's own scripts start with `#!/usr/bin/env node`; make sure the node next to npm is found. Node.js verifies TLS
# certificates against a CA list of its own; it also gets the CA file of the other downloads (cmake/T8guiDependencies).
get_filename_component (t8gui_node_dir "${T8GUI_NPM}" DIRECTORY)
set (t8gui_npm_env ${CMAKE_COMMAND} -E env "PATH=${t8gui_node_dir}:$ENV{PATH}")
if (CMAKE_TLS_CAINFO)
  list (APPEND t8gui_npm_env "NODE_EXTRA_CA_CERTS=${CMAKE_TLS_CAINFO}")
endif ()

# With an older node, npm ci and vite fail with errors that don't name the cause.
execute_process (COMMAND ${t8gui_npm_env} node --version OUTPUT_VARIABLE t8gui_node_output ERROR_QUIET)
string (REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" t8gui_node_version "${t8gui_node_output}")
if (NOT t8gui_node_version)
  t8gui_frontend_error ("no node was found to run ${T8GUI_NPM}")
endif ()
if (t8gui_node_version VERSION_LESS 18)
  t8gui_frontend_error ("${T8GUI_NPM} runs with Node.js ${t8gui_node_version}")
endif ()
set (frontend_dir ${CMAKE_CURRENT_SOURCE_DIR})

add_custom_command (
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/npm-ci.stamp
  COMMAND ${t8gui_npm_env} ${T8GUI_NPM} ci --no-audit --no-fund
  COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/npm-ci.stamp
  DEPENDS ${frontend_dir}/package.json ${frontend_dir}/package-lock.json
  WORKING_DIRECTORY ${frontend_dir}
  COMMENT "Installing the web UI dependencies (npm ci)")

# The license files of the C++ libraries (cmake/T8guiDependencies.cmake), one name=path per line, for the licenses.txt of
# the UI. A file, because a path could contain characters the shell treats specially.
string (REPLACE ";" "\n" t8gui_license_list "${T8GUI_LICENSE_FILES}")
file (WRITE ${CMAKE_CURRENT_BINARY_DIR}/licenses.list "${t8gui_license_list}\n")

file (GLOB_RECURSE frontend_sources CONFIGURE_DEPENDS
  ${frontend_dir}/src/*.ts ${frontend_dir}/src/*.svelte ${frontend_dir}/src/*.css ${frontend_dir}/public/*)
add_custom_command (
  OUTPUT ${frontend_dir}/dist/index.html ${CMAKE_SOURCE_DIR}/THIRD_PARTY_LICENSES.txt
  COMMAND ${t8gui_npm_env} "T8GUI_LICENSE_LIST=${CMAKE_CURRENT_BINARY_DIR}/licenses.list" ${T8GUI_NPM} run build
  # The same list at the top of the repository, where it is easy to find; it is committed and refreshed by the build.
  COMMAND ${CMAKE_COMMAND} -E copy ${frontend_dir}/dist/licenses.txt ${CMAKE_SOURCE_DIR}/THIRD_PARTY_LICENSES.txt
  DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/npm-ci.stamp ${CMAKE_CURRENT_BINARY_DIR}/licenses.list ${frontend_sources} ${frontend_dir}/index.html
          ${frontend_dir}/vite.config.ts
  WORKING_DIRECTORY ${frontend_dir}
  COMMENT "Building the web UI (vite build)")
add_custom_target (t8gui_frontend ALL DEPENDS ${frontend_dir}/dist/index.html ${CMAKE_SOURCE_DIR}/THIRD_PARTY_LICENSES.txt)

install (DIRECTORY ${frontend_dir}/dist/ DESTINATION ${CMAKE_INSTALL_DATADIR}/t8gui/www COMPONENT t8gui)
install (FILES ${CMAKE_SOURCE_DIR}/THIRD_PARTY_LICENSES.txt ${CMAKE_SOURCE_DIR}/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/t8gui COMPONENT t8gui)
