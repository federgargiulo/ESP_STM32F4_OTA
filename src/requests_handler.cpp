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

static int cmpVersions(const String& a, const String& b) 
{
    Serial.println("********************************************************");
    // DEBUG: Stampiamo le versioni originali ricevute
    Serial.println("Comparing versions:");
    Serial.print("  a = "); Serial.println(a);
    Serial.print("  b = "); Serial.println(b);

    // DEBUG: Normalizziamo le versioni (es. rimuovere zeri iniziali, trattini, ecc.)
    String normA = normalizeVersion(a);
    String normB = normalizeVersion(b);
    Serial.print("  normA = "); Serial.println(normA);
    Serial.print("  normB = "); Serial.println(normB);

    // DEBUG: Convertiamo le stringhe normalizzate in vettori di numeri
    std::vector<long> numsA, numsB;
    splitVersionNums(normA, numsA);
    splitVersionNums(normB, numsB);

    // DEBUG: Stampiamo i vettori numerici ottenuti
    Serial.print("  numsA = ");
    for (long n : numsA) { Serial.print(n); Serial.print(" "); }
    Serial.println();

    Serial.print("  numsB = ");
    for (long n : numsB) { Serial.print(n); Serial.print(" "); }
    Serial.println();

    // DEBUG: Determiniamo la lunghezza massima tra i due vettori
    size_t maxLen = max(numsA.size(), numsB.size());
    Serial.print("  maxLen = "); Serial.println(maxLen);

    // DEBUG: Confrontiamo elemento per elemento
    for (size_t i = 0; i < maxLen; i++) {
        long valA = (i < numsA.size()) ? numsA[i] : 0; // Se mancano elementi, assumiamo 0
        long valB = (i < numsB.size()) ? numsB[i] : 0;

        Serial.print("  Comparing index "); Serial.println(i);
        Serial.print("    valA = "); Serial.println(valA);
        Serial.print("    valB = "); Serial.println(valB);

        if (valA < valB) {
            Serial.println("    Result: a < b → return -1");
            return -1;
        }
        if (valA > valB) {
            Serial.println("    Result: a > b → return 1");
            return 1;
        }
        Serial.println("    Equal at this index → continue");
    }

    // DEBUG: Tutti i componenti sono uguali
    Serial.println("  Versions are equal → return 0");
    Serial.println("********************************************************");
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
    Serial.printf("📋 Using Device ID: %s\r\n", deviceId->c_str());
    Serial.printf("📋 Using Secret: %s\r\n", deviceSecret->length() > 0 ? "***SET***" : "***EMPTY***");
    Serial.printf("📋 Auth URL: %s\r\n", API_POST_AUTH_URL);

    HTTPClient http;
    http.begin(API_POST_AUTH_URL);
    http.addHeader("Content-Type", "application/json");

    JsonDocument doc;
    doc["device_id"] = *deviceId;
    doc["secret"] = *deviceSecret;

    String requestBody;
    serializeJson(doc, requestBody);
    
    Serial.printf("📤 Request Body: %s\r\n", requestBody.c_str());

    int httpResponseCode = http.POST(requestBody);
    
    Serial.printf("📥 HTTP Response Code: %d\r\n", httpResponseCode);
    
    if (httpResponseCode == 200) {
        String response = http.getString();
        Serial.printf("📥 Response Body: %s\r\n", response.c_str());
        Serial.printf("📏 Response Length: %d bytes\r\n", response.length());
        
        JsonDocument responseDoc;
        DeserializationError error = deserializeJson(responseDoc, response);
        
        if (error) {
            Serial.printf("❌ JSON Parse Error: %s\r\n", error.c_str());
            http.end();
            return false;
        }
        
        Serial.println("✅ JSON parsed successfully");
        
        // Debug: stampa tutti i campi del JSON
        Serial.println("📋 JSON Fields:");
        for (JsonPair kv : responseDoc.as<JsonObject>()) {
            Serial.printf("  - %s: %s\r\n", kv.key().c_str(), kv.value().as<String>().c_str());
        }
        
        // CORREZIONE: Usa il metodo moderno invece di containsKey deprecato
        if (responseDoc["token"].is<String>()) {
            authToken = responseDoc["token"].as<String>();
            Serial.printf("🎫 Auth Token received: %s\r\n", authToken.length() > 0 ? "***RECEIVED***" : "***EMPTY***");
            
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
        Serial.printf("❌ HTTP Error: %d\r\n", httpResponseCode);
        String errorResponse = http.getString();
        Serial.printf("❌ Error Response: %s\r\n", errorResponse.c_str());
    }
    
    http.end();
    return false;
}

bool RequestsHandler::fetchUpdateManifest() 
{
    if (!authenticate()) 
    {
        return false;
    }

    HTTPClient http;
    http.begin(API_GET_UPDATE_MANIFEST_URL);
    http.addHeader("Authorization", "Bearer " + authToken);

    int httpResponseCode = http.GET();
    
    if (httpResponseCode == 200) 
    {
        updateManifest = http.getString();
        Serial.println("✅ Update manifest fetched");
        http.end();
        return true;
    }
    
    Serial.printf("❌ Failed to fetch manifest: %d\r\n", httpResponseCode);
    http.end();
    return false;
}

String extractUsbFirmwareVersion(const String& manifestContent) 
{
    const String versionPrefix = "USB Firmware Version:";
    int startIndex = manifestContent.indexOf(versionPrefix);
    if (startIndex < 0) 
        return ""; // Prefix not found

    int endIndex = manifestContent.indexOf('\n', startIndex);
    if (endIndex < 0) 
        endIndex = manifestContent.length(); // No newline, take until end

    return manifestContent.substring(startIndex, endIndex);
}

bool RequestsHandler::checkUpdateFor(const char* chipFamily) 
{
    DeserializationError err = deserializeJson(jsondoc, updateManifest);
    if (err) {
        Serial.printf("JSON parsing failed: %s\r\n", err.c_str());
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

        // fetch current version from version.txt
        if (usbFirmwareVersion.isEmpty()) {
            Serial.println("📦 No USB firmware info in manifest");
            return false;
        }
        if (!storageHandler) {
            Serial.println("❌ StorageHandler not attached");
            return false;
        }

        std::vector<uint8_t> buffer;
        if (!storageHandler->readStorageFile("version.txt", buffer)) 
        {
            Serial.println("❌ Failed to read current USB firmware version");
            return true; // Assume update available if we can't read the version
        }

        String currentVersion = extractUsbFirmwareVersion(String((const char*)buffer.data(), buffer.size()));

        int cmp = cmpVersions(usbFirmwareVersion, currentVersion);

        if (cmp > 0) 
        {
            Serial.printf("Found update for '%s'. Current: '%s', update: '%s'\r\n", chipFamily, currentVersion.c_str(), updateVersion.c_str());
            return true;
        } 
        else if (cmp == 0) 
        {
            Serial.printf("Already up-to-date for '%s': %s\r\n", chipFamily, currentVersion.c_str());
            return false;
        } 
        else 
        {
            Serial.printf("Local version newer for '%s'. Current: '%s', available: '%s'\r\n", chipFamily, currentVersion.c_str(), updateVersion.c_str());
        }
        
        return false;
    }

    Serial.printf("No manifest entry found for chipFamily '%s'\r\n", chipFamily);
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

    std::vector<uint8_t> buffer;
    if (!storageHandler->readStorageFile("version.txt", buffer)) 
    {
        Serial.println("❌ Failed to read current USB firmware version");
        return true; // Assume update available if we can't read the version
    }

    String currentVersion = extractUsbFirmwareVersion(String((const char*)buffer.data(), buffer.size()));
    
    Serial.printf("📦 USB firmware check - Current: '%s', Available: '%s'\r\n", currentVersion.c_str(), usbFirmwareVersion.c_str());

    int cmp = cmpVersions(usbFirmwareVersion, currentVersion);
    if (currentVersion.isEmpty() || cmp > 0) 
    {
        Serial.println("📦 USB firmware update available!");
        return true;
    } 
    else 
    {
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

    Serial.printf("Starting OTA from: '%s'\r\n", otaURL.c_str());
    http.begin(client, otaURL.c_str());
    
    if (!authToken.isEmpty()) {
        String authHeader = "Bearer " + authToken;
        http.addHeader("Authorization", authHeader);
    }

    int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        Serial.printf("Firmware download failed, HTTP code: %d\r\n", httpCode);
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
        Serial.printf("OTA update failed. Expected: %d, written: %d\r\n", contentLength, written);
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
        Serial.printf("Error Occurred. Error #: %d\r\n", Update.getError());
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
    Serial.printf("📋 Firmware: %s\r\n", usbFirmwareFilename.c_str());
    Serial.printf("🌐 URL: %s\r\n", usbFirmwareURL.c_str());
    Serial.printf("🧠 Free heap: %d bytes\r\n", ESP.getFreeHeap());
    
    HTTPClient http;
    http.setTimeout(30000);
    http.begin(usbFirmwareURL);
    http.addHeader("Authorization", "Bearer " + authToken);

    int httpResponseCode = http.GET();
    if (httpResponseCode != 200) {
        Serial.printf("❌ HTTP error: %d\r\n", httpResponseCode);
        http.end();
        return false;
    }

    int contentLength = http.getSize();
    if (contentLength <= 0) {
        Serial.println("❌ Invalid content length");
        http.end();
        return false;
    }

    Serial.printf("📦 Firmware size: %d bytes\r\n", contentLength);

    // Start streaming write
    if (!storageHandler->startStorageWrite("app.bin", contentLength)) {
        Serial.println("❌ Failed to start streaming write");
        http.end();
        return false;
    }

    WiFiClient* stream = http.getStreamPtr();
    const size_t CHUNK_SIZE = 4096;
    uint8_t* buffer = (uint8_t*)malloc(CHUNK_SIZE);
    
    if (!buffer) {
        Serial.println("❌ Failed to allocate buffer");
        storageHandler->finalizeStorageWrite();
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
                success = storageHandler->writeStorageChunk(buffer, bytesRead);
                totalBytes += bytesRead;
                
                // Progress every 10%
                int progressPercent = (totalBytes * 100) / contentLength;
                static int lastProgress = -1;
                if (progressPercent != lastProgress && progressPercent % 10 == 0) {
                    Serial.printf("📥 Progress: %d%% (%d/%d bytes)\r\n", 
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
        success = storageHandler->finalizeStorageWrite();
    } else {
        storageHandler->finalizeStorageWrite(); // Cleanup
        success = false;
    }

    if (success) {
        Serial.printf("✅ Download completed: %d bytes\r\n", totalBytes);
        
        // Schedule VERSION.TXT creation
        String versionContent = "USB Firmware Version: " + usbFirmwareVersion + "\r\n";
        versionContent += "Filename: " + usbFirmwareFilename + "\r\n"; 
        versionContent += "Date: " + getFormattedDateTime() + "\r\n";
        versionContent += "Size: " + String(totalBytes) + " bytes\r\n";
        
        pendingVersionFile = true;
        pendingVersionContent = versionContent;
        
        return true;
    } else {
        Serial.printf("❌ Download failed: %d/%d bytes\r\n", totalBytes, contentLength);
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
    Serial.printf("🔍 StorageHandler pointer: %p\r\n", storageHandler);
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
    
    Serial.printf("📦 Total size: %d bytes, downloading in %d byte chunks\r\n", 
                 contentLength, DOWNLOAD_CHUNK_SIZE);
    
    // Initialize streaming write
    if (!storageHandler->startStorageWrite("app.bin", contentLength)) {
        Serial.println("❌ Failed to initialize streaming write");
        return false;
    }
    
    uint8_t* buffer = (uint8_t*)malloc(WRITE_BUFFER_SIZE);
    if (!buffer) {
        Serial.println("❌ Failed to allocate write buffer");
        storageHandler->finalizeStorageWrite();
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
                    success = storageHandler->writeStorageChunk(buffer, bytesRead);
                    chunkDownloaded += bytesRead;
                    totalDownloaded += bytesRead;
                } else {
                    break;
                }
            }
            
            Serial.printf("📥 Chunk %d-%d downloaded (%d%%)\r\n", 
                         (int)totalDownloaded - (int)chunkDownloaded, 
                         (int)totalDownloaded - 1,
                         (int)((totalDownloaded * 100) / contentLength));
        } else {
            Serial.printf("❌ HTTP Range request failed: %d\r\n", httpResponseCode);
            success = false;
        }
        
        http.end();
        delay(10); // Small delay between chunks
    }
    
    free(buffer);
    
    if (success) {
        success = storageHandler->finalizeStorageWrite();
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
    Serial.printf("✅ StorageHandler attached: %p\r\n", handler);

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

    bool versionFileResult = storageHandler->writeStorageFile("version.txt",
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
// const char* kAppBin83     = "app.bin";
// const char* kVersion83    = "version.txt";
// const char* kReadme83     = "readme.txt";
// const char* kStatus83     = "status.txt";

// Quando avvii lo streaming del firmware:
// storageHandler->startStorageWrite(kAppBin83, totalBytes);
// ...e poi i chunk e finalize

// Per i file di testo:
// storageHandler->writeStorageFile(kVersion83, (const uint8_t*)versionContent.c_str(), versionContent.length());
// storageHandler->writeStorageFile(kReadme83, (const uint8_t*)readmeContent.c_str(), readmeContent.length());
// storageHandler->writeStorageFile(kStatus83, (const uint8_t*)statusContent.c_str(), statusContent.length());

// Per la lettura del VERSION.TXT
// std::vector<uint8_t> buffer;
// bool readSuccess = storageHandler->readStorageFile(kVersion83, buffer);
// String versionContent = String((const char*)buffer.data(), buffer.size());
