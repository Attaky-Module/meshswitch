idf_component_register(SRCS "main.c"
                       PRIV_REQUIRES app_update board boot_state bootloader_support chooser_core
                                     esp_partition esp_timer nvs_flash)
