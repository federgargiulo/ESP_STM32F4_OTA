#ifndef _STATUS_LED_HANDLER_H
#define _STATUS_LED_HANDLER_H

#include <WS2812FX.h>


class StatusLedHandler
    {
    public:
        void begin(WS2812FX* instance);
        //
        void setSpeed(uint8_t value) { this->ws2812fx_instance->setSpeed(value); }
        //
        void update() { this->ws2812fx_instance->service(); }
        //
    private:
        WS2812FX* ws2812fx_instance;
    };


#endif