#include <Arduino.h>
#include <WS2812FX.h>       // https://github.com/kitesurfer1404/WS2812FX
#include <WiFiManager.h>    // https://github.com/tzapu/WiFiManager
#include <EventManager.h>   // https://github.com/igormiktor/arduino-EventManager
#include <Update.h>
#include <Preferences.h>
#include "defines.h"
#include "custom_event_codes.h"
#include "storage_handler.h"
#include "requests_handler.h"
#include "uart_handler.h"
#include "protocol_via_uart.h"

// --- onboard WS2812 rgb led handling
WS2812FX ws2812fx = WS2812FX(1, ONBOARD_LED_PIN, NEO_GRB + NEO_KHZ800);

EventManager eventManager;
StorageHandler storage;
RequestsHandler requests;
UartHandler uartHandler;
ProtocolViaUart protocolHandler;

// Preferences preferences;

// #define FORCE_AP_BUTTON_PIN 0

WiFiManager wm; // global wm instance
bool wmPortalStarted = false;
String device_id;
String secret;

// WiFiManagerParameter custom_button; // global param ( for non blocking w params )
String custom_html_code;
WiFiManagerParameter custom_html; // global param ( for non blocking w params )
// WiFiManagerParameter device_id_custom_field; // global param ( for non blocking w params )

// int customFieldLength = 40;
// char* custom_html_code;

Preferences prefs;

hw_timer_t* msec_timer;

HardwareSerial commUart(1);


uint32_t next_uart_write_time = 0;

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------


void IRAM_ATTR msecTimerCallback()
    {
    // Perform your millisecond-timed task here
    uartHandler.doReceive();
    }


// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------


void checkResetWiFiCredentialsButton()
    {
    // check for button press
    if (digitalRead(RESET_CREDENTIALS_BUTTON_PIN) == LOW)
        {
        // poor mans debounce/press-hold, code not ideal for production
        delay(100);
        if (digitalRead(RESET_CREDENTIALS_BUTTON_PIN) == LOW)
            {
            Serial.println("⚠️  Detected reset credentials button pressed. Erasing Config...");
            wm.resetSettings();
            }
        }
    }


// ----------------------------------------------------------------------------


String getWMParam(String name)
    {
    //read parameter from server, for custom input
    String value;
    if (wm.server->hasArg(name))
        value = wm.server->arg(name);
    return value;
    }


// ----------------------------------------------------------------------------


void wifiManagerSaveCustomParamsCallback()
    {
    Serial.println("[CALLBACK] saveParamCallback fired");
    Serial.println("PARAM input_deviceid = " + getWMParam("input_deviceid"));
    Serial.println("PARAM input_secret = " + getWMParam("input_secret"));
    //
    prefs.putString("device_id", getWMParam("input_deviceid"));
    prefs.putString("secret", getWMParam("input_secret"));
    }


// ----------------------------------------------------------------------------


void configureWiFiManager()
    {
    device_id = prefs.getString("device_id", "");
    secret = prefs.getString("secret", "");

    // custom html input fields
    custom_html_code = "<h2>Advanced Settings</h2><label for='input_deviceid'>Device ID:</label><input type='text' name='input_deviceid' value='" + device_id + "'/><label for='input_secret'>Secret:</label><input type='text' name='input_secret' value='" + secret + "'/>";
    new (&custom_html) WiFiManagerParameter(custom_html_code.c_str());
    wm.addParameter(&custom_html);

    wm.setSaveParamsCallback(wifiManagerSaveCustomParamsCallback);

    // detects portal start
    wm.setAPCallback([](WiFiManager* wm) {
        wmPortalStarted = true;
        Serial.println("⚡ Captive portal started!");
        });
    }


// ----------------------------------------------------------------------------


void uartMessageHandler(char** tokens, int tokenCount)
    {
    // Handle incoming uart messages
    //
    // This callback will be called once receiving a valid packet from uart
    // Parameters:
    //      tokens: array of char* of the already splitted tokens
    //      tokenCount: number of available tokens
    //
    if (tokenCount == 0) {
        Serial.println("⚠️ Empty UART message received");
        return;
    }
    
    Serial.printf("📨 UART Command received: %s (with %d tokens)\n", tokens[0], tokenCount);
    
    if (strcmp(tokens[0], "GET_TIME") == 0)
        {
        Serial.println("🕒 Processing GET_TIME command");
        protocolHandler.handleGetTimeCommand(tokens, tokenCount);
        }
    else if (strcmp(tokens[0], "REGISTER_TREATMENT") == 0)
        {
        Serial.println("💊 Processing REGISTER_TREATMENT command");
        protocolHandler.handleRegisterTreatmentCommand(tokens, tokenCount);
        }
    else if (strcmp(tokens[0], "CONS") == 0)
        {
        // Legacy command support
        Serial.println("🔄 Processing legacy CONS command");
        // TODO: Handle CONS command if needed
        }
    else
        {
        Serial.printf("❓ Unknown UART command: %s\n", tokens[0]);
        }
    }


// ----------------------------------------------------------------------------


void eventListener(int eventClass, int eventCode)
    {
    // Serial.printf("[eventListener] eventClass: %d, eventCode: %d\n", eventClass, eventCode);
    bool success;
    //
    // String testBuffer;
    // uint32_t bytesWritten = 0;
    //
    switch (eventCode)
        {
        case EVT_BOOT_COMPLETE:
            // requests to initialize storage
            eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_INIT_STORAGE);
            break;
            //
            //
        case EVT_REQ_INIT_STORAGE:
            // sets status led as blinking orange
            ws2812fx.setSpeed(500);
            ws2812fx.setColor(0xdc7215);
            ws2812fx.setMode(FX_MODE_BLINK);
            //
            // initializes usb msc storage
            Serial.println("initializing storage...");
            success = storage.begin();
            eventManager.queueEvent(EventManager::kEventUser0, success ? EVT_INIT_STORAGE_SUCCESS : EVT_INIT_STORAGE_FAILURE);
            break;
            //
            //
        case EVT_INIT_STORAGE_SUCCESS:
            //

            // storage initialized successfully, requests to connect to wifi
            eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_INIT_WIFI);
            // sets status led as blinking green
            ws2812fx.setSpeed(500);
            ws2812fx.setColor(0x00aa00);
            ws2812fx.setMode(FX_MODE_BLINK);
            break;
            //
            //
        case EVT_REQ_INIT_WIFI:
            // --- tries to connect to wifi
            WiFi.mode(WIFI_STA); // explicitly set mode, esp defaults to STA+AP  
            //wm.setConfigPortalBlocking(false);
            // wm.setEnableConfigPortal(false);
            wm.setConnectTimeout(15); // how long to try to connect for before continuing
            //
            requests.begin(&eventManager);
            requests.setDeviceID(&device_id);
            requests.setDeviceSecret(&secret);
            requests.attachStorageHandler(&storage);

            wmPortalStarted = false;
            // add a custom input field
            // new (&custom_field) WiFiManagerParameter("customfieldid", "Custom Field Label", "Custom Field Value", customFieldLength,"placeholder=\"Custom Field Placeholder\"");

            // test custom html input type(checkbox)
            // new (&custom_field) WiFiManagerParameter("customfieldid", "Custom Field Label", "Custom Field Value", customFieldLength,"placeholder=\"Custom Field Placeholder\" type=\"checkbox\""); // custom html type

            // test custom html(radio)
            // custom_html_code = "<br/><label for='customfieldid'>Custom Field Label</label><input type='radio' name='customfieldid' value='1' checked> One<br><input type='radio' name='customfieldid' value='2'> Two<br><input type='radio' name='customfieldid' value='3'> Three";
            // new (&custom_field) WiFiManagerParameter(custom_html_code); // custom html input

            // wm.addParameter(&custom_field);

            // id/name, placeholder/prompt, default, length
            // WiFiManagerParameter deviceIdParameter("device_id", "Device ID:", "test_device_001", 40);
            // new (&device_id_custom_field) WiFiManagerParameter("device_id", "Device ID:", "test_device_001", 40);
            // wm.addParameter(&device_id_custom_field);


            // wm.setSaveParamsCallback(wifiManagerSaveParamCallback);
            //
            // success = wm.autoConnect(); // auto generated AP name from chipid
            // success = wm.autoConnect("AutoConnectAP"); // anonymous ap
            char ap_name[32];
            sprintf(ap_name, "%s%llX", WIFI_AP_NAME_PREFIX, ESP.getEfuseMac());
            success = wm.autoConnect(ap_name, WIFI_AP_PASSWORD); // password protected ap
            Serial.printf("[D] EVT_REQ_INIT_WIFI wm.autoConnect result: %d\n", success);
            // if (!success || (success && wmPortalStarted))
            if (!success)
                eventManager.queueEvent(EventManager::kEventUser0, EVT_INIT_WIFI_FAILURE);
            else
                {
                // Check how we got here
                Serial.println(wmPortalStarted ? "🔑 Connected via captive portal" : "📡 Connected using stored credentials");
                eventManager.queueEvent(EventManager::kEventUser0, EVT_INIT_WIFI_SUCCESS);
                }



            // if (!success) {
            //     Serial.println("Failed to connect or hit timeout");
            //     // ESP.restart();
            //     }
            // else {
            //     //if you get here you have connected to the WiFi    
            //     Serial.println("connected...yeey :)");
            //     }

            // eventManager.queueEvent(EventManager::kEventUser0, success ? EVT_INIT_WIFI_SUCCESS : EVT_INIT_WIFI_FAILURE);
            break;
            //
            //
        case EVT_INIT_WIFI_SUCCESS:
            //
            // TODO: handle connect success
            ws2812fx.setSpeed(2000);
            ws2812fx.setColor(0x00aa00);
            ws2812fx.setMode(FX_MODE_FADE);
            //
            eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_AUTHENTICATE);
            //
            break;
            //
            //
        case EVT_INIT_WIFI_FAILURE:
            Serial.println("[D] EVT_INIT_WIFI_FAILURE");
            // TODO: handle connect failure
            ws2812fx.setSpeed(1000);
            ws2812fx.setMode(FX_MODE_RUNNING_RED_BLUE);
            //
            //wm.setConfigPortalBlocking(false);
            //wm.startConfigPortal();
            //
            break;
            //
            //
        case EVT_REQ_AUTHENTICATE:
            //
            success = requests.authenticate();
            eventManager.queueEvent(EventManager::kEventUser0, success ? EVT_REQ_FETCH_UPDATE_MANIFEST : EVT_NETWORK_ERROR);
            //
            break;
            //
            //
        case EVT_REQ_FETCH_UPDATE_MANIFEST:
            //
            success = requests.fetchUpdateManifest();
            eventManager.queueEvent(EventManager::kEventUser0, success ? EVT_FETCH_UPDATE_MANIFEST_SUCCESS : EVT_NETWORK_ERROR);
            //
            break;
            //
            //
        case EVT_NETWORK_ERROR:
            //
            Serial.println("❌ NETWORK ERROR");
            //
            break;
            //
            //
        case EVT_FETCH_UPDATE_MANIFEST_SUCCESS:
            //
            // Priority 1: Check if there is an ESP32 OTA update (ESP32-S3 compatible)
            success = requests.checkUpdateFor("esp32");
            if (success) {
                eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_PERFORM_OTA);
            } else {
                // Priority 2: If no OTA update, check USB firmware
                success = requests.checkUSBFirmwareUpdate();
                if (success) {
                    eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_DOWNLOAD_USB_FIRMWARE);
                }
            }
            //
            break;
            //
            //
        case EVT_REQ_PERFORM_OTA:
            //
            success = requests.performOTA();
            // Note: if OTA succeeds, ESP32 will restart - no further events processed
            //
            break;
            //
            //
        case EVT_REQ_DOWNLOAD_USB_FIRMWARE:
            //
            Serial.println("📦 Starting USB firmware download...");
            ws2812fx.setSpeed(200);
            ws2812fx.setColor(0x0000ff); // Blue for download
            ws2812fx.setMode(FX_MODE_BLINK);
            //
            success = requests.downloadUSBFirmware();
            eventManager.queueEvent(EventManager::kEventUser0, success ? EVT_DOWNLOAD_USB_FIRMWARE_SUCCESS : EVT_DOWNLOAD_USB_FIRMWARE_FAILURE);
            //
            break;
            //
            //
        case EVT_DOWNLOAD_USB_FIRMWARE_SUCCESS:
            //
            Serial.println("✅ USB firmware download completed successfully!");
            Serial.println("🔍 POST-DOWNLOAD DEBUG: Checking USB mass storage state...");
            
            // Print detailed status after download
            storage.printUSBStatus();
            
            // Force aggressive USB refresh for Windows compatibility
            Serial.println("🔄 Performing Windows-specific USB refresh...");
            storage.forceUSBRefresh();
            
            // Print instructions for Windows
            Serial.println("📋 WINDOWS DEBUG INSTRUCTIONS:");
            Serial.println("   1. Open File Explorer (Windows + E)");
            Serial.println("   2. Look for 'ESP32 FAT16' drive");
            Serial.println("   3. If not visible, try 'This PC' view");
            Serial.println("   4. Check Device Manager for USB devices");
            Serial.println("   5. Look for files: FW_F4V11BIN and VERSIONTXT");
            
            // Set LED to indicate success
            ws2812fx.setSpeed(2000);
            ws2812fx.setColor(0x00aa00); // Green for success
            ws2812fx.setMode(FX_MODE_FADE);
            //
            break;
            //
            //
        case EVT_DOWNLOAD_USB_FIRMWARE_FAILURE:
            //
            Serial.println("❌ USB firmware download failed, will retry on next boot");
            ws2812fx.setSpeed(500);
            ws2812fx.setColor(0xaa0000); // Red for failure
            ws2812fx.setMode(FX_MODE_BLINK);
            //
            break;
            //
            //
        case EVT_PROTOCOL_REQ_GET_TIME:
            //
            Serial.println("🕒 Processing GET_TIME protocol request");
            protocolHandler.getRemainingTime();
            //
            break;
            //
            //
        case EVT_PROTOCOL_REQ_REGISTER_TREATMENT:
            //
            Serial.println("💊 Processing REGISTER_TREATMENT protocol request");  
            protocolHandler.sendConsumedTime();
            //
            break;
            //
            //
        case EVT_PROTOCOL_GET_TIME_SUCCESS:
            //
            Serial.println("✅ GET_TIME protocol completed successfully");
            //
            break;
            //
            //
        case EVT_PROTOCOL_GET_TIME_FAILURE:
            //
            Serial.println("❌ GET_TIME protocol failed");
            //
            break;
            //
            //
        case EVT_PROTOCOL_SEND_TIME_SUCCESS:
            //
            Serial.println("✅ SEND_TIME protocol completed successfully");
            //
            break;
            //
            //
        case EVT_PROTOCOL_SEND_TIME_FAILURE:
            //
            Serial.println("❌ SEND_TIME protocol failed");
            //
            break;
            //
            //
        }
    }


// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------


void setup()
    {
    Serial.begin(115200);
    delay(1000);
    Serial.println("=== ESP32-S3 BOOT DEBUG ===");
    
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
    
    commUart.begin(UART_BAUDRATE, UART_MODE, UART_RX_GPIO, UART_TX_GPIO);
    uartHandler.setPacketDelimiterChars(UART_PROTOCOL_SOL_CHAR, UART_PROTOCOL_EOL_CHAR);
    uartHandler.setPacketTerminationChar(UART_PROTOCOL_TERMINATION_CHAR);
    uartHandler.setTokenCharSeparators((char*)UART_PROTOCOL_SEPARATOR_CHARS);
    uartHandler.setMessageHandler(uartMessageHandler);
    uartHandler.begin(&commUart);
    Serial.println("6. UART handler initialized");
    
    protocolHandler.begin(&eventManager, &prefs, &uartHandler);
    Serial.println("7. Protocol handler initialized");
    
    // TEMPORARILY DISABLE UART TIMER - IT'S CAUSING REBOOT LOOPS
    // The timer interrupt is calling UART functions that try to take semaphores
    // which is not allowed in interrupt context
    /*
    msec_timer = timerBegin(0, 80, true); // Timer 0, prescaler 80 (1MHz), count up
    timerAttachInterrupt(msec_timer, &msecTimerCallback, false); // Attach interrupt (edge trigger)
    timerAlarmWrite(msec_timer, 10000, true); // 10ms interval, repeat
    timerAlarmEnable(msec_timer); // Enable the alarm
    */
    Serial.println("8. UART timer DISABLED to prevent reboot loop");
    
    prefs.begin("config", false);
    Serial.println("9. Preferences initialized");
    
    // Simple WiFi manager setup
    configureWiFiManager();
    Serial.println("10. WiFi Manager configured");
    
    eventManager.queueEvent(EventManager::kEventUser0, EVT_BOOT_COMPLETE);
    Serial.println("11. Boot complete event queued");
    Serial.println("=== SETUP COMPLETE ===");
    }


// ----------------------------------------------------------------------------


void loop()
    {
    /*
    uint32_t now = millis();
    if (now > next_uart_write_time)
        {
        next_uart_write_time = now + 1000;
        uartHandler.sendMessage("Hello world!");
        }
    */

    // Check for serial commands for debugging
    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();
        if (cmd == "usbstatus" || cmd == "usb") {
            Serial.println("🔍 Manual USB status check requested:");
            storage.printUSBStatus();
        } else if (cmd == "refresh" || cmd == "usbrefresh") {
            Serial.println("🔄 Manual USB refresh requested:");
            storage.forceUSBRefresh();
        } else if (cmd == "testwrite" || cmd == "test") {
            Serial.println("🧪 Testing file write to USB storage:");
            String testContent = "Test file " + String(millis());
            bool success = storage.addFileToUSB("TESTBIN", (uint8_t*)testContent.c_str(), testContent.length());
            Serial.printf("Test write result: %s\n", success ? "SUCCESS" : "FAILED");
        } else if (cmd == "forcedownload" || cmd == "force") {
            Serial.println("🔄 Forcing USB firmware download (ignoring version):");
            if (requests.downloadUSBFirmware()) {
                Serial.println("✅ Forced download completed");
            } else {
                Serial.println("❌ Forced download failed");
            }
        } else if (cmd == "windows" || cmd == "win") {
            Serial.println("🪟 WINDOWS TROUBLESHOOTING:");
            Serial.println("Current USB MSC status:");
            storage.printUSBStatus();
            Serial.println("");
            Serial.println("Windows-specific checks:");
            Serial.println("1. Device Manager → Universal Serial Bus controllers");
            Serial.println("2. Look for 'USB Mass Storage Device'");
            Serial.println("3. Disk Management (diskmgmt.msc) → Look for ESP32 disk");
            Serial.println("4. File Explorer → This PC → Look for 'ESP32 FAT16'");
            Serial.println("5. Try different USB port/cable");
            Serial.println("");
            Serial.println("Forcing Windows-compatible refresh...");
            storage.forceUSBRefresh();
        } else if (cmd == "help") {
            Serial.println("📋 Available commands:");
            Serial.println("  usbstatus, usb - Print USB MSC status");
            Serial.println("  refresh, usbrefresh - Force USB MSC refresh");
            Serial.println("  testwrite, test - Write test file to USB");
            Serial.println("  forcedownload, force - Force firmware download");
            Serial.println("  windows, win - Windows-specific troubleshooting");
            Serial.println("  help - Show this help");
        }
    }
    
    //
    // triggers ws2812 led update
    ws2812fx.service();
    //
    // triggers event manager update
    eventManager.processEvent();
    //
    // updates wifi manager
    wm.process();
    }


// ----------------------------------------------------------------------------
