#ifndef _REQUESTS_HANDLER_H
#define _REQUESTS_HANDLER_H

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <Preferences.h>
#include "defines.h"
#include "custom_event_codes.h"

// Forward declarations
class StorageHandler;
class EventManager;

// Funzione utility globale (definita in file_utils.cpp)
String getFormattedDateTime();

class RequestsHandler {
public:
    RequestsHandler();
    
    void begin(EventManager* eventManager);
    void setDeviceID(String* deviceId) { this->deviceId = deviceId; }
    void setDeviceSecret(String* deviceSecret) { this->deviceSecret = deviceSecret; }
    void attachStorageHandler(StorageHandler* storage) ;
    
    bool authenticate();
    bool fetchUpdateManifest();
    bool checkUpdateFor(const char* chipFamily);
    bool checkUSBFirmwareUpdate();
    bool performOTA();
    bool downloadUSBFirmware();
    bool downloadUSBFirmwareChunked();
    void signalCompletion();

    // Stack overflow prevention
    void processPendingVersionFile();

    // Alias per compatibilità
    bool checkUpdateManifest() { return fetchUpdateManifest(); }

private:
    EventManager* eventManager;
    String* deviceId;
    String* deviceSecret;
    String authToken;
    JsonDocument jsondoc;
    String payload;
    String updateManifest;
    String otaURL;
    String otaMD5;
    String usbFirmwareVersion;
    String usbFirmwareFilename;
    String usbFirmwareURL;
    String usbFirmwareMD5;
    StorageHandler* storageHandler;

    // Stack overflow prevention - posticipa la creazione di VERSION.TXT
    bool pendingVersionFile = false;
    String pendingVersionContent;
};

#endif