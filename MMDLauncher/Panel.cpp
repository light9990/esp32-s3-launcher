#include "App.h"
#include "PanelPage.h"
#include <esp_timer.h>
#include <esp_system.h>
WebServer server(80);
String csrf;
extern void firmwareTick();
bool authorize(bool write) {
 if(!server.authenticate("admin",settings.adminPassword)){server.requestAuthentication(BASIC_AUTH,"MMD Launcher");return false;}
 server.sendHeader("Cache-Control","no-store");
 if(write && server.header("X-CSRF-Token")!=csrf) {replyError(403,"Session expired. Reload the page");return false;}
 return true;
}
void replyError(int code,const String &s) {server.send(code,"application/json; charset=utf-8","{\"ok\":false,\"message\":"+jsonQuote(s)+"}");}
void replyOK(const String &s) {server.send(200,"application/json; charset=utf-8","{\"ok\":true,\"message\":"+jsonQuote(s)+"}");}
static bool available() {
 if(uploadBusy||cardBusy()||rebootAt) {replyError(409,"An upload or restart is in progress");return false;}return true;
}
static int slotArg() {
 String s=server.arg("slot");if(s=="0")return 0;if(s=="1")return 1;return -1;
}
static String rgbJson(const uint8_t *c) {return "["+String(c[0])+","+String(c[1])+","+String(c[2])+"]";}
static String stateJson() {
 return String("{\"version\":\"")+AL_VERSION+"\",\"csrf\":"+jsonQuote(csrf)+",\"uptime\":"+String((unsigned long long)(esp_timer_get_time()/1000000))+",\"flash\":"+String(ESP.getFlashChipSize())+",\"psram\":"+String(ESP.getPsramSize())+",\"heap\":"+String(ESP.getFreeHeap())+",\"resetReason\":"+String((int)esp_reset_reason())+",\"layoutOK\":"+(layoutOK?"true":"false")+",\"layoutError\":"+jsonQuote(layoutError)+",\"storageOK\":"+(storageOK?"true":"false")+",\"uploadBusy\":"+(uploadBusy?"true":"false")+",\"autostart\":"+String(autostartSeconds())+",\"network\":"+networkJson()+",\"slots\":"+firmwareJson()+",\"settings\":{\"apName\":"+jsonQuote(settings.apName)+",\"defaultSlot\":"+String(settings.defaultSlot)+",\"red\":"+rgbJson(settings.red)+",\"purple\":"+rgbJson(settings.purple)+",\"blinkMs\":"+String(settings.blinkMs)+"}}";
}
static bool color(const String &s,uint8_t *out) {
 if(s.length()!=7||s[0]!='#')return false;
 for(int i=1;i<7;i++)if(!isxdigit((unsigned char)s[i]))return false;
 unsigned long n=strtoul(s.c_str()+1,nullptr,16);out[0]=n>>16;out[1]=n>>8;out[2]=n;return true;
}
void startPanel() {
 char token[33];for(int i=0;i<4;i++)snprintf(token+i*8,9,"%08lx",(unsigned long)esp_random());csrf=token;
 const char *headers[]={"X-CSRF-Token"};server.collectHeaders(headers,1);
 server.on("/",HTTP_GET,[](){if(!authorize())return;cancelAutostart();server.sendHeader("X-Frame-Options","DENY");server.sendHeader("X-Content-Type-Options","nosniff");server.send_P(200,"text/html; charset=utf-8",PANEL_HTML);});
 server.on("/api/state",HTTP_GET,[](){if(authorize()){cancelAutostart();server.send(200,"application/json; charset=utf-8",stateJson());}});
 server.on("/api/logs",HTTP_GET,[](){if(authorize())server.send(200,"text/plain; charset=utf-8",logs);});
 server.on("/api/cancel",HTTP_POST,[](){if(!authorize(true))return;cancelAutostart();replyOK("Automatic launch cancelled");});
 server.on("/api/scan",HTTP_GET,[](){if(authorize())server.send(200,"application/json; charset=utf-8",scanJson());});
 server.on("/api/scan",HTTP_POST,[](){if(!authorize(true)||!available())return;String e;if(!startScan(e))replyError(409,e);else replyOK("Scanning");});
 server.on("/api/connect",HTTP_POST,[](){if(!authorize(true)||!available())return;cancelAutostart();String e;if(!connectNetwork(server.arg("ssid"),server.arg("password"),e))replyError(400,e);else replyOK("Connecting; only successful credentials will be saved");});
 server.on("/api/disconnect",HTTP_POST,[](){if(!authorize(true)||!available())return;String e;if(!disconnectNetwork(server.arg("forget")=="1",e))replyError(400,e);else replyOK("Disconnected. Access point remains available");});
 server.on("/api/run",HTTP_POST,[](){if(!authorize(true)||!available())return;String e;if(!launchSlot(slotArg(),e))replyError(400,e);else replyOK("Starting application. Launcher will be offline. Press RST to return.");});
 server.on("/api/delete",HTTP_POST,[](){if(!authorize(true)||!available())return;String e;if(!removeSlot(slotArg(),e))replyError(400,e);else replyOK("Slot removed");});
 server.on("/api/rename",HTTP_POST,[](){
  if(!authorize(true)||!available())return;int i=slotArg();
  if(i<0||!validSlot(i)||server.arg("name").length()>64||server.arg("note").length()>128){replyError(400,"Invalid slot or text length");return;}
  SlotRecord r=slots[i];strlcpy(r.name,server.arg("name").c_str(),sizeof(r.name));strlcpy(r.note,server.arg("note").c_str(),sizeof(r.note));
  if(!saveSlot(i,r))replyError(500,"Save failed");else replyOK("Saved");
 });
 server.on("/api/default",HTTP_POST,[](){
  if(!authorize(true)||!available())return;int i=slotArg();
  if(server.arg("slot")!="-1"&&!validSlot(i)){replyError(400,"Invalid default slot");return;}
  Settings s=settings;s.defaultSlot=i;
  if(!saveSettings(s))replyError(500,"Save failed");else {cancelAutostart();replyOK("Default saved; starts after power-on or hardware reset unless cancelled");}
 });
 server.on("/api/led",HTTP_POST,[](){
  if(!authorize(true)||!available())return;
  Settings s=settings;String ms=server.arg("blink");bool numeric=ms.length()>0&&ms.length()<=4;for(size_t i=0;i<ms.length();i++)numeric&=isDigit(ms[i]);
  int blink=ms.toInt();
  if(!numeric||blink<100||blink>3000||!color(server.arg("red"),s.red)||!color(server.arg("purple"),s.purple)){replyError(400,"Invalid colors or blink interval (100..3000 ms)");return;}
  s.blinkMs=blink;if(!saveSettings(s))replyError(500,"Save failed");else replyOK("LED settings saved");
 });
 server.on("/api/settings",HTTP_POST,[](){
  if(!authorize(true)||!available())return;
  Settings s=settings;String name=server.arg("apName"),ap=server.arg("apPassword"),admin=server.arg("adminPassword");
  if(name.length()<1||name.length()>32||(!ap.isEmpty()&&(ap.length()<8||ap.length()>63))||(!admin.isEmpty()&&(admin.length()<8||admin.length()>63))){replyError(400,"SSID: 1..32 bytes; passwords: 8..63 characters");return;}
  strlcpy(s.apName,name.c_str(),sizeof(s.apName));if(ap.length())strlcpy(s.apPassword,ap.c_str(),sizeof(s.apPassword));if(admin.length())strlcpy(s.adminPassword,admin.c_str(),sizeof(s.adminPassword));
  cancelAutostart();if(!saveSettings(s)){replyError(500,"Save failed");return;}
  replyOK("Saved. Restarting; reconnect using new settings.");rebootAt=millis()+1500;
 });
 server.on("/api/reboot",HTTP_POST,[](){if(!authorize(true)||!available())return;cancelAutostart();replyOK("Restarting launcher");rebootAt=millis()+1000;});
 registerFirmwareRoutes();
 registerCardRoutes();
 server.onNotFound([](){if(authorize())replyError(404,"Unknown endpoint");});
 server.begin();logLine("Web panel ready at http://192.168.4.1 (AP)");
}
void handlePanel(){cardTick();server.handleClient();firmwareTick();}
