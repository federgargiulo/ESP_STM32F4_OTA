#include <Arduino.h>
// #include "USB.h"
// #include "USBMSC.h"
// #include <LittleFS.h>
// #include <FastLED.h>
// #include <Adafruit_NeoPixel.h>
#include <WS2812FX.h>
#include "storage_handler.h"

#define ONBOARD_LED_PIN 48
#define TIMER_MS 5000

StorageHandler storage;
// USBMSC MSC;
// CRGB leds[1];
WS2812FX ws2812fx = WS2812FX(1, ONBOARD_LED_PIN, NEO_GRB + NEO_KHZ800);

unsigned long last_change = 0;
unsigned long now = 0;

// Adafruit_NeoPixel onboard_led(1, 48, NEO_GRB + NEO_KHZ800);



void setup() {
    delay(4000);
    Serial.begin(115200);
    unsigned long start = millis();
    while (!Serial && millis() - start < 5000) {
        delay(10);  // Wait up to 5 seconds for host to connect
        }

    ws2812fx.init();
    ws2812fx.setBrightness(8);
    ws2812fx.setSpeed(1000);
    ws2812fx.setColor(0x007BFF);
    ws2812fx.setMode(FX_MODE_BLINK);
    ws2812fx.start();
    // FastLED.addLeds<WS2812B, ONBOARD_LED_PIN, GRB>(leds, 1);
    // leds[0] = CRGB::Green;

    // onboard_led.begin();
    // onboard_led.setPixelColor(0, onboard_led.Color(0, 150, 0));

    Serial.println("\nESP32-S3 USB MSC with Pre-formatted FAT16");

    storage.begin();

    ws2812fx.setSpeed(100);
    }


void loop() {
    // FastLED.show();

    now = millis();

    ws2812fx.service();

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