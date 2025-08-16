#ifndef _NETWORK_HANDLER_H
#define _NETWORK_HANDLER_H

#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <EventManager.h>
#include "defines.h"
#include "custom_event_codes.h"


class NetworkHandler
    {
    public:
        void begin(EventManager* eventManager);
        //
        bool fetchUpdateManifest();
        bool checkUpdateFor(const char* chipFamily);

        //
    private:
        EventManager* eventManager;
        //
        JsonDocument jsondoc;
        String payload;
    };


#endif