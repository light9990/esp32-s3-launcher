#include "CardFiles.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#ifdef ARDUINO
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#else
#include <random>
#endif

#ifndef MMD_CARD_ROOT
#define MMD_CARD_ROOT "/sd"
#endif

namespace card {
static const Path sys = "/MMD_SYS";
static const Path bin = sys + "/TRASH";
static const Path work = sys + "/STAGE";
static const Path signature = "MMD Launcher card workspace v1\n";
struct CloseDir { void operator()(DIR* d) const { closedir(d); } };
using Dir = std::unique_ptr<DIR, CloseDir>;
static Dir openDir(const Path& p) { return Dir(opendir((MMD_CARD_ROOT + p).c_str())); }
static Path native(const Path& p) { return MMD_CARD_ROOT + p; }
Path join(const Path& d, const Path& n) { return d == "/" ? "/" + n : d + "/" + n; }
Path parent(const Path& p) { auto i=p.rfind('/'); return i == 0 ? "/" : p.substr(0,i); }
Path leaf(const Path& p) { return p.substr(p.rfind('/')+1); }
static Result io(const char* what) {
    int e=errno;
    return {e==ENOENT?404:e==ENOSPC?507:e==EEXIST?409:500, std::string(what)+" ("+strerror(e)+")"};
}
static bool dot(const char* n) { return !strcmp(n,".") || !strcmp(n,".."); }
static bool nameOK(const Path& n) {
    if (n.empty() || dot(n.c_str()) || n.front()==' ' || n.back()==' ' || n.back()=='.') return false;
    for (unsigned char c : n) if (c<32 || c==127 || strchr("/\\:\"<>|?*",c)) return false;
    return true;
}
bool userPath(const Path& p,bool rootAllowed) {
    if (p=="/") return rootAllowed;
    if (p.empty() || p.front()!='/' || p.size()>4095) return false;
    for (size_t i=1;;) {
        auto end=p.find('/',i);
        auto n=p.substr(i,end-i);
        if (!nameOK(n) || (i==1 && !strcasecmp(n.c_str(),"MMD_SYS"))) return false;
        if (end==Path::npos) return true;
        i=end+1;
    }
}
static bool info(const Path& p, struct stat& st) { return stat(native(p).c_str(),&st)==0; }
// Only accept long names actually returned by the filesystem. FAT short aliases could
// otherwise make two paths to the same directory look unrelated during a move.
static Result existing(const Path& p) {
    if (!userPath(p,true)) return {400,"مسیر نامعتبر است."};
    Path here="/";
    for (size_t i=1;i<p.size();) {
        size_t end=p.find('/',i);
        Path name=p.substr(i,end-i);
        Dir d=openDir(here);
        if (!d) return io("Open directory");
        bool found=false;
        while (auto* child=readdir(d.get())) if (name==child->d_name) {found=true;break;}
        if (!found) return {404,"مسیر پیدا نشد. فهرست را تازه کن."};
        here=join(here,name);
        if (end==Path::npos) break;
        i=end+1;
    }
    return {};
}
static Result dirExists(const Path& p) {
    if (p=="/") return openDir(p)?Result{}:io("Open card root");
    struct stat st{};
    if (!info(p,st)) return io("Read directory");
    return S_ISDIR(st.st_mode)?Result{}:Result{400,"مقصد باید پوشه باشد."};
}
static Result targetPath(const Path& p) {
    if (!userPath(p)) return {400,"نام یا مسیر مقصد معتبر نیست."};
    auto r=existing(parent(p));
    return r ? dirExists(parent(p)) : r;
}
static Result makeDir(const Path& p) {
    if (mkdir(native(p).c_str(),0777)==0) return {};
    return errno==EEXIST?dirExists(p):io("Create directory");
}
static FILE* openFile(const Path& p,const char* mode) { return fopen(native(p).c_str(),mode); }
static Result movePath(const Path& a,const Path& b) {
    if (rename(native(a).c_str(),native(b).c_str())!=0) return io("Rename");
    return {};
}
static bool readText(const Path& p,Path& text) {
    FILE* f=openFile(p,"rb");
    if (!f) return false;
    char buf[256]; text.clear();
    size_t n;
    while ((n=fread(buf,1,sizeof(buf),f))>0 && text.size()<4096) text.append(buf,n);
    bool ok=feof(f) && !ferror(f) && text.size()<=4095;
    fclose(f); return ok;
}
static Result saveText(const Path& p,const Path& text) {
    FILE* f=openFile(p,"wb");
    if (!f) return io("Write metadata");
    bool ok=fwrite(text.data(),1,text.size(),f)==text.size();
    if (fclose(f)!=0) ok=false;
    return ok?Result{}:Result{500,"ثبت مسیر روی کارت کامل نشد."};
}
static Result layout(bool create) {
    struct stat s{};
    if (!info(sys,s)) {
        if (errno!=ENOENT) return io("Read workspace");
        if (!create) return {404,"سطل زباله هنوز ساخته نشده است."};
        if (mkdir(native(sys).c_str(),0777)!=0) return io("Create workspace");
        auto r=saveText(sys+"/FM1.TAG",signature);
        if (!r) return r;
    }
    Path marker;
    if (!readText(sys+"/FM1.TAG",marker) || marker!=signature)
        return {422,"پوشهٔ MMD_SYS متعلق به این فایل‌منیجر شناخته نشد. نام آن را روی رایانه عوض کن."};
    if (!create) return dirExists(bin);
    for (const Path* d : {&bin,&work}) {
        auto r=makeDir(*d);
        if (!r) return r;
    }
    return {};
}
static Path randomId() {
#ifdef ARDUINO
    uint32_t v=esp_random();
#else
    static std::mt19937 rnd(std::random_device{}()); uint32_t v=rnd();
#endif
    char id[9]; snprintf(id,sizeof(id),"%08lx",(unsigned long)v); return id;
}
static Path newPath(const Path& dir) {
    struct stat st{};
    for (int i=0;i<20;++i) {
        Path p=join(dir,randomId());
        if (!info(p,st) && errno==ENOENT) return p;
    }
    return {};
}
static Result walkList(const Path& p,const Visitor& visit,bool publicList) {
    Dir d=openDir(p);
    if (!d) return io("Open directory");
    for (;;) {
        errno=0;
        auto* e=readdir(d.get());
        if (!e) return errno?io("Read directory"):Result{};
        if (dot(e->d_name) || (publicList && p=="/" && !strcasecmp(e->d_name,"MMD_SYS"))) continue;
        struct stat s{};
        if (!info(join(p,e->d_name),s)) return io("Read entry");
        bool isDir=S_ISDIR(s.st_mode);
        if (!visit({e->d_name,isDir,isDir?0u:static_cast<uint32_t>(s.st_size)})) return {499,"ارسال فهرست متوقف شد."};
    }
}
Result list(const Path& p,const Visitor& visit) {
    auto r=existing(p);
    return r?walkList(p,visit,true):r;
}
Result folder(const Path& p) {
    auto r=targetPath(p); if (!r) return r;
    if (mkdir(native(p).c_str(),0777)!=0) return io("Create folder");
    return {};
}
Result readFile(const Path& path,FILE*& file,uint64_t& size) {
    file=nullptr;
    if (!userPath(path)) return {400,"یک فایل انتخاب کن."};
    auto r=existing(path); if (!r) return r;
    struct stat st{};
    if (!info(path,st)) return io("Read file");
    if (!S_ISREG(st.st_mode)) return {400,"یک فایل انتخاب کن."};
    file=openFile(path,"rb");
    if (!file) return io("Open file");
    size=static_cast<uint32_t>(st.st_size);
    return {};
}
static Result toTrash(const Path& path,Path& record) {
    auto r=layout(true); if (!r) return r;
    record=newPath(bin);
    if (record.empty()) return {500,"ساخت شناسهٔ سطل ممکن نشد."};
    if (mkdir(native(record).c_str(),0777)!=0) return io("Create trash entry");
    r=saveText(record+"/PATH",path);
    if (r) r=movePath(path,record+"/DATA");
    if (!r) { unlink(native(record+"/PATH").c_str()); rmdir(native(record).c_str()); }
    return r;
}
Result trash(const Path& p) {
    if (!userPath(p)) return {400,"این مسیر قابل حذف نیست."};
    auto r=existing(p); Path record;
    return r?toTrash(p,record):r;
}
static bool validId(const Path& id) {
    return id.size()==8 && id.find_first_not_of("0123456789abcdefABCDEF")==Path::npos;
}
Result listTrash(const TrashVisitor& visit) {
    auto r=layout(false);
    if (!r) return r.code==404?Result{}:r;
    Result inner;
    r=walkList(bin,[&](const Entry& e){
        if (!e.directory || !validId(e.name)) return true;
        Path entry=join(bin,e.name), orig;
        struct stat s{};
        if (!info(entry+"/DATA",s)) {
            if (errno==ENOENT) return true;
            inner=io("Read recycled file"); return false;
        }
        if (!readText(entry+"/PATH",orig) || !userPath(orig)) {inner={500,"مسیر اصلی یک مورد در سطل قابل خواندن نیست."};return false;}
        bool dir=S_ISDIR(s.st_mode);
        return visit(e.name,{orig,dir,dir?0u:static_cast<uint32_t>(s.st_size)});
    },false);
    return inner?r:inner;
}
static Result forgetRecord(const Path& r) {
    if (unlink(native(r+"/PATH").c_str())!=0 && errno!=ENOENT) return io("Remove trash metadata");
    return rmdir(native(r).c_str())==0?Result{}:io("Remove trash record");
}
static Result restoreParents(const Path& path) {
    size_t i=path.find('/',1); Path p;
    while (i!=Path::npos) {
        p=path.substr(0,i);
        auto r=makeDir(p); if (!r) return r;
        r=existing(p); if (!r) return r;
        i=path.find('/',i+1);
    }
    return {};
}
Result restore(const Path& id,const Path& newName) {
    if (!validId(id)) return {400,"شناسهٔ سطل نامعتبر است."};
    auto r=layout(false); if (!r) return r;
    Path rec=join(bin,id),p;
    if (!readText(rec+"/PATH",p) || !userPath(p)) return {404,"مسیر اصلی بازیابی پیدا نشد."};
    if (!newName.empty()) {
        if (!nameOK(newName)) return {400,"نام جدید معتبر نیست."};
        p=join(parent(p),newName);
        if (!userPath(p)) return {400,"نام جدید معتبر نیست."};
    }
    r=restoreParents(p); if (!r) return r;
    struct stat s{};
    if (info(p,s)) return {409,"این نام در مقصد وجود دارد. برای بازیابی نام دیگری انتخاب کن."};
    if (errno!=ENOENT) return io("Read destination");
    r=movePath(rec+"/DATA",p); if (r) forgetRecord(rec);
    return r;
}
static Result canPlace(const Path& p,bool replace,bool& exists) {
    auto r=targetPath(p); if (!r) return r;
    struct stat st{};
    exists=info(p,st);
    if (!exists) return errno==ENOENT?Result{}:io("Read destination");
    if (!replace) return {409,"مورد هم‌نام وجود دارد."};
    r=existing(p);
    return r?Result{}:Result{400,"برای جایگزینی، نام دقیقِ ثبت‌شده در فهرست را وارد کن."};
}
static Result publish(const Path& temp,const Path& to,bool replace) {
    bool occupied=false;
    auto r=canPlace(to,replace,occupied); if (!r) return r;
    Path old;
    if (occupied) {r=toTrash(to,old); if (!r) return r;}
    r=movePath(temp,to);
    if (!r && occupied) {
        if (movePath(old+"/DATA",to)) forgetRecord(old);
        else r.message+=" — نسخهٔ قبلی در سطل زباله است.";
    }
    return r;
}
Result putStart(const Path& target,bool replace,Path& stage,FILE*& file) {
    file=nullptr;stage.clear();
    bool occupied=false;
    auto r=canPlace(target,replace,occupied); if (!r) return r;
    r=layout(true); if (!r) return r;
    stage=newPath(work);
    if (stage.empty()) return {500,"ساخت نام موقت ممکن نشد."};
    file=openFile(stage,"wb");
    return file?Result{}:io("Open upload");
}
Result putFinish(const Path& stage,const Path& target,bool replace) { return publish(stage,target,replace); }
void discardFile(const Path& stage) { if (!stage.empty()) unlink(native(stage).c_str()); }

static void cooperate() {
#ifdef ARDUINO
    vTaskDelay(1);
#endif
}
static Result copyFile(const Path& src,const Path& dst, uint32_t expectedSize) {
    FILE* in=openFile(src,"rb");
    if (!in) return io("Open source");
    FILE* out=openFile(dst,"wb");
    if (!out) {auto r=io("Create copy");fclose(in);return r;}
    uint8_t buf[4096];
    uint64_t sent=0;
    Result r;
    while (true) {
        size_t n=fread(buf,1,sizeof(buf),in);
        if (n && fwrite(buf,1,n,out)!=n) {r=io("Write copy");break;}
        sent+=n;
        if (n<sizeof(buf)) {
            if (ferror(in) || sent!=expectedSize) r={500,"خواندن کامل فایل ممکن نشد."};
            break;
        }
        if (!(sent%65536)) cooperate();
    }
    fclose(in);
    if (fclose(out)!=0 && r) r=io("Finish copy");
    return r;
}
// Iterative traversal keeps nesting off the ESP task stack. Delete children before their parent.
struct Frame { Path from,to; Dir dir; };
static Result tree(const Path& src,const Path& dst,bool copy,bool keepRoot=false) {
    struct stat st{};
    if (!info(src,st)) return io("Read item");
    if (!S_ISDIR(st.st_mode)) {
        if (copy) return copyFile(src,dst,static_cast<uint32_t>(st.st_size));
        return unlink(native(src).c_str())==0?Result{}:io("Remove file");
    }
    std::vector<Frame> stack;
    auto enter=[&](const Path& from,const Path& to)->Result{
        if (copy && mkdir(native(to).c_str(),0777)!=0) return io("Create copied folder");
        Dir d=openDir(from); if (!d) return io("Open folder");
        stack.push_back({from,to,std::move(d)}); return {};
    };
    auto r=enter(src,dst); if (!r) return r;
    unsigned visited=0;
    while (!stack.empty()) {
        auto& f=stack.back();
        errno=0; auto* e=readdir(f.dir.get());
        if (!e) {
            if (errno) return io("Read folder");
            Path done=f.from; stack.pop_back();
            if (!copy && (!keepRoot || !stack.empty()) && rmdir(native(done).c_str())!=0) return io("Remove folder");
            continue;
        }
        if (dot(e->d_name)) continue;
        Path from=join(f.from,e->d_name),to=copy?join(f.to,e->d_name):Path();
        if (!info(from,st)) return io("Read child");
        if (S_ISDIR(st.st_mode)) r=enter(from,to);
        else if (copy) r=copyFile(from,to,static_cast<uint32_t>(st.st_size));
        else if (unlink(native(from).c_str())!=0) r=io("Remove child");
        if (!r) return r;
        if (++visited%16==0) cooperate();
    }
    return {};
}
static bool nested(const Path& child,const Path& p) {
    return child.size()>p.size() && child.compare(0,p.size(),p)==0 && child[p.size()]=='/';
}
Result transfer(const Path& from,const Path& to,bool move,bool replace) {
    if (!userPath(from) || !userPath(to) || from==to || nested(to,from) || nested(from,to))
        return {400,"مبدأ و مقصد یکی هستند یا یکی داخل دیگری است."};
    auto r=existing(from); if (!r) return r;
    // FatFs names are case-insensitive. Recycle first so a reset during a
    // case-only rename still leaves the original in a recoverable location.
    if (move && parent(from)==parent(to) && !strcasecmp(leaf(from).c_str(),leaf(to).c_str())) {
        struct stat dest{};
        if (info(to,dest) && existing(to)) return {409,"یک مورد مجزا با همین نام وجود دارد."};
        Path rec; r=toTrash(from,rec); if (!r) return r;
        r=movePath(rec+"/DATA",to);
        if (r || movePath(rec+"/DATA",from)) forgetRecord(rec);
        return r;
    }
    bool occupied=false;
    r=canPlace(to,replace,occupied); if (!r) return r;
    if (move) return publish(from,to,replace);
    r=layout(true); if (!r) return r;
    Path staged=newPath(work);
    if (staged.empty()) return {500,"ساخت نام موقت ممکن نشد."};
    r=tree(from,staged,true);
    if (r) r=publish(staged,to,replace);
    if (!r) tree(staged,"",false);
    return r;
}
Result emptyTrash() {
    auto r=layout(false); if (!r) return r.code==404?Result{}:r;
    // Empty DATA before its PATH. An interrupted purge still leaves surviving data restorable.
    Result item;
    r=walkList(bin,[&](const Entry& e){
        if (!validId(e.name) || !e.directory) return true;
        Path rec=join(bin,e.name), data=rec+"/DATA";
        struct stat st{};
        if (info(data,st)) item=tree(data,"",false);
        else if (errno!=ENOENT) item=io("Read trash entry");
        if (!item) return false;
        item=forgetRecord(rec); return bool(item);
    },false);
    if (!item) return item;
    if (!r) return r;
    auto cleanup=tree(work,"",false,true);
    return cleanup.code==404?Result{}:cleanup;
}
}
