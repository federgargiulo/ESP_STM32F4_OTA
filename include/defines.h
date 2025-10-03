#ifndef _DEFINES_H
#define _DEFINES_H

#define FIRMWARE_VERSION                "20250922.02"

#define WIFI_AP_NAME_PREFIX             "Cogito_ESP32_"
#define WIFI_AP_PASSWORD                "12345678"

#define API_POST_AUTH_URL               "http://brera.pinomonitoring.click:8074/auth"
#define API_GET_UPDATE_MANIFEST_URL     "http://brera.pinomonitoring.click:8074/update-manifest"

#define API_PROTOCOL_GET_REMAINING_TIME "http://brera.pinomonitoring.click:1880/get-remaining-time"
#define API_PROTOCOL_SET_CONSUMED_TIME  "http://brera.pinomonitoring.click:1880/set-consumed-time"

#define ONBOARD_LED_PIN                 48
#define RESET_BUTTON_PIN                40
#define RESET_CREDENTIALS_BUTTON_PIN    40  // AGGIUNTO: alias per compatibilità

// UART pins
#define UART1_TX_GPIO                   17
#define UART1_RX_GPIO                   16

// UART buffer sizes
#define UART_RX_BUFFER_SIZE             512
#define UART_TX_BUFFER_SIZE             256
#define UART_PROTOCOL_SEPARATOR_CHARS   " ,;"

#endif
