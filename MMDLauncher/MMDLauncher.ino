#include "App.h"
#include "UsbPanel.h"
#include <esp_timer.h>
#include <esp_system.h>
unsigned long rebootAt=0;
String logs;
void logLine(const String &s) {
 String line=String((uint32_t)(esp_timer_get_time()/1000000))+"s | "+s;
 Serial.println(line); logs+=line+"\n";
 if(logs.length()>8000) logs.remove(0,logs.length()-8000);
}
void setup() {
 Serial.begin(115200);
 Serial.setDebugOutput(true);
 pinMode(AL_BUTTON_PIN,INPUT_PULLUP);
 delay(150);
 logLine("MMD Launcher " AL_VERSION);
 logLine("ESP reset reason = " + String(static_cast<int>(esp_reset_reason())));
 WiFi.persistent(false);
 WiFi.mode(WIFI_OFF);
 startCard(); startStore(); startFirmware(); startUsbPanel();
}
void loop() {
 handleUsbPanel(); handleAutostart();
 if(rebootAt && (int32_t)(millis()-rebootAt)>=0) ESP.restart();
 delay(2);
}
