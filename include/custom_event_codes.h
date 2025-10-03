#ifndef _CUSTOM_EVENT_CODES_H
#define _CUSTOM_EVENT_CODES_H

// Boot sequence events (seguendo la sequenza del vecchio codice)
#define EVT_BOOT_COMPLETE              1001
#define EVT_REQ_INIT_STORAGE           1002
#define EVT_INIT_STORAGE_SUCCESS       1003
#define EVT_INIT_STORAGE_FAILURE       1004
#define EVT_REQ_INIT_WIFI              1005
#define EVT_INIT_WIFI_SUCCESS          1006
#define EVT_INIT_WIFI_FAILURE          1007

// Authentication e manifest events (MANCAVANO!)
#define EVT_REQ_AUTHENTICATE           1008
#define EVT_REQ_FETCH_UPDATE_MANIFEST  1009
#define EVT_FETCH_UPDATE_MANIFEST_SUCCESS 1010
#define EVT_NETWORK_ERROR              1011

// OTA e USB firmware events
#define EVT_REQ_PERFORM_OTA            1012
#define EVT_REQ_DOWNLOAD_USB_FIRMWARE  1013
#define EVT_DOWNLOAD_USB_FIRMWARE_SUCCESS 1014
#define EVT_DOWNLOAD_USB_FIRMWARE_FAILURE 1015

// USB Mass Storage events
#define EVT_MSC_WRITE_BEGIN            2001
#define EVT_MSC_WRITE_END              2002

// Network events
#define EVT_WIFI_CONNECTED             3001
#define EVT_WIFI_DISCONNECTED          3002

// Protocol events
#define EVT_PROTOCOL_REQ_GET_TIME       4001
#define EVT_PROTOCOL_REQ_REGISTER_TREATMENT 4002
#define EVT_PROTOCOL_GET_TIME_SUCCESS   4003
#define EVT_PROTOCOL_GET_TIME_FAILURE   4004
#define EVT_PROTOCOL_SEND_TIME_SUCCESS  4005
#define EVT_PROTOCOL_SEND_TIME_FAILURE  4006

#endif
