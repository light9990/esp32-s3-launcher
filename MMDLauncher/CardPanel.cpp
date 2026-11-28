#include "App.h"
#include "CardFiles.h"
#include "CardScript.h"
#include <SD.h>
#include <atomic>
#include <algorithm>
#include <esp_random.h>

namespace {
using card::Path;
using card::Result;

struct Incoming {
    Path target, stage;
    FILE* file=nullptr;
    uint64_t expected=0, received=0;
    bool replace=false, ended=false;
    unsigned parts=0;
    unsigned long last=0;
    Result result;
} incoming;

enum class Work { Copy, Move, Empty, Install };
struct Job {
    Work kind=Work::Copy;
    unsigned id=0;
    bool active=false, replace=false;
    Path from,to;
    FILE* image=nullptr;
    size_t remaining=0;
    Result result;
} job;
std::atomic<bool> workerDone{false};
uint8_t ioBuffer[8192];

Path arg(const char* key) {
    auto s=server.arg(key);
    return Path(s.c_str(),s.length());
}
void respond(const Result& r) {
    if (r) replyOK(r.message.empty()?String("انجام شد."):String(r.message.c_str()));
    else replyError(r.code,r.message.c_str());
}
bool cardReady(bool write) {
    if (!authorize(write)) return false;
    if (cardBusy() || uploadBusy || rebootAt) {replyError(423,"یک انتقال یا راه‌اندازی در جریان است.");return false;}
    if (!mountCard()) {replyError(503,cardMountError());return false;}
    cancelAutostart();return true;
}
String quote(const Path& p) {return jsonQuote(String(p.c_str()));}
String bytes(uint64_t n) {return String((unsigned long long)n);}
void listing(bool recycled) {
    if (!cardReady(false)) return;
    bool started=false, first=true;
    String batch;
    batch.reserve(3072);
    auto begin=[&](){
        if (started) return;
        started=true;
        server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        server.send(200,"application/json; charset=utf-8","");
        server.sendContent("{\"items\":[");
    };
    auto emit=[&](const Path& id,const card::Entry& e){
        begin();
        if (!first) batch+=',';
        first=false;
        batch+="{\"name\":"+quote(e.name)+",\"dir\":"+(e.directory?"true":"false")+",\"size\":"+bytes(e.size);
        if (!id.empty()) batch+=",\"id\":"+quote(id);
        batch+='}';
        if (batch.length()>2048) {server.sendContent(batch);batch="";delay(1);}
        return server.client().connected();
    };
    Result r=recycled?card::listTrash(emit):card::list(arg("path"),[&](const card::Entry& e){return emit("",e);});
    if (!r && !started) {respond(r);return;}
    begin();
    if (batch.length()) server.sendContent(batch);
    uint64_t total=SD.totalBytes(), used=SD.usedBytes();
    server.sendContent(String("],\"ok\":")+(r?"true":"false")+",\"message\":"+quote(r.message)+",\"total\":"+bytes(total)+",\"free\":"+bytes(total>=used?total-used:0)+"}");
    server.sendContent("");
}
void clearIncoming() {
    if (incoming.file) fclose(incoming.file);
    card::discardFile(incoming.stage);
    incoming=Incoming{};
}
bool parseCount(const Path& s,uint64_t& v) {
    v=0;
    if (s.empty() || s.size()>10) return false;
    for(char c:s) {if(c<'0'||c>'9') return false;v=v*10+(c-'0');}
    return v<=UINT32_MAX;
}
void receiveFile() {
    auto& u=server.upload();
    incoming.last=millis();
    switch(u.status) {
    case UPLOAD_FILE_START:
        if (++incoming.parts!=1) {incoming.result={400,"هر درخواست یک فایل می‌پذیرد."};return;}
        if (!server.authenticate("admin",settings.adminPassword) || server.header("X-CSRF-Token")!=csrf) {
            incoming.result={403,"ابتدا وارد پنل شو."};return;
        }
        if (job.active || uploadBusy || rebootAt) {incoming.result={423,"برد مشغول است."};return;}
        if (!mountCard()) {incoming.result={503,cardMountError()};return;}
        if (!parseCount(arg("size"),incoming.expected)) {incoming.result={400,"اندازهٔ فایل قابل ذخیره روی کارت نیست."};return;}
        cancelAutostart();
        incoming.target=arg("path");incoming.replace=arg("replace")=="1";
        incoming.result=card::putStart(incoming.target,incoming.replace,incoming.stage,incoming.file);
        break;
    case UPLOAD_FILE_WRITE:
        if (!incoming.result || !incoming.file) return;
        if (u.currentSize>incoming.expected-incoming.received) {incoming.result={400,"داده از اندازهٔ اعلام‌شده بیشتر است."};return;}
        if (fwrite(u.buf,1,u.currentSize,incoming.file)!=u.currentSize) {incoming.result={507,"نوشتن روی کارت کامل نشد. فضای آزاد کارت را بررسی کن."};return;}
        incoming.received+=u.currentSize;
        break;
    case UPLOAD_FILE_END:
        if (incoming.file) {
            if (fclose(incoming.file)!=0) incoming.result={500,"ذخیرهٔ کامل فایل ممکن نشد."};
            incoming.file=nullptr;
        }
        if (incoming.result && (incoming.received!=incoming.expected || u.totalSize!=incoming.expected))
            incoming.result={400,"انتقال فایل ناقص ماند."};
        incoming.ended=true;
        break;
    case UPLOAD_FILE_ABORTED: clearIncoming();break;
    }
}
String downloadName(const Path& filename) {
    static const char digits[]="0123456789ABCDEF";
    String encoded;
    for (unsigned char c:filename) {
        if ((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_') encoded+=char(c);
        else {encoded+='%';encoded+=digits[c>>4];encoded+=digits[c&15];}
    }
    return encoded;
}
void download() {
    if (!cardReady(false)) return;
    Path path=arg("path");FILE* file=nullptr;uint64_t size=0;
    Result r=card::readFile(path,file,size);
    if (!r) {respond(r);return;}
    server.sendHeader("Content-Disposition","attachment; filename=\"download\"; filename*=UTF-8''"+downloadName(card::leaf(path)));
    server.sendHeader("X-Content-Type-Options","nosniff");
    // The two largest FAT file sizes coincide with Arduino WebServer length sentinels.
    const bool chunked=size==CONTENT_LENGTH_UNKNOWN || size==CONTENT_LENGTH_NOT_SET;
    if (chunked) {
        server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        server.send(200,"application/octet-stream","");
    } else {server.setContentLength(size);server.send(200,"application/octet-stream","");}
    auto client=server.client();
    uint64_t left=size;
    while (left && client.connected()) {
        size_t n=fread(ioBuffer,1,std::min<uint64_t>(left,sizeof(ioBuffer)),file);
        if (!n) break;
        if (chunked) server.sendContent(reinterpret_cast<const char*>(ioBuffer),n);
        else {
            size_t off=0;
            unsigned long last=millis();
            while(off<n && client.connected() && millis()-last<10000) {
                auto w=client.write(ioBuffer+off,n-off);
                if (w) {off+=w;last=millis();}
                else delay(1);
            }
            if (off!=n) break;
        }
        left-=n;delay(1);
    }
    fclose(file);
    if (left) client.stop();
    else if (chunked) server.sendContent("");
}
void newJob(Work kind) {
    job=Job{};job.kind=kind;job.active=true;job.id=esp_random()|1u;
    workerDone.store(false,std::memory_order_relaxed);
}
void sendJob() {
    String s=String("{\"ok\":true,\"id\":")+String(job.id)+",\"running\":"+(job.active?"true":"false");
    if (!job.active) s+=",\"code\":"+String(job.result.code)+",\"message\":"+quote(job.result.message);
    server.send(200,"application/json; charset=utf-8",s+"}");
}
void fsWorker(void*) {
    job.result=job.kind==Work::Empty?card::emptyTrash():card::transfer(job.from,job.to,job.kind==Work::Move,job.replace);
    workerDone.store(true,std::memory_order_release);
    vTaskDelete(nullptr);
}
void startJob(Work w) {
    if (!cardReady(true)) return;
    newJob(w);job.from=arg("from");job.to=arg("to");job.replace=arg("replace")=="1";
    if (xTaskCreate(fsWorker,"mmd-card",16384,nullptr,1,nullptr)!=pdPASS) {
        job.active=false;job.result={503,"حافظه برای شروع عملیات کافی نیست."};respond(job.result);return;
    }
    sendJob();
}
void startInstall() {
    if (!cardReady(true)) return;
    auto path=arg("path");
    if (path.size()<4 || strcasecmp(path.c_str()+path.size()-4,".bin")) {replyError(400,"یک فایل application BIN انتخاب کن.");return;}
    auto slot=arg("slot");uint64_t stamp=0;
    if ((slot!="0" && slot!="1") || !parseCount(arg("time"),stamp)) {replyError(400,"جایگاه یا تاریخ معتبر نیست.");return;}
    uint64_t revision=0;
    if (!parseCount(arg("revision"),revision) || slotRevision(slot=="0"?0:1)!=revision) {
        replyError(412,"جایگاه تغییر کرده است. دوباره «نصب در جایگاه» را بزن و مقصد را بررسی کن.");return;
    }
    FILE* file=nullptr;uint64_t size=0;
    auto r=card::readFile(path,file,size);
    if (!r) {respond(r);return;}
    String error;
    if (size>AL_SLOT_SIZE || !firmwareStart(slot=="0"?0:1,size,server.arg("name"),"",stamp,error)) {
        fclose(file);replyError(400,error.length()?error:String("فایل از فضای ۵ MiB جایگاه بزرگ‌تر است."));return;
    }
    newJob(Work::Install);job.image=file;job.remaining=size;sendJob();
}
}
bool cardBusy() {return job.active || incoming.parts!=0;}
void cardTick() {
    if (incoming.parts && millis()-incoming.last>45000) clearIncoming();
    if (!job.active) return;
    if (job.kind!=Work::Install) {
        if (workerDone.load(std::memory_order_acquire)) job.active=false;
        return;
    }
    size_t expected=std::min(job.remaining,sizeof(ioBuffer));
    size_t n=fread(ioBuffer,1,expected,job.image);
    String error;
    if (n!=expected) {error="خواندن فایل از کارت قطع شد.";firmwareAbort();}
    else if (firmwareWrite(ioBuffer,n,error)) {
        job.remaining-=n;
        if (job.remaining) return;
        firmwareFinish(error);
    }
    fclose(job.image);job.image=nullptr;job.active=false;
    if (error.length()) job.result={400,error.c_str()};
}
void registerCardRoutes() {
    server.on("/card.js",HTTP_GET,[](){if(authorize())server.send_P(200,"text/javascript; charset=utf-8",CARD_JS);});
    server.on("/api/sd/list",HTTP_GET,[](){listing(false);});
    server.on("/api/sd/trash",HTTP_GET,[](){listing(true);});
    server.on("/api/sd/download",HTTP_GET,download);
    server.on("/api/sd/job",HTTP_GET,[](){if(authorize())sendJob();});
    server.on("/api/sd/remount",HTTP_POST,[](){
        if (!authorize(true)) return;
        if (cardBusy()||uploadBusy||rebootAt) {replyError(423,"برد مشغول است.");return;}
        if (!mountCard(true)) {replyError(503,cardMountError());return;}
        replyOK("کارت آماده است.");
    });
    server.on("/api/sd/mkdir",HTTP_POST,[](){if(cardReady(true))respond(card::folder(arg("path")));});
    server.on("/api/sd/recycle",HTTP_POST,[](){if(cardReady(true))respond(card::trash(arg("path")));});
    server.on("/api/sd/restore",HTTP_POST,[](){if(cardReady(true))respond(card::restore(arg("id"),arg("name")));});
    server.on("/api/sd/copy",HTTP_POST,[](){startJob(Work::Copy);});
    server.on("/api/sd/move",HTTP_POST,[](){startJob(Work::Move);});
    server.on("/api/sd/empty",HTTP_POST,[](){startJob(Work::Empty);});
    server.on("/api/sd/install",HTTP_POST,startInstall);
    server.on("/api/sd/upload",HTTP_POST,[](){
        if (!authorize(true)) {clearIncoming();return;}
        auto r=incoming.result;
        if (r && (!incoming.ended || incoming.parts!=1 || incoming.stage.empty())) r={400,"فایل کامل دریافت نشد."};
        if (r) r=card::putFinish(incoming.stage,incoming.target,incoming.replace);
        clearIncoming();respond(r);
    },receiveFile);
}
