#ifndef _PROTOCOL_VIA_UART_H
#define _PROTOCOL_VIA_UART_H

#include <Arduino.h>
#include <EventManager.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "defines.h"
#include "custom_event_codes.h"
#include "uart_handler.h"


class ProtocolViaUart
    {
    public:
        ProtocolViaUart();
        //
        void begin(EventManager* eventManager, Preferences* prefs, UartHandler* uartHandler);
        //
        int getRemainingTime();
        int sendConsumedTime();
        //
        void handleGetTimeCommand(char** tokens, int tokenCount);
        void handleRegisterTreatmentCommand(char** tokens, int tokenCount);
        void updateCredentials(const String& user, const String& pass);
        //
        void PrintUser();
    private:
        EventManager* eventManager;
        UartHandler* uartHandler;
        //
        String serverURL_getRemaining;
        String serverURL_setConsumedTime;
        String username;
        String devicePassword;
        int timeRem;
        int timeConsumed;
        bool isEnabled;
        String treatment;
        //
    };


#endif