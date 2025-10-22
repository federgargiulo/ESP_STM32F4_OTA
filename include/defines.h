#ifndef _DEFINES_H
#define _DEFINES_H

#define FIRMWARE_VERSION                "20251023.02"

#define WIFI_AP_NAME_PREFIX             "Cogito_ESP32_"
#define WIFI_AP_PASSWORD                "12345678"

#define API_POST_AUTH_URL               "http://brera.pinomonitoring.click:8074/auth"
#define API_GET_UPDATE_MANIFEST_URL     "http://brera.pinomonitoring.click:8074/update-manifest"

#define API_PROTOCOL_GET_REMAINING_TIME "https://brera.pinomonitoring.click:1880/api/get-remaining-time"
#define API_PROTOCOL_SET_CONSUMED_TIME  "https://brera.pinomonitoring.click:1880/api/set-consumed-time"

#define ONBOARD_LED_PIN                 48
#define RESET_BUTTON_PIN                40
#define RESET_CREDENTIALS_BUTTON_PIN    40  // AGGIUNTO: alias per compatibilità

#define UART_TX_GPIO                    18
#define UART_RX_GPIO                    17
#define UART_BAUDRATE                   115200
#define UART_MODE                       SERIAL_8N1
#define UART_RX_BUFFER_SIZE	            256
#define UART_TX_BUFFER_SIZE	            256
#define UART_PROTOCOL_SOL_CHAR          0x02
#define UART_PROTOCOL_EOL_CHAR          0x03
#define UART_PROTOCOL_TERMINATION_CHAR  '/'
#define UART_PROTOCOL_SEPARATOR_CHARS   "/:"


#endif
