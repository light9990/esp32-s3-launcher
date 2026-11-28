#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_partition.h>
#include "Config.h"
struct Settings {
 uint32_t schema=1;
 char apName[33]=AL_AP_NAME, apPassword[64]=AL_AP_PASSWORD, adminPassword[64]=AL_ADMIN_PASSWORD;
 char ssid[33]={0}, wifiPassword[65]={0};
 bool connectSaved=false;
 int8_t defaultSlot=-1;
 uint8_t red[3]={20,0,0}, purple[3]={20,0,20};
 uint16_t blinkMs=500;
};
struct SlotRecord {
 uint32_t schema=1, size=0;
 uint64_t installed=0;
 char name[65]={0}, note[129]={0};
};
extern Settings settings;
extern SlotRecord slots[2];
extern bool storageOK, layoutOK, uploadBusy;
extern String layoutError, csrf, logs;
extern WebServer server;
extern unsigned long rebootAt;
void logLine(const String &s);
String jsonQuote(const String &s);
bool saveSettings(const Settings &s);
bool saveSlot(int i,const SlotRecord &s);
uint32_t slotRevision(int i);
void startStore();
void startNetwork();
void handleNetwork();
bool connectNetwork(const String &ssid,const String &pass,String &error);
bool disconnectNetwork(bool forget,String &error);
String networkJson();
String scanJson();
bool startScan(String &error);
void startPanel();
void handlePanel();
void startFirmware();
const esp_partition_t *slotPartition(int i);
bool validSlot(int i);
bool launchSlot(int i,String &error);
bool removeSlot(int i,String &error);
void registerFirmwareRoutes();
void cancelAutostart();
void handleAutostart();
int autostartSeconds();
bool authorize(bool write=false);
void replyError(int code,const String &message);
void replyOK(const String &message);
String firmwareJson();

void registerCardRoutes();
void startCard();
bool mountCard(bool reconnect=false);
const char* cardMountError();
void cardTick();
bool cardBusy();
bool firmwareStart(int slot,size_t length,const String& name,const String& note,uint32_t stamp,String& error);
bool firmwareWrite(const uint8_t* data,size_t length,String& error);
bool firmwareFinish(String& error);
void firmwareAbort();
