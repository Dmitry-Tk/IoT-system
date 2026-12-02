option(WIFI_USE_STA "Build with Wi-Fi station mode" ON)    # Wi-Fi = WIFI_MODE_STA
# option(WIFI_USE_STA "Build with Wi-Fi station mode" OFF) # Wi-Fi = WIFI_MODE_AP

set(srcs
    "main.c"
    "parser.h"
    "parser.c"
    "web_server.h"
    "web_server.c"
    "hw_peripheral.h"
    "hw_peripheral.c"
)

set(requires
    esp_wifi
    esp_event
    nvs_flash
    esp_http_server
    esp_netif
    esp_driver_uart
)

if(WIFI_USE_STA)
    list(APPEND srcs "wifi_sta.h" "wifi_sta.c")
    list(APPEND requires esp_timer)
endif()

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "."
    REQUIRES ${requires}
    EMBED_FILES "index.html"
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE WIFI_USE_STA=$<BOOL:${WIFI_USE_STA}>)
