# The web UI of web/ (roadmap B7, at "/" since R1). `mise run build:ui` writes web/dist: the page as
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
    PRIV_REQUIRES esp_app_format dc_ui
)

include("${CMAKE_CURRENT_LIST_DIR}/ui_dist.cmake")
db_ui_check_dist("${DB_UI_DIST}")
# A new headers.json runs CMake again, which writes the header again.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${DB_UI_HEADERS}")
db_ui_write_headers("${DB_UI_HEADERS}" "${CMAKE_CURRENT_BINARY_DIR}/db_ui_headers.h")

# The npm packages of the page in the image SBOM (B9): esp-idf-sbom manifests in this directory,
# not in git. A license that tools/sbom/license-policy.json does not allow stops the build.
# A new list, policy or script runs CMake again, so the check runs again.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${DB_UI_PACKAGES}"
    "${PROJECT_DIR}/tools/sbom/ui_manifests.py"
    "${PROJECT_DIR}/tools/sbom/license_check.py"
    "${PROJECT_DIR}/tools/sbom/license-policy.json")
idf_build_get_property(python PYTHON)
execute_process(
    COMMAND "${python}" "${PROJECT_DIR}/tools/sbom/ui_manifests.py" "${DB_UI_PACKAGES}" "${COMPONENT_DIR}"
    RESULT_VARIABLE manifests_result)
if(NOT manifests_result EQUAL 0)
    message(FATAL_ERROR "db_ui: tools/sbom/ui_manifests.py failed. A package of the page has a license that the policy does not allow.")
endif()

target_add_binary_data(${COMPONENT_LIB} "${DB_UI_PAGE}" BINARY)

# The flash budget: at each build, a gzip file of more than 96 KiB fails the build
# (tests/check_ui_budget.sh has the reason).
set(budget_stamp "${CMAKE_CURRENT_BINARY_DIR}/db_ui_budget.stamp")
add_custom_command(
    OUTPUT "${budget_stamp}"
    COMMAND sh "${PROJECT_DIR}/tests/check_ui_budget.sh" "${DB_UI_PAGE}"
    COMMAND ${CMAKE_COMMAND} -E touch "${budget_stamp}"
    DEPENDS "${DB_UI_PAGE}" "${PROJECT_DIR}/tests/check_ui_budget.sh"
    VERBATIM)
add_custom_target(db_ui_budget DEPENDS "${budget_stamp}")
add_dependencies(${COMPONENT_LIB} db_ui_budget)
