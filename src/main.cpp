#include <Arduino.h>
#include <WS2812FX.h>
#include <EventManager.h>
#include "custom_event_codes.h"
#include "storage_handler.h"
#include "status_led_handler.h"

// --- onboard WS2812 rgb led handling
#define LED_PIN 48
WS2812FX ws2812fx = WS2812FX(1, LED_PIN, NEO_GRB + NEO_KHZ800);
StatusLedHandler statusLed;

EventManager eventManager;

StorageHandler storage;

// unsigned long last_change = 0;
// unsigned long now = 0;


void eventListener(int eventCode, int eventParam)
    {
    Serial.printf("[eventListener] eventCode: %d, eventParam: %d\n", eventCode, eventParam);
    }


void setup() {
    delay(4000);
    Serial.begin(115200);
    unsigned long start = millis();
    while (!Serial && (millis() - start) < 5000)
        delay(10);  // Wait up to 5 seconds for host to connect

    eventManager.addListener(EventManager::kEventUser0, eventListener);

    Serial.println("\nESP32-S3 USB MSC with Pre-formatted FAT16");

    statusLed.begin(&ws2812fx);

    // initializes usb msc storage
    storage.attachEventManager(&eventManager);
    storage.begin();

    // ws2812fx.setSpeed(100);
    statusLed.setSpeed(100);
    }


void loop() {
    // now = millis();

    // ws2812fx.service();
    eventManager.processEvent();
    //
    statusLed.update();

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