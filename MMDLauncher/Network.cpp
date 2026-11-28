#include "App.h"
static String pendingSsid,pendingPass,netState="idle",netError;
static bool pending=false,savePending=false,wasConnected=false;
static unsigned long connectAt=0,retryAt=0;
static volatile uint8_t disconnectReason=0;
static String networks="[]";
static bool scanning=false;
static void beginConnection(const String &s,const String &p,bool save) {
 pendingSsid=s;pendingPass=p;pending=true;savePending=save;connectAt=millis();
 netState="connecting";netError="";disconnectReason=0;
 WiFi.disconnect(false,false);WiFi.begin(s.c_str(),p.c_str());
 logLine("Connecting to "+s);
}
void startNetwork() {
 WiFi.persistent(false);WiFi.mode(WIFI_AP_STA);WiFi.setAutoReconnect(false);
 WiFi.setHostname("MMD-launcher");
 WiFi.onEvent([](WiFiEvent_t,WiFiEventInfo_t info){disconnectReason=info.wifi_sta_disconnected.reason;},ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
 WiFi.softAPConfig(IPAddress(192,168,4,1),IPAddress(192,168,4,1),IPAddress(255,255,255,0));
 if(!WiFi.softAP(settings.apName,settings.apPassword)) logLine("ERROR: access point could not start");
 else logLine("AP ready: "+String(settings.apName)+" / "+WiFi.softAPIP().toString());
 if(settings.connectSaved && settings.ssid[0]) beginConnection(settings.ssid,settings.wifiPassword,false);
}
bool connectNetwork(const String &s,const String &p,String &error) {
 if(s.length()<1||s.length()>32||p.length()>64) {error="Invalid SSID/password length";return false;}
 if(scanning||pending||uploadBusy) {error="Wait for current operation";return false;}
 if(!storageOK) {error="Settings storage unavailable";return false;}
 beginConnection(s,p,true);return true;
}
bool disconnectNetwork(bool forget,String &error) {
 if(uploadBusy) {error="Upload is active";return false;}
 Settings s=settings;s.connectSaved=false;
 if(forget) {memset(s.ssid,0,sizeof(s.ssid));memset(s.wifiPassword,0,sizeof(s.wifiPassword));}
 if(!saveSettings(s)) {error="Could not save settings";return false;}
 pending=false;pendingPass="";pendingSsid="";savePending=false;
 WiFi.disconnect(false,false);netState="disconnected";netError="";logLine(forget?"Saved WiFi forgotten":"WiFi disconnected");return true;
}
bool startScan(String &error) {
 if(uploadBusy||pending) {error="Wait for upload/connection to finish";return false;}
 if(scanning)return true;
 WiFi.scanDelete();int r=WiFi.scanNetworks(true,true);
 if(r==WIFI_SCAN_FAILED) {error="Could not start scan";return false;}
 scanning=true;return true;
}
String scanJson() {return String("{\"scanning\":")+(scanning?"true":"false")+",\"networks\":"+networks+"}";}
void handleNetwork() {
 bool connected=WiFi.status()==WL_CONNECTED;
 if(pending) {
  if(connected && WiFi.SSID()==pendingSsid) {
   netState="connected";
   if(savePending) {
    Settings s=settings;strlcpy(s.ssid,pendingSsid.c_str(),sizeof(s.ssid));strlcpy(s.wifiPassword,pendingPass.c_str(),sizeof(s.wifiPassword));s.connectSaved=true;
    if(!saveSettings(s)) {netError="Connected but settings could not be saved";logLine(netError);}
   }
   pending=false;pendingPass="";savePending=false;
   logLine("WiFi connected / "+WiFi.localIP().toString());
  } else if(millis()-connectAt>25000) {
   pending=false;pendingPass="";savePending=false;WiFi.disconnect(false,false);
   netState="failed";netError="Connection timed out. WiFi reason="+String(disconnectReason);logLine(netError);retryAt=millis();
  }
 }
 if(wasConnected&&!connected&&!pending) {netState="disconnected";retryAt=millis();logLine("WiFi disconnected; reason="+String(disconnectReason));}
 if(!connected&&!pending&&!scanning&&!uploadBusy&&settings.connectSaved&&settings.ssid[0]&&millis()-retryAt>30000) {
  retryAt=millis();beginConnection(settings.ssid,settings.wifiPassword,false);
 }
 wasConnected=connected;
 if(scanning) {
  int n=WiFi.scanComplete();
  if(n>=0) {
   networks="[";
   for(int i=0;i<n && i<40;i++) {if(i)networks+=',';networks+="{\"ssid\":"+jsonQuote(WiFi.SSID(i))+",\"rssi\":"+String(WiFi.RSSI(i))+",\"channel\":"+String(WiFi.channel(i))+",\"secure\":"+(WiFi.encryptionType(i)==WIFI_AUTH_OPEN?String("false"):String("true"))+"}";}
   networks+=']';WiFi.scanDelete();scanning=false;
  } else if(n==WIFI_SCAN_FAILED) {scanning=false;netError="Scan failed";}
 }
 bool blink=!connected && WiFi.softAPgetStationNum()>0;
 const uint8_t *rgb=connected?settings.purple:settings.red;
 bool lit=!blink || ((millis()/settings.blinkMs)%2==0);
 static uint32_t last=0xffffffffu;
 uint32_t color=lit?((uint32_t)rgb[0]<<16)|((uint32_t)rgb[1]<<8)|rgb[2]:0;
 if(color!=last) {rgbLedWrite(AL_RGB_PIN,(color>>16)&255,(color>>8)&255,color&255);last=color;}
}
String networkJson() {
 bool ok=WiFi.status()==WL_CONNECTED;
 return String("{\"state\":")+jsonQuote(ok?"connected":netState)+",\"error\":"+jsonQuote(netError)+",\"ssid\":"+jsonQuote(ok?WiFi.SSID():pending?pendingSsid:String(settings.ssid))+",\"ip\":"+jsonQuote(ok?WiFi.localIP().toString():"")+",\"apIp\":"+jsonQuote(WiFi.softAPIP().toString())+",\"rssi\":"+String(ok?WiFi.RSSI():0)+",\"clients\":"+String(WiFi.softAPgetStationNum())+",\"saved\":"+(settings.ssid[0]?"true":"false")+"}";
}
