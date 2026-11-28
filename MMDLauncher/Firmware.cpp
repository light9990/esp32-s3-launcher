#include "App.h"
#include "BootProtocol.h"
#include <algorithm>
#include <esp_ota_ops.h>
#include <esp_image_format.h>
#include <esp_flash.h>
#include <esp_system.h>
#include <esp_timer.h>
bool layoutOK=false,uploadBusy=false;
String layoutError;
static bool valid[2]={false,false};
static bool autoArmed=false;
static unsigned long autoAt=0;
static bool verifiedImage(int i, size_t expected) {
 const esp_partition_t *p=slotPartition(i); if(!p || expected<32 || expected>p->size)return false;
 esp_image_metadata_t m={};esp_partition_pos_t pos={p->address,p->size};
 return esp_image_verify(ESP_IMAGE_VERIFY_SILENT,&pos,&m)==ESP_OK && m.image_len==expected;
}
const esp_partition_t *slotPartition(int i) {
 if(i<0||i>1)return nullptr;
 return esp_partition_find_first(ESP_PARTITION_TYPE_APP,(esp_partition_subtype_t)(ESP_PARTITION_SUBTYPE_APP_OTA_0+i),i==0?"app0":"app1");
}
bool validSlot(int i) {return i>=0&&i<2&&valid[i];}
static bool bootMarkerFound() {
 uint8_t buf[512 + AL_LEGACY_MARKER_LEN - 1];
 for (uint32_t offset = 0; offset < 0x8000; offset += 512) {
  const size_t count = std::min<size_t>(sizeof(buf), 0x8000 - offset);
  if (esp_flash_read(esp_flash_default_chip, buf, offset, count) != ESP_OK) return false;
  if (al_has_boot_marker(buf, count)) return true;
 }
 return false;
}
void startFirmware() {
 uint32_t physical=0;esp_flash_get_physical_size(esp_flash_default_chip,&physical);
 const esp_partition_t *r=esp_ota_get_running_partition();
 const esp_partition_t *c=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,(esp_partition_subtype_t)0x40,"bootctl");
 const esp_partition_t *n=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_NVS,"launchcfg");
 const auto a=slotPartition(0),b=slotPartition(1);
 if(physical!=0x1000000)layoutError="Requires actual 16 MiB flash; detected "+String(physical);
 else if(!r||r->subtype!=ESP_PARTITION_SUBTYPE_APP_FACTORY||r->address!=0x10000||r->size!=0x200000||!a||a->address!=0x210000||a->size!=AL_SLOT_SIZE||!b||b->address!=0x710000||b->size!=AL_SLOT_SIZE||!c||c->address!=AL_BOOTCTL_ADDR||c->size!=4096||!n||n->address!=0xfd0000||n->size!=0x10000)layoutError="Partition layout differs. Reinstall by USB using included partitions.csv";
 else if(!bootMarkerFound())layoutError="Custom bootloader missing. Keep bootloader.bin beside the sketch and upload by USB";
 else layoutOK=true;
 if(!layoutOK)logLine("INSTALL ERROR: "+layoutError);
 else {
  for(int i=0;i<2;i++)valid[i]=verifiedImage(i,slots[i].size);
  logLine("16 MiB layout and custom bootloader marker verified");
 }
 if(layoutOK && settings.defaultSlot>=0 && validSlot(settings.defaultSlot) && esp_reset_reason()==ESP_RST_POWERON) {autoArmed=true;autoAt=millis()+15000;logLine("Default app will run in 15 seconds; open panel or press BOOT to cancel");}
}
void cancelAutostart() {if(autoArmed)logLine("Automatic launch cancelled");autoArmed=false;}
int autostartSeconds() {return autoArmed?max(0,(int)((int32_t)(autoAt-millis())+999)/1000):-1;}
void handleAutostart() {
 if(digitalRead(AL_BUTTON_PIN)==LOW)cancelAutostart();
 if(autoArmed && (int32_t)(millis()-autoAt)>=0) {
  autoArmed=false;String error;
  if(!launchSlot(settings.defaultSlot,error))logLine(error);
 }
}
bool launchSlot(int i,String &error) {
 if(!layoutOK||uploadBusy||rebootAt) {error="Launcher is busy or layout is invalid";return false;}
 if(!validSlot(i)||!verifiedImage(i,slots[i].size)) {error="No valid firmware in this slot";return false;}
 const esp_partition_t *p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,(esp_partition_subtype_t)0x40,"bootctl");
 ALBootRequest r={AL_BOOT_MAGIC,(uint32_t)i,~(uint32_t)i,0};r.crc=al_crc32(&r,12);
 esp_err_t e=esp_partition_erase_range(p,0,4096);
 if(e==ESP_OK)e=esp_partition_write(p,0,&r,sizeof(r));
 ALBootRequest check={};
 if(e==ESP_OK)e=esp_partition_read(p,0,&check,sizeof(check));
 if(e!=ESP_OK||memcmp(&r,&check,sizeof(r))) {error="Cannot save boot request";return false;}
 cancelAutostart();rebootAt=millis()+1000;logLine("Launching slot "+String(i+1)+"; press RST to return");return true;
}
bool removeSlot(int i,String &error) {
 if(!layoutOK||uploadBusy||rebootAt||i<0||i>1) {error="Operation unavailable";return false;}
 SlotRecord empty;
 if(!saveSlot(i,empty)) {error="Cannot save slot state";return false;}
 valid[i]=false;
 esp_err_t e=esp_partition_erase_range(slotPartition(i),0,4096);
 if(settings.defaultSlot==i) {Settings s=settings;s.defaultSlot=-1;if(!saveSettings(s))logLine("Could not clear default app; slot remains invalid");}
 cancelAutostart();
 if(e!=ESP_OK) {error=String("Slot disabled, but erase failed: ")+esp_err_to_name(e);return false;}
 logLine("Removed slot "+String(i+1));return true;
}
String firmwareJson() {
 String s="[";
 for(int i=0;i<2;i++) {
  if(i)s+=',';
  esp_app_desc_t d={};if(validSlot(i))esp_ota_get_partition_description(slotPartition(i),&d);
  s+="{\"id\":"+String(i)+",\"revision\":"+String(slotRevision(i))+",\"valid\":"+(validSlot(i)?String("true"):String("false"))+",\"capacity\":"+String(AL_SLOT_SIZE)+",\"size\":"+String(slots[i].size)+",\"name\":"+jsonQuote(slots[i].name)+",\"note\":"+jsonQuote(slots[i].note)+",\"version\":"+jsonQuote(d.version)+",\"project\":"+jsonQuote(d.project_name)+",\"installed\":"+String((unsigned long long)slots[i].installed)+"}";
 }
 return s+"]";
}
struct ImageWriter {
 int slot=-1;
 size_t expected=0, received=0, used=0;
 uint8_t header[sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)+sizeof(esp_app_desc_t)]={};
 esp_ota_handle_t handle=0;
 bool open=false;
 SlotRecord record;
};
static ImageWriter image;
static bool httpOwned=false, httpComplete=false;
static unsigned httpFiles=0;
static unsigned long httpActivity=0;
static String httpError;

bool firmwareStart(int slot,size_t length,const String& name,const String& note,uint32_t stamp,String& error) {
 if(uploadBusy || rebootAt || !layoutOK || !storageOK) {error="جایگاه آمادهٔ نصب نیست.";return false;}
 if(slot<0 || slot>1 || length<sizeof(image.header) || length>AL_SLOT_SIZE) {error="اندازه یا جایگاه فایل معتبر نیست. سقف هر جایگاه ۵ MiB است.";return false;}
 if(name.length()>64 || note.length()>128) {error="نام یا یادداشت طولانی است.";return false;}
 image=ImageWriter();
 image.slot=slot; image.expected=length; image.record.size=length;
 strlcpy(image.record.name,name.length()?name.c_str():"Firmware",sizeof(image.record.name));
 strlcpy(image.record.note,note.c_str(),sizeof(image.record.note));
 image.record.installed=stamp;
 cancelAutostart();uploadBusy=true;return true;
}
void firmwareAbort() {
 if(image.open) esp_ota_abort(image.handle);
 image.open=false; uploadBusy=false;
}
static bool failImage(String& error,const String& message) {
 error=message; firmwareAbort(); logLine("Installation: "+message); return false;
}
bool firmwareWrite(const uint8_t* data,size_t length,String& error) {
 if(!uploadBusy || length>image.expected-image.received) return failImage(error,"اندازهٔ فایل با مقدار اعلام‌شده فرق دارد.");
 image.received+=length;
 if(image.used<sizeof(image.header)) {
  size_t n=std::min(length,sizeof(image.header)-image.used);
  memcpy(image.header+image.used,data,n); image.used+=n; data+=n; length-=n;
  if(image.used<sizeof(image.header)) return true;
  esp_image_header_t h; memcpy(&h,image.header,sizeof(h));
  esp_app_desc_t d; memcpy(&d,image.header+sizeof(h)+sizeof(esp_image_segment_header_t),sizeof(d));
  if(h.magic!=ESP_IMAGE_HEADER_MAGIC || h.chip_id!=ESP_CHIP_ID_ESP32S3 || !h.segment_count || h.segment_count>16 || d.magic_word!=ESP_APP_DESC_MAGIC_WORD)
   return failImage(error,"فایل باید application BIN مخصوص ESP32-S3 باشد.");
  SlotRecord empty;
  if(!saveSlot(image.slot,empty)) return failImage(error,"ثبت وضعیت جایگاه ممکن نشد.");
  valid[image.slot]=false;
  esp_err_t e=esp_ota_begin(slotPartition(image.slot),image.expected,&image.handle);
  if(e!=ESP_OK) return failImage(error,String("OTA begin: ")+esp_err_to_name(e));
  image.open=true;
  e=esp_ota_write(image.handle,image.header,sizeof(image.header));
  if(e!=ESP_OK) return failImage(error,String("OTA header: ")+esp_err_to_name(e));
 }
 if(length) {
  esp_err_t e=esp_ota_write(image.handle,data,length);
  if(e!=ESP_OK) return failImage(error,String("OTA write: ")+esp_err_to_name(e));
 }
 return true;
}
bool firmwareFinish(String& error) {
 if(!image.open || image.received!=image.expected) return failImage(error,"انتقال فایل کامل نشد.");
 esp_err_t e=esp_ota_end(image.handle);image.open=false;
 if(e!=ESP_OK) return failImage(error,String("Image verification: ")+esp_err_to_name(e));
 if(!verifiedImage(image.slot,image.expected)) return failImage(error,"بررسی دوبارهٔ تصویر در فلش ناموفق بود.");
 if(!saveSlot(image.slot,image.record)) return failImage(error,"ثبت مشخصات برنامه ناموفق بود.");
 valid[image.slot]=true;uploadBusy=false;
 logLine("Installed and verified slot "+String(image.slot+1)+" / "+String(image.received)+" bytes");
 return true;
}
static bool numberArg(const char *name,uint32_t &v) {
 String s=server.arg(name);if(s.isEmpty()||s.length()>10)return false;
 uint64_t n=0;for(size_t i=0;i<s.length();i++){if(s[i]<'0'||s[i]>'9')return false;n=n*10+s[i]-'0';if(n>UINT32_MAX)return false;}v=n;return true;
}
static void resetHttpUpload() {
 if(httpOwned) firmwareAbort();
 httpOwned=false; httpComplete=false; httpFiles=0; httpError="";
}
static void uploadChunk() {
 auto& u=server.upload(); httpActivity=millis();
 switch(u.status) {
 case UPLOAD_FILE_START: {
  if(++httpFiles!=1) {httpError="یک فایل در هر درخواست مجاز است.";break;}
  if(!server.authenticate("admin",settings.adminPassword)||server.header("X-CSRF-Token")!=csrf) {httpError="Authentication required";break;}
  if(cardBusy()) {httpError="کارت در حال انجام عملیات است.";break;}
  uint32_t slot,size,stamp=0;numberArg("time",stamp);
  if(!numberArg("slot",slot)||slot>1||!numberArg("size",size)) {httpError="Invalid slot or length";break;}
  httpOwned=firmwareStart(slot,size,server.arg("name"),server.arg("note"),stamp,httpError);
  break;
 }
 case UPLOAD_FILE_WRITE:
  if(httpOwned && httpError.isEmpty() && !firmwareWrite(u.buf,u.currentSize,httpError)) httpOwned=false;
  break;
 case UPLOAD_FILE_END:
  // Commit in the completion handler, after the entire multipart message was accepted.
  if(httpOwned && httpError.isEmpty()) {
   httpComplete=u.totalSize==image.expected && image.received==image.expected;
   if(!httpComplete) httpError="انتقال ناقص بود.";
  }
  break;
 case UPLOAD_FILE_ABORTED: resetHttpUpload(); break;
 }
}
void registerFirmwareRoutes() {
 server.on("/api/upload",HTTP_POST,[](){
  if(!authorize(true)){resetHttpUpload();return;}
  if(httpError.isEmpty() && httpComplete && httpOwned && firmwareFinish(httpError)) {
   httpOwned=false;replyOK("Installed and verified. Press Run to start.");
  } else replyError(400,httpError.length()?httpError:String("No complete firmware received"));
  resetHttpUpload();
 },uploadChunk);
 server.on("/api/backup",HTTP_GET,[](){
  if(!authorize())return;
  uint32_t i=0;
  if(!numberArg("slot",i)||i>1||!validSlot(i)||uploadBusy||rebootAt){replyError(409,"No available firmware to back up");return;}
  cancelAutostart();
  const auto p=slotPartition(i);
  server.sendHeader("Content-Disposition","attachment; filename=\"slot"+String(i+1)+"-application.bin\"");
  server.setContentLength(slots[i].size);server.send(200,"application/octet-stream","");
  uint8_t buf[2048];auto client=server.client();size_t done=0;
  while(done<slots[i].size && client.connected()) {
   size_t n=min(sizeof(buf),(size_t)slots[i].size-done);
   if(esp_partition_read(p,done,buf,n)!=ESP_OK){logLine("Backup read failed");break;}
   size_t sent=0;unsigned long last=millis();
   while(sent<n&&client.connected()&&millis()-last<10000) {size_t wrote=client.write(buf+sent,n-sent);if(wrote){sent+=wrote;last=millis();}delay(1);}
   if(sent!=n)break;done+=n;delay(1);
  }
  if(done!=slots[i].size) {logLine("Backup interrupted");client.stop();}
 });
}
void firmwareTick() {
 if(httpFiles && millis()-httpActivity>45000) {logLine("Firmware transfer timed out");resetHttpUpload();}
}
