#include "network_handler.h"


void NetworkHandler::begin(EventManager* eventManager)
    {
    this->eventManager = eventManager;
    }


bool NetworkHandler::fetchUpdateManifest()
    {
    HTTPClient http;
    http.begin(API_GET_UPDATE_MANIFEST_URL);
    //
    int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        Serial.printf("Manifest fetch failed, HTTP code: %d\n", httpCode);
        http.end();
        return false;
        }
    //
    this->payload = http.getString();
    Serial.printf("Fetched JSON manifest:\n%s\n", this->payload.c_str());
    http.end();
    //
    return true;
    }


bool NetworkHandler::checkUpdateFor(const char* chipFamily)
    {
    DeserializationError err = deserializeJson(this->jsondoc, this->payload);
    if (err) {
        Serial.printf("JSON parsing failed: %s\n", err.c_str());
        return false;
        }

    JsonArray builds = this->jsondoc["builds"];
    if (builds)
        for (JsonObject item : builds)
            {
            const char* itemChipFamily = item["chipFamily"];
            if (strcmp(chipFamily, itemChipFamily) == 0)
                {
                String updateVersion = item["version"];
                Serial.printf("Found update for '%s' chip family. Current version: '%s', update version: '%s'\n", chipFamily, FIRMWARE_VERSION, updateVersion.c_str());
                return true;
                }
            }
    //
    return false;
    }

