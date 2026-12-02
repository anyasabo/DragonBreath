idf_component_register(
    SRCS "app_main.c" "db_prusa_auto.c"
    INCLUDE_DIRS "."
    REQUIRES pb_board pb_ntc pb_heater pb_fan pb_policy pb_leds pb_buttons pb_hil pb_status pb_metrics pb_peer pb_netlog pb_httpd db_portal
             dc_wifi dc_moonraker dc_source dc_bambu dc_prusa dc_ui pb_ha db_klipper_mqtt dc_evlog nvs_flash esp_wifi esp_timer app_update
)
