#include "App.h"
#include <nvs_flash.h>
#include <esp_random.h>
Settings settings;
SlotRecord slots[2];
static uint32_t revisions[2];
uint32_t slotRevision(int i) { return i>=0 && i<2 ? revisions[i] : 0; }
bool storageOK=false;
static Preferences prefs;
String jsonQuote(const String &s) {
 String o="\""; const char *h="0123456789abcdef";
 for(size_t i=0;i<s.length();i++) {
  uint8_t c=s[i];
  if(c=='"'||c=='\\') {o+='\\';o+=(char)c;}
  else if(c<32) {o+="\\u00";o+=h[c>>4];o+=h[c&15];}
  else o+=(char)c;
 }
 return o+'"';
}
void startStore() {
 revisions[0]=esp_random(); revisions[1]=esp_random();
 esp_err_t e=nvs_flash_init_partition("launchcfg");
 if(e!=ESP_OK) {logLine(String("Settings storage error: ")+esp_err_to_name(e));return;}
 storageOK=prefs.begin("launcher",false,"launchcfg");
 if(!storageOK) {logLine("Cannot open settings. No settings erased.");return;}
 if(prefs.getBytesLength("settings")==sizeof(Settings)) {
  Settings s; prefs.getBytes("settings",&s,sizeof(s));
  if(s.schema==1 && s.apName[32]==0 && s.apPassword[63]==0 && s.adminPassword[63]==0 && s.ssid[32]==0 && s.wifiPassword[64]==0 && s.defaultSlot>=-1 && s.defaultSlot<2 && strlen(s.apPassword)>=8 && strlen(s.adminPassword)>=8 && s.blinkMs>=100 && s.blinkMs<=3000) settings=s;
  else logLine("Settings invalid; using defaults without erasing storage.");
 }
 for(int i=0;i<2;i++) {
  String key="slot"+String(i);
  if(prefs.getBytesLength(key.c_str())==sizeof(SlotRecord)) {
   SlotRecord r; prefs.getBytes(key.c_str(),&r,sizeof(r));
   if(r.schema==1 && r.size<=AL_SLOT_SIZE && r.name[64]==0 && r.note[128]==0) slots[i]=r;
  }
 }
 logLine("Settings loaded from dedicated NVS partition.");
}
bool saveSettings(const Settings &s) {
 if(!storageOK||prefs.putBytes("settings",&s,sizeof(s))!=sizeof(s)) {logLine("Settings write failed");return false;}
 Settings check; if(prefs.getBytes("settings",&check,sizeof(check))!=sizeof(check)||memcmp(&s,&check,sizeof(s)))return false;
 settings=s; return true;
}
bool saveSlot(int i,const SlotRecord &s) {
 if(i<0||i>1||!storageOK)return false;
 String key="slot"+String(i);
 if(prefs.putBytes(key.c_str(),&s,sizeof(s))!=sizeof(s))return false;
 slots[i]=s;++revisions[i];return true;
}
