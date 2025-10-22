#include <Arduino.h>
#include <WS2812FX.h>
#include <WiFiManager.h>
#include <EventManager.h>
#include <Update.h>
#include <Preferences.h>
#include <nvs_flash.h>
#include <esp_partition.h>
#include "defines.h"
#include "custom_event_codes.h"
#include "storage_handler.h"
#include "requests_handler.h"
#include "uart_handler.h"
#include "protocol_via_uart.h"
#include "file_utils.h"
#include <exception>
#include "esp_task_wdt.h"
#include "esp_pthread.h"
#include <cstring>  // ← aggiungi questa include

// Oggetti globali
WS2812FX ws2812fx = WS2812FX(1, ONBOARD_LED_PIN, NEO_GRB + NEO_KHZ800);
EventManager eventManager;
StorageHandler storage;
RequestsHandler requests;
UartHandler uartHandler;
ProtocolViaUart protocolHandler;

// WiFiManager e parametri
WiFiManager wm;
bool wmPortalStarted = false;
String PayPerUseUser;
String PayPerUsePass;
String ota_device_id;
String ota_secret;
WiFiManagerParameter paramPayperuseUser;
WiFiManagerParameter paramPayperusePass;
WiFiManagerParameter paramOtaDeviceId;
WiFiManagerParameter paramOtaDeviceSecret;
WiFiManagerParameter paramAdminPwd;

// CORREZIONE: Usa namespace "config" come nel vecchio codice
Preferences prefs;



// Hardware
hw_timer_t* msec_timer;
HardwareSerial commUart(1);
uint32_t next_uart_write_time = 0;

// CORREZIONE: Abilita UART solo dopo OTA check (come nel vecchio codice)
bool g_uartActive = false;

// Forward declarations
String getResetReasonString();
void checkResetWiFiCredentialsButton();
String getWMParam(String name);
void wifiManagerSaveCustomParamsCallback();
void configureWiFiManager();
void uartMessageHandler(char** tokens, int tokenCount);
void eventListener(int eventClass, int eventCode);
void debugNVSStatus();
void reloadSetupFormFields();   // forward declaration

volatile bool uartReadyFlag = false;

void IRAM_ATTR msecTimerCallback()
{
    // Perform your millisecond-timed task here
    uartReadyFlag = true;  // solo un flag, ISR-safe
}



String getResetReasonString() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "POWERON";
        case ESP_RST_EXT: return "EXTERNAL";
        case ESP_RST_SW: return "SOFTWARE";
        case ESP_RST_PANIC: return "PANIC";
        case ESP_RST_INT_WDT: return "WDT";
        case ESP_RST_TASK_WDT: return "TASK_WDT";
        case ESP_RST_WDT: return "WDT";
        case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        case ESP_RST_SDIO: return "SDIO";
        default: return "UNKNOWN";
    }
}

void checkResetWiFiCredentialsButton() {
    if (digitalRead(RESET_CREDENTIALS_BUTTON_PIN) == LOW) {
        delay(100);
        bool resetButtonPressed = digitalRead(RESET_CREDENTIALS_BUTTON_PIN) == LOW;
        Serial.printf("🔍 Reset button state: %s (pin %d)\r\n", 
                     resetButtonPressed ? "PRESSED" : "NOT_PRESSED", RESET_CREDENTIALS_BUTTON_PIN);
        
        if (resetButtonPressed) {
            Serial.println("⚠️ Detected reset credentials button pressed. Erasing Config...");
            wm.resetSettings();
            ESP.restart();
        }
    }
}

String getWMParam(String name) {
    String value;
    if (wm.server->hasArg(name))
        value = wm.server->arg(name);
    return value;
}

void wifiManagerSaveCustomParamsCallback() {
    if (!wm.server) return;

    if (!wm.server->hasArg("verify_password")) {
        wm.server->send(400, "text/html",
            "<html><body><h2>Admin password missing</h2>"
            "<a href='/param'>Back</a></body></html>");
        wm.server->client().stop();
        reloadSetupFormFields();
        return;
    }

    String adminPwd = wm.server->arg("verify_password");
    adminPwd.trim();

    if (adminPwd != "brerabrera") {
        wm.server->send(403, "text/html",
            "<html><body style='font-family:sans-serif;text-align:center;padding-top:2em'>"
            "<h2 style='color:#c00'>❌ Wrong admin password</h2>"
            "<p>Credentials have NOT been saved.</p>"
            "<a href='/param'>Back to Setup</a>"
            "</body></html>");
        wm.server->client().stop();
        reloadSetupFormFields();
        return;
    }

    String newPayPerUseUser = wm.server->arg("input_user_payperuse");
    String newPayPerUsePass = wm.server->arg("input_pass_payperuse");
    String newOtaDeviceId = wm.server->arg("input_deviceid_ota");
    String newOtaSecret   = wm.server->arg("input_device_secret_ota");

    prefs.putString("newPPUUser",     newPayPerUseUser);
    Serial.printf("⚠️ Preferences updated with new credentials user: %s\r\n", newPayPerUseUser.c_str());
    prefs.putString("newPPUPass",     newPayPerUsePass);
    prefs.putString("newOtaDeviceId",     newOtaDeviceId);
    prefs.putString("newOtaSecret", newOtaSecret);

    PayPerUseUser  = newPayPerUseUser;
    PayPerUsePass  = newPayPerUsePass;
    ota_device_id = newOtaDeviceId;
    ota_secret    = newOtaSecret;

    protocolHandler.updateCredentials(PayPerUseUser, PayPerUsePass);
    requests.setDeviceID(&ota_device_id);
    requests.setDeviceSecret(&ota_secret);

    wm.server->send(200, "text/html",
        "<html><body style='font-family:sans-serif;text-align:center;padding-top:2em'>"
        "<h2>✅ Credentials saved</h2>"
        "<meta http-equiv='refresh' content='2;url=/param'>"
        "<p>Redirecting...</p>"
        "<a href='/param'>Back</a>"
        "</body></html>");
    wm.server->client().stop();

    Serial.println("✅ Credentials saved via Setup page");
    reloadSetupFormFields();
}

void reloadSetupFormFields() {
    auto applyValue = [](WiFiManagerParameter &param, const String &value) {
        const size_t bufLen = param.getValueLength();
        if (bufLen == 0) return;
        char *buf = const_cast<char*>(param.getValue());
        if (!buf) return;
        std::snprintf(buf, bufLen, "%s", value.c_str());
    };

    applyValue(paramPayperuseUser,   PayPerUseUser);
    applyValue(paramPayperusePass,   PayPerUsePass);
    applyValue(paramOtaDeviceId,   ota_device_id);
    applyValue(paramOtaDeviceSecret, ota_secret);
    applyValue(paramAdminPwd,   "");  // svuota il campo password admin
}

void configureWiFiManager() {
    PayPerUseUser  = prefs.getString("newPPUUser",  "");
    PayPerUsePass  = prefs.getString("newPPUPass",  "");
    ota_device_id = prefs.getString("newOtaDeviceId",  "");
    ota_secret    = prefs.getString("newOtaSecret", "");

    new (&paramPayperuseUser)   WiFiManagerParameter("input_user_payperuse",   "PayPerUse username",    PayPerUseUser.c_str(),  32);
    new (&paramPayperusePass)   WiFiManagerParameter("input_pass_payperuse",   "PayPerUse password",    PayPerUsePass.c_str(),  32, "type='password'");
    new (&paramOtaDeviceId)   WiFiManagerParameter("input_deviceid_ota",    "Device ID",        ota_device_id.c_str(), 32);
    new (&paramOtaDeviceSecret)WiFiManagerParameter("input_device_secret_ota","Device secret",  ota_secret.c_str(),    64, "type='password'");
    new (&paramAdminPwd)   WiFiManagerParameter("verify_password",   "Admin password",   "",                16, "type='password'");

    wm.addParameter(&paramPayperuseUser);
    wm.addParameter(&paramPayperusePass);
    wm.addParameter(&paramOtaDeviceId);
    wm.addParameter(&paramOtaDeviceSecret);
    wm.addParameter(&paramAdminPwd);

    // mostra un pulsante “Manage Credentials” nel menu principale
    std::vector<const char*> menu = {"wifi","param","info","exit","update"};
    wm.setMenu(menu);
    wm.setCustomMenuHTML(
      "<div style='margin:12px 0;text-align:center'>"
      "<a style='display:inline-block;width:100%;padding:10px;background:#0a7;color:#fff;"
      "text-decoration:none;border-radius:4px;font-size:16px' >"
      "🔐 Manage Credentials</a></div>"
    );

    wm.setSaveParamsCallback(wifiManagerSaveCustomParamsCallback);
    wm.setAPCallback([](WiFiManager*) {
        wmPortalStarted = true;
    });
 
}

void uartMessageHandler(char** tokens, int tokenCount) {
    
    if (tokenCount == 0) {
        Serial.println("⚠️ Empty UART message received");
        return;
    }
    Serial.printf("📨 UART Command received: %s (with %d tokens)\r\n", tokens[0], tokenCount);

    if (strcmp(tokens[0], "AL") == 0) {
        char msg[32];
        msg[0] = 0x02;
        msg[1] = 1+sprintf((char *)&(msg[2]), "ACK");
        uartHandler.sendMessage(msg);
    } else if (strcmp(tokens[0], "TIME") == 0) {
        protocolHandler.handleGetTimeCommand(tokens, tokenCount);
    }
    else if (strcmp(tokens[0], "START") == 0) {
        protocolHandler.handleRegisterTreatmentCommand(tokens, tokenCount);
    }
    else if (strcmp(tokens[0], "STOP") == 0) {
        char* args[2] = { (char*)"STOP", nullptr };
        protocolHandler.handleRegisterTreatmentCommand(args, 1);
    }
    else if (strcmp(tokens[0], "STONGO") == 0) {
        char* args[2] = { (char*)"STONGO", nullptr };
        protocolHandler.handleRegisterTreatmentCommand(args, 1);
    }
    else if (strcmp(tokens[0], "WMNGR") == 0) {
        wm.setConfigPortalBlocking(false);
        wm.startConfigPortal();
        uartHandler.sendMessage("ACK");
    }
    else if (strcmp(tokens[0], "CONN") == 0) {
       // char* args[2] = { (char*)"CONN", nullptr };
       Serial.printf("📨 UART Command to be handled: %s (with %d tokens)\r\n", tokens[0], 1)   ;
        protocolHandler.handleRegisterTreatmentCommand(tokens, 1);
    }
    else if (strcmp(tokens[0], "CONS") == 0) {
       Serial.printf("📨 UART Command to be handled: %s (with %d tokens)\r\n", tokens[0], tokenCount);
        protocolHandler.handleRegisterTreatmentCommand(tokens, 3);
    }
    else {
        Serial.printf("❓ Unknown UART command: %s\r\n", tokens[0]);
    }
}

// CORREZIONE: Event listener che segue ESATTAMENTE la sequenza del vecchio codice
void eventListener(int eventClass, int eventCode) {
    if (eventClass != EventManager::kEventUser0) return;

    bool success;

    switch (eventCode) {
        case EVT_BOOT_COMPLETE:
            // CORREZIONE: Inizia con storage come nel vecchio codice
            eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_INIT_STORAGE);
            break;

        case EVT_REQ_INIT_STORAGE:
            Serial.println("initializing storage...");
            success = storage.begin();

            // Enable detailed USB debug logging by default
            if (success) {
                // storage.setUsbDebug(true);
                Serial.println("🔎 USB MSC debug enabled by default");
                Serial.println("💡 Use 'usbhelp' for USB troubleshooting commands");
            }

            // 🔍 DEBUG: Verifica inizializzazione storage
            Serial.printf("🔍 Storage initialization result: %s\r\n", success ? "SUCCESS" : "FAILED");
            Serial.printf("🔍 Storage isInitialized(): %s\r\n", storage.isInitialized() ? "YES" : "NO");
            
            eventManager.queueEvent(EventManager::kEventUser0, 
                                   success ? EVT_INIT_STORAGE_SUCCESS : EVT_INIT_STORAGE_FAILURE);
            break;

        case EVT_INIT_STORAGE_SUCCESS:
            // CORREZIONE: SOLO ADESSO configura requests con storage inizializzato
            Serial.println("🔧 Configuring RequestsHandler with initialized storage...");
            requests.begin(&eventManager);
            requests.setDeviceID(&ota_device_id);
            requests.setDeviceSecret(&ota_secret);

            // 🔍 DEBUG: Verifica storage prima dell'attachment
            Serial.printf("🔍 Pre-attachment - Storage address: %p\r\n", &storage);
            Serial.printf("🔍 Pre-attachment - Storage initialized: %s\r\n", storage.isInitialized() ? "YES" : "NO");
            
            requests.attachStorageHandler(&storage);
            
            // 🔍 DEBUG: Verifica attachment
            Serial.println("🔍 StorageHandler attached to RequestsHandler");
            
            // CORREZIONE: Dopo storage inizializzato, vai a WiFi
            eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_INIT_WIFI);
            break;

        case EVT_REQ_INIT_WIFI: {
            Serial.println("🔍 WiFi Debug: Starting EVT_REQ_INIT_WIFI");

            WiFi.mode(WIFI_STA);
            wm.setConnectTimeout(15);

            // CORREZIONE: NON riconfigurare requests qui, è già stato fatto!
            // Le righe seguenti sono state SPOSTATE in EVT_INIT_STORAGE_SUCCESS
            // requests.begin(&eventManager);
            // requests.setDeviceID(&device_id);
            // requests.setDeviceSecret(&secret);
            // requests.attachStorageHandler(&storage);

            wmPortalStarted = false;

            // CORREZIONE: Usa il nome AP come nel vecchio codice
            char ap_name[32];
            sprintf(ap_name, "%s%llX", WIFI_AP_NAME_PREFIX, ESP.getEfuseMac());
            
            success = wm.autoConnect(ap_name, WIFI_AP_PASSWORD);

            Serial.printf("[D] EVT_REQ_INIT_WIFI wm.autoConnect result: %d\r\n", success);

            if (!success) {
                eventManager.queueEvent(EventManager::kEventUser0, EVT_INIT_WIFI_FAILURE);
            } else {
                Serial.println(wmPortalStarted ? "🔑 Connected via captive portal" : "📡 Connected using stored credentials");
                eventManager.queueEvent(EventManager::kEventUser0, EVT_INIT_WIFI_SUCCESS);
            }
            break;
        }

        case EVT_INIT_WIFI_SUCCESS:
            // AGGIUNGI qui la chiamata iniziale per ottenere il tempo
            Serial.println("🕒 WiFi connected, fetching initial remaining time...");
            protocolHandler.getRemainingTime();
            
            // CORREZIONE: Dopo WiFi connesso, vai ad autenticazione!
            eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_AUTHENTICATE);
            break;

        case EVT_INIT_WIFI_FAILURE:
            Serial.println("[D] EVT_INIT_WIFI_FAILURE");
            break;

        case EVT_REQ_AUTHENTICATE:
            // CORREZIONE: Questo era il passo MANCANTE!
            Serial.println("🔐 Authenticating with server...");
            
            // Debug delle credenziali prima dell'autenticazione
            Serial.printf("🔍 Current device_id: '%s' (length: %d)\r\n", ota_device_id.c_str(), ota_device_id.length());
            Serial.printf("🔍 Current secret: '%s' (length: %d)\r\n", 
                         ota_secret.length() > 0 ? "***SET***" : "***EMPTY***", ota_secret.length());

            // Verifica che le credenziali siano state passate correttamente al RequestsHandler
            requests.setDeviceID(&ota_device_id);
            requests.setDeviceSecret(&ota_secret);

            success = requests.authenticate();
            eventManager.queueEvent(EventManager::kEventUser0, 
                                   success ? EVT_REQ_FETCH_UPDATE_MANIFEST : EVT_NETWORK_ERROR);
            break;

        case EVT_REQ_FETCH_UPDATE_MANIFEST:
            Serial.println("📋 Fetching update manifest...");
            success = requests.fetchUpdateManifest();
            eventManager.queueEvent(EventManager::kEventUser0, 
                                   success ? EVT_FETCH_UPDATE_MANIFEST_SUCCESS : EVT_NETWORK_ERROR);
            break;

        case EVT_NETWORK_ERROR:
            Serial.println("❌ NETWORK ERROR");
            // CORREZIONE: Attiva UART anche in caso di errore
            g_uartActive = true;
            Serial.println("🟠 UART attivata (network error, si prosegue)");
            break;

        case EVT_FETCH_UPDATE_MANIFEST_SUCCESS: {
            // CORREZIONE: Logica identica al vecchio codice
            // Priority 1: Check if there is an ESP32 OTA update
            success = requests.checkUpdateFor("esp32");
            if (success) {
                eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_PERFORM_OTA);
            } else {
                // Priority 2: If no OTA update, check USB firmware
                success = requests.checkUSBFirmwareUpdate();
                if (success) {
                    eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_DOWNLOAD_USB_FIRMWARE);
                } else {
                    // Nessun update → attiva UART
                    g_uartActive = true;
                    Serial.println("🟢 UART attivata (no OTA/USB pendenti)");
                }
            }
            break;
        }

        case EVT_REQ_PERFORM_OTA:
            success = requests.performOTA();
            // Note: if OTA succeeds, ESP32 will restart
            break;

        case EVT_REQ_DOWNLOAD_USB_FIRMWARE:
            Serial.println("📦 Starting USB firmware download...");
            ws2812fx.setSpeed(200);
            ws2812fx.setColor(0x0000ff);
            ws2812fx.setMode(FX_MODE_BLINK);
            
            success = requests.downloadUSBFirmware();
            eventManager.queueEvent(EventManager::kEventUser0, 
                                   success ? EVT_DOWNLOAD_USB_FIRMWARE_SUCCESS : EVT_DOWNLOAD_USB_FIRMWARE_FAILURE);
            break;

        case EVT_DOWNLOAD_USB_FIRMWARE_SUCCESS: {
            Serial.println("✅ USB firmware download completed successfully!");
            
            String readmeContent = "ESP32-S3 USB Mass Storage Device\r\n";
            readmeContent += "================================\r\n\r\n";
            readmeContent += "Firmware Version: " + String(FIRMWARE_VERSION) + "\r\n";
            readmeContent += "Device Type: Cogito ESP32 Handler\r\n";
            // CORREZIONE: usa minuscolo
            storage.writeStorageFile("readme.txt", (const uint8_t*)readmeContent.c_str(), readmeContent.length());

            String statusContent = "ESP32-S3 Device Status\r\n";
            statusContent += "=====================\r\n\r\n";
            statusContent += "Firmware Version: " + String(FIRMWARE_VERSION) + "\r\n";
            statusContent += "WiFi Status: " + String(WiFi.isConnected() ? "Connected" : "Disconnected") + "\r\n";
            statusContent += "Free Heap: " + String(ESP.getFreeHeap()) + " bytes\r\n";
            // CORREZIONE: usa minuscolo
            storage.writeStorageFile("status.txt", (const uint8_t*)statusContent.c_str(), statusContent.length());

            ws2812fx.setSpeed(2000);
            ws2812fx.setColor(0x00aa00);
            ws2812fx.setMode(FX_MODE_FADE);
            
            g_uartActive = true;
            Serial.println("🟢 UART attivata (download USB completato)");
            break;
        }

        case EVT_DOWNLOAD_USB_FIRMWARE_FAILURE:
            Serial.println("❌ USB firmware download failed, will retry on next boot");
            ws2812fx.setSpeed(500);
            ws2812fx.setColor(0xaa0000);
            ws2812fx.setMode(FX_MODE_BLINK);
            
            g_uartActive = true;
            Serial.println("🟠 UART attivata (download USB fallito, si prosegue)");
            break;

        case EVT_MSC_WRITE_BEGIN:
            Serial.println("🟡 MSC WRITE BEGIN - Starting yellow LED");
            ws2812fx.setColor(0xCCCC00);
            ws2812fx.setMode(FX_MODE_BLINK);
            ws2812fx.setSpeed(120);
            break;

        case EVT_MSC_WRITE_END:
            Serial.println("🟢 MSC WRITE END - Returning to green LED");
            ws2812fx.setMode(FX_MODE_STATIC);
            ws2812fx.setColor(0x007B00);
            break;

        // Protocol events
        case EVT_PROTOCOL_REQ_GET_TIME:
            Serial.println("🕒 Processing GET_TIME protocol request");
            protocolHandler.getRemainingTime();
            break;

        case EVT_PROTOCOL_REQ_REGISTER_TREATMENT:
            Serial.println("💊 Processing REGISTER_TREATMENT protocol request");
            protocolHandler.sendConsumedTime();
            break;

        case EVT_PROTOCOL_GET_TIME_SUCCESS:
            Serial.println("✅ GET_TIME protocol completed successfully");
            break;

        case EVT_PROTOCOL_GET_TIME_FAILURE:
            Serial.println("❌ GET_TIME protocol failed");
            break;

        case EVT_PROTOCOL_SEND_TIME_SUCCESS:
            Serial.println("✅ SEND_TIME protocol completed successfully");
            break;

        case EVT_PROTOCOL_SEND_TIME_FAILURE:
            Serial.println("❌ SEND_TIME protocol failed");
            break;
    }
}

void debugNVSStatus() {
    Serial.println("🔍 === NVS PARTITION DEBUG ===");
    
    const esp_partition_t* nvs_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, NULL);
    if (nvs_partition) {
        Serial.printf("📀 NVS Partition found: size=%d KB, address=0x%x\r\n", 
                     nvs_partition->size / 1024, nvs_partition->address);
    }

    esp_err_t err = nvs_flash_init();
    if (err == ESP_OK) {
        Serial.println("✅ NVS Flash initialized correctly");
    } else {
        Serial.printf("❌ NVS Flash error: %s\r\n", esp_err_to_name(err));
    }

    // CORREZIONE: Verifica namespace "config"
    nvs_handle_t nvs_handle;
    esp_err_t nvs_err = nvs_open("config", NVS_READONLY, &nvs_handle);
    if (nvs_err == ESP_OK) {
        size_t required_size = 0;
        nvs_err = nvs_get_str(nvs_handle, "device_id", NULL, &required_size);
        if (nvs_err == ESP_OK && required_size > 0) {
            Serial.printf("✅ Device ID found in NVS (size: %d bytes)\r\n", required_size);
        } else {
            Serial.println("⚠️ No Device ID found in NVS");
        }
        nvs_close(nvs_handle);
    }
    
    Serial.println("🔍 === END NVS DEBUG ===");
}

void checkLoopTaskStack() {
    // Debug info per il loop task stack
    TaskHandle_t loopTaskHandle = xTaskGetCurrentTaskHandle();
    if (loopTaskHandle != NULL) {
        // Mostra solo informazioni disponibili
        Serial.printf("🔍 Current task handle: %p\r\n", loopTaskHandle);
        Serial.printf("🔍 Free heap: %d bytes\r\n", ESP.getFreeHeap());
        Serial.printf("🔍 Min free heap: %d bytes\r\n", ESP.getMinFreeHeap());

        // Stack info disponibile solo per task creati esplicitamente
        // Il loop task di Arduino non può essere modificato dinamicamente
        Serial.println("ℹ️ Loop task stack size is fixed by Arduino framework");
    }
}

void setup() {
    Serial.begin(115200);
    unsigned long t0 = millis();
    while (!Serial && (millis() - t0) < 3000) { delay(10); }
    if (!Serial) {
        Serial.end();
        Serial.begin(115200);
    }
    delay(100);
    Serial.println("=== ESP32-S3 BOOT DEBUG ===");

    esp_reset_reason_t reset_reason = esp_reset_reason();
    Serial.printf("🔍 Reset reason: %d (%s)\r\n", reset_reason, getResetReasonString().c_str());

    // Initialize NVS
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    debugNVSStatus();

    // Setup hardware
    pinMode(ONBOARD_LED_PIN, OUTPUT);
    digitalWrite(ONBOARD_LED_PIN, HIGH);
    delay(120);
    digitalWrite(ONBOARD_LED_PIN, LOW);

    eventManager.addListener(EventManager::kEventUser0, eventListener);
    Serial.println("1. Event listener added");

    pinMode(RESET_CREDENTIALS_BUTTON_PIN, INPUT_PULLUP);
    Serial.println("2. GPIO pins configured");

    ws2812fx.init();
    ws2812fx.setBrightness(8);
    ws2812fx.setSpeed(1000);
    ws2812fx.setColor(0x007B00);
    ws2812fx.setMode(FX_MODE_STATIC);
    ws2812fx.start();
    Serial.println("3. LED initialized");

    storage.attachEventManager(&eventManager);
    Serial.println("4. Storage attached");

    checkResetWiFiCredentialsButton();
    Serial.println("5. Reset button checked");

    // CORREZIONE: Usa namespace "config" come nel vecchio codice
    
    prefs.begin("config", false);
    Serial.println("6. Preferences initialized");
    protocolHandler.begin(&eventManager, &prefs, &uartHandler);

    commUart.begin(UART_BAUDRATE, UART_MODE, UART_RX_GPIO, UART_TX_GPIO);
    uartHandler.setPacketDelimiterChars(UART_PROTOCOL_SOL_CHAR, UART_PROTOCOL_EOL_CHAR);
    uartHandler.setPacketTerminationChar(UART_PROTOCOL_TERMINATION_CHAR);
    uartHandler.setTokenCharSeparators((char*)UART_PROTOCOL_SEPARATOR_CHARS);
    uartHandler.setMessageHandler(uartMessageHandler);
    uartHandler.begin(&commUart);
   

    
    
    msec_timer = timerBegin(0, 80, true); // Timer 0, prescaler 80 (1MHz), count up
    timerAttachInterrupt(msec_timer, &msecTimerCallback, false); // Attach interrupt (edge trigger)
    timerAlarmWrite(msec_timer, 10000, true); // 10ms interval, repeat
    timerAlarmEnable(msec_timer); // Enable the alarm
    Serial.println("7. UART Protocol handler initialized");
    
    configureWiFiManager();
    Serial.println("8. WiFi Manager configured");

    // CORREZIONE: Inizia con EVT_BOOT_COMPLETE come nel vecchio codice
    eventManager.queueEvent(EventManager::kEventUser0, EVT_BOOT_COMPLETE);
    Serial.println("9. Boot complete event queued");
    Serial.println("=== SETUP COMPLETE ===");
}

void loop() {
    // Handle serial commands
    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();
        cmd.toLowerCase();

        if (cmd == "wipeusb") {
            Serial.println("🧹 Wiping USB partition first 64KB...");
            bool ok = storage.wipeStoragePartition();
            Serial.println(ok ? "✅ Done. Restart ESP32 to initialize FAT32." : "❌ Failed");
        }
        else if (cmd == "usbdbg on") {
            storage.setUsbDebug(true);
            Serial.println("🔎 USB MSC debug: ON");
        }
        else if (cmd == "usbdbg off") {
            storage.setUsbDebug(false);
            Serial.println("🔕 USB MSC debug: OFF");
        }
        else if (cmd == "status") {
            Serial.println("📊 SYSTEM STATUS:");
            Serial.printf("WiFi: %s\r\n", WiFi.isConnected() ? "Connected" : "Disconnected");
            Serial.printf("Device ID: %s\r\n", ota_device_id.c_str());
            Serial.printf("Secret: %s\r\n", ota_secret.length() > 0 ? "***SET***" : "***EMPTY***");
            Serial.printf("Free Heap: %d bytes\r\n", ESP.getFreeHeap());
        }
        else if (cmd == "forcedownload" || cmd == "force") {
            Serial.println("🔄 Forcing USB firmware download...");
            if (requests.downloadUSBFirmware()) {
                Serial.println("✅ Forced download completed");
            } else {
                Serial.println("❌ Forced download failed");
            }
        }
        else if (cmd.startsWith("dumpsect")) {
            // comando: dumpsect 0 (dump settore 0)
            uint32_t lba = 0;
            if (cmd.length() > 9) {
                lba = cmd.substring(9).toInt();
            }
            Serial.printf("🔍 Dumping sector %u:\r\n", lba);
            storage.dumpSector(lba, 1);
        }
        else if (cmd.startsWith("selftest")) {
            // comando: selftest 16 (test LBA 16)
            uint32_t lba = 16;
            if (cmd.length() > 9) {
                lba = cmd.substring(9).toInt();
            }
            Serial.printf("🧪 Self-test at LBA %u:\r\n", lba);
            bool ok = storage.selfTestMSC(lba);
            Serial.printf("Result: %s\r\n", ok ? "✅ PASS" : "❌ FAIL");
        }
        else if (cmd == "usbhelp") {
            Serial.println("🔧 USB DEBUG COMMANDS:");
            Serial.println("  usbdbg on/off  - Enable/disable USB debug logging");
            Serial.println("  wipeusb        - Wipe USB partition (force reformat)");
            Serial.println("  dumpsect [N]   - Hex dump of sector N (default: 0)");
            Serial.println("  selftest [N]   - Read/write test at LBA N (default: 16)");
            Serial.println("  status         - Show system status");
            Serial.println("📝 Per vedere la chiavetta USB da Windows:");
            Serial.println("  1. Inserire cavo USB ESP32 -> PC");
            Serial.println("  2. Windows dovrebbe riconoscere drive automaticamente");
            Serial.println("  3. Se non funziona: 'wipeusb' e riavviare ESP32");
            Serial.println("  4. Usare 'usbdbg on' per debug dettagliato");
            Serial.println("  5. Monitorare debug logs per errori");
        }
        else if (cmd == "reset") {
            Serial.println("🔄 Resetting WiFi credentials...");
            wm.resetSettings();
            ESP.restart();
        }
    }
    
    if (uartReadyFlag) {
        uartReadyFlag = false;
        uartHandler.doReceive(); // ora è sicuro, eseguito in task principale
    }

    ws2812fx.service();
    eventManager.processEvent();
    wm.process();
    
    // Stack overflow prevention - processa files in sospeso
    requests.processPendingVersionFile();
    storage.service(); // flush cache se inattiva
    
    delay(10);
}
