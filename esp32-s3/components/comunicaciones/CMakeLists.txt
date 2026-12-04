file(GLOB component_sources "*.cpp" "*.c")
idf_component_register(
    SRCS ${component_sources}
    INCLUDE_DIRS "." "../../.."
    REQUIRES esp_wifi esp_event esp_netif espressif__mqtt espressif__cjson esp_https_ota bootloader_support core almacenamiento configuracion sensores actuadores Musica driver espressif__mdns esp_driver_spi joltwallet__littlefs esp_rom esp_http_server esp_timer mbedtls
    EMBED_FILES "../../web/robot.html" "../../web/robot.js" "../../web/robot.css"
)
