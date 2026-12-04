idf_component_register(
    SRCS "Nvs.cpp" "Almacenamiento.cpp" "GestorPerfiles.cpp"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash joltwallet__littlefs esp_rom esp_partition
)
