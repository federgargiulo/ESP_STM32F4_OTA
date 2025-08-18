#include "requests_handler.h"


// ----------------------------------------------------------------------------


void RequestsHandler::begin(EventManager* eventManager)
    {
    this->eventManager = eventManager;
    this->authToken = "";
    }


// ----------------------------------------------------------------------------


bool RequestsHandler::authenticate()
    {
    HTTPClient http;
    http.begin(API_POST_AUTH_URL);
    //
    this->authToken = "";
    // Specifies content-type header
    http.addHeader("Content-Type", "application/json");
    // Sends HTTP POST request
    String postBody = "{\"device_id\":\"" + *(this->deviceId) + "\",\"secret\":\"" + *(this->deviceSecret) + "\"}";
    int responseCode = http.POST(postBody);
    //
    Serial.printf("@@@ authenticate payload: %s, responseCode: %d\n", postBody.c_str(), responseCode);
    this->payload = http.getString();
    Serial.printf("@@@ authenticate response data:\n%s\n", this->payload.c_str());
    DeserializationError err = deserializeJson(this->jsondoc, this->payload);
    if (err) {
        Serial.printf("JSON parsing failed: %s\n", err.c_str());
        return false;
        }
    //
    const char* token = this->jsondoc["token"];
    if (token)
        this->authToken = token;
    //
    http.end();
    //
    return responseCode == 200 && token;
    }


// ----------------------------------------------------------------------------


bool RequestsHandler::fetchUpdateManifest()
    {
    HTTPClient http;
    http.begin(API_GET_UPDATE_MANIFEST_URL);
    String authHeader = "Bearer " + this->authToken;
    http.addHeader("Authorization", authHeader.c_str());
    //
    int responseCode = http.GET();
    if (responseCode != HTTP_CODE_OK) {
        Serial.printf("Manifest fetch failed, HTTP code: %d\n", responseCode);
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


// ----------------------------------------------------------------------------


bool RequestsHandler::checkUpdateFor(const char* chipFamily)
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


// ----------------------------------------------------------------------------

