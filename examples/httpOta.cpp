#include <Arduino.h>
#include <HttpOta.h>

HttpOta HttpOta;

void setup(){
    HttpOtaConfig config("http://example.com/ota", 80);
    HttpOta.begin(config);
}

void loop(){
    HttpOta.loop();
}