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

// --- onboard WS2812 rgb led handling
WS2812FX ws2812fx = WS2812FX(1, ONBOARD_LED_PIN, NEO_GRB + NEO_KHZ800);

EventManager eventManager;
StorageHandler storage;
RequestsHandler requests;
UartHandler uartHandler;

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
    // TODO: handle incoming uart messages here
    //
    // this callback will be called once receiving a valid packet from uart
    // parameters:
    //      tokens: array of char* of the already splitted tokens
    //      tokenCount: number of available tokens
    //
    // === EXAMPLE CODE
    if (strcmp(tokens[0], "CONS") == 0)
        {
        // TODO: write a ProtocolHandler class to handle application-specific protocol handling
        // this class must have a pointer to EventManager, and its methods must push events on the event bus
        // protocolHandler.handleConsumeTime(tokens, tokenCount);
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
            // checks if there is an update for this device
            success = requests.checkUpdateFor("esp32");
            if (success)
                eventManager.queueEvent(EventManager::kEventUser0, EVT_REQ_PERFORM_OTA);
            //
            break;
            //
            //
        case EVT_REQ_PERFORM_OTA:
            //
            success = requests.performOTA();
            // eventManager.queueEvent(EventManager::kEventUser0, success ? EVT_FETCH_UPDATE_MANIFEST_SUCCESS : EVT_NETWORK_ERROR);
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
    eventManager.addListener(EventManager::kEventUser0, eventListener);
    //
    pinMode(RESET_CREDENTIALS_BUTTON_PIN, INPUT_PULLUP);
    //
    ws2812fx.init();
    ws2812fx.setBrightness(8);
    ws2812fx.setSpeed(1000);
    // ws2812fx.setColor(0x007BFF);
    ws2812fx.setColor(0x007B00);
    ws2812fx.setMode(FX_MODE_STATIC);
    ws2812fx.start();
    //
    //
    storage.attachEventManager(&eventManager);
    //
    delay(4000); // JUST FOR DEBUG - TO BE REMOVED IN PRODUCTION
    Serial.begin(115200);
    unsigned long start = millis();
    while (!Serial && (millis() - start) < 5000)
        delay(10);  // Wait up to 5 seconds for host to connect

    Serial.println("\nESP32-S3 USB MSC with Pre-formatted FAT16");
    //
    checkResetWiFiCredentialsButton();
    //
    commUart.begin(UART_BAUDRATE, UART_MODE, UART_RX_GPIO, UART_TX_GPIO);
    uartHandler.setPacketDelimiterChars(UART_PROTOCOL_SOL_CHAR, UART_PROTOCOL_EOL_CHAR);
    uartHandler.setPacketTerminationChar(UART_PROTOCOL_TERMINATION_CHAR);
    uartHandler.setTokenCharSeparators(UART_PROTOCOL_SEPARATOR_CHARS);
    uartHandler.setMessageHandler(uartMessageHandler);
    uartHandler.begin(&commUart);
    //
    // starts uart timer
    msec_timer = timerBegin(1000000); // Set timer frequency to 1Mhz
    timerAttachInterrupt(msec_timer, &msecTimerCallback); // Attach interrupt
    // sets alarm to run callback function every second (value in microseconds).
    // Repeat the alarm (third parameter) with unlimited count = 0 (fourth parameter).
    timerAlarm(msec_timer, 10000, true, 0);
    //
    //
    prefs.begin("config", false);
    configureWiFiManager();
    //
    // signals boot complete
    eventManager.queueEvent(EventManager::kEventUser0, EVT_BOOT_COMPLETE);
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
