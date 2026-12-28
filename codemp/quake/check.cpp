/* GPL-2.0. In-process server harness. Inputs are supplied by the user. */
#include "q1.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <vector>
#include <string>
#include <chrono>

using Bytes=std::vector<char>;
static Bytes read(const std::string &name) {
    std::ifstream stream(name,std::ios::binary|std::ios::ate);
    if(!stream) return {};
    Bytes data(size_t(stream.tellg())); stream.seekg(0); stream.read(data.data(),data.size()); return data;
}
static q1_blob_t blob(const Bytes &v) { return {v.empty()?nullptr:v.data(),v.size()}; }
static int error() { std::fprintf(stderr,"FAIL %s\n",Q1_Error()); return 1; }
static int enemyHits[Q1_SEATS];
static void events(bool verbose) {
    q1_event_t event;
    while(Q1_Event(&event)) {
        if(event.kind==Q1_DAMAGE && unsigned(event.seat)<Q1_SEATS && !std::strncmp(event.text,"monster_",8))
            enemyHits[event.seat]++;
        if(verbose && (event.kind<=Q1_CENTER || event.kind>=Q1_INTERMISSION))
        std::printf("event %d seat=%d source=%d value=%d %s\n",event.kind,event.seat,event.entity,event.value,event.text);
    }
}
int main(int argc,char **argv) {
    if(argc<3) {
        std::fprintf(stderr,"usage: q1check dataDir map [mode=1] [seats=4] [ticks=144] [skill=1] [verbose]\n"); return 2;
    }
    const std::string dir=std::string(argv[1])+"/";
    auto program=read(dir+"progs.dat"), bsp=read(dir+argv[2]+".bsp"), ent=read(dir+argv[2]+".ent");
    std::vector<std::string> paths;
    std::vector<Bytes> payloads;
    std::vector<q1_brush_t> external;
    for(auto &file:std::filesystem::directory_iterator(dir)) {
        std::string name=file.path().filename().string();
        if(name.rfind("b_",0)==0 && file.path().extension()==".bsp") {
            paths.push_back("maps/"+name);
            payloads.push_back(read(dir+name));
        }
    }
    for(size_t i=0;i<paths.size();i++) external.push_back({paths[i].c_str(),blob(payloads[i])});
    q1_config_t c={}; c.mode=argc>3?std::atoi(argv[3]):1; c.capacity=argc>4?std::atoi(argv[4]):4;
    int ticks=argc>5?std::atoi(argv[5]):144;
    c.skill=argc>6?std::atoi(argv[6]):1; bool verbose=argc>7;
    c.confirmExit=1; std::snprintf(c.map,sizeof(c.map),"%s",argv[2]);
    auto start=std::chrono::steady_clock::now();
    auto loadMap=[&](){return Q1_LoadProfile(&c,blob(program),blob(bsp),blob(ent),external.data(),int(external.size()));};
    if(!loadMap()) return error();
    events(verbose);
    for(int i=0;i<c.capacity;i++) {
        if(!Q1_Join(i,("script"+std::to_string(i)).c_str(),i>=2,nullptr)) {
            std::fprintf(stderr,"join failure %d ",i); return error();
        }
        events(verbose);
    }
    auto init=std::chrono::steady_clock::now();
    for(int i=0;i<ticks;i++) {
        if(!Q1_Step()) return error(); events(verbose);
    }
    q1_state_t s={};
    if(!Q1_State(&s)) return error();
    int visible=0;
    for(int i=0;i<s.entities;i++) {
        q1_entity_t e;
        if(!Q1_Entity(i,&e)) continue;
        visible+=e.model!=0;
        if(verbose && (i<=c.capacity || !std::strncmp(e.classname,"trigger_",8))) {
            std::printf("#%d source=%d %s %s %.1f %.1f %.1f -> %s\n",i,e.source,e.classname,e.name,
                        e.origin[0],e.origin[1],e.origin[2],e.destination);
        }
    }
    for(int i=0;i<c.capacity;i++) {
        q1_player_t p;
        if(!Q1_Player(i,&p)) return error();
        if(c.mode==Q1_COOP && ticks<300 && p.health<=0) {
            std::fprintf(stderr,"death seat=%d health=%.1f enemy_hits=%d\n",i,p.health,enemyHits[i]);
            if(!verbose && (!enemyHits[i] || ticks<144)) return 1;
        }
        if(verbose) std::printf("seat %d health=%.1f items=%d ammo=%.0f weapon=%s\n",
                                i,p.health,p.items,p.currentAmmo,Q1_Model(p.weaponModel));
    }
    double load=std::chrono::duration<double>(init-start).count()*1000;
    double step=std::chrono::duration<double>(std::chrono::steady_clock::now()-init).count()*1000;
    std::printf("OK %s %.1fs %d ents %d shown %d skipped %d unresolved %d monsters %d secrets track %d load %.2fms run %.2fms\n",
                argv[2],s.time,s.entities,visible,s.inhibited,s.missing,s.monsters,s.totalSecrets,s.track,load,step);
    Bytes save(Q1_Save(nullptr,0));
    if(save.empty() || !Q1_Save(save.data(),save.size())) return error();
    save[save.size()/2]^=1;
    if(Q1_Restore(blob(save)) || !Q1_State(&s)) return 3;
    save[save.size()/2]^=1;
    Q1_Unload();
    if(!loadMap() || !Q1_Restore(blob(save))) return error();
    Bytes after(Q1_Save(nullptr,0));
    if(!Q1_Save(after.data(),after.size()) || save!=after) {
        std::fprintf(stderr,"snapshot drift %zu -> %zu\n",save.size(),after.size());
        int shown=0;
        for(size_t j=0;j<save.size() && j<after.size() && shown<12;j++) if(save[j]!=after[j]) {
            std::fprintf(stderr,"byte %zu %d -> %d\n",j,int(save[j]),int(after[j])); ++shown;
        }
        return 4;
    }
    if(!Q1_Step()) return error();
    if(verbose) std::printf("snapshot %zu bytes rejected corrupt, restored and resumed\n",save.size());
    Q1_Unload(); return 0;
}
