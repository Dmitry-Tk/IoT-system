idf_component_register(SRCS "ESP32C6_WiFiws2UART_STM32.c"
                    INCLUDE_DIRS "."
                    REQUIRES 
                    esp_wifi 
                    esp_event 
                    nvs_flash 
                    esp_http_server 
                    esp_netif 
                    EMBED_FILES "index.html")
