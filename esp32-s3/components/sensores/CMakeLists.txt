file(GLOB component_sources "*.cpp" "*.c")
idf_component_register(
    SRCS ${component_sources}
    INCLUDE_DIRS "."
    REQUIRES esp_driver_rmt esp_driver_gpio esp_driver_i2c vl53l1x configuracion core almacenamiento driver ui actuadores
)