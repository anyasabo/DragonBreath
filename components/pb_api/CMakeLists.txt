# pb_api — the C code of api/openapi.yaml (D25 of docs/ui-roadmap.md).
#
# api/openapi.yaml is the one source of API v3. tools/gen_api_v3.py writes two
# headers into the build directory (not into git):
# - pb_api_v3_codes.h: a C enum and its strings for each named string enum of
#   the document (Mode, Action, FaultCode, ...). pb_policy, pb_metrics and
#   pb_httpd send only these strings: the API, the metric labels and the log
#   use one vocabulary.
# - pb_api_v3_routes.h: the /api/v3 route table (pb_httpd).
# It runs with the Python of ESP-IDF, which has PyYAML (esptool needs it).
idf_component_register()

idf_build_get_property(pb_python PYTHON)
idf_build_get_property(pb_project_dir PROJECT_DIR)
set(pb_api_doc "${pb_project_dir}/api/openapi.yaml")
set(pb_api_gen_script "${pb_project_dir}/tools/gen_api_v3.py")
set(pb_api_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/gen")
set(pb_api_gen_headers "${pb_api_gen_dir}/pb_api_v3_codes.h" "${pb_api_gen_dir}/pb_api_v3_routes.h")
add_custom_command(
    OUTPUT ${pb_api_gen_headers}
    COMMAND ${pb_python} ${pb_api_gen_script} ${pb_api_doc} ${pb_api_gen_dir}
    DEPENDS ${pb_api_doc} ${pb_api_gen_script}
    COMMENT "Generating the API v3 tables from api/openapi.yaml"
    VERBATIM)
add_custom_target(pb_api_gen DEPENDS ${pb_api_gen_headers})
# An INTERFACE library builds nothing: CMake gives this dependency to each
# component that requires pb_api, so the headers exist before its compile.
add_dependencies(${COMPONENT_LIB} pb_api_gen)
target_include_directories(${COMPONENT_LIB} INTERFACE ${pb_api_gen_dir})
