#ifndef _NETWORK_HANDLER_H
#define _NETWORK_HANDLER_H

#include "WiFi.h"
#include "esp_wps.h"
#include <Preferences.h>
#include <EventManager.h>
#include "custom_event_codes.h"


class NetworkHandler
    {
    public:
        void begin(Preferences* preferencesInstance, EventManager* eventManager);
        //
        void tryConnectWifi();
        //
    private:
        Preferences* preferences;
        EventManager* eventManager;
        //
        static void onWiFiStationConnected(WiFiEvent_t event, WiFiEventInfo_t info);
        static void onWiFiGotIP(WiFiEvent_t event, WiFiEventInfo_t info);
        static void onWiFiStationDisconnected(WiFiEvent_t event, WiFiEventInfo_t info);

        // static void handleWiFiEvents(WiFiEvent_t event, system_event_info_t info);
    };


#endif