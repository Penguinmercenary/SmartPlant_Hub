idf_component_register(SRCS "main.c"
                    INCLUDE_DIRS "."
                    REQUIRES esp_timer esp_driver_i2c esp_driver_gpio esp_wifi esp_event esp_netif nvs_flash esp_http_client esp-tls mbedtls mqtt pca9685 bh1750 webserver cam care_env express)
