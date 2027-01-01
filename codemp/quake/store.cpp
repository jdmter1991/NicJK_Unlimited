/* GPL-2.0. Server-owned saves outside the virtual filesystem. */
#include "store_read.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// Only the file APIs are needed. Avoid the legacy XP SDK COM headers under /permissive-.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#include <fcntl.h>
#endif

namespace {
void replace(const fs::path &from,const fs::path &to) {
#ifdef _WIN32
    require(MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0,
            "cannot replace save file");
#else
    fs::rename(from,to);
    int d=open(to.parent_path().c_str(),O_RDONLY);
    if(d>=0) { fsync(d); close(d); }
#endif
}
void writeAtomic(const fs::path &path,const Header &h,const Bytes &bytes) {
    fs::create_directories(path.parent_path());
    auto tmp=path; tmp+=".tmp";
    auto backup=path; backup+=".bak";
    auto old=path; old+=".prev";
    require(!fs::is_symlink(tmp) && !fs::is_symlink(path) && !fs::is_symlink(old),"unsafe save path");
    if(fs::exists(tmp)) fs::remove(tmp);
#ifdef _WIN32
    FILE *f=_wfopen(tmp.c_str(),L"wbx");
#else
    FILE *f=std::fopen(tmp.c_str(),"wbx");
#endif
    require(f!=nullptr,"cannot create checkpoint");
    bool ok=std::fwrite(&h,1,sizeof h,f)==sizeof h &&
        (bytes.empty() || std::fwrite(bytes.data(),1,bytes.size(),f)==bytes.size()) && !std::fflush(f);
#ifdef _WIN32
    ok=ok && _commit(_fileno(f))==0;
#else
    ok=ok && fsync(fileno(f))==0;
#endif
    ok=std::fclose(f)==0 && ok;
    require(ok,"checkpoint write failed");
    Header test{};
    require(readFile(tmp,h.party.game.mode,test)==bytes && test.digest==h.digest,"checkpoint did not verify");
    if(fs::exists(path)) {
        bool valid=false;
        try { readFile(path,h.party.game.mode,test); valid=true; } catch(const std::runtime_error &) {}
        if(valid) {
            if(fs::exists(old)) fs::remove(old);
            fs::copy_file(path,old);
            replace(old,backup);
        }
    }
    replace(tmp,path);
}
}
extern "C" const char *Q1_StorageError() { return status.c_str(); }
extern "C" int Q1_SaveSlot(const char *home,const char *name,const q1_party_t *p) {
    return Q1_SaveParty(home,name,p,nullptr);
}
extern "C" int Q1_SaveParty(const char *home,const char *name,const q1_party_t *p,const q1_equipment_t *gear) {
    try {
        status.clear();
        require(p!=nullptr,"no party");
        auto path=location(home,name,p->game.mode);
        auto extra=gear && p->game.rules!=Q1_CLASSIC?sizeof(*gear):0;
        Header h{0x31534a4e,extra?2u:1u,0,0,*p};
        Bytes data(extra);
        if(extra) std::memcpy(data.data(),gear,extra);
        if(!p->transition) {
            auto n=Q1_Save(nullptr,0);
            require(n && n<=limit-extra,"no valid world snapshot");
            data.resize(n+extra);
            require(Q1_Save(data.data()+extra,n)==n,"world changed while saving");
        }
        h.bytes=std::uint32_t(data.size());
        h.digest=hash(h,data);
        validate(h,p->game.mode);
        writeAtomic(path,h,data); return 1;
    } catch(const std::exception &e) { status=e.what(); return 0; }
}
extern "C" int Q1_ReadSlot(const char *home,const char *name,int mode,q1_party_t *out,int restore) {
    return Q1_ReadParty(home,name,mode,out,restore,nullptr);
}
extern "C" int Q1_ReadParty(const char *home,const char *name,int mode,q1_party_t *out,int restore,q1_equipment_t *gear) {
    try {
        status.clear();
        require(out!=nullptr,"no party");
        auto path=location(home,name,mode);
        if(restore<0) path+=".bak";
        Header h{};
        auto data=readFile(path,mode,h);
        auto extra=h.version==2?sizeof(q1_equipment_t):0;
        if(restore==1 || restore==-1) {
            require(!h.party.transition,"map travel record is not a checkpoint");
            if(!Q1_Restore({data.data()+extra,data.size()-extra})) throw std::runtime_error(Q1_Error());
        }
        if(gear) {
            if(extra) std::memcpy(gear,data.data(),extra);
            else *gear={};
        }
        *out=h.party; return 1;
    } catch(const std::exception &e) { status=e.what(); return 0; }
}
