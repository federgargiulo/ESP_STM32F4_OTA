#include "status_led_handler.h"


void StatusLedHandler::begin(WS2812FX* instance)
    {
    this->ws2812fx_instance = instance;
    //
    this->ws2812fx_instance->init();
    this->ws2812fx_instance->setBrightness(8);
    this->ws2812fx_instance->setSpeed(1000);
    this->ws2812fx_instance->setColor(0x007BFF);
    this->ws2812fx_instance->setMode(FX_MODE_BLINK);
    this->ws2812fx_instance->start();

    }