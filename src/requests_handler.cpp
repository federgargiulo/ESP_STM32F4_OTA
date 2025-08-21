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
    this->updateManifest = http.getString();
    Serial.printf("Fetched JSON manifest:\n%s\n", this->updateManifest.c_str());
    http.end();
    //
    return true;
    }


// ----------------------------------------------------------------------------


bool RequestsHandler::checkUpdateFor(const char* chipFamily)
    {
    DeserializationError err = deserializeJson(this->jsondoc, this->updateManifest);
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
                if (!updateVersion.equalsIgnoreCase(FIRMWARE_VERSION))
                    {
                    Serial.printf("Found update for '%s' chip family. Current version: '%s', update version: '%s'\n", chipFamily, FIRMWARE_VERSION, updateVersion.c_str());
                    //
                    // saves ota url and md5 for future use
                    JsonObject ota = item["ota"];
                    this->otaURL = ota["url"].as<String>();
                    this->otaMD5 = ota["md5"].as<String>();
                    //
                    return true;
                    }
                else
                    Serial.println("Firmware already up-to-date.");
                }
            }
    //
    return false;
    }


// ----------------------------------------------------------------------------


// --- OTA with MD5 check ---
bool RequestsHandler::performOTA()
    {
    WiFiClientSecure client;
    client.setInsecure(); // for testing only, later use proper certificate pinning
    // WiFiClient client;
    HTTPClient http;

    Serial.printf("Starting OTA from: '%s'\n", this->otaURL.c_str());
    http.begin(client, this->otaURL.c_str());
    String authHeader = "Bearer " + this->authToken;
    Serial.printf("[D] Authorization: %s\n", authHeader.c_str());
    http.addHeader("Authorization", authHeader);
    http.addHeader("Content-Type", ""); // prevent automatic Content-Type header

    int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        Serial.printf("Firmware download failed, HTTP code: %d\n", httpCode);
        http.end();
        return false;
        }

    int contentLength = http.getSize();
    if (contentLength <= 0) {
        Serial.println("Invalid Content-Length");
        http.end();
        return false;
        }

    if (!Update.begin(contentLength)) {
        Serial.println("Not enough space for OTA update");
        http.end();
        return false;
        }

    // Initialize MD5 context
    mbedtls_md5_context ctx;
    mbedtls_md5_init(&ctx);
    mbedtls_md5_starts(&ctx);

    WiFiClient* stream = http.getStreamPtr();
    uint8_t buff[1024];
    size_t written = 0;

    Serial.println("Starting OTA update...");

    while (http.connected() && written < (size_t)contentLength) {
        size_t available = stream->available();
        if (available) {
            int toRead = (available > sizeof(buff)) ? sizeof(buff) : available;
            int bytesRead = stream->readBytes(buff, toRead);
            if (bytesRead > 0) {
                // Feed both Update and MD5
                Update.write(buff, bytesRead);
                mbedtls_md5_update(&ctx, buff, bytesRead);
                written += bytesRead;
                }
            }
        else
            delay(1);
        }

    // Finalize MD5
    unsigned char result[16];
    mbedtls_md5_finish(&ctx, result);
    mbedtls_md5_free(&ctx);

    http.end();

    // Convert MD5 to hex string
    char md5String[33];
    for (int i = 0; i < 16; i++)
        sprintf(&md5String[i * 2], "%02x", result[i]);
    md5String[32] = '\0';

    Serial.printf("Expected MD5: %s\n", this->otaMD5.c_str());
    Serial.printf("Actual   MD5: %s\n", md5String);

    if (this->otaMD5.equalsIgnoreCase(md5String)) {
        Serial.println("MD5 verified, finalizing OTA...");

        if (!Update.end()) {
            Serial.printf("OTA update failed: %s\n", Update.errorString());
            return false;
            }

        if (Update.isFinished()) {
            Serial.println("OTA update complete, restarting...");
            ESP.restart();
            return true;
            }
        else {
            Serial.println("OTA update not finished properly");
            return false;
            }
        }
    else {
        Serial.println("MD5 mismatch! Aborting OTA.");
        Update.abort();
        return false;
        }
    //
    return true;
    }


// ----------------------------------------------------------------------------
