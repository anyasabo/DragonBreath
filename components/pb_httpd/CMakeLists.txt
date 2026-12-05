# ESP-IDF 6 removed the built-in json component. On ESP-IDF 6 and later,
# idf_component.yml adds the registry cJSON component instead.
set(PB_HTTPD_JSON json)
if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
    set(PB_HTTPD_JSON "")
endif()

idf_component_register(
    SRCS "pb_httpd.c" "pb_httpd_metrics.c" "pb_auth.c" "pb_httpd_replay.c"
         "pb_api_v3.c" "pb_api_v3_json.c" "pb_api_v3_printer.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_http_server pb_heater pb_ntc pb_leds pb_policy dc_source dc_bambu dc_moonraker dc_prusa dc_evlog ${PB_HTTPD_JSON} nvs_flash app_update
             esp_wifi esp_netif esp_timer esp_system pb_metrics pb_netlog
    PRIV_REQUIRES dc_wifi pb_ha db_klipper_mqtt
)

# API v3: api/openapi.yaml is the one source. tools/gen_api_v3.py writes the
# route table and the code tables of the document as C headers in the build
# directory (not in git). It runs with the Python of ESP-IDF, which has PyYAML.
idf_build_get_property(pb_python PYTHON)
idf_build_get_property(pb_project_dir PROJECT_DIR)
set(pb_api_doc "${pb_project_dir}/api/openapi.yaml")
set(pb_api_gen_script "${pb_project_dir}/tools/gen_api_v3.py")
set(pb_api_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/api_v3")
set(pb_api_gen_headers "${pb_api_gen_dir}/pb_api_v3_codes.h" "${pb_api_gen_dir}/pb_api_v3_routes.h")
add_custom_command(
    OUTPUT ${pb_api_gen_headers}
    COMMAND ${pb_python} ${pb_api_gen_script} ${pb_api_doc} ${pb_api_gen_dir}
    DEPENDS ${pb_api_doc} ${pb_api_gen_script}
    COMMENT "Generating the API v3 tables from api/openapi.yaml"
    VERBATIM)
add_custom_target(pb_api_v3_gen DEPENDS ${pb_api_gen_headers})
add_dependencies(${COMPONENT_LIB} pb_api_v3_gen)
target_include_directories(${COMPONENT_LIB} PRIVATE ${pb_api_gen_dir})
