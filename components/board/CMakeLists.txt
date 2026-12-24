idf_component_register(SRCS "board.c" INCLUDE_DIRS "include"
                       REQUIRES chooser_core
                       PRIV_REQUIRES esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_driver_spi esp_lcd esp_timer)
