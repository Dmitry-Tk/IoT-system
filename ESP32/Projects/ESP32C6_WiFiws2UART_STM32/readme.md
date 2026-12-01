### Цель программы: обмен данными между  ESP32 и STM32, управление которым осуществляется посредством веб-сервера (HTTP / WebSocket), развернутого на ESP32C6.

 * Команды управления: старт/стоп передачи данных из STM32/ADC отправляются в STM32 из ESP32 на основе запросов, приходящих в веб-сервер ESP32 от клиента
 * Клиент на десктопе / мобильном устройстве для формирования команд/запросов и получения телеметрии использует HTTTP / WebSocket протокол и подключается к веб-серверу ESP32C6, указывая адрес
   - http://192.168.4.1/   (WIFI_MODE_AP)   в режиме точки доступа
   - http://esp32c6.local/ (WIFI_MODE_STA)  в режиме станции
 * Обмен данными между STM32 и ESP32 ведется по протоколу UART:  STM32/UART4 (TXD=PC10, RXD=PC11) <-> ESP32C6/UART2 (TXD=GPIO4, RXD=GPIO5)
  
Переключение между режимами WIFI_MODE_AP и WIFI_MODE_STA осуществляется через макрос WIFI_USE_STA в файле main / CMakeLists.txt. 
```
  option(WIFI_USE_STA "Build with Wi-Fi station mode" ON)  # Wi-Fi = WIFI_MODE_STA
  #option(WIFI_USE_STA "Build with Wi-Fi station mode" OFF) # Wi-Fi = WIFI_MODE_AP
````  
 После переключения необходимо полностью очистить проект и пересобрать его.ыв