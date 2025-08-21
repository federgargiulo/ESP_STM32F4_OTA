#ifndef _NETWORK_HANDLER_H
#define _NETWORK_HANDLER_H

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <EventManager.h>
#include <Update.h>
#include <mbedtls/md5.h>
#include "defines.h"
#include "custom_event_codes.h"


class RequestsHandler
    {
    public:
        void begin(EventManager* eventManager);
        //
        bool authenticate();
        bool fetchUpdateManifest();
        bool checkUpdateFor(const char* chipFamily);
        bool performOTA();
        //
        void setDeviceID(String* instance) { this->deviceId = instance; }
        void setDeviceSecret(String* instance) { this->deviceSecret = instance; }
        //
    private:
        EventManager* eventManager;
        //
        String* deviceId;
        String* deviceSecret;
        //
        String authToken;
        //
        JsonDocument jsondoc;
        String payload;
        String updateManifest;
        //
        String otaURL;
        String otaMD5;

    };


#endif