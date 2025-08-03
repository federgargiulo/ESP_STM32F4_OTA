#include <Arduino.h>
#include <WS2812FX.h>
#include <EventManager.h>
#include "custom_event_codes.h"
#include "storage_handler.h"
#include "network_handler.h"
#include <Preferences.h>

// --- onboard WS2812 rgb led handling
#define LED_PIN 48
WS2812FX ws2812fx = WS2812FX(1, LED_PIN, NEO_GRB + NEO_KHZ800);

EventManager eventManager;
StorageHandler storage;
NetworkHandler network;

Preferences preferences;



void eventListener(int eventClass, int eventCode)
    {
    // Serial.printf("[eventListener] eventClass: %d, eventCode: %d\n", eventClass, eventCode);
    bool success;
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
            // tries to connect to wifi
            network.begin(&preferences, &eventManager);
            network.tryConnectWifi();
            // eventManager.queueEvent(EventManager::kEventUser0, success ? EVT_INIT_WIFI_SUCCESS : EVT_INIT_WIFI_FAILURE);
            break;
            //
            //
        case EVT_INIT_WIFI_SUCCESS:
            // TODO: handle connect success
            break;
            //
            //
        case EVT_INIT_WIFI_FAILURE:
            // TODO: handle connect failure
            ws2812fx.setSpeed(1000);
            // ws2812fx.setColor(0x00aa00);
            ws2812fx.setMode(FX_MODE_RUNNING_RED_BLUE);

            break;
        }
    }


void setup() {
    eventManager.addListener(EventManager::kEventUser0, eventListener);
    //
    //statusLed.begin(&ws2812fx);
    ws2812fx.init();
    ws2812fx.setBrightness(8);
    ws2812fx.setSpeed(1000);
    // ws2812fx.setColor(0x007BFF);
    ws2812fx.setColor(0x007B00);
    ws2812fx.setMode(FX_MODE_STATIC);
    ws2812fx.start();
    //
    storage.attachEventManager(&eventManager);
    //
    delay(4000);
    Serial.begin(115200);
    unsigned long start = millis();
    while (!Serial && (millis() - start) < 5000)
        delay(10);  // Wait up to 5 seconds for host to connect

    Serial.println("\nESP32-S3 USB MSC with Pre-formatted FAT16");
    //
    // signals boot complete
    eventManager.queueEvent(EventManager::kEventUser0, EVT_BOOT_COMPLETE);
    }


void loop() {
    // now = millis();

    ws2812fx.service();
    eventManager.processEvent();
    //
    // statusLed.update();

    // if (now - last_change > TIMER_MS) {
    //     ws2812fx.setMode((ws2812fx.getMode() + 1) % ws2812fx.getModeCount());
    //     last_change = now;
    //     }

    // static uint32_t last_print_time = 0;
    // if (millis() - last_print_time > 60000) {
    //     size_t freeKB = (LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024;
    //     Serial.printf("Running... LittleFS Free: %d KB\n", freeKB);
    //     last_print_time = millis();
    //     }
    // delay(100);
    }