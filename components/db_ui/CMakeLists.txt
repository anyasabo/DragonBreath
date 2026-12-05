# The web UI of web/ (roadmap B7). `mise run build:ui` writes web/dist: the page as
# index.html.gz and its security headers as headers.json (B5). This component embeds both.
# It never runs npm (D3): the ESP-IDF container has no Node.
set(DB_UI_DIST "${PROJECT_DIR}/web/dist")
set(DB_UI_PAGE "${DB_UI_DIST}/index.html.gz")
set(DB_UI_HEADERS "${DB_UI_DIST}/headers.json")
set(DB_UI_PACKAGES "${DB_UI_DIST}/bundle-packages.json")

idf_component_register(
    SRCS "db_ui.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "${CMAKE_CURRENT_BINARY_DIR}"
    REQUIRES esp_http_server
    PRIV_REQUIRES esp_app_format
)

# A build for a target needs the UI. The CMake scan of the component list (no target) does not.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    foreach(file IN ITEMS "${DB_UI_PAGE}" "${DB_UI_HEADERS}" "${DB_UI_PACKAGES}")
        if(NOT EXISTS "${file}")
            message(FATAL_ERROR "db_ui: ${file} is missing. Run: mise run build:ui")
        endif()
    endforeach()
endif()

# A new headers.json runs CMake again, which writes the header again.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DB_UI_HEADERS}")
file(READ "${DB_UI_HEADERS}" headers_json)
set(defines "")
foreach(name IN ITEMS Content-Security-Policy X-Content-Type-Options Referrer-Policy Permissions-Policy)
    string(JSON value ERROR_VARIABLE json_error GET "${headers_json}" "${name}")
    if(json_error)
        message(FATAL_ERROR "db_ui: ${DB_UI_HEADERS} has no ${name}. Run: mise run build:ui")
    endif()
    string(REPLACE "\\" "\\\\" value "${value}")
    string(REPLACE "\"" "\\\"" value "${value}")
    string(TOUPPER "${name}" macro)
    string(REPLACE "-" "_" macro "${macro}")
    string(APPEND defines "#define DB_UI_${macro} \"${value}\"\n")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/db_ui_headers.h"
     CONTENT "// Generated from web/dist/headers.json by components/db_ui/CMakeLists.txt.\n#pragma once\n${defines}")

# The npm packages of the page in the image SBOM (B9): esp-idf-sbom manifests in this directory,
# not in git. A license that tools/sbom/license-policy.json does not allow stops the build.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DB_UI_PACKAGES}")
idf_build_get_property(python PYTHON)
execute_process(
    COMMAND "${python}" "${PROJECT_DIR}/tools/sbom/ui_manifests.py" "${DB_UI_PACKAGES}" "${COMPONENT_DIR}"
    RESULT_VARIABLE manifests_result)
if(NOT manifests_result EQUAL 0)
    message(FATAL_ERROR "db_ui: tools/sbom/ui_manifests.py failed. A package of the page has a license that the policy does not allow.")
endif()

target_add_binary_data(${COMPONENT_LIB} "${DB_UI_PAGE}" BINARY)

# The flash budget: at each build, a gzip file of more than 64 KiB fails the build.
set(budget_stamp "${CMAKE_CURRENT_BINARY_DIR}/db_ui_budget.stamp")
add_custom_command(
    OUTPUT "${budget_stamp}"
    COMMAND sh "${PROJECT_DIR}/tests/check_ui_budget.sh" "${DB_UI_PAGE}"
    COMMAND ${CMAKE_COMMAND} -E touch "${budget_stamp}"
    DEPENDS "${DB_UI_PAGE}" "${PROJECT_DIR}/tests/check_ui_budget.sh"
    VERBATIM)
add_custom_target(db_ui_budget DEPENDS "${budget_stamp}")
add_dependencies(${COMPONENT_LIB} db_ui_budget)
