#include "requests_handler.h"
#include "file_utils.h"   // <- new include
#include <Preferences.h>
#include <vector>

// -----------------------------------------------------------------------------
// Helpers (solo in questo .cpp)
namespace {

/// Normalizza una stringa versione tenendo solo cifre e punti.
/// Esempi:
///  "v.0.01"      -> "0.01"
///  "2025-08-21"  -> "2025.08.21"
///  "0250821.02"  -> "0250821.02"
static String normalizeVersion(const String& v) {
  String out; out.reserve(v.length());
  bool lastIsDot = false;
  for (size_t i = 0; i < v.length(); ++i) {
    char c = v[i];
    if (c >= '0' && c <= '9') { out += c; lastIsDot = false; }
    else if (c == '.' || c == '-' || c == '_' || c == '/') {
      if (!lastIsDot) { out += '.'; lastIsDot = true; }
    }
    else {
      // altri caratteri → separatore
      if (!lastIsDot) { out += '.'; lastIsDot = true; }
    }
  }
  // trim punti ai bordi
  while (out.length() && out[0] == '.') out.remove(0,1);
  while (out.length() && out[out.length()-1] == '.') out.remove(out.length()-1);
  return out;
}

/// Split su '.' e converte in numeri (interi a 32 bit).
static void splitVersionNums(const String& norm, std::vector<long>& out) {
  out.clear();
  long cur = 0;
  bool hasDigit = false;
  for (size_t i = 0; i <= norm.length(); ++i) {
    if (i < norm.length() && isdigit((unsigned char)norm[i])) {
      hasDigit = true;
      cur = cur*10 + (norm[i]-'0');
    } else {
      if (hasDigit) { out.push_back(cur); cur = 0; hasDigit = false; }
    }
  }
}

/// Confronto versioni:
/// ritorna -1 se a<b, 0 se uguale, +1 se a>b.
static int cmpVersions(const String& a, const String& b) {
  String na = normalizeVersion(a);
  String nb = normalizeVersion(b);
  std::vector<long> va, vb;
  splitVersionNums(na, va);
  splitVersionNums(nb, vb);
  const size_t m = (va.size() > vb.size()) ? va.size() : vb.size();
  for (size_t i=0;i<m;++i) {
    long ai = (i<va.size()?va[i]:0);
    long bi = (i<vb.size()?vb[i]:0);
    if (ai < bi) return -1;
    if (ai > bi) return +1;
  }
  return 0; // numericamente uguali
}

/// Preferences namespace/keys
static const char* PREF_NS          = "ota";
static const char* PREF_ESP32_VER   = "esp32_ver";
static const char* PREF_ESP32_MD5   = "esp32_md5";

// Versione target in arrivo (riempita da checkUpdateFor, usata in performOTA)
static String s_pendingOtaVersion;

} // namespace
// -----------------------------------------------------------------------------


void RequestsHandler::begin(EventManager* eventManager)
{
  this->eventManager  = eventManager;
  this->authToken     = "";
  this->storageHandler = nullptr;
}


// ----------------------------------------------------------------------------


bool RequestsHandler::authenticate()
{
  Serial.println("=== AUTHENTICATION DEBUG START ===");
  Serial.printf("🔗 API URL: %s\n", API_POST_AUTH_URL);
  Serial.printf("🔑 Device ID: '%s'\n", this->deviceId ? this->deviceId->c_str() : "NULL");
  Serial.printf("🔐 Device Secret: '%s'\n", this->deviceSecret ? this->deviceSecret->c_str() : "NULL");

  HTTPClient http;
  http.setTimeout(10000);
  http.begin(API_POST_AUTH_URL);

  this->authToken = "";
  http.addHeader("Content-Type", "application/json");

  String postBody = "{\"device_id\":\"" + *(this->deviceId) + "\",\"secret\":\"" + *(this->deviceSecret) + "\"}";
  Serial.printf("📦 Sending POST request...\n");
  int responseCode = http.POST(postBody);

  Serial.printf("@@@ authenticate payload: %s, responseCode: %d\n", postBody.c_str(), responseCode);
  this->payload = http.getString();
  Serial.printf("@@@ authenticate response data (length=%d):\n%s\n", this->payload.length(), this->payload.c_str());

  if (this->payload.length() == 0) {
    Serial.println("❌ ERROR: Server returned empty response!");
    Serial.printf("❌ HTTP Response Code: %d\n", responseCode);
    Serial.printf("❌ Content-Length: %d\n", http.getSize());
    http.end();
    return false;
  }

  DeserializationError err = deserializeJson(this->jsondoc, this->payload);
  if (err) {
    Serial.printf("JSON parsing failed: %s\n", err.c_str());
    Serial.printf("Response was: '%s'\n", this->payload.c_str());
    http.end();
    return false;
  }

  const char* token = this->jsondoc["token"];
  if (token) this->authToken = token;

  http.end();
  return responseCode == 200 && token;
}


// ----------------------------------------------------------------------------


bool RequestsHandler::fetchUpdateManifest()
{
  HTTPClient http;
  http.begin(API_GET_UPDATE_MANIFEST_URL);
  String authHeader = "Bearer " + this->authToken;
  http.addHeader("Authorization", authHeader.c_str());

  int responseCode = http.GET();
  if (responseCode != HTTP_CODE_OK) {
    Serial.printf("Manifest fetch failed, HTTP code: %d\n", responseCode);
    http.end();
    return false;
  }

  this->updateManifest = http.getString();
  Serial.printf("Fetched JSON manifest:\n%s\n", this->updateManifest.c_str());
  http.end();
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
  if (!builds) return false;

  for (JsonObject item : builds) {
    const char* itemChipFamily = item["chipFamily"];
    if (!itemChipFamily) continue;
    if (strcmp(chipFamily, itemChipFamily) != 0) continue;

    // --- estrai campi ---
    String updateVersion = item["version"] | "";
    JsonObject ota = item["ota"];
    this->otaURL = ota["url"].as<String>();
    this->otaMD5 = ota["md5"].as<String>();

    // opzionale USB
    JsonObject usbFw = item["usb_firmware"];
    if (usbFw) {
      this->usbFirmwareVersion  = usbFw["version"].as<String>();
      this->usbFirmwareFilename = usbFw["filename"].as<String>();
      this->usbFirmwareURL      = usbFw["url"].as<String>();
      this->usbFirmwareMD5      = usbFw["md5"].as<String>();
      Serial.printf("📦 USB Firmware found: %s v%s\n",
                    this->usbFirmwareFilename.c_str(), this->usbFirmwareVersion.c_str());
    } else {
      this->usbFirmwareVersion  = "";
      this->usbFirmwareFilename = "";
      this->usbFirmwareURL      = "";
      this->usbFirmwareMD5      = "";
    }

    // --- decidi se aggiornare (robusto) ---
    // versione corrente di default = compilata
    String currentVersion = FIRMWARE_VERSION;

    // se esiste in Preferences una versione più "alta", usala come corrente
    Preferences prefs;
    prefs.begin(PREF_NS, /*readOnly*/ true);
    String storedVer = prefs.getString(PREF_ESP32_VER, "");
    prefs.end();

    if (storedVer.length() > 0) {
      // usa la maggiore tra FIRMWARE_VERSION e storedVer
      if (cmpVersions(storedVer, currentVersion) > 0) currentVersion = storedVer;
    }

    // confronto robusto
    int cmp = cmpVersions(updateVersion, currentVersion);

    if (cmp > 0) {
      // update disponibile
      s_pendingOtaVersion = updateVersion;
      Serial.printf("Found update for '%s'. Current: '%s', update: '%s'\n",
                    chipFamily, currentVersion.c_str(), updateVersion.c_str());
      return true;
    } else if (cmp == 0) {
      // stessa versione → NON aggiornare
      Serial.printf("No update for '%s': version '%s' already installed.\n",
                    chipFamily, currentVersion.c_str());
      return false;
    } else {
      // versione manifest più vecchia → NON aggiornare
      Serial.printf("Manifest version (%s) is older than current (%s). Skipping.\n",
                    updateVersion.c_str(), currentVersion.c_str());
      return false;
    }
  }

  return false;
}


// ----------------------------------------------------------------------------


bool RequestsHandler::checkUSBFirmwareUpdate()
{
  if (this->usbFirmwareVersion.isEmpty()) {
    Serial.println("📦 No USB firmware info in manifest");
    return false;
  }
  if (!this->storageHandler) {
    Serial.println("❌ StorageHandler not attached");
    return false;
  }

  // Legge versione attuale da VERSION.TXT nel volume USB (8.3 = VERSIONTXT)
  String currentVersion = "";
  this->storageHandler->readFileFromUSB("VERSIONTXT", currentVersion);

  Serial.printf("📦 USB firmware check - Current: '%s', Available: '%s'\n",
                currentVersion.c_str(), this->usbFirmwareVersion.c_str());

  int cmp = cmpVersions(this->usbFirmwareVersion, currentVersion);
  if (currentVersion.isEmpty() || cmp > 0) {
    Serial.println("📦 USB firmware update available!");
    return true;
  } else {
    Serial.println("📦 USB firmware already up-to-date");
    return false;
  }
}


// ----------------------------------------------------------------------------


bool RequestsHandler::performOTA()
{
  WiFiClient client;
  HTTPClient http;

  Serial.printf("Starting OTA from: '%s'\n", this->otaURL.c_str());
  http.begin(client, this->otaURL.c_str());
  String authHeader = "Bearer " + this->authToken;
  Serial.printf("[D] Authorization: %s\n", authHeader.c_str());
  http.addHeader("Authorization", authHeader);
  http.addHeader("Content-Type", ""); // evita header auto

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

  // MD5 runtime
  mbedtls_md5_context ctx;
  mbedtls_md5_init(&ctx);
  mbedtls_md5_starts_ret(&ctx);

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
        Update.write(buff, bytesRead);
        mbedtls_md5_update(&ctx, buff, bytesRead);
        written += bytesRead;
      }
    } else {
      delay(1);
    }
  }

  unsigned char result[16];
  mbedtls_md5_finish(&ctx, result);
  mbedtls_md5_free(&ctx);
  http.end();

  char md5String[33];
  for (int i = 0; i < 16; i++) sprintf(&md5String[i * 2], "%02x", result[i]);
  md5String[32] = '\0';

  Serial.printf("Expected MD5: %s\n", this->otaMD5.c_str());
  Serial.printf("Actual   MD5: %s\n", md5String);

  if (!this->otaMD5.equalsIgnoreCase(md5String)) {
    Serial.println("MD5 mismatch! Aborting OTA.");
    Update.abort();
    return false;
  }

  Serial.println("MD5 verified, finalizing OTA...");

  if (!Update.end()) {
    Serial.printf("OTA update failed: %s\n", Update.errorString());
    return false;
  }

  if (!Update.isFinished()) {
    Serial.println("OTA update not finished properly");
    return false;
  }

  // Salva la versione applicata e l'MD5 prima del riavvio
  Preferences prefs;
  prefs.begin(PREF_NS, /*readOnly*/ false);
  if (s_pendingOtaVersion.length() == 0) s_pendingOtaVersion = "unknown";
  prefs.putString(PREF_ESP32_VER, s_pendingOtaVersion);
  prefs.putString(PREF_ESP32_MD5, this->otaMD5);
  prefs.end();

  Serial.println("OTA update complete, restarting...");
  
  // Signal OTA completion with LED blink
  Serial.println("🔵 Signaling OTA completion with LED before restart");
  this->signalCompletion();
  
  ESP.restart();
  return true;
}


// ----------------------------------------------------------------------------


bool RequestsHandler::downloadUSBFirmware()
{
  if (this->usbFirmwareURL.isEmpty() || !this->storageHandler) {
    Serial.println("❌ USB firmware URL or StorageHandler not available");
    return false;
  }

  Serial.printf("📥 Starting USB firmware download from: %s\n", this->usbFirmwareURL.c_str());

  HTTPClient http;
  http.begin(this->usbFirmwareURL.c_str());
  String authHeader = "Bearer " + this->authToken;
  http.addHeader("Authorization", authHeader);

  int responseCode = http.GET();
  if (responseCode != HTTP_CODE_OK) {
    Serial.printf("❌ USB firmware download failed, HTTP code: %d\n", responseCode);
    http.end();
    return false;
  }

  int contentLength = http.getSize();
  if (contentLength <= 0) {
    Serial.println("❌ Invalid Content-Length for USB firmware");
    http.end();
    return false;
  }

  Serial.printf("📦 USB firmware size: %d bytes\n", contentLength);

  uint8_t* buffer = (uint8_t*)malloc(contentLength);
  if (!buffer) {
    Serial.println("❌ Failed to allocate memory for USB firmware");
    http.end();
    return false;
  }

  WiFiClient* stream = http.getStreamPtr();
  size_t downloaded = 0;

  while (http.connected() && downloaded < (size_t)contentLength) {
    size_t available = stream->available();
    if (available) {
      int toRead = (available > (contentLength - downloaded)) ? (contentLength - downloaded) : available;
      int bytesRead = stream->readBytes(buffer + downloaded, toRead);
      if (bytesRead > 0) {
        downloaded += bytesRead;
        if ((downloaded % 10240) == 0) {
          Serial.printf("📥 Downloaded: %d/%d bytes (%.1f%%)\n",
                        (int)downloaded, contentLength, (float)downloaded * 100.0f / contentLength);
        }
      }
    } else {
      delay(1);
    }
  }

  http.end();

  if (downloaded != (size_t)contentLength) {
    Serial.printf("❌ USB firmware download incomplete: %d/%d bytes\n", (int)downloaded, contentLength);
    free(buffer);
    return false;
  }

  // Verifica MD5 del firmware USB (se presente nel manifest)
  if (this->usbFirmwareMD5.length() > 0) {
    mbedtls_md5_context ctx;
    unsigned char md5raw[16];
    char md5hex[33];

    mbedtls_md5_init(&ctx);
    mbedtls_md5_starts_ret(&ctx);
    mbedtls_md5_update(&ctx, buffer, downloaded);
    mbedtls_md5_finish(&ctx, md5raw);
    mbedtls_md5_free(&ctx);

    for (int i = 0; i < 16; ++i) sprintf(&md5hex[i * 2], "%02x", md5raw[i]);
    md5hex[32] = '\0';

    Serial.printf("USB MD5 expected: %s\n", this->usbFirmwareMD5.c_str());
    Serial.printf("USB MD5 actual  : %s\n", md5hex);

    if (strcasecmp(this->usbFirmwareMD5.c_str(), md5hex) != 0) {
      Serial.println("❌ USB MD5 mismatch, aborting write to USB");
      free(buffer);
      return false;
    }
  }

  Serial.printf("✅ USB firmware downloaded: %d bytes\n", (int)downloaded);

  // Nome 8.3 per il file bin su FAT16: usiamo un nome più semplice per test
  String bin83 = to8dot3("FIRMWARE.BIN"); // Nome più semplice per compatibilità Windows
  bool success = this->storageHandler->addFileToUSB(bin83.c_str(), buffer, downloaded);

  if (success) {
    // Aggiorna VERSION.TXT (8.3)
    String versionData = this->usbFirmwareVersion;
    String ver83 = to8dot3("VERSION.TXT");
    bool versionSaved = this->storageHandler->addFileToUSB(ver83.c_str(),
                                                           (uint8_t*)versionData.c_str(),
                                                           versionData.length());
    if (versionSaved) {
      Serial.printf("✅ Version %s saved to VERSION.TXT\n", this->usbFirmwareVersion.c_str());
    } else {
      Serial.println("⚠️ Failed to write VERSION.TXT");
    }
    
    // Print detailed USB status for debugging
    Serial.println("📊 Post-download USB status:");
    this->storageHandler->printUSBStatus();
    
    // Signal completion with LED blink
    Serial.println("🔵 Signaling USB firmware download completion with LED");
    this->signalCompletion();
  } else {
    Serial.println("❌ Failed to write firmware to USB storage");
    Serial.println("📊 USB status after failed write:");
    this->storageHandler->printUSBStatus();
  }

  free(buffer);
  return success;
}


void RequestsHandler::signalCompletion() {
  // Signal completion with blue LED blink
  // Turn on LED (blue dark color)
  digitalWrite(ONBOARD_LED_PIN, HIGH);
  delay(1000); // Blink for 1 second
  digitalWrite(ONBOARD_LED_PIN, LOW);
  
  Serial.println("🔵 LED completion signal sent");
}
