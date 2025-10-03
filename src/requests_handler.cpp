#include "requests_handler.h"
#include "storage_handler.h"
#include "file_utils.h"
#include <Preferences.h>
#include <EventManager.h>
#include <vector>

// Helpers per versioning
namespace {
static String normalizeVersion(const String& v) {
    String result = "";
    for (int i = 0; i < v.length(); i++) {
        char c = v.charAt(i);
        if (isdigit(c) || c == '.') {
            result += c;
        } else if (c == '-') {
            result += '.';
        }
    }
    return result;
}

static void splitVersionNums(const String& norm, std::vector<long>& out) {
    out.clear();
    int start = 0;
    int pos = 0;
    
    while (pos <= norm.length()) {
        if (pos == norm.length() || norm.charAt(pos) == '.') {
            if (pos > start) {
                String part = norm.substring(start, pos);
                out.push_back(part.toInt());
            }
            start = pos + 1;
        }
        pos++;
    }
}

static int cmpVersions(const String& a, const String& b) {
    String normA = normalizeVersion(a);
    String normB = normalizeVersion(b);
    
    std::vector<long> numsA, numsB;
    splitVersionNums(normA, numsA);
    splitVersionNums(normB, numsB);
    
    size_t maxLen = max(numsA.size(), numsB.size());
    
    for (size_t i = 0; i < maxLen; i++) {
        long valA = (i < numsA.size()) ? numsA[i] : 0;
        long valB = (i < numsB.size()) ? numsB[i] : 0;
        
        if (valA < valB) return -1;
        if (valA > valB) return 1;
    }
    return 0;
}

static const char* PREF_NS = "ota";
static const char* PREF_ESP32_VER = "esp32_ver";
static const char* PREF_ESP32_MD5 = "esp32_md5";
}

RequestsHandler::RequestsHandler() {
    eventManager = nullptr;
    deviceId = nullptr;
    deviceSecret = nullptr;
    storageHandler = nullptr;
    pendingVersionFile = false;
    pendingVersionContent = "";
}

void RequestsHandler::begin(EventManager* eventManager) {
    this->eventManager = eventManager;
}

bool RequestsHandler::authenticate() {
    if (!deviceId || !deviceSecret || deviceId->isEmpty() || deviceSecret->isEmpty()) {
        Serial.println("❌ Device credentials not available for authentication");
        return false;
    }

    Serial.println("🔐 Starting authentication...");
    Serial.printf("📋 Using Device ID: %s\n", deviceId->c_str());
    Serial.printf("📋 Using Secret: %s\n", deviceSecret->length() > 0 ? "***SET***" : "***EMPTY***");
    Serial.printf("📋 Auth URL: %s\n", API_POST_AUTH_URL);

    HTTPClient http;
    http.begin(API_POST_AUTH_URL);
    http.addHeader("Content-Type", "application/json");

    JsonDocument doc;
    doc["device_id"] = *deviceId;
    doc["secret"] = *deviceSecret;

    String requestBody;
    serializeJson(doc, requestBody);
    
    Serial.printf("📤 Request Body: %s\n", requestBody.c_str());

    int httpResponseCode = http.POST(requestBody);
    
    Serial.printf("📥 HTTP Response Code: %d\n", httpResponseCode);
    
    if (httpResponseCode == 200) {
        String response = http.getString();
        Serial.printf("📥 Response Body: %s\n", response.c_str());
        Serial.printf("📏 Response Length: %d bytes\n", response.length());
        
        JsonDocument responseDoc;
        DeserializationError error = deserializeJson(responseDoc, response);
        
        if (error) {
            Serial.printf("❌ JSON Parse Error: %s\n", error.c_str());
            http.end();
            return false;
        }
        
        Serial.println("✅ JSON parsed successfully");
        
        // Debug: stampa tutti i campi del JSON
        Serial.println("📋 JSON Fields:");
        for (JsonPair kv : responseDoc.as<JsonObject>()) {
            Serial.printf("  - %s: %s\n", kv.key().c_str(), kv.value().as<String>().c_str());
        }
        
        // CORREZIONE: Usa il metodo moderno invece di containsKey deprecato
        if (responseDoc["token"].is<String>()) {
            authToken = responseDoc["token"].as<String>();
            Serial.printf("🎫 Auth Token received: %s\n", authToken.length() > 0 ? "***RECEIVED***" : "***EMPTY***");
            
            if (!authToken.isEmpty()) {
                Serial.println("✅ Authentication successful");
                http.end();
                return true;
            } else {
                Serial.println("❌ Authentication failed: empty token");
            }
        } else {
            Serial.println("❌ Authentication failed: no token field in response");
        }
    } else {
        Serial.printf("❌ HTTP Error: %d\n", httpResponseCode);
        String errorResponse = http.getString();
        Serial.printf("❌ Error Response: %s\n", errorResponse.c_str());
    }
    
    http.end();
    return false;
}

bool RequestsHandler::fetchUpdateManifest() {
    if (!authenticate()) {
        return false;
    }

    HTTPClient http;
    http.begin(API_GET_UPDATE_MANIFEST_URL);
    http.addHeader("Authorization", "Bearer " + authToken);

    int httpResponseCode = http.GET();
    
    if (httpResponseCode == 200) {
        updateManifest = http.getString();
        Serial.println("✅ Update manifest fetched");
        http.end();
        return true;
    }
    
    Serial.printf("❌ Failed to fetch manifest: %d\n", httpResponseCode);
    http.end();
    return false;
}

bool RequestsHandler::checkUpdateFor(const char* chipFamily) {
    DeserializationError err = deserializeJson(jsondoc, updateManifest);
    if (err) {
        Serial.printf("JSON parsing failed: %s\n", err.c_str());
        return false;
    }

    JsonArray builds = jsondoc["builds"];
    if (!builds) return false;

    for (JsonObject item : builds) {
        const char* itemChipFamily = item["chipFamily"];
        if (!itemChipFamily) continue;
        if (strcmp(chipFamily, itemChipFamily) != 0) continue;

        String updateVersion = item["version"] | "";
        JsonObject ota = item["ota"];
        otaURL = ota["url"].as<String>();
        otaMD5 = ota["md5"].as<String>();

        JsonObject usbFw = item["usb_firmware"];
        if (usbFw) {
            usbFirmwareVersion = usbFw["version"].as<String>();
            usbFirmwareFilename = usbFw["filename"].as<String>();
            usbFirmwareURL = usbFw["url"].as<String>();
            usbFirmwareMD5 = usbFw["md5"].as<String>();
        }

        String currentVersion = FIRMWARE_VERSION;
        Preferences prefs;
        prefs.begin(PREF_NS, true);
        String storedVer = prefs.getString(PREF_ESP32_VER, "");
        prefs.end();

        if (storedVer.length() > 0) {
            if (cmpVersions(storedVer, currentVersion) > 0) {
                currentVersion = storedVer;
            }
        }

        int cmp = cmpVersions(updateVersion, currentVersion);

        if (cmp > 0) {
            Serial.printf("Found update for '%s'. Current: '%s', update: '%s'\n",
                        chipFamily, currentVersion.c_str(), updateVersion.c_str());
            return true;
        } else if (cmp == 0) {
            Serial.printf("Already up-to-date for '%s': %s\n", chipFamily, currentVersion.c_str());
            return false;
        } else {
            Serial.printf("Local version newer for '%s'. Current: '%s', available: '%s'\n",
                        chipFamily, currentVersion.c_str(), updateVersion.c_str());
            return false;
        }
    }

    Serial.printf("No manifest entry found for chipFamily '%s'\n", chipFamily);
    return false;
}

bool RequestsHandler::checkUSBFirmwareUpdate() {
    if (usbFirmwareVersion.isEmpty()) {
        Serial.println("📦 No USB firmware info in manifest");
        return false;
    }
    if (!storageHandler) {
        Serial.println("❌ StorageHandler not attached");
        return false;
    }

    String currentVersion = "";
    // CORREZIONE: usa minuscolo
    const char* ver83 = "version txt";
    storageHandler->readFileFromUSB(ver83, currentVersion);

    Serial.printf("📦 USB firmware check - Current: '%s', Available: '%s'\n",
                currentVersion.c_str(), usbFirmwareVersion.c_str());

    int cmp = cmpVersions(usbFirmwareVersion, currentVersion);
    if (currentVersion.isEmpty() || cmp > 0) {
        Serial.println("📦 USB firmware update available!");
        return true;
    } else {
        Serial.println("📦 USB firmware already up-to-date");
        return false;
    }
}

bool RequestsHandler::performOTA() {
    if (otaURL.isEmpty()) {
        Serial.println("❌ No OTA URL available");
        return false;
    }

    WiFiClient client;
    HTTPClient http;

    Serial.printf("Starting OTA from: '%s'\n", otaURL.c_str());
    http.begin(client, otaURL.c_str());
    
    if (!authToken.isEmpty()) {
        String authHeader = "Bearer " + authToken;
        http.addHeader("Authorization", authHeader);
    }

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

    WiFiClient* stream = http.getStreamPtr();
    size_t written = Update.writeStream(*stream);

    if (written == contentLength) {
        Serial.println("OTA update written successfully");
    } else {
        Serial.printf("OTA update failed. Expected: %d, written: %d\n", contentLength, written);
    }

    if (Update.end()) {
        Serial.println("OTA update completed successfully");
        if (Update.isFinished()) {
            Serial.println("Update successfully completed. Rebooting...");
            ESP.restart();
        } else {
            Serial.println("Update not finished? Something went wrong!");
        }
    } else {
        Serial.printf("Error Occurred. Error #: %d\n", Update.getError());
    }

    http.end();
    return Update.isFinished();
}

bool RequestsHandler::downloadUSBFirmware() {
    if (!WiFi.isConnected()) {
        Serial.println("❌ WiFi not connected");
        return false;
    }

    if (usbFirmwareURL.isEmpty() || usbFirmwareFilename.isEmpty()) {
        Serial.println("❌ USB firmware URL or filename not available");
        return false;
    }

    if (authToken.isEmpty()) {
        Serial.println("❌ Authentication token not available");
        return false;
    }

    if (!storageHandler || !storageHandler->isInitialized()) {
        Serial.println("❌ StorageHandler not available or initialized");
        return false;
    }

    Serial.println("📥 Starting USB firmware download...");
    Serial.printf("📋 Firmware: %s\n", usbFirmwareFilename.c_str());
    Serial.printf("🌐 URL: %s\n", usbFirmwareURL.c_str());
    Serial.printf("🧠 Free heap: %d bytes\n", ESP.getFreeHeap());
    
    HTTPClient http;
    http.setTimeout(30000);
    http.begin(usbFirmwareURL);
    http.addHeader("Authorization", "Bearer " + authToken);

    int httpResponseCode = http.GET();
    if (httpResponseCode != 200) {
        Serial.printf("❌ HTTP error: %d\n", httpResponseCode);
        http.end();
        return false;
    }

    int contentLength = http.getSize();
    if (contentLength <= 0) {
        Serial.println("❌ Invalid content length");
        http.end();
        return false;
    }

    Serial.printf("📦 Firmware size: %d bytes\n", contentLength);

    // Start streaming write - CORREZIONE: usa minuscolo
    if (!storageHandler->startUSBFileWrite("app     bin", contentLength)) {
        Serial.println("❌ Failed to start streaming write");
        http.end();
        return false;
    }

    WiFiClient* stream = http.getStreamPtr();
    const size_t CHUNK_SIZE = 4096;
    uint8_t* buffer = (uint8_t*)malloc(CHUNK_SIZE);
    
    if (!buffer) {
        Serial.println("❌ Failed to allocate buffer");
        storageHandler->finalizeUSBFileWrite();
        http.end();
        return false;
    }

    int totalBytes = 0;
    bool success = true;

    while (http.connected() && totalBytes < contentLength && success) {
        int available = stream->available();
        if (available > 0) {
            int bytesToRead = std::min(available, (int)CHUNK_SIZE);
            int bytesRead = stream->readBytes(buffer, bytesToRead);
            
            if (bytesRead > 0) {
                success = storageHandler->writeUSBFileChunk(buffer, bytesRead);
                totalBytes += bytesRead;
                
                // Progress every 10%
                int progressPercent = (totalBytes * 100) / contentLength;
                static int lastProgress = -1;
                if (progressPercent != lastProgress && progressPercent % 10 == 0) {
                    Serial.printf("📥 Progress: %d%% (%d/%d bytes)\n", 
                                 progressPercent, totalBytes, contentLength);
                    lastProgress = progressPercent;
                }
            }
        }
        delay(1); // Prevent watchdog timeout
    }

    free(buffer);
    http.end();

    if (success && totalBytes == contentLength) {
        success = storageHandler->finalizeUSBFileWrite();
    } else {
        storageHandler->finalizeUSBFileWrite(); // Cleanup
        success = false;
    }

    if (success) {
        Serial.printf("✅ Download completed: %d bytes\n", totalBytes);
        
        // Schedule VERSION.TXT creation
        String versionContent = "USB Firmware Version: " + usbFirmwareVersion + "\n";
        versionContent += "Filename: " + usbFirmwareFilename + "\n"; 
        versionContent += "Date: " + getFormattedDateTime() + "\n";
        versionContent += "Size: " + String(totalBytes) + " bytes\n";
        
        pendingVersionFile = true;
        pendingVersionContent = versionContent;
        
        return true;
    } else {
        Serial.printf("❌ Download failed: %d/%d bytes\n", totalBytes, contentLength);
        return false;
    }
}

bool RequestsHandler::downloadUSBFirmwareChunked() {
    if (!WiFi.isConnected()) {
        Serial.println("❌ WiFi not connected");
        return false;
    }

    if (usbFirmwareURL.isEmpty() || usbFirmwareFilename.isEmpty()) {
        Serial.println("❌ USB firmware URL or filename not available from manifest");
        return false;
    }

    if (authToken.isEmpty()) {
        Serial.println("❌ Authentication token not available");
        return false;
    }

    // 🔍 DEBUG: Verifica storageHandler
    Serial.printf("🔍 StorageHandler pointer: %p\n", storageHandler);
    if (!storageHandler) {
        Serial.println("❌ StorageHandler is NULL - not attached!");
        return false;
    }
    
    // 🔍 DEBUG: Verifica se storage è inizializzato  
    if (!storageHandler->isInitialized()) {
        Serial.println("❌ StorageHandler not initialized!");
        return false;
    }

    const size_t DOWNLOAD_CHUNK_SIZE = 32768; // 32KB per chunk HTTP
    const size_t WRITE_BUFFER_SIZE = 4096;   // 4KB per buffer scrittura
    
    // Get file size first
    HTTPClient http;
    http.begin(usbFirmwareURL);
    http.addHeader("Authorization", "Bearer " + authToken);

    int httpResponseCode = http.GET(); // GET request per ottenere size
    int contentLength = http.getSize();
    http.end();
    
    if (contentLength <= 0) {
        Serial.println("❌ Cannot determine file size");
        return false;
    }
    
    Serial.printf("📦 Total size: %d bytes, downloading in %d byte chunks\n", 
                 contentLength, DOWNLOAD_CHUNK_SIZE);
    
    // Initialize streaming write - CORREZIONE: usa minuscolo
    if (!storageHandler->startUSBFileWrite("app     bin", contentLength)) {
        Serial.println("❌ Failed to initialize streaming write");
        return false;
    }
    
    uint8_t* buffer = (uint8_t*)malloc(WRITE_BUFFER_SIZE);
    if (!buffer) {
        Serial.println("❌ Failed to allocate write buffer");
        storageHandler->finalizeUSBFileWrite();
        return false;
    }
    
    bool success = true;
    size_t totalDownloaded = 0;
    
    // Download in chunks
    while (totalDownloaded < contentLength && success) {
        size_t chunkSize = min((size_t)(contentLength - totalDownloaded), DOWNLOAD_CHUNK_SIZE);
        
        // HTTP Range request
        http.begin(usbFirmwareURL);
        http.addHeader("Authorization", "Bearer " + authToken);
        
        String rangeHeader = "bytes=" + String(totalDownloaded) + "-" + String(totalDownloaded + chunkSize - 1);
        http.addHeader("Range", rangeHeader);
        
        httpResponseCode = http.GET();
        
        if (httpResponseCode == 206) { // Partial Content
            WiFiClient* stream = http.getStreamPtr();
            size_t chunkDownloaded = 0;
            
            // Read chunk in small buffers and write to storage
            while (chunkDownloaded < chunkSize && success) {
                size_t toRead = min(WRITE_BUFFER_SIZE, chunkSize - chunkDownloaded);
                size_t bytesRead = stream->readBytes(buffer, toRead);
                
                if (bytesRead > 0) {
                    success = storageHandler->writeUSBFileChunk(buffer, bytesRead);
                    chunkDownloaded += bytesRead;
                    totalDownloaded += bytesRead;
                } else {
                    break;
                }
            }
            
            Serial.printf("📥 Chunk %d-%d downloaded (%d%%)\n", 
                         (int)totalDownloaded - (int)chunkDownloaded, 
                         (int)totalDownloaded - 1,
                         (int)((totalDownloaded * 100) / contentLength));
        } else {
            Serial.printf("❌ HTTP Range request failed: %d\n", httpResponseCode);
            success = false;
        }
        
        http.end();
        delay(10); // Small delay between chunks
    }
    
    free(buffer);
    
    if (success) {
        success = storageHandler->finalizeUSBFileWrite();
    }
    
    return success && (totalDownloaded == contentLength);
}

void RequestsHandler::signalCompletion() {
    if (eventManager) {
        eventManager->queueEvent(EventManager::kEventUser0, EVT_BOOT_COMPLETE);
    }
}

void RequestsHandler::attachStorageHandler(StorageHandler* handler) {
    this->storageHandler = handler;
    Serial.printf("✅ StorageHandler attached: %p\n", handler);

    if (handler && handler->isInitialized()) {
        Serial.println("✅ StorageHandler is initialized and ready");
    } else {
        Serial.println("⚠️ StorageHandler attached but not initialized");
    }
}

void RequestsHandler::processPendingVersionFile() {
    if (!pendingVersionFile || !storageHandler) {
        return;
    }

    Serial.println("📋 Processing pending VERSION.TXT file creation...");

    // CORREZIONE: usa minuscolo
    const char* versionFilename = "version txt";
    bool versionFileResult = storageHandler->addFileToUSB(versionFilename,
                                                         (const uint8_t*)pendingVersionContent.c_str(),
                                                         pendingVersionContent.length());

    if (versionFileResult) {
        Serial.println("✅ VERSION.TXT file created successfully (deferred)");
    } else {
        Serial.println("⚠️ Failed to create VERSION.TXT file (deferred, continuing anyway)");
    }

    pendingVersionFile = false;
    pendingVersionContent = "";
}

// Nome 8.3 esatto (11 chars)
const char* kAppBin83     = "APP     BIN";  // MAIUSCOLO
const char* kVersion83    = "VERSION TXT";  // MAIUSCOLO  
const char* kReadme83     = "README  TXT";  // MAIUSCOLO
const char* kStatus83     = "STATO   TXT";  // MAIUSCOLO

// Quando avvii lo streaming del firmware:
// storageHandler->startUSBFileWrite(kAppBin83, totalBytes);
// ...e poi i chunk e finalize

// Per i file di testo:
// storageHandler->addFileToUSB(kVersion83, (const uint8_t*)versionContent.c_str(), versionContent.length());
// storageHandler->addFileToUSB(kReadme83, (const uint8_t*)readmeContent.c_str(), readmeContent.length());
// storageHandler->addFileToUSB(kStatus83, (const uint8_t*)statusContent.c_str(), statusContent.length());

// Per la lettura del VERSION.TXT
// storageHandler->readFileFromUSB(kVersion83, content);
