# Builds the web UI with npm. The server finds it in <prefix>/share/t8gui/www (installed) or frontend/dist
# (source tree). Without npm the UI is skipped; the server then shows a short notice instead.
find_program (T8GUI_NPM npm)
if (NOT T8GUI_NPM)
  message (STATUS "t8gui: npm not found, the web UI is not built (install Node.js >= 22.12 or set T8GUI_NPM)")
  return ()
endif ()

# npm's own scripts start with `#!/usr/bin/env node`; make sure the node next to npm is found. Node.js verifies TLS
# certificates against a CA list of its own; it also gets the CA file of the other downloads (cmake/T8guiDependencies).
get_filename_component (t8gui_node_dir "${T8GUI_NPM}" DIRECTORY)
set (t8gui_npm_env ${CMAKE_COMMAND} -E env "PATH=${t8gui_node_dir}:$ENV{PATH}")
if (CMAKE_TLS_CAINFO)
  list (APPEND t8gui_npm_env "NODE_EXTRA_CA_CERTS=${CMAKE_TLS_CAINFO}")
endif ()
set (frontend_dir ${CMAKE_CURRENT_SOURCE_DIR})

add_custom_command (
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/npm-ci.stamp
  COMMAND ${t8gui_npm_env} ${T8GUI_NPM} ci --no-audit --no-fund
  COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_CURRENT_BINARY_DIR}/npm-ci.stamp
  DEPENDS ${frontend_dir}/package.json ${frontend_dir}/package-lock.json
  WORKING_DIRECTORY ${frontend_dir}
  COMMENT "Installing the web UI dependencies (npm ci)")

file (GLOB_RECURSE frontend_sources CONFIGURE_DEPENDS
  ${frontend_dir}/src/*.ts ${frontend_dir}/src/*.svelte ${frontend_dir}/src/*.css ${frontend_dir}/public/*)
add_custom_command (
  OUTPUT ${frontend_dir}/dist/index.html
  COMMAND ${t8gui_npm_env} ${T8GUI_NPM} run build
  DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/npm-ci.stamp ${frontend_sources} ${frontend_dir}/index.html
          ${frontend_dir}/vite.config.ts
  WORKING_DIRECTORY ${frontend_dir}
  COMMENT "Building the web UI (vite build)")
add_custom_target (t8gui_frontend ALL DEPENDS ${frontend_dir}/dist/index.html)

install (DIRECTORY ${frontend_dir}/dist/ DESTINATION ${CMAKE_INSTALL_DATADIR}/t8gui/www COMPONENT t8gui)
