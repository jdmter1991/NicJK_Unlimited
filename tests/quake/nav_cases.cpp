// Standalone steering regression cases. Link only with codemp/quake/nav.cpp.
#include "../../codemp/quake/nav.h"
#include "../../codemp/quake/native.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

static q1_entity_t actors[9];
static q1_state_t world;
static int water;
static bool wall,pit,post,shaft,shoreline,gap,room,crowd,catwalk;
static bool flushContact;
static bool partition;
static bool lip;
static int squadRoom;
static int stairWall;
static int ride;
static int hatch;
static int ledge;
static int flooded;
static int parked;
static int submerged;
static int bridge;
static int escapePool;
static int leapPool;
static int airPool;
static int wetCorner;
static int liftEdge;
static int vertical;
static bool lintel;
static int sill;
static int wind;
static int gate;
static int roomPad;
static int pressure;
static int station;
static int bank;
static int poolCar;
static int airGate;
static int movingGate;
static int bevel;
static int slider;
unsigned Q1_CollisionID() { return 7; }
int Q1_State(q1_state_t *out) { *out=world; return 1; }
static float moverWait=0;
float Q1_MoverWait(int) {return moverWait;}
int Q1_Player(int,q1_player_t *out) { out->water=water; return 1; }
int Q1_Entity(int id,q1_entity_t *out) {
    if(id<1 || id>=world.entities || id>=int(sizeof actors/sizeof actors[0]))return 0;
    *out=actors[id];return 1;
}
int Q1_Trace(const float *a,const float *b,const float *mins,const float *,int,int mask,q1_trace_t *tr) {
    tr->fraction=wall && a[0]<16 && b[1]>15?.5f:1.f;
    if(slider) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(a[2]<-110)tr->contents=slider==2?-5:-3;
        if(slider==3 && b[0]-a[0]>300)tr->fraction=.5f;
        if(b[2]<0 && a[2]>=0 && a[0]<72) {
            tr->fraction=0;tr->normal[2]=1;tr->end[2]=0;
        }
        if(b[2]<a[2] && b[2]<-64 && a[0]>230) {
            tr->fraction=.5f;tr->normal[2]=1;
            if(a[0]<350 && slider!=4)tr->hit=2;
        }
        return 1;
    }
    if(bevel) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(mins[0] && a[0]<15)tr->startsolid=tr->allsolid=1;
        if(mins[0] && a[0]>=15 && b[0]<15) {
            tr->fraction=(a[0]-15)/(a[0]-b[0]);tr->normal[0]=bevel==5?-1:1;
        }
        if(!mins[0] && bevel==4 && a[0]<8 && b[0]>8)tr->fraction=.3f;
        if(b[2]<a[2] && !tr->startsolid) {
            if(!mins[0] && a[0]==8 && bevel==2)return 1;
            if(!mins[0] && a[0]==8 && bevel==3)tr->contents=-5;
            tr->fraction=.4f;tr->normal[2]=1;
        }
        return 1;
    }
    if(movingGate) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        bool gate=std::abs(a[0]-60)<2 && !mask;
        if(a[2]>0 && b[2]<0 && mins[0]) {
            float z=gate?32.f:0.f;
            tr->fraction=(a[2]-z)/(a[2]-b[2]);tr->normal[2]=1;tr->end[2]=z;
            tr->hit=gate?(movingGate==3?6:2):0;
            if(movingGate==4)tr->contents=-5;
        }
        if(!mask && b[0]-a[0]>52 && (movingGate==2 || a[1]<10 || a[1]>22))
            tr->fraction=.3f;
        return 1;
    }
    if(airGate) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(airGate==2 && !mins[0] && b[2]>85 && b[2]<160)tr->contents=-5;
        if(a[2]>0 && b[2]<0 && mins[0]) {
            bool blocked=airGate==3 || (!mask && airGate==4);
            float z=blocked?120.f:0.f;
            tr->fraction=(a[2]-z)/(a[2]-b[2]);tr->normal[2]=1;tr->end[2]=z;
            tr->hit=(!mask && airGate==4)?4:0;
        }
        return 1;
    }
    if(poolCar) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(!mins[0] && b[2]<12)tr->contents=poolCar==2?-4:-3;
        if(poolCar==3 && b[2]>300 && a[2]<50 && mins[0])tr->fraction=.6f;
        if(b[1]>=48 && a[2]>=396 && b[2]<396 && a[2]>b[2]) {
            tr->fraction=(a[2]-396)/(a[2]-b[2]);tr->normal[2]=1;tr->end[2]=396;
        } else if(mask==1 && mins[0] && b[1]<40 && b[2]<=actors[2].origin[2] &&
                  a[2]>=actors[2].origin[2] && a[2]>b[2]) {
            tr->hit=2;tr->fraction=(a[2]-actors[2].origin[2])/(a[2]-b[2]);tr->normal[2]=1;
            tr->end[2]=actors[2].origin[2];
        }
        return 1;
    }
    if(ledge) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(ledge>=5 && b[0]>=16) {
            if(b[2]<-610)tr->contents=-3;
            if(ledge==6 && b[2]<-680)tr->contents=-2;
            if(ledge==7 && b[2]<-392 && b[2]>-461)tr->contents=-4;
            if(ledge==8 && mask==1 && a[2]>-100 && b[2]<-530)tr->fraction=.7f;
            if(ledge==9 && !mask && b[2]<-530)tr->fraction=.77f;
            return 1;
        }
        if(ledge==2 && !mins[0] && a[2]<-70 && a[2]>-170)tr->contents=-5;
        if(ledge==3 && a[0]<12 && b[0]>12 && mask==2)tr->fraction=.5f;
        if(a[2]<=b[2] || a[0]!=b[0] || a[1]!=b[1])return 1;
        bool rider=ledge==4 && !mask && b[0]>=16;
        float bottom=b[0]<16?0.f:rider?-210.f:-272.f;
        if(a[2]>=bottom && b[2]<=bottom) {
            tr->fraction=(a[2]-bottom)/(a[2]-b[2]);tr->normal[2]=1;
            tr->end[2]=bottom;tr->hit=rider?2:0;
        }
        return 1;
    }
    if(sill) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(mask==1 && a[2]>b[2] && a[0]==b[0] && a[1]==b[1]) {
            if(a[2]<8 || a[2]>15 || sill==2)tr->startsolid=1;
            else if(b[2]<=8) {
                tr->fraction=(a[2]-8)/(a[2]-b[2]);tr->normal[2]=1;
                tr->end[2]=8;
            }
        }
        if(sill==3 && mask==2 && b[2]<0)tr->contents=-5;
        return 1;
    }
    if(flooded) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        bool deep=a[0]>16;
        if(deep && a[2]<=-888 && flooded!=3)tr->contents=-3;
        if(deep && a[2]>-550 && a[2]<-462 && flooded==4)tr->contents=-5;
        if(a[2]<=b[2] || a[0]!=b[0] || a[1]!=b[1])return 1;
        bool blocked=deep && mask==1 && flooded==2;
        float bottom=deep?(blocked?-8.f:-900.f):0.f;
        if(flooded==5 && !deep)return 1;
        if(a[2]>=bottom && b[2]<=bottom) {
            tr->fraction=(a[2]-bottom)/(a[2]-b[2]);tr->normal[2]=1;
            tr->end[2]=bottom;tr->hit=blocked?3:0;
            if(deep && !blocked && flooded!=3)tr->contents=-3;
        }
        return 1;
    }
    if(station) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(a[2]<=b[2] || a[0]!=b[0] || a[1]!=b[1] || b[2]>0)return 1;
        int hit=a[0]<=48 || a[0]>=816?0:-1;
        if(station==1 && a[0]>432)hit=0;
        for(int i=3;i<world.entities;i++) {
            const auto &car=actors[i];
            if(mask!=1 || car.solid!=4 || car.origin[2]<-1)continue;
            if(std::abs(a[0]-car.origin[0])<=48 && std::abs(a[1]-car.origin[1])<=48)hit=i;
        }
        if(hit>=0) {
            tr->hit=hit;tr->normal[2]=1;tr->fraction=a[2]/(a[2]-b[2]);tr->end[2]=0;
        }
        return 1;
    }
    if(pressure) {
        *tr={};tr->fraction=1;
        std::memcpy(tr->end,b,12);
        if(a[2]>b[2] && a[0]==b[0] && a[1]==b[1]) {
            int hit=mask!=1?0:a[0]<24?2:a[0]<44?0:a[0]<84?3:a[0]<124?4:0;
            float z=hit==3 || hit==4 ? actors[hit].origin[2] : a[0]>=124 ? 32.f:0.f;
            if(a[2]<z)tr->startsolid=1;
            else if(z>=b[2] && !(hit==4 && pressure==2)) {
                tr->fraction=(a[2]-z)/(a[2]-b[2]);tr->hit=hit;tr->normal[2]=1;
                tr->end[2]=z;
                if(hit==4 && pressure==3)tr->contents=-5;
            }
        }
        return 1;
    }
    if(roomPad) {
        *tr={};tr->fraction=1;
        std::memcpy(tr->end,b,12);
        if(a[2]>b[2] && a[0]==b[0] && a[1]==b[1]) {
            bool inside=a[0]>28;
            if(inside && roomPad==2)return 1;
            tr->hit=inside && mask==1?3:0;tr->normal[2]=1;tr->fraction=.5f;
            tr->end[2]=inside?actors[3].origin[2]:0;
        }
        return 1;
    }
    if(gate && mask==1 && a[0]<32 && b[0]>32 && a[1]==0 && b[1]==0) {
        *tr={};tr->hit=3;
        tr->fraction=gate==1?.5f:1;
        tr->startsolid=gate==2;
        return 1;
    }
    if(wind) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(mask==1 && wind==2 && b[2]-a[2]>300)tr->fraction=.3f;
        if(mask==1 && a[2]>b[2] && wind!=3) {
            tr->fraction=.1f;tr->normal[2]=1;
        }
        return 1;
    }
    if(vertical) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,12);
        if(lintel && mask==2 && a[1]<=-64 && b[2]>a[2]+50)tr->fraction=.19f;
        if(mask==1 && vertical>=5 && a[2]>=119 && a[1]<12 && b[0]>25)tr->fraction=0;
        if(vertical==6 && a[1]>36 && a[1]<56 && a[2]>b[2])return 1;
        if(mask==1 && vertical==3 && b[0]>25 && std::abs(b[1])<10 && b[0]>a[0])
            tr->fraction=.3f;
        if(a[2]>b[2] && a[0]==b[0] && a[1]==b[1]) {
            bool inside=std::abs(a[1])<64 || vertical>=3;
            if(vertical==2 && a[1]>-54 && a[1]<-23)return 1;
            if(inside && b[2]>actors[3].origin[2]-24-mins[2])return 1;
            tr->hit=inside && mask==1?3:0;
            tr->normal[2]=1;tr->fraction=.25f;
            tr->end[2]=(inside?actors[3].origin[2]-24:a[2]-25)-mins[2];
        }
        return 1;
    }
    if(liftEdge && mask!=2) {
        *tr={};tr->fraction=1;
        if(a[1]>-48) {
            tr->hit=liftEdge==2?2:3;
            tr->startsolid=1;
            tr->allsolid=b[1]>-48;
        } else if(liftEdge==3 && b[1]<a[1])tr->fraction=.3f;
        else if(b[2]<a[2]) {tr->fraction=.1f;tr->normal[2]=1;}
        return 1;
    }
    if(wetCorner) {
        *tr={};tr->fraction=1;
        tr->contents=wetCorner==2?-5:-3;
        if(mask==1 && a[1]<=0 && b[0]>=24) {
            tr->fraction=.1f;
            tr->normal[0]=-1;
            tr->hit=wetCorner==3?3:0;
        }
        return 1;
    }
    if(airPool) {
        *tr={};tr->fraction=1;
        tr->contents=airPool==3?-3:-1;
        if(airPool>=5 && b[2]<32)
            tr->contents=(airPool==6 && b[0]<23 && b[1]>2)?-5:-3;
        if(mask==1 && airPool==2 && b[1]>12)tr->fraction=.5f;
        if(mask==1 && airPool==4 && a[0]==b[0] && b[1]>12)tr->startsolid=1;
        if(mask==1 && airPool==7 && a[0]==24 && a[1]==0 && b[0]==48)tr->fraction=.65f;
        return 1;
    }
    if(leapPool) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,3*sizeof(float));
        if(mask==1 && a[0]==b[0] && a[2]>b[2] && (a[0]<80 || a[0]>=336)) {
            tr->fraction=.5f;tr->normal[2]=1;
            tr->end[2]=a[0]>=336?(actors[3].source==87?-16.f:-96.f):0.f;
            if(leapPool==4 && a[0]>=336)tr->hit=3;
        }
        if(leapPool==2 && b[2]>42 && mask==1)tr->fraction=.5f;
        if(leapPool==3 && b[0]>=336 && mask==2)tr->contents=-4;
        return 1;
    }
    if(escapePool) {
        *tr={};tr->fraction=1;tr->contents=-1;
        std::memcpy(tr->end,b,3*sizeof(float));
        if(mask==2 && a[1]>-10 && a[2]<-5)
            tr->contents=escapePool==5?-3:escapePool==7?-5:-4;
        if(mask==2 && escapePool==3 && a[1]<-110)tr->contents=-4;
        if(a[2]==0 && b[1]<-200 && b[0]==0) {
            tr->normal[1]=1;tr->fraction=.4f;tr->end[1]=-96;
        }
        if(escapePool==2 && b[2]>a[2])tr->fraction=.5f;
        if(a[2]==58 && b[2]<0 && escapePool!=4) {
            tr->normal[2]=escapePool==8?.4f:1.f;
            tr->fraction=.147f;tr->end[2]=48;
            if(escapePool==6)tr->hit=3;
        }
        return 1;
    }
    if(bridge) {
        if(mask==1 && a[2]>b[2] && b[2]<0 && bridge!=2 &&
            !(bridge==3 && a[1]>30 && a[1]<50)) {
            tr->hit=3;tr->fraction=.1f;tr->normal[2]=1;
            tr->end[0]=a[0];tr->end[1]=a[1];tr->end[2]=0;
        }
        if(bridge==4 && mask==2 && a[1]>38)tr->contents=-5;
        if(bridge==6 && mask==1 && b[1]>48)tr->fraction=.25f;
    }
    if(submerged && mask==1) {
        if(submerged==2 && b[2]>10 && a[0]==0)tr->fraction=.8f;
        if(a[0]==24 && a[2]==12 && b[2]==5) {
            tr->hit=3;tr->fraction=4.f/7;tr->normal[2]=1;
            if(submerged==3)tr->contents=-5;
        }
    }
    if(squadRoom) {
        tr->end[0]=b[0];tr->end[1]=b[1];tr->end[2]=b[2];
        if(mask==1 && b[1]<-16)tr->fraction=.1f;
        if(mask==1 && squadRoom==2 && b[0]>28)tr->fraction=.1f;
        if(mask==2 && squadRoom==3 && b[0]>28)tr->contents=-5;
        if(squadRoom==4 && (a[0]>25.f || a[0]<-25.f))return 1;
    }
    if(lip && mask==2 && b[2]<a[2] && a[0]>11 && a[0]<37 && a[1]<7)return 1;
    if(partition && mask==1 && a[0]==0 && b[0]>18) {tr->hit=2;tr->fraction=.3f;}
    if(stairWall && mask==1) {
        if(a[0]==0 && b[0]==24) {tr->hit=2;tr->startsolid=1;}
        if(a[0]==b[0] && a[2]>b[2]+30) {
            float floor=a[0]<20?8.f:stairWall==2?29.f:24.f;
            if(stairWall==3 && a[0]>6 && a[0]<15)return 1;
            if(stairWall==4 && a[0]>6 && a[0]<15)tr->startsolid=1;
            if(stairWall==5 && a[0]>6 && a[0]<15)tr->contents=-5;
            tr->hit=2;tr->fraction=(a[2]-floor)/(a[2]-b[2]);tr->normal[2]=1;
            tr->end[0]=a[0];tr->end[1]=a[1];tr->end[2]=floor;
        }
        if(stairWall==6 && a[0]<12 && b[0]>=12) {tr->hit=2;tr->fraction=.5f;}
    }
    if(ride && mask==1 && a[2]>0 && b[2]<-50) {
        tr->hit=3;tr->fraction=.02f;tr->normal[2]=1;
    }
    if(ride==2 && a[2]==22 && b[0]==48) {tr->hit=0;tr->fraction=.5f;}
    if(crowd && !mask && b[0]>15 && (!catwalk || a[1]<20)) {tr->hit=2;tr->fraction=.1f;}
    if(flushContact && !mask && b[0]>a[0]+.01f && std::abs(a[1])<48) {
        tr->hit=2;tr->fraction=0;tr->normal[0]=-1;
    }
    if(shoreline && a[2]<12 && b[1]>9) {
        tr->fraction=.1f;tr->normal[1]=-1;
        tr->end[0]=a[0];tr->end[1]=0;
    }
    if(b[2]<a[2] && (room || (shoreline && a[2]>20) ||
       (gap && (a[0]<7 || a[0]>18 || a[1]>6)))) {
        tr->fraction=.25f;tr->normal[2]=1;
    }
    if(hatch && a[2]-b[2]>250 && a[0]>15 && a[0]<33) {
        tr->fraction=.7f;tr->normal[2]=1;
        tr->end[0]=a[0];tr->end[1]=a[1];tr->end[2]=(mask==1 && hatch==2)?0.f:-336.f;
    }
    if(hatch==3 && mask==2 && a[2]<-50 && a[2]==b[2])tr->contents=-5;
    if(parked && a[2]>100 && b[2]<0 && mask!=2) {
        tr->fraction=.94f;tr->normal[2]=1;tr->end[2]=0;
        tr->hit=parked==2 && mask==0?1:3;
    }
    if(parked==3 && mask==2 && a[2]<50 && a[2]==b[2])tr->contents=-4;
    if(bank) {
        tr->contents=mask==2 && a[0]==24 && a[2]==0?-3:-1;
        if(bank>=6 && mask==2 && a[0]==24 && (a[2]<24 || bank==7))
            tr->contents=bank==8 && a[2]==18?-5:-3;
        if(bank==9 && a[2]==0 && b[2]>48)tr->fraction=.1f;
        if(bank==2 && a[2]==0 && b[2]>48)tr->fraction=.3f;
        if(bank==3 && a[2]>48 && b[0]<0)tr->startsolid=1;
        if(bank==4 && mask==2 && a[0]<0)tr->contents=-5;
        if(bank!=5 && b[2]<a[2] && b[0]<0) {
            tr->fraction=.25f;tr->normal[2]=1;
            tr->end[0]=b[0];tr->end[1]=b[1];tr->end[2]=bank>=6?64.f:48.f;
        }
    }
    if(shaft && mask==2 && a[0]<-70 && b[0]>-30)tr->fraction=.5f;
    if(post && b[2]<a[2]) {
        if(a[1]<2)tr->startsolid=1;
        else {tr->fraction=.1f;tr->normal[2]=1;}
    }
    if(pit && b[2]<a[2] && (a[0]>=19 || a[1]<=5)) {
        tr->fraction=.1f;
        tr->normal[2]=1;
    }
    return 1;
}
struct Graph {
    q1_nav_header_t header{0x314e3151,1,7,24,3,2};
    q1_node_t nodes[3]{{{0,0,0},0,1,0},{{24,0,0},1,1,0},{{24,24,0},2,0,0}};
    q1_link_t edges[2]{{1,0,-1,24},{2,0,-1,24}};
    void load(){assert(Q1_NavLoad({this,sizeof *this}));}
};
// A directed path longer than the old hard cut-off. A second seat starts
// part way along it. Expanding one frontier must not erase the other.
static void pursuit() {
    constexpr int n=20003;
    q1_nav_header_t h{0x314e3151,1,7,24,n,n-1};
    std::vector<q1_node_t> nodes(n);
    std::vector<q1_link_t> links(n-1);
    for(int i=0;i<n;i++) {
        nodes[i]={{float(i*24),0,0},i,i+1<n?1:0,0};
        if(i+1<n) links[i]={i+1,0,-1,24};
    }
    const size_t nn=n*sizeof(nodes[0]),ne=(n-1)*sizeof(links[0]);
    std::vector<unsigned char> data(sizeof h+nn+ne);
    std::memcpy(data.data(),&h,sizeof h);
    std::memcpy(data.data()+sizeof h,nodes.data(),nn);
    auto load=[&] {
        std::memcpy(data.data()+sizeof h+nn,links.data(),ne);
        assert(Q1_NavLoad({data.data(),data.size()}));
    };
    load();
    actors[1]={};actors[1].health=100;
    actors[2]=actors[1];actors[2].origin[0]=24*42;
    q1_nav_stats_t stats{};
    int last=0;
    bool done[2]{};
    for(int tick=0;tick<24 && !(done[0] && done[1]);tick++) {
        world.time+=.08f;
        for(int i=0;i<2;i++)if(!done[i]) {
            q1_goal_t goal{};
            q1_usercmd_t cmd{};cmd.forward=321;
            auto dest=nodes[n-1-tick].origin;
            assert(Q1_NavMove(i,dest,0,-1,0,&cmd,&goal));
            Q1_NavStats(&stats);
            assert(stats.expanded-last<=2048 && !stats.failed);
            last=stats.expanded;
            if(goal.status==3) {
                assert(goal.id<0 && !cmd.forward && !cmd.side && !cmd.jump);
                assert(Q1_NavRoute(i,dest,0,-1,&goal) && goal.status==3);
                Q1_NavStats(&stats);
                assert(stats.expanded==last);
            } else {
                assert(goal.status==1 && cmd.forward>0 && goal.id>42*i && goal.id<=42*i+4);
                done[i]=true;
            }
        }
    }
    assert(done[0] && done[1] && stats.searches==2);
    puts("two long directed paths, moving target, bounded work OK");
    links[n-2].flags=Q1_HAZARD;
    load();
    q1_goal_t goal{};
    auto end=nodes.back().origin;
    int tries=0;
    do {
        world.time+=.08f;
        if(!Q1_NavRoute(0,end,0,-1,&goal))break;
        assert(goal.status==3 && ++tries<20);
    } while(true);
    Q1_NavStats(&stats);
    assert(tries>0 && goal.status==-2 && stats.failed==1);
    Q1_NavRelease(0);
    assert(Q1_NavRoute(0,end,Q1_HAZARD,-1,&goal) && goal.status==3);
    actors[1].health=0;
    assert(!Q1_NavRoute(0,end,Q1_HAZARD,-1,&goal));
    actors[1].health=100;
    assert(Q1_NavRoute(0,nodes[2].origin,0,-1,&goal) && goal.id==2);
    puts("exhausted frontier, hazard and death cancellation OK");
}
int main(){
    std::setvbuf(stdout,nullptr,_IONBF,0);
    {
        int fp=100;
        assert(!Q1_ProtectHit(0,0,&fp,30) && !Q1_ProtectHit(4,0,&fp,30) && fp==100);
        assert(Q1_ProtectHit(1,0,&fp,30)==12 && fp==70);
        assert(Q1_ProtectHit(2,0,&fp,30)==18 && fp==55);
        assert(Q1_ProtectHit(3,0,&fp,30)==24 && fp==47);
        assert(Q1_ProtectHit(2,1,&fp,30)==18 && fp==39);
        assert(Q1_ProtectHit(2,0,&fp,100)==46 && fp==0);
        assert(!Q1_ProtectHit(3,0,&fp,100));
        fp=150;
        assert(Q1_ProtectHit(1,0,&fp,600)==40 && fp==50);
        assert(!Q1_ProtectHit(1,0,&fp,1) && fp==50);
        puts("JA Protect ranks, partial Force, boon and per-hit cap OK");
    }
    world.entities=4;world.time=1;
    auto &bot=actors[1];
    bot.health=100;
    {
        // The touch volume can begin in front of the encoded entrance.
        // A stale walk to that entrance leads straight into the return pad.
        struct Hall {
            q1_nav_header_t header{0x314e3151,1,7,24,4,3};
            q1_node_t nodes[4]{{{0,0,0},0,1,0},{{48,0,0},1,1,0},
                               {{216,0,0},2,1,0},{{264,0,0},3,0,0}};
            q1_link_t edges[3]{{1,0,-1,48},{2,0,-1,168},{3,0,-1,48}};
        } g;
        assert(Q1_NavLoad({&g,sizeof g}));
        q1_goal_t goal{};
        assert(Q1_NavRoute(0,g.nodes[3].origin,0,-1,&goal) && goal.id==1);
        bot.origin[0]=216;world.time+=.08f;
        assert(Q1_NavRoute(0,g.nodes[3].origin,0,1,&goal) && goal.id==3);
        bot.origin[0]=0;
        puts("early portal traversal discards the old approach OK");
    }
    {
        struct AirGate {
            q1_nav_header_t header{0x314e3151,1,7,24,2,1};
            q1_node_t nodes[2]{{{0,0,0},0,1,0},{{600,0,0},1,0,0}};
            q1_link_t edge{1,Q1_TELEPORT|Q1_DROP,72,379};
        } g;
        auto &portal=actors[2],&landing=actors[3];
        portal.id=2;portal.source=72;portal.solid=1;portal.classname="trigger_teleport";
        portal.target="gate";portal.origin[0]=24;
        landing.id=3;landing.source=73;landing.classname="info_teleport_destination";
        landing.targetname="gate";landing.origin[0]=608;landing.origin[2]=331;
        q1_goal_t goal{};
        auto route=[&](int check,int flags) {
            airGate=check;
            assert(Q1_NavLoad({&g,sizeof g}));
            return Q1_NavRoute(0,g.nodes[1].origin,flags,-1,&goal)!=0;
        };
        assert(!route(1,0)); // never chase enemies into a long fall
        assert(!route(2,Q1_FOLLOW_DROP) && !route(3,Q1_FOLLOW_DROP));
        landing.targetname="elsewhere";
        assert(!route(1,Q1_FOLLOW_DROP));
        landing.targetname="gate";
        assert(route(4,Q1_FOLLOW_DROP) && goal.status==4);
        airGate=1;world.time+=.1f;
        assert(Q1_NavRoute(0,g.nodes[1].origin,Q1_FOLLOW_DROP,-1,&goal) &&
               goal.status==1 && goal.point[0]==24);
        actors[2]={};actors[3]={};airGate=0;
        puts("airborne portal requires clear floor, live target, safe column and unoccupied arrival OK");
    }
    {
        struct Sill {
            q1_nav_header_t header{0x314e3151,1,7,24,2,0};
            q1_node_t nodes[2]{{{0,0,0},0,0,0},{{120,0,0},0,0,0}};
        } g;
        world.entities=5;
        auto &d=actors[2];
        d.id=2;d.source=75;d.classname="door";d.solid=4;d.targetname="trap";
        d.mins[0]=52;d.maxs[0]=68;d.mins[1]=-64;d.maxs[1]=64;d.mins[2]=64;d.maxs[2]=176;
        for(int i=3;i<=4;++i) {
            auto &plate=actors[i];
            plate.id=i;plate.source=73+i;plate.classname="trigger_multiple";plate.solid=1;plate.target="trap";
            plate.mins[0]=i==3?28.f:88.f;plate.maxs[0]=plate.mins[0]+4;
            plate.mins[1]=-64;plate.maxs[1]=64;plate.mins[2]=-8;plate.maxs[2]=40;
        }
        q1_goal_t goal{};
        auto next=[&](int flags) {
            world.time+=.1f;
            return Q1_NavRoute(0,g.nodes[1].origin,flags,-1,&goal)!=0;
        };
        auto reload=[&](int check) {
            movingGate=check;
            assert(Q1_NavLoad({&g,sizeof g}));
            return next(Q1_FOLLOW_DROP);
        };
        assert(!reload(4));
        actors[3].target="other";
        assert(!reload(1));
        actors[3].target="trap";
        assert(Q1_NavLoad({&g,sizeof g}) && !next(0));
        assert(reload(1) && goal.status==2 && goal.point[0]==22);
        world.entities=6;
        actors[5].health=80;actors[5].origin[0]=120;
        assert(Q1_NavCrossingSill(0,4));
        actors[5].origin[0]=5;
        assert(!Q1_NavCrossingSill(0,4));
        actors[5]={};world.entities=5;
        bot.origin[0]=22;
        d.origin[2]=-88;d.velocity[2]=-200;
        assert(next(Q1_FOLLOW_DROP) && goal.status==2 && !goal.point[1]);
        d.velocity[2]=0;
        for(int state:{2,3}) {
            movingGate=state;
            assert(next(Q1_FOLLOW_DROP) && goal.status==2 && !goal.point[1]);
        }
        movingGate=1;
        assert(next(Q1_FOLLOW_DROP) && goal.status==2 && goal.point[1]==16);
        bot.origin[1]=16;
        assert(next(Q1_FOLLOW_DROP) && goal.status==1 && goal.point[0]>120 && goal.point[1]==16);
        actors[2]={};actors[3]={};actors[4]={};movingGate=0;world.entities=4;
        bot.origin[0]=bot.origin[1]=0;
        puts("paired pressure gate checks stationary cutout, both margins and clear footing OK");
    }
    {
        struct Pool {
            q1_nav_header_t header{0x314e3151,1,7,24,2,0};
            q1_node_t nodes[2]{{{0,0,0},0,0,Q1_SWIM},{{0,72,396},0,0,0}};
        } g;
        world.entities=8;bot.id=1;bot.mins[2]=-24;water=2;
        bot.mins[0]=bot.mins[1]=-16;bot.maxs[0]=bot.maxs[1]=16;bot.maxs[2]=32;
        auto &car=actors[2];
        car.id=2;car.source=71;car.classname="train";car.solid=4;car.targetname="lift";car.target="b";
        car.mins[0]=-72;car.maxs[0]=72;car.mins[1]=-32;car.maxs[1]=32;
        car.mins[2]=-40;car.maxs[2]=-24;car.origin[2]=-100;
        const char *names[]={"a","b","c","d"};
        for(int i=0;i<4;i++) {
            auto &c=actors[i+3];
            c.id=i+3;c.source=72+i;c.classname="path_corner";c.solid=1;
            c.targetname=names[i];c.target=names[(i+1)%4];
            c.origin[0]=-72;c.origin[1]=i<2?-32.f:88.f;c.origin[2]=i==1 || i==2?344.f:-140.f;
        }
        auto &trigger=actors[7];
        trigger.id=7;trigger.source=76;trigger.classname="trigger_once";trigger.target="lift";
        trigger.solid=1;
        for(int k=0;k<3;k++) {trigger.mins[k]=-36;trigger.maxs[k]=36;}
        q1_goal_t goal{};
        auto tryRoute=[&](int test) {
            poolCar=test;
            assert(Q1_NavLoad({&g,sizeof g}));
            return Q1_NavRoute(0,g.nodes[1].origin,Q1_FOLLOW_DROP,-1,&goal)!=0;
        };
        assert(!tryRoute(2) && !tryRoute(3)); // harmful liquid, blocked shaft
        actors[6].target="missing";
        assert(!tryRoute(1));
        actors[6].target="a";trigger.target="other";
        assert(!tryRoute(1));
        trigger.target="lift";
        assert(tryRoute(1) && goal.source==71 && (goal.link&Q1_PLATFORM));
        trigger.solid=0;car.velocity[2]=150;car.target="c";
        bot.origin[2]=car.origin[2]=226;bot.flags=512;water=0;
        assert(tryRoute(1) && goal.source==71 && Q1_NavOnTrain(0,1));
        poolCar=0;world.entities=4;
        for(auto &e:actors)e={};
        bot.health=100;
        puts("pool train needs real corners, water, clearance and activation, restores riders OK");
    }
    {
        Graph g;
        g.nodes[1]={{432,0,-64},1,1,0};
        g.nodes[2]={{456,0,-64},2,0,0};
        g.edges[0].to=0;
        auto &deck=actors[2];
        deck.id=2;deck.source=45;deck.classname="door";deck.solid=4;deck.targetname="slide";
        deck.mins[0]=368;deck.maxs[0]=496;deck.mins[1]=-168;deck.maxs[1]=168;
        deck.mins[2]=-104;deck.maxs[2]=-96;
        bot={};bot.health=100;bot.id=1;bot.flags=512;bot.mins[2]=-24;bot.maxs[2]=32;
        q1_goal_t goal{};
        auto route=[&](int state,int flags=Q1_FOLLOW_DROP) {
            slider=state;g.load();
            return Q1_NavRoute(0,g.nodes[2].origin,flags,-1,&goal);
        };
        assert(!route(1));
        deck.origin[0]=-120;deck.velocity[0]=-20;assert(!route(1));
        deck.velocity[0]=0;
        assert(!route(1,0) && !route(2) && !route(3) && !route(4));
        assert(route(1) && goal.source==45 && goal.link==Q1_DROP);
        bot.origin[0]=68;bot.velocity[0]=270;
        assert(Q1_NavRoute(0,g.nodes[2].origin,Q1_FOLLOW_DROP,goal.id,&goal) && goal.link==Q1_JUMP);
        slider=0;Q1_NavClear();deck={};bot={};bot.health=100;
        puts("bridge jump needs water, headroom, extended support and a run-up OK");
    }
    {
        Graph g;
        g.nodes[1]={{48,0,-900},1,1,Q1_SWIM};
        g.nodes[2]={{96,0,-900},2,0,Q1_SWIM};
        g.edges[0]={1,Q1_DROP|Q1_SWIM|Q1_PLATFORM|Q1_DIVE,65,1250};
        g.edges[1]={2,Q1_SWIM,-1,48};
        auto &button=actors[2],&lid=actors[3];
        button.id=2;button.source=60;button.classname="func_button";button.solid=4;button.target="release";
        lid.id=3;lid.source=65;lid.classname="door";lid.solid=4;lid.targetname=button.target;
        lid.mins[0]=-16;lid.maxs[0]=176;lid.mins[1]=-88;lid.maxs[1]=88;
        lid.mins[2]=-40;lid.maxs[2]=-32;lid.origin[0]=128;
        bot.flags=512;bot.id=1;bot.mins[2]=-24;bot.maxs[2]=32;
        q1_goal_t goal{};q1_usercmd_t cmd{};
        auto route=[&](int state) {
            flooded=state;g.load();
            return Q1_NavRoute(0,g.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal);
        };
        assert(!route(2) && !route(3) && !route(4) && !route(5));
        lid.velocity[0]=15;assert(!route(1));lid.velocity[0]=0;
        button.target="unrelated";assert(!route(1));button.target=lid.targetname;
        assert(route(1) && goal.source==65 && (goal.link&Q1_FOLLOW_DROP));
        assert(Q1_NavMove(0,g.nodes[2].origin,Q1_FOLLOW_DROP,-1,0,&cmd,&goal));
        assert(cmd.forward>0 && !cmd.up && !cmd.jump);
        flooded=2;
        assert(!Q1_NavRoute(0,g.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal));
        flooded=1;g.load();
        assert(!Q1_NavRoute(0,g.nodes[2].origin,0,-1,&goal));
        bot.origin[0]=48;bot.origin[2]=-900;
        Q1_NavRelease(0);
        assert(!Q1_NavRoute(0,g.nodes[0].origin,Q1_FOLLOW_DROP,-1,&goal));
        puts("wet hatch requires switch, fixed bank, open column and water landing OK");
        Q1_NavClear();flooded=0;button={};lid={};bot={};bot.health=100;
    }
    {
        constexpr int mark=Q1_PLATFORM|Q1_DROP,ride=Q1_PLATFORM|Q1_JUMP;
        struct Pair {
            q1_nav_header_t header{0x314e3151,1,7,24,4,3};
            q1_node_t nodes[4]{{{0,0,0},0,1,0},{{96,0,0},1,1,mark},
                               {{384,0,0},2,1,mark},{{480,0,0},3,0,0}};
            q1_link_t edges[3]{{1,ride,71,5200},{2,ride|Q1_STEP,72,1},{3,mark|Q1_STEP,71,1}};
        } g;
        world.entities=5;
        station=1;bot.flags=512;bot.mins[2]=-24;bot.id=1;
        actors[2]=bot;actors[2].id=2;actors[2].origin[0]=96;
        auto &car=actors[3],&other=actors[4];
        car.id=3;car.source=71;car.classname="train";car.solid=4;car.targetname="start";
        car.origin[0]=96;
        car.mins[0]=car.mins[1]=-48;car.maxs[0]=car.maxs[1]=48;
        car.mins[2]=-40;car.maxs[2]=-24;
        other=car;other.id=4;other.source=72;other.origin[0]=384;
        assert(Q1_NavLoad({&g,sizeof g}));
        assert(Q1_NavOnTrain(0,1) && !Q1_NavOnTrain(-1,1) && !Q1_NavOnTrain(0,0));
        q1_usercmd_t cmd{};q1_goal_t goal{};
        auto steer=[&](const float *p) {
            world.time+=.1f;cmd={};cmd.attack=1;cmd.impulse=101;
            return Q1_NavMove(0,p,Q1_FOLLOW_DROP,-1,1,&cmd,&goal);
        };
        auto end=g.nodes[3].origin;
        moverWait=.3f;
        assert(steer(end) && goal.status==4 && !cmd.forward);
        moverWait=3;
        assert(steer(end) && goal.point[0]==96 && goal.source==71 && !cmd.attack && !cmd.impulse);
        bot.origin[0]=96;
        assert(steer(end) && !cmd.forward && !cmd.side && cmd.attack);
        bot.origin[0]=car.origin[0]=189;car.velocity[0]=100;
        Q1_NavRelease(0);
        assert(steer(g.nodes[0].origin) && goal.source==71 && goal.point[0]==189 && !cmd.jump);
        bot.origin[0]=car.origin[0]=384;other.origin[0]=96;car.velocity[0]=0;
        assert(steer(end) && goal.point[0]==480 && cmd.forward>0);
        bot.origin[0]=0;
        Q1_NavRelease(0);
        assert(steer(end) && goal.source==72 && goal.point[0]==96);
        other.targetname="different";
        assert(Q1_NavLoad({&g,sizeof g}));
        assert(!Q1_NavOnTrain(0,1) && !Q1_NavRoute(0,end,0,-1,&goal));
        puts("paired train timing, alternate car, mid-turn restore and target identity OK");

        struct Transfer {
            q1_nav_header_t header{0x314e3151,1,7,24,8,7};
            q1_node_t nodes[8]{{{0,0,0},0,1,0},{{96,0,0},1,1,mark},
                               {{384,0,0},2,1,mark},{{480,0,0},3,1,mark},
                               {{480,-32,0},4,1,mark},{{576,-32,0},5,1,mark},
                               {{768,-32,0},6,1,mark},{{864,-32,0},7,0,0}};
            q1_link_t edges[7]{{1,ride,71,9600},{2,ride|Q1_STEP,71,1},{3,mark|Q1_STEP,73,1},
                              {4,mark|Q1_STEP,73,1},{5,ride,72,1},{6,ride|Q1_STEP,72,1},{7,mark|Q1_STEP,72,1}};
        } t;
        world.entities=6;station=2;
        auto &pad=actors[5];
        pad=car;pad.id=5;pad.source=73;pad.classname="door";
        pad.origin[0]=480;pad.origin[1]=-16;pad.origin[2]=-128;
        other.targetname=car.targetname;other.origin[0]=576;other.origin[1]=-32;
        car.origin[0]=96;
        end=t.nodes[7].origin;
        assert(Q1_NavLoad({&t,sizeof t}));
        moverWait=0;
        assert(steer(end) && goal.status==4 && !cmd.forward);
        moverWait=3;
        assert(steer(end) && goal.point[0]==96);
        bot.origin[0]=car.origin[0]=384;
        assert(steer(end) && goal.point[0]==384 && !cmd.forward);
        pad.origin[2]=0;
        assert(steer(end) && goal.point[0]==480 && cmd.forward>0);
        bot.origin[0]=480;
        Q1_NavRelease(0);
        assert(steer(end) && goal.point[1]==-32);
        bot.origin[1]=-32;
        assert(steer(end) && goal.source==72 && goal.point[0]==576);
        bot.origin[0]=other.origin[0]=768;
        assert(steer(end) && goal.point[0]==864);
        pad.targetname="different";
        assert(Q1_NavLoad({&t,sizeof t}));
        assert(!Q1_NavOnTrain(0,1));
        puts("two shuttles require both dwell windows and a supported transfer OK");
        Q1_NavClear();station=0;moverWait=0;world.entities=4;world.time=1;
        pad={};car={};other={};actors[2]={};bot={};bot.health=100;
    }
    {
        struct Detour {
            q1_nav_header_t header{0x314e3151,1,7,24,3,3};
            q1_node_t nodes[3]{{{0,0,0},0,2,0},{{0,96,0},2,1,0},{{96,0,0},3,0,0}};
            q1_link_t edges[3]{{2,Q1_DOOR,141,96},{1,0,-1,96},{2,0,-1,136}};
        } g;
        auto &door=actors[3];
        door.id=3;door.source=141;door.solid=4;door.classname="door";door.targetname="remote";
        auto route=[&](int expected){
            assert(Q1_NavLoad({&g,sizeof g}));
            q1_goal_t goal{};
            assert(Q1_NavRoute(0,g.nodes[2].origin,0,-1,&goal) && goal.id==expected);
        };
        gate=1;route(1);
        gate=2;route(1);
        gate=0;route(2);
        gate=1;door.velocity[2]=100;route(2);
        door.velocity[2]=0;door.targetname="";route(2);
        door.targetname="remote";g.edges[1].flags=Q1_HAZARD;route(2);
        door={};gate=0;
        puts("locked remote gate, open, moving, touch and only route OK");
    }
    {
        auto &car=actors[3],&pad=actors[2];
        car.id=3;car.source=71;car.classname="door";car.targetname="lift";car.solid=4;
        car.mins[0]=0;car.maxs[0]=192;car.mins[1]=-96;car.maxs[1]=96;
        car.mins[2]=-40;car.maxs[2]=136;
        pad.id=2;pad.source=72;pad.classname="trigger_multiple";pad.target="lift";pad.solid=1;
        pad.mins[0]=40;pad.maxs[0]=152;pad.mins[1]=-40;pad.maxs[1]=40;
        pad.mins[2]=-152;pad.maxs[2]=8;
        Graph g;
        g.nodes[1].origin[0]=96;g.nodes[1].origin[2]=-320;
        g.nodes[2].origin[0]=96;g.nodes[2].origin[1]=72;g.nodes[2].origin[2]=-320;
        g.edges[0]={1,Q1_DOOR|Q1_PLATFORM|Q1_DROP,71,990};
        g.edges[1].cost=72;
        bot.flags=512;
        const auto dest=g.nodes[2].origin;
        q1_goal_t goal{};
        roomPad=2;g.load();
        assert(Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal) &&
               (goal.status==4 || goal.point[0]<=-20));
        roomPad=1;world.time+=.1f;
        assert(Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal) && goal.status==1 &&
               goal.point[0]==96 && goal.point[2]==0);
        bot.origin[0]=96;bot.origin[2]=car.origin[2]=-130;car.velocity[2]=-200;
        world.time+=.7f;
        assert(Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal) && goal.status==4);
        bot.origin[2]=car.origin[2]=-276;car.velocity[2]=0;
        world.time+=.9f;
        assert(Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal) && goal.id==2);
        bot={};bot.health=100;
        pad.solid=0;g.load();
        assert(!Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal));
        roomPad=0;car={};pad={};world.time=1;
        puts("lowering room waits for deck, rides, exits above sample, needs pad OK");
    }
    {
        world.entities=5;
        auto &pad=actors[2],&first=actors[3],&second=actors[4];
        pad.id=2;pad.source=40;pad.classname="func_button";pad.solid=4;pad.target="stairs";
        pad.mins[0]=pad.mins[1]=-20;pad.maxs[0]=pad.maxs[1]=20;
        pad.mins[2]=-48;pad.maxs[2]=-24;
        first.id=3;first.source=41;first.classname="door";first.solid=4;first.targetname="stairs";
        second=first;second.id=4;second.source=42;
        Graph g;
        g.nodes[1]={{144,0,32},1,1,0};
        g.nodes[2]={{192,0,32},2,0,0};
        g.edges[0]={1,Q1_PLATFORM|Q1_STEP,40,352};
        g.edges[1].cost=48;
        pressure=1;bot.flags=512;g.load();
        auto expect=[&](int status) {
            q1_goal_t goal{};
            world.time+=.2f;
            assert(Q1_NavRoute(0,g.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal));
            assert(goal.status==status && goal.link==(Q1_STEP|Q1_PLATFORM));
            assert(goal.point[0]==(status==4 ? 0 : 144));
        };
        expect(4);
        first.origin[2]=16;second.origin[2]=32;
        second.velocity[2]=32;expect(4);
        second.velocity[2]=0;second.targetname="other";expect(4);
        second.targetname="stairs";pressure=2;expect(4);
        pressure=3;expect(4);
        pressure=1;expect(1);
        bot.origin[0]=144;bot.origin[2]=32;world.time+=.8f;
        q1_goal_t goal{};
        assert(Q1_NavRoute(0,g.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal) && goal.id==2);
        bot={};bot.health=100;
        pad.health=30;g.load();
        assert(!Q1_NavRoute(0,g.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal));
        pressure=0;pad={};first={};second={};world.entities=4;world.time=1;
        puts("pressure stairs require two stationary matched steps and safe support OK");
    }
    {
        auto &jet=actors[3];
        jet.id=3;jet.source=80;jet.classname="trigger_push";jet.solid=1;
        jet.mins[0]=jet.mins[1]=-54;jet.maxs[0]=jet.maxs[1]=54;
        jet.mins[2]=56;jet.maxs[2]=402;
        Graph well;
        well.nodes[1]={{96,0,440},1,1,0};
        well.nodes[2]={{168,0,440},2,0,0};
        well.edges[0]={1,Q1_PUSH|Q1_JUMP,80,560};
        bot.flags=512;bot.mins[2]=-24;
        wind=1;
        q1_goal_t goal{};q1_usercmd_t cmd{};
        auto move=[&]() {
            cmd={};
            return Q1_NavMove(0,well.nodes[2].origin,0,-1,0,&cmd,&goal);
        };
        for(int mode=2;mode<=4;mode++) {
            wind=mode;
            jet.solid=mode==4?0:1;
            well.load();
            assert(!move() && !cmd.jump);
        }
        wind=1;jet.solid=1;well.load();
        assert(move() && cmd.jump && goal.source==80 && goal.point[2]>402);
        bot.origin[2]=96;bot.flags=0;bot.velocity[2]=750;
        assert(move() && !cmd.jump && goal.point[0]==0);
        bot.origin[2]=433;
        assert(move() && !cmd.jump && goal.point[0]==96 && cmd.forward>0);
        bot.origin[0]=96;bot.origin[2]=440;bot.flags=512;bot.velocity[2]=0;
        assert(move() && goal.point[0]==168 && !cmd.jump);
        Q1_NavClear();wind=0;bot={};bot.health=100;jet={};
        puts("vertical push requires trigger, open column and support, jump then steer OK");
    }
    {
        world.entities=5;
        auto &car=actors[3],&panel=actors[4];
        car.id=3;car.source=72;car.solid=4;car.classname="door";car.targetname="up";
        car.mins[0]=-56;car.maxs[0]=56;car.mins[1]=-64;car.maxs[1]=64;
        car.mins[2]=-32;car.maxs[2]=-24;
        panel.id=4;panel.source=73;panel.solid=4;panel.classname="func_button";panel.target="up";
        panel.origin[0]=-64;panel.origin[2]=16;
        Graph g;
        g.nodes[0].origin[1]=-120;
        g.nodes[1]={{0,120,272},1,1,0};
        g.nodes[2]={{0,172,272},2,0,0};
        g.edges[0]={1,Q1_PLATFORM,72,1776};
        bot.flags=512;bot.mins[2]=-24;bot.origin[1]=-92;
        actors[2]=bot;actors[2].id=2;actors[2].origin[1]=-24;
        vertical=1;lintel=true;g.load();
        q1_usercmd_t cmd{};q1_goal_t goal{};
        auto approach=[&]() {
            world.time+=.1f;
            Q1_NavMove(0,actors[2].origin,Q1_FOLLOW_DROP,-1,0,&cmd,&goal);
            return goal.link==Q1_PLATFORM && goal.point[1]<bot.origin[1];
        };
        assert(approach() && cmd.forward>0 && !cmd.jump);
        float waiting[3]={};
        assert(Q1_NavEscort(0,1,2,90,waiting) && waiting[1]<bot.origin[1]);
        lintel=false;assert(!approach());
        lintel=true;panel.target="unused";assert(!approach());
        world.entities=6;
        auto &relay=actors[5];
        relay.id=5;relay.solid=1;relay.source=74;relay.classname="trigger_multiple";
        relay.targetname="call";relay.target="up";panel.target="call";
        g.load();assert(approach());
        relay.target="elsewhere";assert(!approach());
        relay.target="up";relay.classname="trigger_once";g.load();assert(!approach());
        relay={};world.entities=5;
        panel.target="up";g.load();
        puts("only an intact repeatable panel relay can call the lift OK");
        panel.target="up";actors[2].origin[2]=272;assert(!approach());
        car.origin[2]=272;assert(approach());
        car.origin[2]=0;
        actors[2].origin[2]=0;bot.origin[1]=-25;assert(!approach());
        lintel=false;vertical=0;world.entities=4;
        actors[2]={};car={};panel={};bot={};bot.health=100;
        puts("button lift holds followers clear only under a blocked approach ceiling OK");
    }
    {
        Graph shaft;
        auto &train=actors[3];
        train.id=3;train.source=71;train.solid=4;train.classname="train";
        train.mins[0]=-96;train.maxs[0]=96;train.mins[1]=-64;train.maxs[1]=64;
        train.mins[2]=-96;train.maxs[2]=-24;
        shaft.nodes[0].origin[1]=-120;
        shaft.nodes[1]={{0,120,392},1,1,0};
        shaft.nodes[2]={{0,-120,192},2,0,0};
        shaft.edges[0]={1,Q1_PLATFORM,71,4200};
        shaft.edges[1]={2,Q1_PLATFORM,71,3240};
        bot.flags=512;bot.mins[2]=-24;bot.origin[1]=-120;
        actors[2]=bot;actors[2].origin[1]=-32;
        vertical=1;
        shaft.load();
        float waiting[3]={};
        for(float yaw:{-70.f,0.f,130.f}) {
            assert(Q1_NavEscort(0,1,2,yaw,waiting));
            assert(waiting[1]<=-120 && !waiting[0]);
        }
        q1_goal_t goal{};
        auto go=[&]() {
            world.time+=.1f;
            assert(Q1_NavRoute(0,shaft.nodes[1].origin,Q1_FOLLOW_DROP,-1,&goal));
            assert(goal.source==71 && goal.link==Q1_PLATFORM);
        };
        moverWait=.3f;go();assert(goal.status==4);
        moverWait=2;train.velocity[2]=80;go();assert(goal.status==4);
        train.velocity[2]=0;vertical=2;go();assert(goal.status==4);
        vertical=1;go();assert(goal.status==1 && goal.point[1]==0);
        bot.origin[1]=0;go();assert(goal.status==4);
        bot.origin[2]=train.origin[2]=192;go();assert(goal.status==4);
        bot.origin[2]=train.origin[2]=392;train.velocity[2]=20;go();assert(goal.status==4);
        train.velocity[2]=0;moverWait=.5f;go();assert(goal.status==4);
        moverWait=2;go();assert(goal.status==1 && goal.point[1]==120);
        Q1_NavRelease(0);
        // The large room has a raised rim. Its actual support is 24
        // below the upper bound. Walk around a pillar during descent.
        train.classname="door";train.velocity[2]=-10;
        train.origin[2]=0;train.mins[2]=-560;train.maxs[2]=0;
        train.mins[0]=train.mins[1]=-192;train.maxs[0]=train.maxs[1]=192;
        bot.origin[2]=24;
        float leader[3]={134,0,0};
        vertical=3;
        assert(Q1_NavRoute(0,leader,Q1_FOLLOW_DROP,-1,&goal));
        assert(goal.source==71 && goal.link==(Q1_DOOR|Q1_PLATFORM) &&
               std::abs(goal.point[1])>10 && goal.point[2]==.5f);
        vertical=4;
        assert(Q1_NavRoute(0,leader,Q1_FOLLOW_DROP,-1,&goal));
        assert(goal.source==71 && goal.point[0]==104 && goal.point[1]==0);
        train.velocity[2]=-80;
        assert(!Q1_NavRoute(0,leader,Q1_FOLLOW_DROP,-1,&goal) || goal.link!=(Q1_DOOR|Q1_PLATFORM));
        puts("vertical train formation, dwell, missing deck, stops and descending room OK");
        Q1_NavClear();vertical=0;moverWait=0;world.time=1;
        bot={};bot.health=100;actors[2]={};train={};
    }
    {
        struct Landing {
            q1_nav_header_t header{0x314e3151,1,7,24,3,3};
            q1_node_t nodes[3]{{{0,0,0},0,2,0},{{0,72,0},2,1,0},{{96,-96,0},3,0,0}};
            q1_link_t edges[3]{{2,Q1_JUMP,-1,275},{1,0,-1,80},{2,0,-1,218}};
        } landing;
        q1_goal_t goal{};
        assert(Q1_NavLoad({&landing,sizeof landing}));
        assert(Q1_NavRoute(0,landing.nodes[2].origin,0,-1,&goal));
        assert(goal.id==1 && !goal.link);
        landing.edges[2].flags=Q1_HAZARD;
        assert(Q1_NavLoad({&landing,sizeof landing}));
        assert(Q1_NavRoute(0,landing.nodes[2].origin,0,-1,&goal));
        assert(goal.id==2 && goal.link==Q1_JUMP);
        Q1_NavClear();
        puts("prefer an open level walk off the deck and keep a necessary jump OK");
    }
    {
        // A step can be the shortest route in the baked graph while a
        // swimmer hits its lip. The alternate lane rejoins after the step.
        constexpr int dive=Q1_SWIM|Q1_DIVE;
        struct Lanes {
            q1_nav_header_t header{0x314e3151,1,7,24,5,5};
            q1_node_t nodes[5]{{{0,0,0},0,2,dive},{{24,0,0},2,1,dive},
                {{24,24,0},3,1,dive},{{48,0,12},4,1,dive},{{72,0,48},5,0,Q1_SWIM}};
            q1_link_t edges[5]{{1,dive,-1,24},{2,dive,-1,34},{3,dive|Q1_STEP,-1,30},
                {3,dive,-1,38},{4,Q1_SWIM,-1,46}};
        } lanes;
        airPool=7;water=3;
        float air[3]{};
        assert(Q1_NavLoad({&lanes,sizeof lanes}));
        assert(Q1_NavAir(0,air) && air[0]==72 && air[2]==48);
        lanes.edges[3].flags|=Q1_HAZARD;
        assert(Q1_NavLoad({&lanes,sizeof lanes}));
        assert(!Q1_NavAir(0,air));
        airPool=water=0;Q1_NavClear();
        puts("air search rejects a clipped step and keeps an alternate submerged lane OK");
    }
    {
        Graph pool;
        pool.nodes[0].flags=pool.nodes[1].flags=Q1_SWIM|Q1_DIVE;
        pool.nodes[2].flags=Q1_SWIM;
        pool.edges[0].flags=Q1_SWIM|Q1_DIVE;
        pool.edges[1].flags=Q1_SWIM;
        pool.load();
        water=3;
        float target[3]{};
        for(airPool=1;airPool<=4;++airPool)
            assert(bool(Q1_NavAir(0,target))==(airPool==1));
        assert(target[0]==24 && target[1]==24);
        airPool=1;water=2;
        assert(!Q1_NavAir(0,target));
        water=3;
        assert(!Q1_NavAir(-1,target) && !Q1_NavAir(0,nullptr));
        pool.nodes[2].origin[2]=32;
        for(airPool=5;airPool<=6;airPool++) {
            pool.load();
            q1_usercmd_t stroke{};
            q1_goal_t goal{};
            assert(Q1_NavAir(0,target));
            assert(Q1_NavMove(0,target,0,-1,0,&stroke,&goal));
            if(airPool==5) {
                assert(stroke.up>210 && !stroke.jump && goal.point[2]==32);
                assert(std::abs(std::hypot(stroke.forward,stroke.up)-320.f)<.1f);
            } else assert(stroke.up==0 && goal.point[1]==0);
        }
        pool.nodes[2].origin[2]=0;
        airPool=1;
        pool.edges[1].flags|=Q1_HAZARD;
        pool.load();
        assert(!Q1_NavAir(0,target));
        airPool=water=0;
        Q1_NavClear();
        puts("submerged detour checks live obstruction, headroom, air and hazards OK");
    }
    {
        Graph pool;
        pool.nodes[0].flags=pool.nodes[1].flags=Q1_SWIM|Q1_DIVE;
        pool.edges[0].flags=Q1_SWIM|Q1_DIVE;
        water=3;
        for(wetCorner=1;wetCorner<=3;++wetCorner) {
            q1_usercmd_t cmd{};
            q1_goal_t goal{};
            pool.load();
            assert(Q1_NavMove(0,pool.nodes[1].origin,0,-1,0,&cmd,&goal));
            assert(cmd.forward>0 && !cmd.jump);
            assert((goal.point[1]>0 && cmd.angles[1]>80)==(wetCorner==1));
        }
        wetCorner=water=0;
        Q1_NavClear();
        puts("swimmer clears a tight corner only in water and only beside a static wall OK");
    }
    {
        q1_usercmd_t cmd{};
        q1_goal_t goal{};
        bot.mins[2]=-24;water=2;
        for(escapePool=1;escapePool<=8;++escapePool) {
            const bool expected=escapePool==1 || escapePool==7;
            assert(bool(Q1_NavEscape(0,&cmd,&goal))==expected);
            if(expected) {
                assert(goal.id==-1 && goal.link==Q1_SWIM && goal.point[1]<-96 && goal.point[2]==48);
                assert(cmd.forward>0 && cmd.up>0 && !cmd.jump);
            }
        }
        escapePool=1;water=0;
        assert(!Q1_NavEscape(0,&cmd,&goal));
        assert(!Q1_NavEscape(-1,&cmd,&goal));
        escapePool=0;
        puts("damaging liquid escape requires clear headroom and dry static support OK");
    }
    {
        Graph jumps;
        jumps.nodes[1].origin[0]=jumps.nodes[2].origin[0]=384;
        jumps.nodes[1].origin[2]=jumps.nodes[2].origin[2]=-96;
        jumps.edges[0]={1,Q1_FORCEJUMP|Q1_JUMP,-1,1034};
        const auto dest=jumps.nodes[1].origin;
        const int ready=Q1_FORCEJUMP|Q1_JUMP_READY;
        q1_usercmd_t cmd{};
        q1_goal_t goal{};
        bot.flags=512;
        for(leapPool=1;leapPool<=4;leapPool++) {
            jumps.load();
            assert(!Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal));
            assert(Q1_NavMove(0,dest,Q1_FORCEJUMP,-1,0,&cmd,&goal));
            assert(!cmd.jump && !cmd.forward && goal.status==4);
            assert(Q1_NavMove(0,dest,ready,-1,0,&cmd,&goal));
            if(leapPool!=1) {
                assert(!cmd.jump && !cmd.forward && goal.status==-4);
                continue;
            }
            assert(cmd.forward>0 && !cmd.jump);
            bot.origin[0]=50;bot.velocity[0]=280;world.time+=.21f;
            assert(Q1_NavMove(0,dest,ready,1,0,&cmd,&goal) && cmd.forward>0 && cmd.jump);
            bot.flags=0;bot.origin[0]=199;bot.origin[2]=95;world.time+=.4f;
            assert(Q1_NavMove(0,dest,Q1_FORCEJUMP,1,0,&cmd,&goal) && cmd.jump && cmd.forward>0);
            bot.origin[0]=bot.origin[2]=bot.velocity[0]=0;bot.flags=512;
        }
        leapPool=0;bot.flags=0;world.time=1;
        Q1_NavClear();
        puts("powered gap checks rank, reserve, dry ledge, headroom and sustained air steering OK");
    }
    {
        Graph span;
        span.nodes[1].origin[0]=span.nodes[2].origin[0]=384;
        span.nodes[1].origin[2]=span.nodes[2].origin[2]=-16;
        span.edges[0]={1,Q1_DOOR|Q1_PLATFORM,87,544};
        auto &deck=actors[3];
        deck.id=3;deck.source=87;deck.classname="door";deck.solid=4;
        deck.mins[0]=96;deck.maxs[0]=336;deck.mins[1]=-40;deck.maxs[1]=40;
        deck.mins[2]=-420;deck.maxs[2]=-212;
        bot.flags=512;bot.mins[2]=-24;
        const int ready=Q1_FORCEJUMP|Q1_JUMP_READY;
        for(leapPool=1;leapPool<=5;++leapPool) {
            span.load();
            world.time=5;
            deck.velocity[2]=leapPool==5?50.f:0.f;
            const auto dest=span.nodes[1].origin;
            q1_usercmd_t cmd{};
            q1_goal_t goal{};
            assert(Q1_NavMove(0,dest,ready,-1,0,&cmd,&goal));
            assert(goal.status==4 && !cmd.forward && !cmd.jump);
            world.time+=1.25f;
            for(int flags:{0,Q1_FORCEJUMP|0,Q1_JUMP_READY|0}) {
                cmd={};
                assert(Q1_NavMove(0,dest,flags,1,0,&cmd,&goal));
                assert(goal.status==4 && !cmd.forward && !cmd.jump);
            }
            assert(Q1_NavMove(0,dest,ready,1,0,&cmd,&goal));
            if(leapPool!=1) {
                assert(goal.status==4 && !cmd.forward && !cmd.jump);
                continue;
            }
            assert(cmd.forward>0 && !cmd.jump && goal.source==87 && goal.link==(Q1_FORCEJUMP|Q1_JUMP));
            bot.origin[0]=50;bot.velocity[0]=280;world.time+=.21f;
            assert(Q1_NavMove(0,dest,ready,1,0,&cmd,&goal) && cmd.forward>0 && cmd.jump);
            bot.origin[0]=bot.velocity[0]=0;
        }
        bot.flags=0;bot.mins[2]=0;world.time=1;deck={};leapPool=0;
        Q1_NavClear();
        puts("powered pursuit over a lowered span waits for stationary deck and safe runway OK");
    }
    {
        Graph pool;
        pool.nodes[0].flags=pool.nodes[1].flags=Q1_SWIM;
        pool.edges[0].flags=Q1_DOOR|Q1_SWIM;
        pool.edges[0].source=81;
        bot.mins[2]=-24;actors[2]=bot;
        auto &car=actors[3];
        car.id=3;car.source=81;car.classname="plat";car.solid=4;
        car.mins[0]=16;car.maxs[0]=72;
        car.mins[1]=-32;car.maxs[1]=32;
        car.mins[2]=-88;car.maxs[2]=-16;
        water=3;
        for(submerged=1;submerged<=4;submerged++) {
            car.velocity[2]=submerged==4?100.f:0.f;
            pool.load();
            q1_usercmd_t cmd{};
            q1_goal_t goal{};
            assert(Q1_NavMove(0,pool.nodes[1].origin,0,-1,0,&cmd,&goal));
            assert(goal.status==1 && cmd.forward>0 && !cmd.jump);
            assert((goal.point[2]==12 && cmd.up>0)==(submerged==1));
            assert(Q1_NavMove(1,pool.nodes[1].origin,0,-1,0,&cmd,&goal));
            assert(goal.status==3 && !cmd.forward && !cmd.side && !cmd.jump);
            assert((cmd.up>0)==(submerged==1));
        }
        bot.mins[2]=0;actors[2]={};car={};submerged=water=0;
        puts("submerged boarding, reserved position, headroom, hazard and moving deck OK");
    }
    {
        Graph path;
        bot.flags=512;bot.mins[2]=-24;
        auto &car=actors[3];
        car.id=3;car.source=82;car.classname="door";car.solid=4;
        car.mins[0]=-40;car.maxs[0]=40;
        car.mins[1]=-256;car.maxs[1]=256;
        car.mins[2]=-40;car.maxs[2]=-24;
        for(bridge=1;bridge<=7;bridge++) {
            car.velocity[0]=bridge==5?110.f:0.f;
            path.load();
            q1_goal_t goal{};
            float dest[3]={10,356,bridge==7?-100.f:16.f};
            int ok=Q1_NavRoute(0,dest,0,-1,&goal);
            assert((ok && goal.source==82)==(bridge==1));
            if(bridge==1) {
                assert(goal.point[1]>60 && goal.point[2]>.01f);
                dest[1]=-210;
                assert(Q1_NavRoute(0,dest,0,-1,&goal) && goal.point[1]<-60);
            }
        }
        bot.flags=0;bot.mins[2]=0;car={};bridge=0;
        puts("live bridge, retraction, gap, hazard, moving brush, barrier and lower goal OK");
    }
    {
        Graph brush;
        auto &trigger=actors[2];
        trigger.source=19;
        trigger.solid=1;
        trigger.classname="trigger_teleport_silent";
        trigger.mins[0]=20;trigger.maxs[0]=36;
        trigger.mins[1]=-32;trigger.maxs[1]=768;
        trigger.mins[2]=-32;trigger.maxs[2]=288;
        brush.nodes[1].origin[2]=brush.nodes[2].origin[2]=-2048;
        brush.edges[0].flags=Q1_TELEPORT;
        brush.edges[0].source=19;
        brush.load();
        q1_goal_t crossing{};
        assert(Q1_NavRoute(0,brush.nodes[2].origin,0,-1,&crossing));
        assert(crossing.source==19 && crossing.link==Q1_TELEPORT);
        assert(crossing.point[0]==24 && crossing.point[1]==0 && crossing.point[2]==0);
        // The real trigger owns movement. A route query must not move us.
        assert(bot.origin[2]==0);
        trigger={};
        puts("wide vertical teleport preserves the selected lane and entry height OK");
    }
    {
        float left[3]{},right[3]{};
        auto &mate=actors[2];auto &human=actors[3];
        bot.flags=mate.flags=human.flags=512;
        mate.health=human.health=100;
        room=true;squadRoom=1;
        assert(Q1_NavEscort(0,2,3,90,left) && Q1_NavEscort(1,2,3,90,right));
        assert(left[0]<-50 && right[0]>50 && left[1]>=-16 && right[1]>=-16);
        const auto savedBot=bot;
        const auto savedHuman=human;
        std::memcpy(bot.origin,left,sizeof left);
        human.velocity[0]=human.velocity[1]=0;
        float flank[3]{};
        assert(Q1_NavEscort(0,2,3,-90,flank) && flank[0]==bot.origin[0]);
        assert(Q1_NavEscort(0,2,3,180,flank) && flank[0]!=bot.origin[0]);
        human.velocity[1]=150;
        assert(Q1_NavEscort(0,2,3,-90,flank) && flank[0]!=bot.origin[0]);
        bot=savedBot;human=savedHuman;
        puts("stationary party keeps a safe flank and yields the forward corridor OK");
        std::memcpy(mate.origin,left,sizeof left);
        assert(Q1_NavEscort(0,2,3,90,left) && left[0]<-70 && left[1]>45);
        // A stopped returning member occupies the other companion's
        // preferred spot. Keep the two followers on opposite flanks.
        std::memcpy(bot.origin,right,sizeof right);
        assert(Q1_NavEscort(1,2,3,90,right) && right[0]>70 && right[1]>45);
        bot.origin[0]=bot.origin[1]=0;
        mate.origin[0]=0;
        for(squadRoom=2;squadRoom<=3;squadRoom++)
            assert(Q1_NavEscort(1,2,3,90,right) && right[0]<-50);
        squadRoom=4;
        assert(!Q1_NavEscort(0,2,3,90,left));
        assert(!Q1_NavEscort(0,0,3,90,left));
        room=false;squadRoom=0;mate={};human={};bot.flags=0;
        puts("formation stays off blocked, occupied, hazardous and unsupported sides OK");
    }
    {
        Graph low;
        low.nodes[2].origin[0]=48;low.nodes[2].origin[1]=0;
        bot.flags=512;bot.origin[0]=bot.origin[1]=bot.origin[2]=0;
        bot.mins[2]=-24;bot.maxs[2]=32;
        for(sill=1;sill<=3;++sill) {
            low.load();q1_usercmd_t cmd{};q1_goal_t nav{};
            Q1_NavMove(0,low.nodes[2].origin,0,-1,0,&cmd,&nav);
            assert((cmd.forward>0)==(sill==1));
        }
        Q1_NavClear();sill=0;bot.mins[2]=bot.maxs[2]=0;bot.flags=0;
        puts("small rise below low lintel requires clearance and safe contact OK");
    }
    Graph bend;
    bend.load();
    wall=true;
    bot.origin[0]=6;
    auto end=bend.nodes[2].origin;
    q1_goal_t goal{};
    assert(Q1_NavRoute(0,end,0,-1,&goal) && goal.id==1);
    world.time+=2;
    assert(Q1_NavRoute(0,end,0,1,&goal) && goal.id==1);
    bot.origin[0]=20;
    assert(Q1_NavRoute(0,end,0,1,&goal) && goal.id==2);
    puts("corner clearance and sole passage retry OK");
    wall=false;
    bot.flags=512;bot.origin[0]=0;
    pit=true;
    bend.load();
    assert(Q1_NavRoute(0,end,0,-1,&goal) && goal.id==1);
    bot.origin[0]=17;
    assert(Q1_NavRoute(0,end,0,1,&goal) && goal.id==2);
    puts("clear air over a drop does not cut the corner OK");
    {
        struct Lanes {
            q1_nav_header_t header{0x314e3151,1,7,24,4,4};
            q1_node_t nodes[4]{{{0,0,0},0,2,0},{{24,0,0},2,1,0},
                               {{24,24,0},3,1,0},{{48,0,0},4,0,0}};
            q1_link_t edges[4]{{1,0,-1,24},{2,0,-1,34},{3,0,-1,24},{3,0,-1,34}};
        } g;
        pit=false;room=lip=true;bot.origin[0]=0;
        assert(Q1_NavLoad({&g,sizeof g}));
        assert(Q1_NavRoute(0,g.nodes[3].origin,0,-1,&goal) && goal.id==2);
        g.edges[1].cost=1e7f;
        assert(Q1_NavLoad({&g,sizeof g}));
        assert(Q1_NavRoute(0,g.nodes[3].origin,0,-1,&goal) && goal.id==1);
        room=lip=false;
        puts("prefer supported lane above a drop and preserve sole narrow crossing OK");
    }
    pit=false;post=true;bot.origin[0]=0;
    q1_usercmd_t angle{};
    bend.load();
    assert(Q1_NavMove(0,bend.nodes[1].origin,0,-1,0,&angle,&goal));
    assert(angle.forward>0 && angle.angles[1]>0 && angle.angles[1]<30);
    puts("small steering correction at a stair wall OK");
    post=false;
    gap=true;
    bend.load();
    assert(Q1_NavMove(0,bend.nodes[1].origin,0,-1,0,&angle,&goal));
    assert(angle.forward>0 && angle.angles[1]>30 && angle.angles[1]<90);
    gap=false;
    puts("avoid gap before a supported endpoint OK");
    {
        auto prior=bot;
        bot.mins[0]=-16;bot.maxs[0]=16;bot.mins[2]=-24;bot.flags=512;
        for(bevel=1;bevel<=5;bevel++) {
            bend.load();
            angle={};
            Q1_NavMove(0,bend.nodes[1].origin,Q1_FOLLOW_DROP,-1,0,&angle,&goal);
            assert((angle.forward>0)==(bevel==1));
        }
        bevel=0;bot=prior;
        puts("leave a clipped corner only over clear floor facing away from the wall OK");
    }
    room=crowd=true;
    actors[2].ref=87;actors[2].solid=3;actors[2].health=80;
    actors[2].origin[0]=38;actors[2].origin[1]=7;
    bend.load();
    angle={};
    assert(Q1_NavMove(0,bend.nodes[1].origin,0,-1,1,&angle,&goal));
    assert(angle.angles[1]==0 && angle.side>100 && angle.forward<1);
    actors[2].origin[1]=-1;
    assert(Q1_NavMove(0,bend.nodes[1].origin,0,-1,1,&angle,&goal));
    assert(angle.side>100);
    catwalk=true;
    actors[2].origin[1]=7;
    bend.load();
    assert(Q1_NavMove(0,bend.nodes[1].origin,0,-1,1,&angle,&goal));
    assert(angle.side<-100 && angle.angles[1]==0);
    catwalk=false;
    puts("prefer the open lane beyond the first body OK");
    {
        Graph slant=bend;
        slant.nodes[1].origin[1]=3;
        auto savedBody=actors[2];
        actors[2].mins[0]=-32;actors[2].maxs[0]=32;
        flushContact=true;
        slant.load();
        angle={};
        assert(Q1_NavMove(0,slant.nodes[1].origin,0,-1,1,&angle,&goal));
        assert(std::abs(angle.forward)<1 && angle.side>100);
        flushContact=false;
        actors[2]=savedBody;
        puts("slide parallel to a blocking hull on an angled approach OK");
    }
    Graph shallows=bend;
    shallows.edges[0].flags=Q1_SWIM;
    shallows.nodes[1].flags=Q1_SWIM;
    for(water=2;water<=3;++water) {
        shallows.load();
        angle={};
        assert(Q1_NavMove(0,shallows.nodes[1].origin,0,-1,1,&angle,&goal));
        if(water==2)assert(angle.side>100 && angle.angles[1]==0);
        else assert(angle.side==0 && angle.forward>100);
    }
    water=0;
    bend.load();
    puts("clear a body at a shallow bank without diverting deep swimmers OK");
    crowd=false;
    assert(Q1_NavMove(0,bend.nodes[1].origin,0,-1,1,&angle,&goal));
    assert(angle.side==0 && angle.forward>100);
    room=false;
    puts("pass moving obstruction without turning away from target OK");
    pit=false;bot.flags=0;
    Graph dive;
    dive.nodes[1].origin[2]=-48;
    dive.edges[0].flags=Q1_SWIM|Q1_DIVE;
    dive.load();
    water=3;
    bot.origin[0]=18;
    q1_usercmd_t cmd{};
    assert(Q1_NavMove(0,dive.nodes[1].origin,0,-1,0,&cmd,&goal));
    assert(cmd.up==-200 && !cmd.jump && cmd.forward>0 && cmd.forward<100);
    puts("flooded shaft descent OK");
    Graph lip;
    lip.nodes[1].origin[2]=32;
    lip.edges[0].flags=Q1_SWIM;
    lip.load();
    shoreline=true;water=2;bot.origin[0]=24;
    cmd={};
    assert(Q1_NavMove(0,lip.nodes[1].origin,0,-1,0,&cmd,&goal));
    assert(cmd.forward>100 && cmd.up>0 && cmd.jump && cmd.angles[1]>89 && cmd.angles[1]<91);
    shoreline=false;
    puts("face the bank when swimming below the landing OK");
    water=0;
    {
        auto savedBot=bot,saved2=actors[2],saved3=actors[3];
        auto &door=actors[3],&control=actors[2];
        door={};door.id=3;door.source=201;door.classname="door";door.targetname="floor";
        door.mins[2]=-184;door.maxs[2]=-24;door.maxs[0]=96;door.maxs[1]=80;door.solid=4;
        control={};control.id=2;control.source=203;control.classname="func_button";
        control.target="floor";control.solid=4;control.origin[0]=48;control.origin[1]=76;control.origin[2]=20;
        bot.origin[0]=bot.origin[1]=bot.origin[2]=0;bot.flags=512;
        Graph down;
        down.nodes[1].origin[2]=down.nodes[2].origin[2]=-160;
        down.edges[0].flags=Q1_DROP;
        auto dest=down.nodes[2].origin;
        ride=1;
        down.load();
        assert(Q1_NavRoute(0,dest,0,-1,&goal) && goal.link==Q1_DROP);
        ride=2;
        down.load();
        assert(Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal) && goal.link==Q1_DROP);
        ride=1;control.health=1;
        down.load();
        assert(Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal) && goal.link==Q1_DROP);
        control.health=0;
        down.load();
        assert(Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,-1,&goal) && goal.link==Q1_PLATFORM &&
               goal.point[0]==48 && goal.point[1]==76 && goal.source==201);
        door.velocity[2]=-100;bot.origin[2]=door.origin[2]=-70;
        assert(Q1_NavRoute(0,dest,Q1_FOLLOW_DROP,goal.id,&goal) && goal.link==Q1_PLATFORM && goal.point[1]==40);
        ride=0;actors[2]=saved2;actors[3]=saved3;bot=savedBot;
        puts("descending door requires follower, visible physical plate and non-shootable control OK");
    }
    {
        Graph filtered;
        auto old=actors[2];
        auto &object=actors[2];
        object={};object.id=2;object.source=22;object.classname="func_wall";object.solid=4;
        bot.origin[0]=bot.origin[1]=bot.origin[2]=0;
        auto dest=filtered.nodes[2].origin;
        filtered.edges[0]={1,Q1_TELEPORT,232,24};
        filtered.load();
        assert(!Q1_NavRoute(0,dest,0,-1,&goal) && goal.status==-2);
        filtered.edges[0]={1,Q1_DOOR,22,24};
        partition=true;
        filtered.load();
        assert(!Q1_NavRoute(0,dest,0,-1,&goal) && goal.status==-2);
        auto adjacent=actors[3];
        actors[3]=object;actors[3].id=3;actors[3].source=23;
        filtered.edges[0].source=23;
        filtered.load();
        assert(!Q1_NavRoute(0,dest,0,-1,&goal) && goal.status==-2);
        object.solid=0;partition=false;
        Q1_NavRelease(0);
        assert(Q1_NavRoute(0,dest,0,-1,&goal) && goal.id==1 && goal.link==Q1_DOOR);
        object.solid=4;
        filtered.load();
        assert(Q1_NavRoute(0,dest,0,-1,&goal) && goal.id==1);
        actors[2]=old;actors[3]=adjacent;
        puts("mode-specific teleport, solid wall, brush seam, removed wall and clear adjacent edge OK");
    }
    {
        auto old=actors[2],saved=bot;
        actors[2]={};actors[2].id=2;actors[2].source=22;actors[2].classname="func_wall";actors[2].solid=4;
        Graph stairs;
        bot.origin[0]=bot.origin[1]=0;bot.origin[2]=8;
        stairs.nodes[1].origin[2]=stairs.nodes[2].origin[2]=28;
        stairs.edges[0]={1,Q1_DOOR|Q1_JUMP,22,32};
        auto dest=stairs.nodes[2].origin;
        stairWall=1;
        stairs.load();
        assert(Q1_NavRoute(0,dest,0,-1,&goal) && goal.id==1 && goal.link==Q1_STEP);
        for(stairWall=2;stairWall<=6;++stairWall) {
            stairs.load();
            assert(!Q1_NavRoute(0,dest,0,-1,&goal) && goal.status==-2);
        }
        stairWall=0;actors[2]=old;bot=saved;
        puts("actual brush steps, high riser, gap, low ceiling, lava and crossing barrier OK");
    }
    Graph lift;
    lift.nodes[1].origin[2]=120;
    lift.nodes[2].origin[2]=120;lift.nodes[1].count=0;lift.nodes[2].first=1;lift.nodes[2].count=1;
    lift.edges[0]={1,Q1_PLATFORM,45,144};
    lift.edges[1]={0,Q1_PLATFORM,45,144};
    auto &deck=actors[3];
    deck.id=3;deck.source=45;deck.mins[0]=deck.mins[1]=-32;
    deck.maxs[0]=deck.maxs[1]=32;deck.maxs[2]=-24;
    lift.load();
    bot.origin[0]=0;
    actors[2]=bot;
    actors[2].origin[2]=120;
    actors[2].origin[0]=24;actors[2].origin[1]=24;
    assert(Q1_NavRoute(1,lift.nodes[0].origin,0,-1,&goal) && goal.status==4);
    {
        auto saved=deck;
        deck.classname="plat";deck.solid=4;
        actors[2].flags=512;actors[2].health=80;
        parked=1;
        assert(Q1_NavRoute(1,lift.nodes[0].origin,0,-1,&goal) && goal.status==4);
        actors[2].health=12;
        assert(Q1_NavRoute(1,lift.nodes[0].origin,Q1_FOLLOW_DROP,-1,&goal) && goal.status==4);
        actors[2].health=80;
        parked=2;
        assert(Q1_NavRoute(1,lift.nodes[0].origin,Q1_FOLLOW_DROP,-1,&goal) && goal.status==4);
        parked=3;
        assert(Q1_NavRoute(1,lift.nodes[0].origin,Q1_FOLLOW_DROP,-1,&goal) && goal.status==4);
        parked=1;deck.velocity[2]=100;
        assert(Q1_NavRoute(1,lift.nodes[0].origin,Q1_FOLLOW_DROP,-1,&goal) && goal.status==4);
        deck.velocity[2]=0;
        assert(Q1_NavRoute(1,lift.nodes[0].origin,Q1_FOLLOW_DROP,-1,&goal) && goal.status==1 &&
               goal.link==(Q1_DROP|Q1_FOLLOW_DROP) && goal.point[2]==0);
        parked=0;deck=saved;
        Q1_NavRelease(1);
        puts("parked lift limits for health, occupants, slime, motion and ability OK");
    }
    deck.origin[2]=80;
    bot.origin[1]=-26;
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,-1,&goal) && goal.status==1);
    assert(goal.point[1]<deck.mins[1]-24);
    bot.origin[1]=-60;
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,1,&goal) && goal.status==4);
    puts("clear underside before waiting OK");
    {
        auto savedBot=bot,savedDeck=deck;
        bot.flags=512;bot.health=80;
        bot.mins[1]=-16;bot.maxs[1]=16;
        deck.classname="plat";deck.solid=4;
        for(liftEdge=1;liftEdge<=4;++liftEdge) {
            bot.origin[1]=liftEdge==4?-45.f:-47.62f;
            Q1_NavRelease(0);
            assert(Q1_NavRoute(0,lift.nodes[1].origin,0,-1,&goal));
            if(liftEdge==1)assert(goal.status==1 && goal.point[1]<-60);
            else assert(goal.status==4);
        }
        bot=savedBot;deck=savedDeck;liftEdge=0;
        Q1_NavRelease(0);
        puts("leave a fractional platform overlap only on a clear near face OK");
    }
    bot.origin[1]=0;
    deck.origin[2]=0;
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,-1,&goal) && goal.status==4);
    deck.origin[2]=bot.origin[2]=60;
    deck.velocity[2]=100;
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,1,&goal) && goal.status==4);
    deck.origin[2]=bot.origin[2]=120;
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,1,&goal) && goal.status==2);
    puts("lift wait, ride and disembark OK");
    {
        auto savedBot=bot,savedDeck=deck;
        Graph trim;
        trim.nodes[1].origin[0]=48;trim.nodes[1].origin[2]=104;
        trim.nodes[2].origin[0]=48;trim.nodes[2].origin[1]=80;trim.nodes[2].origin[2]=120;
        trim.edges[0]={1,Q1_PLATFORM,45,144};
        deck.classname="plat";deck.solid=4;deck.velocity[2]=0;
        deck.mins[0]=-64;deck.maxs[0]=64;
        bot.flags=512;bot.health=80;bot.mins[2]=-24;
        for(vertical=5;vertical<=6;++vertical) {
            deck.origin[2]=bot.origin[2]=0;
            trim.load();
            assert(Q1_NavRoute(0,trim.nodes[2].origin,0,-1,&goal) && goal.link==Q1_PLATFORM);
            deck.origin[2]=bot.origin[2]=120;
            assert(Q1_NavRoute(0,trim.nodes[2].origin,0,1,&goal));
            if(vertical==5)assert(goal.point[0]==0 && goal.point[1]==80);
            else assert(goal.point[1]!=80);
        }
        bot=savedBot;deck=savedDeck;vertical=0;
        puts("recessed lift exit follows a supported lane past the jamb OK");
    }
    deck.origin[2]=120;deck.velocity[2]=0;
    bot.origin[2]=0;bot.flags=512;bot.health=10;
    auto other=actors[2];
    auto &kit=actors[2];
    kit={};kit.id=2;kit.source=42;kit.model=3;kit.solid=1;kit.origin[0]=-118;
    kit.name="maps/b_bh10.bsp";kit.classname="item_health";
    room=true;
    lift.load();
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,-1,&goal) && goal.point[0]<-90);
    kit.solid=0;
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,-1,&goal) && goal.point[0]>=-68);
    puts("visible lift-side medkit, disappearing pickup OK");
    kit.name="progs/grenade.mdl";kit.classname="";kit.move=10;kit.solid=2;
    kit.origin[0]=-92;kit.origin[1]=65;
    bot.origin[0]=-92;world.time+=.2f;
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,1,&goal));
    assert(goal.status==1 && goal.point[0]<-52 && goal.point[1]<-60);
    kit.solid=0;world.time+=.2f;
    assert(Q1_NavRoute(0,lift.nodes[1].origin,0,1,&goal) && goal.status==4);
    room=false;bot.health=100;bot.flags=0;actors[2]=other;
    puts("avoid grenade without running back under the lift OK");
    shaft=true;
    Graph falseRim;
    falseRim.nodes[0].origin[0]=-96;
    falseRim.nodes[1].origin[0]=-48;
    falseRim.nodes[2].origin[2]=120;
    falseRim.edges[0]={2,Q1_PLATFORM,45,144};
    falseRim.load();
    bot.origin[0]=-96;bot.origin[2]=0;
    assert(!Q1_NavRoute(0,falseRim.nodes[2].origin,0,-1,&goal) && goal.status==-2);
    shaft=false;
    puts("solid wall separates nearby room from platform OK");
    Graph floor;
    floor.nodes[1].origin[0]=48;
    floor.nodes[2].origin[1]=0;
    floor.nodes[2].origin[2]=-336;
    floor.edges[0]={1,Q1_PLATFORM|Q1_DOOR,45,144};
    floor.edges[1]={0,Q1_PLATFORM|Q1_DOOR,45,144};
    hatch=1;bot.origin[0]=0;bot.flags=512;
    floor.load();
    assert(!Q1_NavRoute(0,floor.nodes[2].origin,0,-1,&goal));
    bot.health=10;
    assert(!Q1_NavRoute(0,floor.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal));
    bot.health=100;
    Q1_NavRelease(0);
    hatch=2;
    assert(!Q1_NavRoute(0,floor.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal));
    hatch=3;
    Q1_NavRelease(0);
    assert(!Q1_NavRoute(0,floor.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal));
    hatch=1;
    Q1_NavRelease(0);
    assert(Q1_NavRoute(0,floor.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal));
    assert(goal.id==2 && (goal.link&Q1_FOLLOW_DROP));
    hatch=2;
    assert(!Q1_NavRoute(0,floor.nodes[2].origin,Q1_FOLLOW_DROP,2,&goal));
    hatch=1;
    bot.origin[0]=24;bot.origin[2]=-336;
    Q1_NavRelease(0);
    assert(!Q1_NavRoute(0,floor.nodes[0].origin,Q1_FOLLOW_DROP,-1,&goal));
    hatch=0;
    puts("party descent requires health, open shaft, safe floor and downhill goal OK");
    Graph cliff;
    cliff.nodes[0]={{0,0,0},0,0,0};
    cliff.nodes[1]={{24,0,-272},0,1,0};
    cliff.nodes[2]={{48,0,-272},1,1,0};
    cliff.edges[0]={2,0,-1,24};cliff.edges[1]={1,0,-1,24};
    bot.origin[0]=0;bot.origin[2]=0;bot.flags=512;bot.health=43;
    auto descend=[&](int mode) {
        ledge=mode;cliff.load();
        return Q1_NavRoute(0,cliff.nodes[2].origin,Q1_FOLLOW_DROP,-1,&goal);
    };
    assert(!descend(2)); // damaging liquid in midair
    assert(!descend(3)); // wall across the upper lip
    assert(!descend(4)); // a rider under the drop
    bot.health=15;
    assert(!descend(1));
    bot.health=43;
    cliff.load();
    assert(!Q1_NavRoute(0,cliff.nodes[2].origin,0,-1,&goal));
    assert(descend(1) && goal.id==1 && (goal.link&Q1_FOLLOW_DROP) && goal.source==-1);
    bot.origin[0]=24;bot.origin[2]=-272;
    Q1_NavRelease(0);
    assert(!Q1_NavRoute(0,cliff.nodes[0].origin,Q1_FOLLOW_DROP,-1,&goal));
    ledge=0;bot.health=100;bot.origin[2]=-336;
    puts("follow-only ledge checks health, lip, liquid, landing and direction OK");
    cliff.nodes[1].origin[2]=cliff.nodes[2].origin[2]=-624;
    cliff.nodes[1].flags=cliff.nodes[2].flags=Q1_SWIM;
    cliff.edges[0].flags=cliff.edges[1].flags=Q1_SWIM;
    bot.origin[0]=0;bot.origin[2]=0;
    assert(!descend(6)); // a shallow pool
    assert(!descend(7)); // damaging liquid above it
    assert(!descend(8)); // moving lid
    assert(!descend(9)); // occupied landing
    assert(descend(5) && goal.id==1 && (goal.link&Q1_SWIM) && (goal.link&Q1_FOLLOW_DROP));
    ledge=0;bot.origin[0]=24;bot.origin[2]=-336;
    puts("deep pool descent requires depth, headroom and an unoccupied entry OK");
    Graph coast;
    bot.origin[0]=24;bot.origin[1]=bot.origin[2]=0;
    coast.nodes[0].origin[2]=48;
    coast.nodes[1].flags=Q1_SWIM;
    coast.edges[0].flags=Q1_DROP|Q1_SWIM;
    for(bank=2;bank<=5;++bank) {
        coast.load();
        assert(!Q1_NavRoute(0,coast.nodes[0].origin,0,-1,&goal));
    }
    bank=1;water=2;
    coast.nodes[1].flags|=Q1_DIVE;
    coast.load();
    assert(!Q1_NavRoute(0,coast.nodes[0].origin,0,-1,&goal));
    coast.nodes[1].flags=Q1_SWIM;
    coast.load();
    assert(Q1_NavRoute(0,coast.nodes[0].origin,0,-1,&goal) && goal.link==Q1_SWIM && goal.id==0);
    coast.nodes[1].flags|=Q1_DIVE;
    coast.edges[0].flags=Q1_SWIM|Q1_DIVE;
    water=3;
    for(bank=6;bank<=10;++bank) {
        coast.nodes[0].origin[2]=bank==10?68.f:64.f;
        coast.load();
        assert(bool(Q1_NavRoute(0,coast.nodes[0].origin,0,-1,&goal))==(bank==6));
    }
    bank=water=0;
    puts("return to dry bank requires surface water, clearance and non-hazardous floor OK");
    pursuit();
}

