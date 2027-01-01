/* GPL-2.0. Shared, bounded, directed routes. Rebuild transient plans after a save. */
#include "nav.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <functional>
#include <vector>
namespace {
using Clock=std::chrono::steady_clock;
using Cell=std::pair<int,int>;
using Step=std::pair<float,int>;
struct Plan {
    int leap=-1,span=-1;
    float beganLeap=0,runway=0,checkSpan=0,deckShift=0;
    bool launched=false;
    int end=-1,from=-1,avoid=-1,attempts=0;
    int pickup=-1;
    float checkPickup=0;
    int blockRef=0,blockId=0,passSide=0;
    float time=0,passUntil=0,heading[2]{};
    float swimUntil=0,swimCorner[3]{},swimBeyond[3]{};
    float dodgeUntil=0,dodgeReady=0,dodge[2]{};
    int descent=-1,abilities=0;
    int panel=0,car=0,landing=-1;
    float checkPanel=0,panelUntil=0;
    float rim=0;
    int reserved=-1,special=-1,phase=0,controller=0,deck=-1;
    int returningCar=-1,returningSeat=-1;
    float returnTrip=-1;
    int yieldedCar=-1;
    float yieldedAt=-1;
    float boardingAt=-10;
    int boardingCar=-1;
    bool secondCar=false;
    float entered=0;
    float expires=0,progress=0,until=0,followUntil=0;
    float airUntil=0;
    float climbUntil=0,climbRetry=0,climbPoint[3]{};
    float last[3]{};
    std::vector<int> path;
};
struct Mark {
    float cost;
    int stamp,parent,link;
};
// Long routes (e.g. back from a cooperative respawn) can span tens of
// thousands of nodes. Keep the frontier between bot thinks. Workspaces
// are reused by short searches and never serialized with the party.
struct Search {
    int owner=-1,epoch=0,start=-1,end=-1,abilities=0,omit=-1;
    float last=-1;
    std::vector<Mark> marks;
    std::vector<Step> open;
};
struct Budget {
    float time=-1;
    int pops=0,nodes=0,edges=0;
};
struct Reservation {int owner;float release;};
struct Blast {float point[3];};
struct Graph {
    int cell=0;
    q1_nav_stats_t stats{};
    std::vector<q1_node_t> nodes;
    std::vector<q1_link_t> links;
    std::vector<unsigned char> overhang;
    std::vector<int> descents,banks;
    std::map<int,int> ledgeRims;
    Search searches[4];
    Search air;
    std::vector<float> toAir;
    Budget budget;
    std::vector<Reservation> reservations;
    std::map<Cell,std::vector<int>> byCell;
    std::map<int,int> entities;
    std::map<int,int> portalDrops;
    std::map<int,int> roomTriggers;
    std::map<int,int> swimSwitches;
    std::map<int,int> roomEntry;
    std::map<int,std::vector<float>> trainStops;
    struct Lift { float bottom,top; int panel,relay; };
    std::map<int,Lift> buttonLifts;
    struct Circuit {
        int bank,enter,leave,mate;
        int island=-1,front=-1,back=-1,next=-1,board=-1,alight=-1;
    };
    std::map<int,Circuit> circuits;
    struct PoolTrain {
        int entry,axis;
        float center[2],top,width;
    };
    std::map<int,PoolTrain> poolTrains;
    struct Sill {
        int axis,sign,plate;
        float approach,width,floor;
    };
    std::map<int,Sill> sills;
    struct Span { int deck,plate,axis; };
    std::vector<Span> spans;
    std::vector<int> health,monsters;
    float blastTime=-1;
    std::vector<Blast> blasts;
    Plan plans[Q1_SEATS];
    struct Flank { int leader=-1; float spot[3]{}; } flanks[Q1_SEATS];
} map;
static float d2(const float *a,const float *b,float vertical=1.f) {
    float x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return x*x+y*y+z*z*vertical;
}
static float distance(int a,int b) {
    return std::sqrt(d2(map.nodes[a].origin,map.nodes[b].origin));
}
static int nearest(const float *p,bool floor) {
    for(int k=0;k<3;k++) if(!std::isfinite(p[k]) || std::abs(p[k])>1048576) return -1;
    int x=int(std::round(p[0]/map.cell)), y=int(std::round(p[1]/map.cell)),best=-1;
    float cost=200*200;
    for(int radius=0;radius<=6;radius++) {
        for(int i=-radius;i<=radius;i++) for(int j=-radius;j<=radius;j++) {
            if(std::max(std::abs(i),std::abs(j))!=radius) continue;
            auto at=map.byCell.find({i+x,j+y});
            if(at==map.byCell.end()) continue;
            for(int target:at->second) {
                auto &n=map.nodes[target];
                if(floor && std::abs(n.origin[2]-p[2])>52) continue;
                float d=d2(n.origin,p,2.f);
                if(d<cost) { best=target;cost=d; }
            }
        }
        if(cost<radius*radius*map.cell*map.cell) break;
    }
    return best;
}
static bool segment(int seat,const float *a,const float *b) {
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
    q1_trace_t tr{};
    return Q1_Trace(a,b,mi,ma,seat<0?-1:seat+1,1,&tr) && tr.fraction==1 && !tr.allsolid && !tr.startsolid;
}
static bool original(int source,q1_entity_t &out) {
    auto it=map.entities.find(source);
    return it!=map.entities.end() && Q1_Entity(it->second,&out) && out.source==source;
}
static bool safeLanding(int seat,const q1_entity_t &self,const float *p,float depth,bool swim);
// Some encounters take place on a moving room floor. A static node inside
// the shaft may be hundreds of units below it. Use the actual floor under
// the leader for the short walk in from the door and while descending.
static bool joinFloor(int seat,const q1_entity_t &me,const float *dest,q1_goal_t &out) {
    for(int k=0;k<3;k++)if(!std::isfinite(dest[k]) || std::abs(dest[k])>1048576)return false;
    if(!(me.flags&512) || dest[2]>me.origin[2]+12 || dest[2]<me.origin[2]-56 ||
       d2(me.origin,dest,0)>510*510 || d2(me.origin,dest,0)<48*48)return false;
    // At a wall the leader's narrower native hull can fit where ours
    // cannot. Identify support under their feet with a point trace only.
    const float zero[3]={};
    float a[3]={dest[0],dest[1],dest[2]+me.mins[2]+3},b[3]={a[0],a[1],a[2]-10};
    q1_trace_t tr{};
    q1_entity_t floor{};
    if(!Q1_Trace(a,b,zero,zero,seat+1,1,&tr) || tr.hit<=0 || tr.fraction==1 ||
       tr.allsolid || tr.startsolid || tr.normal[2]<.85f || !Q1_Entity(tr.hit,&floor) ||
       floor.solid!=4 || !floor.classname || std::strcmp(floor.classname,"door") ||
       floor.maxs[2]-floor.mins[2]<160 || floor.maxs[0]-floor.mins[0]<192 ||
       floor.maxs[1]-floor.mins[1]<192 || std::abs(floor.velocity[0])+std::abs(floor.velocity[1])>1 ||
       floor.velocity[2]>0 || floor.velocity[2]<-48)return false;
    // The rim can be taller than the walkable surface of the same
    // inline model. Use the actual hull contact, then trace each step.
    const float top=tr.end[2]-me.mins[2];
    if(std::abs(top-dest[2])>6 || (top<me.origin[2]-18 && floor.velocity[2]>=-1))return false;
    float next[3]={0,0,top+.5f};
    for(int k=0;k<2;k++) {
        float low=floor.origin[k]+floor.mins[k],high=floor.origin[k]+floor.maxs[k];
        if(me.origin[k]<low-48 || me.origin[k]>high+48)return false;
        next[k]=std::clamp(dest[k],low+28,high-28);
    }
    float distance=std::sqrt(d2(next,me.origin,0));
    if(distance<18)return false;
    float dx=(next[0]-me.origin[0])/distance,dy=(next[1]-me.origin[1])/distance;
    // Try tangents at a column. Never step through its corner, off the
    // car, or into the shaft beside it. Check the full moving player's hull.
    for(float turn:{0.f,.54f,-.54f,1.05f,-1.05f,1.54f,-1.54f}) {
        float c=std::cos(turn),s=std::sin(turn),step=std::min(distance,turn==0?104.f:60.f);
        next[0]=me.origin[0]+step*(dx*c-dy*s);
        next[1]=me.origin[1]+step*(dy*c+dx*s);
        if(next[0]<floor.origin[0]+floor.mins[0]+16 || next[0]>floor.origin[0]+floor.maxs[0]-16 ||
           next[1]<floor.origin[1]+floor.mins[1]+16 || next[1]>floor.origin[1]+floor.maxs[1]-16)continue;
        float high[3]={next[0],next[1],std::max(me.origin[2],next[2])+1};
        if(!segment(seat,me.origin,high) || !segment(seat,high,next))continue;
        bool clear=true;
        for(int i=1;i<=9;i++) {
            float q[3]={me.origin[0]+(next[0]-me.origin[0])*i/9,
                        me.origin[1]+(next[1]-me.origin[1])*i/9,high[2]};
            if(!safeLanding(seat,me,q,high[2]-top+8,false)) {clear=false;break;}
        }
        if(!clear)continue;
        out.status=1;out.id=-1;out.link=Q1_DOOR|Q1_PLATFORM;
        out.source=floor.source;out.distance=std::sqrt(d2(next,me.origin));
        std::memcpy(out.point,next,12);
        return true;
    }
    return false;
}
// The static grid describes the water before a sliding bridge extends.
// While actually standing on the bridge, follow its walkable surface.
// Never infer a crossing from the door's resting bounds alone.
static bool onBridge(int seat,const q1_entity_t &me,const float *dest,q1_goal_t &out) {
    for(int k=0;k<3;k++)if(!std::isfinite(dest[k]) || std::abs(dest[k])>1048576)return false;
    if(!(me.flags&512) || dest[2]<me.origin[2]-32 || d2(me.origin,dest,0)<40*40)return false;
    float a[3]={me.origin[0],me.origin[1],me.origin[2]+1};
    float b[3]={a[0],a[1],me.origin[2]-3};
    q1_trace_t tr{};
    const float zero[3]={};
    q1_entity_t car{};
    if(!Q1_Trace(a,b,me.mins,me.maxs,seat+1,1,&tr) || tr.fraction==1 || tr.hit<=0 ||
       tr.allsolid || tr.startsolid || tr.normal[2]<.7f ||
       !Q1_Entity(tr.hit,&car) || car.solid!=4 || !car.classname ||
       (std::strcmp(car.classname,"door") && std::strcmp(car.classname,"func_door") &&
        std::strcmp(car.classname,"func_wall")) || car.source<0 ||
       car.maxs[2]-car.mins[2]>32 || d2(car.velocity,zero)>1)return false;
    float dx=car.maxs[0]-car.mins[0],dy=car.maxs[1]-car.mins[1];
    if(std::max(dx,dy)<160 || std::min(dx,dy)<40 ||
       std::max(dx,dy)<2*std::min(dx,dy))return false;
    const int axis=dy>dx,side=1-axis;
    const float top=car.origin[2]+car.maxs[2]-me.mins[2];
    const float delta=dest[axis]-me.origin[axis];
    if(std::abs(top-me.origin[2])>3 || std::abs(delta)<36)return false;
    float p[3]={0,0,top+.5f};
    p[axis]=std::clamp(me.origin[axis]+std::clamp(delta,-84.f,84.f),
                       car.origin[axis]+car.mins[axis]+16,car.origin[axis]+car.maxs[axis]-16);
    if((p[axis]-me.origin[axis])*(delta>0?1:-1)<20)return false;
    p[side]=std::clamp(dest[side],car.origin[side]+car.mins[side]+20,
                                 car.origin[side]+car.maxs[side]-20);
    p[side]=std::clamp(p[side],me.origin[side]-28,me.origin[side]+28);
    if(!segment(seat,me.origin,p)) {
        // A bank can stand one step above the deck.
        a[2]=p[2]=me.origin[2]+18;
        if(!segment(seat,me.origin,a) || !segment(seat,a,p))return false;
    }
    // Sample actual supporting collision, including the last step onto
    // the bank. This rejects cut-outs, walls and doors withdrawing below us.
    float len=std::sqrt(d2(p,me.origin));
    int steps=int(std::ceil(len/10.f));
    for(int i=1;i<=steps;i++) {
        float q[3];
        for(int k=0;k<2;k++)q[k]=me.origin[k]+(p[k]-me.origin[k])*i/steps;
        q[2]=p[2];
        if(!safeLanding(seat,me,q,22,false))return false;
    }
    out.status=1;out.id=-1;out.link=Q1_DOOR|Q1_PLATFORM;
    out.source=car.source;out.distance=len;
    std::memcpy(out.point,p,12);
    return true;
}
// The expanded collision hull can stand on the last fraction of a lip
// even when the centre of the feet is over a drop. Prefer a supported
// lane, without removing narrow bridges or deliberate drop approaches.
static bool overDrop(const float *p) {
    const float zero[3]={},low[3]={p[0],p[1],p[2]-56.f};
    q1_trace_t tr{};
    return Q1_Trace(p,low,zero,zero,-1,2,&tr) && !tr.allsolid && !tr.startsolid && tr.fraction==1;
}
// A clear hull trace above a pit does not prove that the shortcut has a
// floor. Check support at walking height along the bend before skipping it.
static bool walkSegment(int seat,const q1_entity_t &e,const float *dest) {
    if(!segment(seat,e.origin,dest))return false;
    if(!(e.flags&512))return true;
    float len=std::sqrt(d2(e.origin,dest));
    if(len>120)return false;
    int steps=int(std::ceil(len/10.f));
    for(int j=1;j<steps;j++) {
        float p[3];
        for(int k=0;k<3;k++)p[k]=e.origin[k]+(dest[k]-e.origin[k])*j/steps;
        if(!safeLanding(seat,e,p,22.f,false) || overDrop(p))return false;
    }
    return true;
}
// A sample in a platform's bounding ring may be in the room next door.
// Check the permanent world hull, ignoring the car and any moving doors.
// A lip up to one walking step can be crossed without a jump.
static bool deckAccess(const float *p,const q1_entity_t &mover) {
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
    float a[3]={p[0],p[1],p[2]},b[3];
    for(int k=0;k<2;k++)
        b[k]=mover.origin[k]+.5f*(mover.mins[k]+mover.maxs[k]);
    for(int pass=0;pass<2;pass++,a[2]+=18) {
        b[2]=a[2];
        q1_trace_t tr{};
        if(!Q1_Trace(a,b,mi,ma,-1,2,&tr) || tr.allsolid || tr.startsolid)continue;
        if(tr.fraction==1)return true;
        // A narrow submerged car may end flush with a shaft wall. The
        // collision epsilon stops the hull just short of its centre.
        // Keep the endpoint inside the footprint. Boarding still checks the live car.
        if(mover.classname && !std::strcmp(mover.classname,"plat") &&
           tr.fraction>0 && d2(tr.end,b)<.125f*.125f &&
           mover.maxs[0]-mover.mins[0]>=40 && mover.maxs[1]-mover.mins[1]>=40) {
            const float zero[3]={};
            q1_trace_t water{};
            if(Q1_Trace(a,a,zero,zero,-1,2,&water) && water.contents==-3)return true;
        }
    }
    return false;
}
// The same file is used by co-op, solo and deathmatch. Entity filters
// remove some teleports and add solid walls on other modes. Classify
// actual wall crossings once, keeping the source for killtarget removal.
static constexpr int solidWall=8192;
// Ordinary steps touching a trigger can also carry PUSH|JUMP. Identify
// the explicit long ascent only after validating its geometry on load.
static constexpr int windShaft=32768;
static constexpr int loweringRoom=Q1_DOOR|Q1_PLATFORM|Q1_DROP;
static constexpr int trainCircuit=65536|Q1_PLATFORM;
static constexpr int poolTrain=131072|Q1_PLATFORM|Q1_SWIM;
static constexpr int movingSill=262144|Q1_PLATFORM|Q1_STEP;
static constexpr int extendedDeck=524288|Q1_PLATFORM|Q1_STEP;
static constexpr int hatchBank=1048576|Q1_SWIM|Q1_STEP;
static constexpr int stationMark=Q1_PLATFORM|Q1_DROP;
static constexpr int floodedHatch=Q1_FOLLOW_DROP|Q1_DROP|Q1_SWIM;
static constexpr int dryLedge=Q1_FOLLOW_DROP|Q1_DROP|Q1_STEP;
static constexpr int poolLedge=Q1_FOLLOW_DROP|Q1_DROP|Q1_SWIM|Q1_DIVE;
static bool matchingCars(const q1_entity_t &a,const q1_entity_t &b) {
    auto train=[](const q1_entity_t &e) {
        return e.solid==4 && e.classname && (!std::strcmp(e.classname,"train") ||
               !std::strcmp(e.classname,"func_train")) && e.targetname && *e.targetname;
    };
    if(!train(a) || !train(b) || a.id==b.id || std::strcmp(a.targetname,b.targetname))return false;
    for(int k=0;k<3;k++) {
        float width=a.maxs[k]-a.mins[k];
        if(std::abs(width-(b.maxs[k]-b.mins[k]))>1 ||
           (k<2 && (width<72 || width>192)))return false;
    }
    return true;
}
// Collapse the two encoded dwell points into a single scheduled ride.
// Both pods must still be present on this skill and in this game mode.
static bool circuit(Graph &g,int bank,int id,int entity) {
    auto &edge=g.links[id];
    const auto &a=g.nodes[edge.to];
    if(a.flags!=stationMark || a.count!=1)return false;
    auto &cross=g.links[a.first];
    auto other=g.entities.find(cross.source);
    if(cross.flags!=(Q1_PLATFORM|Q1_JUMP|Q1_STEP) || other==g.entities.end())return false;
    const auto &b=g.nodes[cross.to];
    if(b.flags!=stationMark || b.count!=1 || d2(a.origin,b.origin,0)<192*192 ||
       std::abs(a.origin[2]-b.origin[2])>18)return false;
    auto &walk=g.links[b.first];
    if(walk.flags!=(Q1_PLATFORM|Q1_DROP|Q1_STEP) || g.nodes[bank].flags)return false;
    q1_entity_t car{},mate{};
    if(!Q1_Entity(entity,&car))return false;
    auto valid=[&](const float *stop,const float *land) {
        if(std::abs(stop[2]-land[2])>18)return false;
        int sides=0;
        for(int k=0;k<2;k++) {
            float gap=std::abs(stop[k]-land[k])-.5f*(car.maxs[k]-car.mins[k]);
            if(gap>=22 && gap<=54)++sides;
            else if(gap>-16)return false;
        }
        return sides==1;
    };
    if(!valid(a.origin,g.nodes[bank].origin) || !valid(b.origin,g.nodes[walk.to].origin))return false;
    if(cross.source==edge.source) {
        // Two separate shuttles, with a switch-operated island between
        // them. Every intermediate node is a marker, never a floor.
        auto leg=[&](int i,int flags)->const q1_link_t * {
            const auto &n=g.nodes[i];
            if(n.flags!=stationMark || n.count!=1 || g.links[n.first].flags!=flags)return nullptr;
            return &g.links[n.first];
        };
        auto across=leg(walk.to,walk.flags);
        auto board=across?leg(across->to,edge.flags):nullptr;
        auto next=board?leg(board->to,cross.flags):nullptr;
        auto land=next?leg(next->to,walk.flags):nullptr;
        if(!land || across->source!=walk.source || next->source!=board->source ||
           land->source!=board->source || g.nodes[land->to].flags || land->to==bank)return false;
        q1_entity_t pad{};
        auto bridge=g.entities.find(walk.source),shuttle=g.entities.find(board->source);
        if(bridge==g.entities.end() || shuttle==g.entities.end() ||
           !Q1_Entity(bridge->second,&pad) || !Q1_Entity(shuttle->second,&mate) ||
           !matchingCars(car,mate) || pad.solid!=4 || !pad.classname ||
           (std::strcmp(pad.classname,"door") && std::strcmp(pad.classname,"func_door")) ||
           !pad.targetname || std::strcmp(pad.targetname,car.targetname))return false;
        auto u=g.nodes[walk.to].origin,v=g.nodes[across->to].origin;
        auto c=g.nodes[board->to].origin,d=g.nodes[next->to].origin;
        if(d2(u,v)<32*32 || d2(u,v)>148*148 || std::abs(u[2]-v[2])>1 ||
           d2(c,d,0)<192*192 || std::abs(c[2]-d[2])>1 || std::abs(a.origin[2]-b.origin[2])>1 ||
           !valid(c,v) || !valid(d,g.nodes[land->to].origin))return false;
        for(int k=0;k<2;k++)
            if(std::min(u[k],v[k])<pad.origin[k]+pad.mins[k]+18 ||
               std::max(u[k],v[k])>pad.origin[k]+pad.maxs[k]-18)return false;
        g.circuits[id]={bank,edge.to,cross.to,-1,walk.source,walk.to,across->to,
                        board->source,board->to,next->to};
        edge.to=land->to;
    } else {
        if(walk.source!=edge.source || g.nodes[walk.to].flags ||
           !Q1_Entity(other->second,&mate) || !matchingCars(car,mate))return false;
        g.circuits[id]={bank,edge.to,cross.to,cross.source};
        edge.to=walk.to;
    }
    edge.flags=trainCircuit;
    return true;
}
static bool clearColumn(int seat,const q1_entity_t &jet,float base) {
    float p[3]={0,0,base+2};
    for(int k=0;k<2;k++)p[k]=jet.origin[k]+.5f*(jet.mins[k]+jet.maxs[k]);
    float high[3]={p[0],p[1],jet.origin[2]+jet.maxs[2]+16};
    return segment(seat,p,high);
}
// Some BSPs use a func_wall for the visible steps above a smooth
// collision ramp. Graph samples can be up to one riser below its surface.
// A direct segment starts solid there. Confirm actual support, headroom
// and each full-width horizontal crossing before treating it as stairs.
static bool wallSteps(int hit,const float *a,const float *b) {
    constexpr float step=18.f;
    float len=std::sqrt(d2(a,b));
    if(len<1 || len>52 || std::abs(a[2]-b[2])>36)return false;
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
    int count=int(std::ceil(len/8.f));
    bool supported=false;
    float prev[3]={};
    for(int i=0;i<=count;++i) {
        float pos[3],top[3];
        for(int k=0;k<3;++k)pos[k]=top[k]=a[k]+(b[k]-a[k])*i/count;
        top[2]+=step+.25f;
        pos[2]-=step+.25f;
        q1_trace_t tr{};
        if(!Q1_Trace(top,pos,mi,ma,-1,1,&tr) || tr.fraction>=1 || tr.allsolid ||
           tr.startsolid || tr.normal[2]<.7f || tr.contents==-4 || tr.contents==-5)return false;
        if(tr.hit==hit)supported=true;
        else if(tr.hit>0)return false; // Another mover cannot be static support here.
        pos[2]=tr.end[2]+.125f;
        if(i) {
            if(std::abs(prev[2]-pos[2])>step+.125f)return false;
            float left[3]={prev[0],prev[1],std::max(prev[2],pos[2])};
            float right[3]={pos[0],pos[1],left[2]};
            if(!segment(-1,prev,left) || !segment(-1,left,right) || !segment(-1,right,pos))return false;
        }
        std::memcpy(prev,pos,sizeof prev);
    }
    return supported;
}
static constexpr int portalDrop=Q1_TELEPORT|Q1_DROP;
// Queried for the static candidate at load and again for the actual
// live opening. A floor below a ceiling or another actor isn't a landing.
static bool clearArrival(int seat,const q1_entity_t &door,const q1_entity_t &exit,const float *land) {
    if(!door.classname || std::strcmp(door.classname,"trigger_teleport") || door.solid!=1 ||
       (door.targetname && *door.targetname) || !door.target || !*door.target ||
       !exit.classname || std::strcmp(exit.classname,"info_teleport_destination") ||
       !exit.targetname || std::strcmp(exit.targetname,door.target))return false;
    const auto a=exit.origin;
    float fall=a[2]-land[2];
    if(fall<96 || fall>424 || d2(a,land,0)>20*20)return false;
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32},zero[3]={};
    float b[3]={a[0],a[1],land[2]-5};
    q1_trace_t tr{};
    if(!Q1_Trace(a,b,mi,ma,seat<0?-1:seat+1,seat<0?2:0,&tr) ||
       tr.startsolid || tr.allsolid || tr.fraction>=1 || tr.hit!=0 ||
       tr.normal[2]<.85f || std::abs(tr.end[2]-land[2])>3)return false;
    float flat[3]={a[0],a[1],land[2]+2},end[3]={land[0],land[1],land[2]+2};
    if(!Q1_Trace(flat,end,mi,ma,seat<0?-1:seat+1,seat<0?2:0,&tr) ||
       tr.startsolid || tr.allsolid || tr.fraction<1)return false;
    for(float z=land[2]-22;z<a[2]+24;z+=20) {
        float sample[3]={a[0],a[1],z};
        if(!Q1_Trace(sample,sample,zero,zero,-1,2,&tr) || tr.contents!=-1)return false;
    }
    return true;
}
static void checkGeometry(Graph &g) {
    std::map<Cell,bool> checked;
    // Match repeatable touch volumes once. A generated platform edge
    // alone does not establish that a room can actually be called.
    std::map<std::string,int> pads,arrivals;
    std::multimap<std::string,std::pair<int,int>> buttons;
    std::vector<int> relays;
    for(const auto &pair:g.entities) {
        q1_entity_t obj{};
        if(!Q1_Entity(pair.second,&obj) || !obj.classname)continue;
        if(!std::strcmp(obj.classname,"info_teleport_destination") && obj.targetname && *obj.targetname) {
            auto slot=arrivals.emplace(obj.targetname,pair.second);
            if(!slot.second)slot.first->second=0;
        }
        if(obj.solid==4 && !std::strcmp(obj.classname,"func_button") &&
           obj.target && *obj.target && obj.health<=0)
            buttons.emplace(obj.target,std::make_pair(pair.second,0));
        if(obj.solid!=1 || std::strcmp(obj.classname,"trigger_multiple") ||
           !obj.target || !*obj.target || obj.health>0)continue;
        if(obj.targetname && *obj.targetname) {
            relays.push_back(pair.second);
            continue;
        }
        auto entry=pads.emplace(obj.target,pair.second);
        if(!entry.second)entry.first->second=0;
    }
    // A repeatable named relay can call the elevator and open its
    // upper doors on a timer. Follow one hop from real touch buttons.
    // Keep an unrelated remote panel out of the landing search.
    if(!relays.empty() && !buttons.empty()) {
        const auto direct=buttons;
        for(int id:relays) {
            q1_entity_t relay{};
            if(!Q1_Entity(id,&relay) || !relay.targetname || !relay.target)continue;
            auto range=direct.equal_range(relay.targetname);
            for(auto it=range.first;it!=range.second && buttons.size()<2*g.entities.size();++it)
                buttons.emplace(relay.target,std::make_pair(it->second.first,id));
        }
    }
    g.overhang.resize(g.nodes.size());
    for(int i=0;i<int(g.nodes.size());++i) {
        const auto &n=g.nodes[i];
        g.overhang[i]=!n.flags && overDrop(n.origin);
        for(int k=n.first;k<n.first+n.count;++k) {
            auto &edge=g.links[k];
            if(edge.flags==(Q1_PUSH|Q1_JUMP) && g.nodes[edge.to].origin[2]-n.origin[2]>96) {
                auto it=g.entities.find(edge.source);
                q1_entity_t jet{};
                auto end=g.nodes[edge.to].origin;
                bool ok=it!=g.entities.end() && Q1_Entity(it->second,&jet) && jet.solid==1 &&
                        jet.classname && !std::strcmp(jet.classname,"trigger_push");
                float gap=jet.origin[2]+jet.mins[2]-n.origin[2];
                float lip=end[2]-jet.origin[2]-jet.maxs[2];
                ok=ok && gap>=26 && gap<=74 && lip>=-56 && lip<=145 &&
                   jet.maxs[2]-jet.mins[2]>110 && jet.maxs[2]-jet.mins[2]<4100;
                for(int axis=0;axis<2;axis++) {
                    float x=jet.origin[axis]+.5f*(jet.mins[axis]+jet.maxs[axis]);
                    ok=ok && std::abs(n.origin[axis]-x)<=22 && std::abs(end[axis]-x)<=184;
                }
                if(ok)edge.flags|=windShaft;
                else edge.cost=1e7f;
                continue;
            }
            if(!(edge.flags&(Q1_PLATFORM|Q1_TELEPORT|Q1_DOOR)))continue;
            auto found=g.entities.find(edge.source);
            if(found==g.entities.end()) {
                if(edge.flags&(Q1_PLATFORM|Q1_TELEPORT))edge.cost=1e7f;
                continue;
            }
            if(edge.flags==portalDrop) {
                q1_entity_t door{},exit{};
                bool ok=Q1_Entity(found->second,&door) && door.target && *door.target;
                auto dst=ok?arrivals.find(door.target):arrivals.end();
                if(dst==arrivals.end() || dst->second<=0 || g.nodes[edge.to].flags ||
                   !Q1_Entity(dst->second,&exit) || !clearArrival(-1,door,exit,g.nodes[edge.to].origin))
                    edge.cost=1e7f;
                else g.portalDrops[edge.source]=dst->second;
                continue;
            }
            if(edge.flags==(Q1_PLATFORM|Q1_DROP|Q1_SWIM|Q1_DIVE)) {
                // Only a switch-operated horizontal lid over a real, wet
                // floor may extend the ordinary fall limit. Door bounds
                // are relative to the original BSP even after a reload.
                q1_entity_t lid{};
                auto b=g.nodes[edge.to].origin;
                float drop=n.origin[2]-b[2],span=d2(n.origin,b,0);
                bool ok=!n.flags && g.nodes[edge.to].flags==Q1_SWIM && drop>520 && drop<=1000 &&
                    span>=32*32 && span<=75*75 && Q1_Entity(found->second,&lid) &&
                    lid.solid==4 && lid.classname && !std::strcmp(lid.classname,"door") &&
                    lid.targetname && *lid.targetname && buttons.count(lid.targetname) &&
                    lid.maxs[2]-lid.mins[2]>0 && lid.maxs[2]-lid.mins[2]<=18 &&
                    std::abs(n.origin[2]-lid.maxs[2]-24)<=14;
                for(int j=0;j<2;j++)
                    ok=ok && b[j]>lid.mins[j]+17 && b[j]<lid.maxs[j]-17;
                const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
                float a[3]={n.origin[0],n.origin[1],n.origin[2]+2};
                float foot[3]={a[0],a[1],a[2]-8};
                float lip[3]={b[0],b[1],a[2]};
                q1_trace_t tr{};
                if(!ok || !Q1_Trace(a,foot,mi,ma,-1,2,&tr) || tr.startsolid || tr.allsolid ||
                   tr.fraction==1 || tr.normal[2]<.7f || tr.contents!=-1 || !segment(-1,a,lip))
                    edge.cost=1e7f;
                else edge.flags=floodedHatch;
                continue;
            }
            if(n.flags==stationMark && (edge.flags==(Q1_PLATFORM|Q1_JUMP) ||
               edge.flags==(Q1_PLATFORM|Q1_JUMP|Q1_STEP) || edge.flags==(Q1_PLATFORM|Q1_DROP|Q1_STEP)))continue;
            if(edge.flags==(Q1_PLATFORM|Q1_JUMP) && g.nodes[edge.to].flags==stationMark) {
                if(!circuit(g,i,k,found->second))edge.cost=1e7f;
                continue;
            }
            if(edge.flags==stationMark && !n.flags && !g.nodes[edge.to].flags) {
                const auto lower=g.nodes[edge.to].origin;
                float lip[3]={lower[0],lower[1],n.origin[2]};
                q1_entity_t train{};
                if(n.origin[2]-lower[2]<180 || n.origin[2]-lower[2]>510 ||
                   d2(n.origin,lip)>72*72 || !segment(-1,n.origin,lip) ||
                   !Q1_Entity(found->second,&train) || !train.classname ||
                   (std::strcmp(train.classname,"train") && std::strcmp(train.classname,"func_train")))
                    edge.cost=1e7f;
                else edge.flags=Q1_DROP|Q1_FOLLOW_DROP;
                continue;
            }
            if(edge.flags==loweringRoom) {
                q1_entity_t car{},pad{};
                auto end=g.nodes[edge.to].origin;
                bool ok=Q1_Entity(found->second,&car) && car.solid==4 && car.classname &&
                        !std::strcmp(car.classname,"door") && car.targetname && *car.targetname;
                auto it=ok?pads.find(car.targetname):pads.end();
                ok=ok && it!=pads.end() && it->second && Q1_Entity(it->second,&pad) &&
                   !n.flags && !g.nodes[edge.to].flags && n.origin[2]-end[2]>=92 &&
                   n.origin[2]-end[2]<=564 && d2(n.origin,end,0)<=190*190 &&
                   std::abs(n.origin[2]-pad.origin[2]-pad.maxs[2])<=34;
                for(int axis=0;ok && axis<2;axis++) {
                    float c=pad.origin[axis]+.5f*(pad.mins[axis]+pad.maxs[axis]);
                    ok=std::abs(end[axis]-c)<=31 && c>=car.origin[axis]+car.mins[axis]+32 &&
                       c<=car.origin[axis]+car.maxs[axis]-32;
                }
                if(ok) {
                    g.roomTriggers[edge.source]=it->second;
                    auto start=g.roomEntry.emplace(edge.source,i).first;
                    if(d2(n.origin,end,0)<d2(g.nodes[start->second].origin,end,0))start->second=i;
                }
                else edge.cost=1e7f;
                continue;
            }
            if(edge.flags&Q1_DOOR) {
                q1_entity_t wall{};
                if(Q1_Entity(found->second,&wall) && wall.solid==4 && wall.classname &&
                   !std::strcmp(wall.classname,"func_wall")) {
                    // The exporter also labels links beside a brush, on
                    // top of it or leading away. Test the actual hull.
                    const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
                    q1_trace_t tr{};
                    if(Q1_Trace(n.origin,g.nodes[edge.to].origin,mi,ma,-1,1,&tr) &&
                       (tr.startsolid || tr.allsolid || tr.fraction<1)) {
                        // A hull at the seam between two brush models may
                        // hit either one. Track whichever one blocked us.
                        if(tr.hit==found->second)edge.flags|=solidWall;
                        else if(tr.hit>0 && Q1_Entity(tr.hit,&wall) && wall.source>=0 &&
                                wall.classname && !std::strcmp(wall.classname,"func_wall")) {
                            edge.source=wall.source;
                            edge.flags|=solidWall;
                        }
                        if((edge.flags&solidWall) &&
                           !(edge.flags&~(solidWall|Q1_DOOR|Q1_STEP|Q1_JUMP)) &&
                           wallSteps(tr.hit,n.origin,g.nodes[edge.to].origin))
                            edge.flags=Q1_STEP;
                    }
                }
                continue;
            }
            if(!(edge.flags&Q1_PLATFORM))continue;
            if(edge.flags==(Q1_PLATFORM|Q1_STEP)) {
                // A shuttle may be parked round a corner or under the
                // boarding ledge when the map or save is loaded. Neither
                // station needs a walkable line to its current position.
                // interact checks actual support at boarding and exit.
                q1_entity_t train{};
                if(Q1_Entity(found->second,&train) && train.classname &&
                   !std::strcmp(train.classname,"func_button")) {
                    const auto end=g.nodes[edge.to].origin;
                    float pad[3]={train.origin[0]+.5f*(train.mins[0]+train.maxs[0]),
                                  train.origin[1]+.5f*(train.mins[1]+train.maxs[1]),
                                  train.origin[2]+train.maxs[2]+24};
                    if(train.solid!=4 || train.health>0 || !train.target || !*train.target ||
                       n.flags || g.nodes[edge.to].flags || d2(n.origin,pad)>44*44 ||
                       end[2]-pad[2]<12 || end[2]-pad[2]>240 || d2(pad,end,0)>640*640)
                        edge.cost=1e7f;
                    continue;
                }
                if(!Q1_Entity(found->second,&train) || !train.classname ||
                   (std::strcmp(train.classname,"train") && std::strcmp(train.classname,"func_train")))
                    edge.cost=1e7f;
                continue;
            }
            for(int j:{i,edge.to}) {
                auto key=Cell{edge.source,j};
                auto it=checked.find(key);
                if(it==checked.end()) {
                    q1_entity_t mover{};
                    if(!Q1_Entity(found->second,&mover))break;
                    it=checked.emplace(key,deckAccess(g.nodes[j].origin,mover)).first;
                    if(it->second && edge.flags==Q1_PLATFORM && mover.classname &&
                       (!std::strcmp(mover.classname,"train") || !std::strcmp(mover.classname,"func_train"))) {
                        auto &stops=g.trainStops[edge.source];
                        float z=g.nodes[j].origin[2];
                        if(std::none_of(stops.begin(),stops.end(),[z](float height) {
                            return std::abs(height-z)<8;
                        }))stops.push_back(z);
                    }
                }
                if(!it->second) {edge.cost=1e7f;break;}
            }
            // A thin button-operated lift may extend under a low lintel.
            // Record the two landings only for an accessible up route with
            // a real touch control at the foot of the shaft.
            if(edge.flags!=Q1_PLATFORM || edge.cost>=1e7f || g.buttonLifts.count(edge.source) ||
               g.nodes[edge.to].origin[2]-n.origin[2]<64)continue;
            q1_entity_t car{};
            if(!Q1_Entity(found->second,&car) || car.solid!=4 || !car.classname ||
               std::strcmp(car.classname,"door") || !car.targetname || !*car.targetname ||
               car.maxs[2]-car.mins[2]>80)continue;
            auto range=buttons.equal_range(car.targetname);
            for(auto it=range.first;it!=range.second;++it) {
                q1_entity_t panel{};
                if(!Q1_Entity(it->second.first,&panel))continue;
                bool local=true;
                for(int d=0;d<3;d++) {
                    float c=panel.origin[d]+.5f*(panel.mins[d]+panel.maxs[d]);
                    if(d==2) local=local && std::abs(n.origin[2]-c)<56;
                    else local=local && c>=car.origin[d]+car.mins[d]-24 &&
                                        c<=car.origin[d]+car.maxs[d]+24;
                }
                if(!local)continue;
                g.buttonLifts[edge.source]={n.origin[2],g.nodes[edge.to].origin[2],it->second.first,it->second.second};
                break;
            }
        }
    }
}
// A direct diagonal trace from a swimmer into a stone lip is blocked,
// even when the water jump has room to rise and then cross the edge.
// Only add a return for a known dry ledge beside an open surface.
// Leave underwater passages, hazards and controlled edges directional.
static void checkBank(int bank,const q1_link_t &drop) {
    const auto &land=map.nodes[bank],&wet=map.nodes[drop.to];
    const bool submerged=(drop.flags&Q1_DIVE)!=0;
    if(drop.source!=-1 || drop.cost>=1e7f || land.flags ||
       wet.flags!=(submerged?(Q1_SWIM|Q1_DIVE):Q1_SWIM))return;
    auto a=wet.origin,b=land.origin;
    float rise=b[2]-a[2],len=std::sqrt(d2(a,b,0));
    if(rise<=18 || rise>(submerged?72:54) || len<10 || len>36)return;
    float cost=120+len+rise;
    if(!map.banks.empty() && map.banks[drop.to]>=0 && map.links[map.banks[drop.to]].cost<=cost)return;
    for(int k=wet.first;k<wet.first+wet.count;k++)if(map.links[k].to==bank)return;
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32},zero[3]={};
    float high[3]={a[0],a[1],b[2]+6};
    float end[3]={b[0]+26*(b[0]-a[0])/len,b[1]+26*(b[1]-a[1])/len,b[2]+6};
    float down[3]={end[0],end[1],end[2]-21};
    q1_trace_t tr{};
    if(submerged) {
        // The last 32-unit sample can still have its eyes just below
        // water. Locate the real surface instead of treating a pool with
        // no eye-clear samples as one-way. Maximum dry lip is 16 units
        // above the waterline, plus the 24-unit standing offset.
        float sample[3]={a[0],a[1],a[2]};
        int h=0;
        for(;h<=32;h+=2) {
            sample[2]=a[2]+h;
            if(!Q1_Trace(sample,sample,zero,zero,-1,2,&tr))return;
            if(tr.contents==-1)break;
            if(tr.contents!=-3)return;
        }
        if(h<22 || h>32 || rise-h>40)return;
    }
    if(!Q1_Trace(a,a,zero,zero,-1,2,&tr) || tr.contents!=-3 ||
       !segment(-1,a,high) || !segment(-1,high,end) ||
       !Q1_Trace(end,down,mi,ma,-1,1,&tr) || tr.startsolid || tr.allsolid ||
       tr.hit>0 || tr.fraction==1 || tr.normal[2]<.7f || tr.contents!=-1)return;
    float foot[3]={tr.end[0],tr.end[1],tr.end[2]-22};
    if(!Q1_Trace(foot,foot,zero,zero,-1,2,&tr) || tr.contents!=-1)return;
    if(map.banks.empty())map.banks.resize(map.nodes.size(),-1);
    int &link=map.banks[drop.to];
    if(link<0) {
        link=int(map.links.size());
        map.links.emplace_back();
    }
    map.links[link]={bank,Q1_SWIM,-1,cost};
}
// A sliding floor is a crossing while shut and sometimes a one-way route
// downstairs while open. Derive potential entrances from the two banks of
// each bridge. Never add a reverse edge or extend the generic safe fall.
static void findShafts() {
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
    std::map<Cell,int> sampled;
    for(int i=0;i<int(map.nodes.size());++i) {
        const auto &n=map.nodes[i];
        for(int k=n.first;k<n.first+n.count;++k) {
            const auto edge=map.links[k];
            if(edge.flags==(Q1_DROP|Q1_SWIM) || edge.flags==(Q1_DROP|Q1_SWIM|Q1_DIVE) ||
               edge.flags==(Q1_SWIM|Q1_DIVE))checkBank(i,edge);
            if((edge.flags&(Q1_PLATFORM|Q1_DOOR))!=(Q1_PLATFORM|Q1_DOOR) || edge.cost>=1e7f)continue;
            auto b=map.nodes[edge.to].origin;
            if(std::abs(n.origin[2]-b[2])>24)continue;
            float p[3];
            for(int j=0;j<3;j++)p[j]=(n.origin[j]+b[j])*.5f;
            float below[3]={p[0],p[1],p[2]-520};
            q1_trace_t tr{};
            if(!Q1_Trace(p,below,mi,ma,-1,2,&tr) || tr.startsolid || tr.allsolid ||
               tr.fraction==1 || tr.normal[2]<.7f || p[2]-tr.end[2]<180)continue;
            int bottom=nearest(tr.end,true);
            if(bottom<0 || d2(tr.end,map.nodes[bottom].origin)>22*22 ||
               !sampled.emplace(Cell{edge.source,bottom},1).second)continue;
            const auto landing=map.nodes[bottom].origin;
            float lip[3]={landing[0],landing[1],p[2]};
            int x=int(std::round(lip[0]/map.cell)),y=int(std::round(lip[1]/map.cell));
            for(int dx=-2;dx<=2;dx++)for(int dy=-2;dy<=2;dy++) {
                auto at=map.byCell.find({x+dx,y+dy});
                if(at==map.byCell.end())continue;
                for(int start:at->second) {
                    const auto a=map.nodes[start].origin;
                    if(std::abs(a[2]-lip[2])>16 || d2(a,lip)>60*60 || d2(a,lip)<12*12)continue;
                    q1_trace_t access{};
                    if(!Q1_Trace(a,lip,mi,ma,-1,2,&access) || access.fraction<1 ||
                       access.startsolid || access.allsolid)continue;
                    if(map.descents.empty())map.descents.resize(map.nodes.size(),-1);
                    int &link=map.descents[start];
                    float cost=distance(start,bottom)+400;
                    if(link>=0 && map.links[link].cost<=cost)continue;
                    if(link<0) {
                        link=int(map.links.size());
                        map.links.emplace_back();
                    }
                    map.links[link]={bottom,Q1_DROP|Q1_FOLLOW_DROP,edge.source,cost};
                }
            }
        }
    }
}
// Check enough depth below a surface sample to actually break a fall.
// Verify the entire column again as the follower reaches the rim.
static bool clearPool(int seat,float top,const float *p,int mask) {
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32},zero[3]={};
    float a[3]={p[0],p[1],top},b[3]={p[0],p[1],p[2]-72};
    q1_trace_t tr{};
    if(!Q1_Trace(a,b,mi,ma,seat<0?-1:seat+1,mask,&tr) ||
       tr.startsolid || tr.allsolid || tr.fraction<1)return false;
    for(float z=b[2]-20;z<top;z+=16) {
        float sample[3]={p[0],p[1],z};
        if(!Q1_Trace(sample,sample,zero,zero,-1,2,&tr) ||
           (tr.contents!=-3 && (tr.contents!=-1 || z<=p[2])))return false;
    }
    float eye[3]={p[0],p[1],p[2]+26};
    return Q1_Trace(eye,eye,zero,zero,-1,2,&tr) && tr.contents==-1;
}
// A leader can leave a lift by a tall, one-way ledge. The grid deliberately
// has no ordinary walk/drop link beyond 220 units. Pair only adjacent
// samples with a clear standing hull and an exit on the lower floor or pool.
// Prefer ordinary stairs. Neither combat pursuit nor arena bots use this.
static void findLedges() {
    if(map.cell<16 || map.cell>40)return;
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
    auto support=[&](const float *a,const float *p) {
        float below[3]={p[0],p[1],p[2]-5};
        q1_trace_t tr{};
        return Q1_Trace(a,below,mi,ma,-1,2,&tr) && !tr.startsolid && !tr.allsolid &&
               tr.fraction<1 && tr.hit==0 && tr.normal[2]>.85f &&
               std::abs(tr.end[2]-p[2])<2 && tr.contents==-1;
    };
    for(const auto &column:map.byCell) {
        if(column.second.size()>16)continue;
        const auto &key=column.first;
        for(Cell neighbor:{Cell{key.first+1,key.second},Cell{key.first,key.second+1}}) {
            auto next=map.byCell.find(neighbor);
            if(next==map.byCell.end() || next->second.size()>16)continue;
            for(int i:column.second)for(int j:next->second) {
                int upper=map.nodes[i].origin[2]>map.nodes[j].origin[2]?i:j;
                int lower=upper==i?j:i;
                bool pool=map.nodes[lower].flags==Q1_SWIM;
                if(map.nodes[upper].flags || (!pool && map.nodes[lower].flags))continue;
                auto a=map.nodes[upper].origin,b=map.nodes[lower].origin;
                float drop=a[2]-b[2];
                if(drop<=220 || drop>(pool?960:512) || d2(a,b,0)<16*16 || d2(a,b,0)>40*40 ||
                   (!map.descents.empty() && map.descents[upper]>=0))continue;
                const auto &n=map.nodes[lower];
                bool exit=false;
                for(int k=n.first;k<n.first+n.count;++k) {
                    const auto &e=map.links[k];
                    if(e.cost>=1e7f || e.flags!=(pool?Q1_SWIM:0) ||
                       map.nodes[e.to].flags!=(pool?Q1_SWIM:0))continue;
                    auto q=map.nodes[e.to].origin;
                    if(std::abs(q[2]-b[2])<10 && d2(a,q,0)>d2(a,b,0)) {exit=true;break;}
                }
                if(!exit)continue;
                float lip[3]={b[0],b[1],a[2]};
                q1_trace_t tr{};
                if(!support(a,a) || !(pool?clearPool(-1,a[2],b,2):support(lip,b)) ||
                   !Q1_Trace(a,lip,mi,ma,-1,2,&tr) || tr.fraction<1 || tr.startsolid || tr.allsolid)continue;
                if(map.descents.empty())map.descents.resize(map.nodes.size(),-1);
                map.descents[upper]=int(map.links.size());
                map.ledgeRims.emplace(map.descents[upper],upper);
                map.links.push_back({lower,pool?poolLedge:dryLedge,-1,drop+860.f});
            }
        }
    }
}
// A train may rise out of a pool, travel through the landing and return
// below it. Reconstruct the four live corners, even when loading mid-ride.
// The ordinary grid has neither the submerged deck nor a stationary stop.
static void findPoolTrains() {
    std::map<std::string,int> names;
    std::vector<int> cars;
    std::multimap<std::string,int> switches;
    for(auto &pair:map.entities) {
        q1_entity_t e{};
        if(!Q1_Entity(pair.second,&e) || !e.classname || !e.target || !*e.target)continue;
        if(!std::strcmp(e.classname,"trigger_once") && e.solid==1)
            switches.emplace(e.target,e.id);
        if(!e.targetname || !*e.targetname)continue;
        if(!std::strcmp(e.classname,"path_corner")) {
            if(!names.emplace(e.targetname,e.id).second)names[e.targetname]=-1;
        } else if(!std::strcmp(e.classname,"train") && e.solid==4)cars.push_back(e.id);
    }
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32},zero[3]={};
    for(int id:cars) {
        q1_entity_t car{},c[4]{};
        if(!Q1_Entity(id,&car))continue;
        auto first=names.find(car.target),it=first;
        int count=0;
        while(count<4 && it!=names.end() && it->second>0 && Q1_Entity(it->second,&c[count]))
            it=names.find(c[count++].target);
        if(count!=4 || it!=first || c[0].id==c[2].id)continue;
        int i=0;
        while(i<4 && c[(i+1)%4].origin[2]-c[i].origin[2]<160)++i;
        if(i==4)continue;
        auto a=c[i].origin,b=c[(i+1)%4].origin,d=c[(i+2)%4].origin,f=c[(i+3)%4].origin;
        int axis=std::abs(d[0]-b[0])>1?0:1,side=1-axis;
        float run=d[axis]-b[axis],rise=b[2]-a[2];
        float depth=car.maxs[axis]-car.mins[axis],width=car.maxs[side]-car.mins[side];
        float offset=car.maxs[2]-car.mins[2]+24;
        if(d2(a,b,0)>1 || d2(d,f,0)>1 || std::abs(d[side]-b[side])>1 ||
           std::abs(a[2]-f[2])>1 || std::abs(b[2]-d[2])>1 || rise>1280 ||
           depth<48 || depth>128 || width<64 || width>256 || offset<28 || offset>80 ||
           std::abs(run)<depth || std::abs(run)>256)continue;
        float top=b[2]+offset,dir=run>0?1.f:-1.f;
        float center[3]={a[0]+(car.maxs[0]-car.mins[0])*.5f,a[1]+(car.maxs[1]-car.mins[1])*.5f,top};
        float exit[3]={center[0],center[1],top+10};
        exit[axis]+=dir*std::min(80.f,std::abs(run)-8);
        int end=nearest(exit,true);
        if(end<0 || map.nodes[end].flags)continue;
        auto land=map.nodes[end].origin;
        if(std::abs(land[side]-center[side])>16 || std::abs(land[2]-top)>17 ||
           (land[axis]-center[axis])*dir<depth*.5f+6 || d2(land,center,0)>112*112)continue;
        int start=-1;
        float best=18*18;
        auto col=Cell{int(std::round(center[0]/map.cell)),int(std::round(center[1]/map.cell))};
        auto nodes=map.byCell.find(col);
        if(nodes==map.byCell.end())continue;
        for(int j:nodes->second) {
            const auto &n=map.nodes[j];
            float dz=top-n.origin[2],cost=d2(n.origin,center,0);
            if(n.flags==Q1_SWIM && dz>=96 && dz<rise-32 && cost<best) {start=j;best=cost;}
        }
        if(start<0 || (!map.banks.empty() && map.banks[start]>=0))continue;
        const auto water=map.nodes[start].origin;
        bool active=car.nextthink>0 || d2(car.velocity,zero)>1;
        auto range=switches.equal_range(car.targetname);
        for(auto s=range.first;!active && s!=range.second;++s) {
            q1_entity_t trigger{};
            if(!Q1_Entity(s->second,&trigger))continue;
            bool inside=true;
            for(int k=0;k<3;++k)if(water[k]<trigger.origin[k]+trigger.mins[k] ||
               water[k]>trigger.origin[k]+trigger.maxs[k])inside=false;
            active=inside;
        }
        if(!active)continue;
        q1_trace_t tr{};
        auto clear=[&](const float *from,const float *to) {
            return Q1_Trace(from,to,mi,ma,-1,2,&tr) && !tr.allsolid && !tr.startsolid && tr.fraction==1;
        };
        center[2]=std::max(top,land[2])+.5f;
        float eye[3]={water[0],water[1],water[2]+24};
        float floor[3]={land[0],land[1],land[2]-4};
        if(!clear(water,center) || !clear(center,land) ||
           !Q1_Trace(water,water,zero,zero,-1,2,&tr) || tr.contents!=-3 ||
           !Q1_Trace(eye,eye,zero,zero,-1,2,&tr) || tr.contents!=-1 ||
           !Q1_Trace(land,floor,mi,ma,-1,2,&tr) || tr.startsolid || tr.allsolid ||
           tr.fraction>=1 || tr.normal[2]<.85f || tr.contents!=-1)continue;
        if(map.banks.empty())map.banks.resize(map.nodes.size(),-1);
        int link=int(map.links.size());
        map.banks[start]=link;
        map.links.push_back({end,poolTrain,car.source,6.f*(rise+std::abs(run))});
        map.poolTrains[link]={start,axis,{center[0],center[1]},top,width};
    }
}
// A pair of thin, opposite floor triggers can control a descending gate
// over a stepped threshold. The static grid cannot see the cutout in the
// *lowered* brush. Add a possible crossing between dry entry floors only.
// The actual aperture must be measured again, in place, before use.
// A sliding floor can extend a low bank toward a higher diving board.
// The static grid only sees the pool. Connect the two permanent banks,
// validating the moving part again at search time and before takeoff.
static bool deckReady(const q1_entity_t &d,int axis,float sign) {
    return d.solid==4 && std::abs(d.velocity[0])+std::abs(d.velocity[1])+std::abs(d.velocity[2])<1 &&
           std::abs(d.origin[2])<1 && std::abs(d.origin[1-axis])<1 &&
           d.origin[axis]*sign>=d.maxs[axis]-d.mins[axis]-12;
}
static void findDeckJumps() {
    for(const auto &pair:map.entities) {
        q1_entity_t d{};
        if(!Q1_Entity(pair.second,&d) || !d.classname || std::strcmp(d.classname,"door") ||
           !d.targetname || !*d.targetname || d.maxs[2]-d.mins[2]>16)continue;
        int x=d.maxs[0]-d.mins[0]<d.maxs[1]-d.mins[1]?0:1,y=1-x;
        float width=d.maxs[y]-d.mins[y],length=d.maxs[x]-d.mins[x];
        if(width<192 || length<96 || length>160)continue;
        for(float sign:{-1.f,1.f}) {
            float bank[3]={0,0,d.maxs[2]+32};
            bank[x]=(d.mins[x]+d.maxs[x])*.5f;
            bank[y]=(d.mins[y]+d.maxs[y])*.5f;
            int end=nearest(bank,true);
            if(end<0 || d2(bank,map.nodes[end].origin)>24*24)continue;
            float run[3]={bank[0],bank[1],bank[2]+64};
            run[x]+=sign*(length*1.5f+232);
            int start=nearest(run,true);
            if(start<0 || d2(run,map.nodes[start].origin)>26*26 ||
               (!map.banks.empty() && map.banks[start]>=0))continue;
            auto a=map.nodes[start].origin,b=map.nodes[end].origin;
            if(std::abs(a[y]-b[y])>20 || a[2]-b[2]<40 || a[2]-b[2]>85)continue;
            float high[3]={a[0],a[1],a[2]+48},far[3]={b[0],b[1],high[2]};
            if(!segment(-1,a,high) || !segment(-1,high,far) || !segment(-1,far,b))continue;
            float zero[3]={},pool[3]={a[0],a[1],b[2]-96};
            pool[x]=a[x]-sign*128;
            q1_trace_t tr{};
            if(!Q1_Trace(pool,pool,zero,zero,-1,2,&tr) || tr.contents!=-3)continue;
            if(map.banks.empty())map.banks.resize(map.nodes.size(),-1);
            map.banks[start]=int(map.links.size());
            map.links.push_back({end,extendedDeck,d.source,620.f});
        }
    }
}
// A closed sliding lid can hide the last swimming stroke to a dry
// bank. Pair adjacent samples at the pool rim, using only static
// geometry during discovery. Recheck the live hull before use.
static void findHatchBanks(const q1_entity_t &lid) {
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32},zero[3]={};
    for(int axis:{0,1})for(float sign:{-1.f,1.f}) {
        float p[3]={.5f*(lid.mins[0]+lid.maxs[0]),.5f*(lid.mins[1]+lid.maxs[1]),lid.maxs[2]+8};
        p[axis]=(sign<0?lid.mins[axis]:lid.maxs[axis])-sign*32;
        int from=nearest(p,false);
        if(from<0 || map.nodes[from].flags!=Q1_SWIM || (!map.banks.empty() && map.banks[from]>=0))continue;
        auto a=map.nodes[from].origin;
        if(d2(a,p)>18*18)continue;
        p[axis]+=sign*map.cell;p[2]+=48;
        int to=nearest(p,true);
        if(to<0 || map.nodes[to].flags || d2(p,map.nodes[to].origin)>18*18)continue;
        auto b=map.nodes[to].origin;
        float top[3]={a[0],a[1],b[2]+6},landing[3]={b[0],b[1],b[2]+6};
        landing[axis]+=sign*26;
        float floor[3]={landing[0],landing[1],b[2]-14};
        q1_trace_t tr{};
        if(b[2]-a[2]<24 || b[2]-a[2]>50 || (b[axis]-a[axis])*sign<12 ||
           !Q1_Trace(a,a,zero,zero,-1,2,&tr) || tr.contents!=-3 ||
           !Q1_Trace(top,landing,mi,ma,-1,2,&tr) || tr.startsolid || tr.fraction<1 ||
           !Q1_Trace(landing,floor,mi,ma,-1,2,&tr) || tr.startsolid ||
           tr.fraction>=1 || tr.normal[2]<.7f || tr.contents!=-1)continue;
        if(map.banks.empty())map.banks.resize(map.nodes.size(),-1);
        map.banks[from]=int(map.links.size());
        map.links.push_back({to,hatchBank,lid.source,115.f});
    }
}
static bool clearHatchBank(const q1_link_t &edge,const float *a,int seat) {
    q1_entity_t lid{};
    const float zero[3]={};
    if(!original(edge.source,lid) || lid.solid!=4 || d2(lid.velocity,zero)>1 ||
       d2(lid.origin,zero)<32*32)return false;
    auto b=map.nodes[edge.to].origin;
    float high[3]={a[0],a[1],b[2]+6};
    return segment(seat,a,high) && segment(seat,high,b);
}
static void findSills() {
    std::map<std::string,std::vector<int>> plates;
    std::map<std::string,std::vector<int>> submerged;
    for(auto &entry:map.entities) {
        q1_entity_t e{};
        if(Q1_Entity(entry.second,&e) && e.solid==1 && e.classname && e.target && *e.target &&
           !std::strcmp(e.classname,"trigger_multiple"))plates[e.target].push_back(entry.first);
        if(e.solid==1 && e.classname && !std::strcmp(e.classname,"trigger_once") &&
           e.target && *e.target && !e.damageable && (!e.targetname || !*e.targetname)) {
            float p[3],zero[3]={};q1_trace_t tr{};
            for(int j=0;j<3;++j)p[j]=e.origin[j]+(e.mins[j]+e.maxs[j])*.5f;
            if(Q1_Trace(p,p,zero,zero,-1,2,&tr) && tr.contents==-3)
                submerged[e.target].push_back(entry.first);
        }
    }
    if(plates.empty() && submerged.empty())return;
    for(auto &entry:map.entities) {
        q1_entity_t d{},a{},b{};
        if(!Q1_Entity(entry.second,&d) || d.solid!=4 || !d.classname || std::strcmp(d.classname,"door") ||
           !d.targetname || !*d.targetname)continue;
        auto wet=submerged.find(d.targetname);
        if(wet!=submerged.end() && wet->second.size()==1 && d.maxs[2]-d.mins[2]<=24 &&
           d.maxs[0]-d.mins[0]>=80 && d.maxs[1]-d.mins[1]>=80) {
            map.swimSwitches[d.source]=wet->second.front();
            findHatchBanks(d);
        }
        auto it=plates.find(d.targetname);
        // A broad trigger over a long, thin floor can retract the
        // floor sideways. Record the live pair without changing the
        // grid or assuming that a stationary deck is safe to board.
        if(it!=plates.end() && it->second.size()==1 && original(it->second[0],a)) {
            int x=(d.maxs[1]-d.mins[1]>d.maxs[0]-d.mins[0]),y=1-x;
            float length=d.maxs[x]-d.mins[x],width=d.maxs[y]-d.mins[y];
            if(length>=520 && length<=1200 && width>=96 && width<=256 && length>3*width &&
               d.maxs[2]-d.mins[2]<=32 && std::abs(d.origin[x])<.1f && std::abs(d.origin[2])<.1f &&
               a.mins[x]>=d.mins[x] && a.maxs[x]<=d.maxs[x] && a.maxs[x]-a.mins[x]>=length*.6f &&
               a.mins[y]>=d.mins[y] && a.maxs[y]<=d.maxs[y] && a.maxs[y]-a.mins[y]>=width*.5f &&
               a.mins[2]>=d.maxs[2] && a.mins[2]<=d.maxs[2]+24 && a.maxs[2]>d.maxs[2]+24)
                map.spans.push_back({d.source,a.source,x});
        }
        if(it==plates.end() || it->second.size()!=2 || !original(it->second[0],a) ||
           !original(it->second[1],b))continue;
        int x=d.maxs[0]-d.mins[0]<d.maxs[1]-d.mins[1]?0:1,y=1-x;
        float width=d.maxs[y]-d.mins[y],thick=d.maxs[x]-d.mins[x];
        if(thick<6 || thick>24 || width<72 || width>240 || d.origin[x] || d.origin[y])continue;
        float mid=(d.maxs[x]+d.mins[x])*.5f,side=(d.maxs[y]+d.mins[y])*.5f;
        float z=a.origin[2]+(a.mins[2]+a.maxs[2])*.5f;
        if(d.mins[2]<z+32 || d.mins[2]>z+112 || d.maxs[2]-d.mins[2]<80)continue;
        float dist[2];bool fit=true;
        int k=0;
        for(auto t:{&a,&b}) {
            dist[k++]=t->origin[x]+(t->maxs[x]+t->mins[x])*.5f-mid;
            fit=fit && t->maxs[x]-t->mins[x]<=8 &&
                std::abs(t->origin[y]+t->mins[y]-d.mins[y])<4 &&
                std::abs(t->origin[y]+t->maxs[y]-d.maxs[y])<4 &&
                std::abs(t->origin[2]+(t->mins[2]+t->maxs[2])*.5f-z)<3;
        }
        float r=std::abs(dist[0]);
        if(!fit || std::abs(dist[0]+dist[1])>3 || r<23+thick*.25f || r>47)continue;
        int banks[2];float height[2];
        const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
        for(int i=0;i<2;++i) {
            float p[3]={0,0,z},q[3];p[x]=mid+dist[i]+(dist[i]>0?28.f:-28.f);p[y]=side;
            std::memcpy(q,p,12);q[2]-=36;
            q1_trace_t tr{};
            if(!Q1_Trace(p,q,mi,ma,-1,2,&tr) || tr.fraction>=1 || tr.startsolid || tr.allsolid ||
               tr.normal[2]<.9f || tr.contents!=-1) {fit=false;break;}
            height[i]=tr.end[2];
            int n=nearest(tr.end,true);
            if(n<0 || map.nodes[n].flags || d2(tr.end,map.nodes[n].origin)>22*22 ||
               std::abs(map.nodes[n].origin[2]-height[i])>4) {fit=false;break;}
            banks[i]=n;
        }
        if(!fit || std::abs(height[1]-height[0])>4 || banks[0]==banks[1])continue;
        if(map.banks.empty())map.banks.resize(map.nodes.size(),-1);
        for(int i=0;i<2;++i) {
            int &link=map.banks[banks[i]];
            if(link>=0)continue;
            link=int(map.links.size());
            map.links.push_back({banks[1-i],movingSill,d.source,620.f});
            map.sills[link]={x,dist[i]<0?1:-1,it->second[i],r+8,width,height[i]};
        }
    }
}
static bool openShaft(int seat,float top,const q1_link_t &edge,const float *offset=nullptr) {
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32},zero[3]={};
    const auto floor=offset?offset:map.nodes[edge.to].origin;
    if(edge.flags==poolLedge)return top-floor[2]<=968 && clearPool(seat,top+2,floor,1);
    float a[3]={floor[0],floor[1],top+2},b[3]={floor[0],floor[1],floor[2]-8};
    q1_trace_t tr{};
    const bool wet=edge.flags==floodedHatch,ledge=edge.flags==dryLedge;
    if(!Q1_Trace(a,b,mi,ma,seat+1,1,&tr) || tr.startsolid || tr.allsolid || tr.fraction==1 ||
       tr.normal[2]<.7f || tr.end[2]>floor[2]+100 || top-tr.end[2]>(wet?1008:520))return false;
    if(ledge && (tr.hit!=0 || tr.contents!=-1 || std::abs(tr.end[2]-floor[2])>2 ||
                 tr.normal[2]<.85f))return false;
    if(wet) {
        q1_entity_t lid{};
        if(!original(edge.source,lid) || lid.solid!=4 || tr.hit!=0 ||
           tr.contents!=-3 || std::abs(tr.end[2]-floor[2])>4)return false;
        for(float speed:lid.velocity)if(std::abs(speed)>.1f)return false;
    }
    // Test the water column as well as the actual contact point. A live
    // moving stair may stand above the static floor of the shaft.
    int wetSamples=0;
    for(float z=tr.end[2]-22;z<top;z+=24) {
        float point[3]={a[0],a[1],z};
        q1_trace_t sample{};
        if(!Q1_Trace(point,point,zero,zero,-1,2,&sample) || sample.contents==-4 || sample.contents==-5 ||
           (wet && z<tr.end[2] && sample.contents!=-3) ||
           (ledge && sample.contents!=-1 && sample.contents!=-3))
            return false;
        if(sample.contents==-3)++wetSamples;
    }
    // A suspended sheet of water can interrupt a fall to a dry floor.
    // Keep the 432-unit cap for uninterrupted falls.
    if(ledge && top-tr.end[2]>432 && wetSamples<3)return false;
    return true;
}
static bool descent(Plan &p,int seat,const q1_entity_t &me,float now,int abilities,q1_goal_t &out) {
    if(p.descent<0)return false;
    const auto &edge=map.links[p.descent];
    bool falling=p.rim-me.origin[2]>24;
    bool landed=falling && (me.flags&512);
    if(falling && edge.flags==poolLedge) {
        q1_player_t player{};
        if(Q1_Player(seat,&player) && player.water>=2)landed=true;
    }
    bool blocked=false;
    float beyond[3]={};
    const float *floor=map.nodes[edge.to].origin;
    if(!falling && (edge.flags==dryLedge || edge.flags==poolLedge)) {
        // A hull can balance on the very edge of a grid column. If it has
        // braked there, aim a few units past it. Recheck the whole fall,
        // including the shifted landing and any actors under this rider.
        if((me.flags&512) && now-p.entered>.2f && d2(floor,me.origin,0)<10*10) {
            auto rim=map.ledgeRims.find(p.descent);
            if(rim!=map.ledgeRims.end()) {
                const auto from=map.nodes[rim->second].origin;
                float scale=8.f/std::sqrt(d2(floor,from,0));
                for(int k=0;k<2;k++)beyond[k]=floor[k]+(floor[k]-from[k])*scale;
                beyond[2]=floor[2];
                if(openShaft(seat,p.rim,edge,beyond))floor=beyond;
            }
        }
        float lip[3]={floor[0],floor[1],me.origin[2]};
        float below[3]={floor[0],floor[1],floor[2]-5};
        q1_trace_t tr{};
        blocked=d2(lip,me.origin)>68*68 || !segment(seat,me.origin,lip);
        if(!blocked)blocked=edge.flags==poolLedge?!clearPool(seat,p.rim,floor,0):
                (!Q1_Trace(lip,below,me.mins,me.maxs,seat+1,0,&tr) || tr.startsolid ||
                 tr.allsolid || tr.hit!=0 || tr.fraction==1 || std::abs(tr.end[2]-floor[2])>2);
    }
    if(landed || blocked || now<p.entered || now-p.entered>3 ||
       (!falling && (!(abilities&Q1_FOLLOW_DROP) || me.health<=15 || !openShaft(seat,p.rim,edge)))) {
        p.descent=-1;p.progress=now;p.expires=0;
        if(!landed) {p.avoid=edge.to;p.until=now+3;}
        return false;
    }
    out.id=edge.to;out.link=edge.flags;out.source=edge.source;out.status=1;
    std::memcpy(out.point,floor,12);
    out.distance=std::sqrt(d2(out.point,me.origin));
    return true;
}
static bool raisedFloor(int seat,const q1_entity_t &me,int &node) {
    if(!(me.flags&512))return false;
    int near=nearest(me.origin,false);
    if(near<0)return false;
    const float *q=map.nodes[near].origin;
    float dz=me.origin[2]-q[2];
    if(dz<18 || dz>108 || d2(me.origin,q,0)>36*36)return false;
    float a[3]={me.origin[0],me.origin[1],me.origin[2]+1};
    float b[3]={a[0],a[1],me.origin[2]-3};
    q1_trace_t tr{};
    q1_entity_t support{};
    if(!Q1_Trace(a,b,me.mins,me.maxs,seat+1,1,&tr) || tr.fraction==1 || tr.hit<=0 ||
       !Q1_Entity(tr.hit,&support) || support.solid!=4)return false;
    // A lower room floor can be less than the 52-unit nearest-floor
    // tolerance above a stair sample. Only relax that sample for an
    // actual rider, never for a static ledge above a different floor.
    if(node>=0 && (!map.roomTriggers.count(support.source) || node!=near))return false;
    node=near;
    return true;
}
// Some lifts are tall doors. While raised they cover an ordinary downward
// link. A follower can press the touch button on that deck to descend to
// the leader. Movement is ordinary user input, with no scripted activation.
static bool rideDoor(Plan &p,int seat,const q1_entity_t &me,float now,int abilities,
                     const float *dest,q1_goal_t &out,int landing=-1) {
    if(!(abilities&Q1_FOLLOW_DROP) || me.health<=15 || !(me.flags&512)) {
        p.panel=0;
        return false;
    }
    q1_entity_t door{},button{};
    const float zero[3]={};
    if(!p.panel) {
        if(landing<0 || (now<p.checkPanel && p.checkPanel-now<1.f))return false;
        const auto below=map.nodes[landing].origin;
        if(below[2]>me.origin[2]-55 || dest[2]>me.origin[2]-48 ||
           d2(me.origin,below,0)>76*76)return false;
        p.checkPanel=now+.25f;
        float a[3]={below[0],below[1],me.origin[2]+2};
        q1_trace_t tr{};
        if(!Q1_Trace(a,below,me.mins,me.maxs,seat+1,1,&tr) || tr.hit<=0 ||
           tr.startsolid || tr.allsolid || tr.normal[2]<.8f ||
           !Q1_Entity(tr.hit,&door) || door.solid!=4 || !door.classname ||
           std::strcmp(door.classname,"door") || !door.targetname || !*door.targetname ||
           std::abs(door.origin[2]+door.maxs[2]+24-me.origin[2])>18 ||
           door.maxs[2]-door.mins[2]<48 || std::abs(door.velocity[2])>1)return false;
        int control=0;
        for(const auto &pair:map.entities) {
            q1_entity_t other{};
            if(!Q1_Entity(pair.second,&other) || pair.second==tr.hit)continue;
            if(other.targetname && !std::strcmp(other.targetname,door.targetname))return false;
            if(!other.target || std::strcmp(other.target,door.targetname) || !other.classname ||
               std::strcmp(other.classname,"func_button") || other.health>0 || other.solid!=4)continue;
            float c[3];
            for(int i=0;i<3;i++)c[i]=other.origin[i]+.5f*(other.mins[i]+other.maxs[i]);
            if(std::abs(c[2]-me.origin[2])>36 || d2(me.origin,c)>152*152 ||
               c[0]<door.origin[0]+door.mins[0] || c[0]>door.origin[0]+door.maxs[0] ||
               c[1]<door.origin[1]+door.mins[1] || c[1]>door.origin[1]+door.maxs[1])continue;
            float eye[3]={me.origin[0],me.origin[1],me.origin[2]+22};
            q1_trace_t sight{};
            if(!Q1_Trace(eye,c,zero,zero,seat+1,1,&sight) || sight.startsolid ||
               sight.allsolid || (sight.fraction<1 && sight.hit!=pair.second))continue;
            if(control)return false;
            button=other;control=pair.second;
        }
        if(!control)return false;
        p.car=tr.hit;p.panel=control;p.landing=landing;p.panelUntil=now+4;
    } else if(now>p.panelUntil || now+4<p.panelUntil ||
              !Q1_Entity(p.car,&door) || !Q1_Entity(p.panel,&button) ||
              !door.targetname || !*door.targetname || !button.target ||
              std::strcmp(button.target,door.targetname) || door.solid!=4 ||
              me.origin[2]<map.nodes[p.landing].origin[2]+18 || door.velocity[2]>1) {
        p.panel=0;p.expires=0;p.progress=now;p.checkPanel=now+.6f;
        return false;
    }
    const auto &toward=door.velocity[2]<-1?door:button;
    out.id=p.landing;out.link=Q1_PLATFORM;out.source=door.source;out.status=1;
    for(int i=0;i<2;i++)out.point[i]=toward.origin[i]+.5f*(toward.mins[i]+toward.maxs[i]);
    out.point[2]=me.origin[2];
    out.distance=std::sqrt(d2(out.point,me.origin));
    if(door.velocity[2]<-1 && out.distance<18)out.status=4;
    return true;
}
static void claim(Plan &plan,int seat,int node,float until) {
    if(plan.reserved>=0 && map.reservations[plan.reserved].owner==seat)
        map.reservations[plan.reserved]={};
    plan.reserved=node;
    if(node>=0)map.reservations[node]={seat,until};
}
static bool arrivalReady(int seat,float now,const q1_link_t &edge,const q1_entity_t &door) {
    auto dst=map.portalDrops.find(edge.source);
    auto &r=map.reservations[edge.to];
    q1_entity_t exit{};
    return (r.owner==seat || r.release<=now) && dst!=map.portalDrops.end() &&
           Q1_Entity(dst->second,&exit) && clearArrival(seat,door,exit,map.nodes[edge.to].origin);
}
// A returning lift can leave a wounded rider exposed for several seconds.
// Only detour for a visible, ordinary medkit on this landing. Approach the
// near side of its pickup volume and never path back under the descending car.
static bool waitingHealth(Plan &p,int seat,const q1_entity_t &me,float now,
                          const float *lo,const float *hi,float *wait) {
    if(me.health>24 || !(me.flags&512))return false;
    bool refresh=now>=p.checkPickup;
    if(!refresh && p.pickup<0)return false;
    if(refresh) {p.pickup=-1;p.checkPickup=now+.65f;}
    float best=120.f*120;
    int chosen=-1;
    for(int id:map.health) {
        if(!refresh && p.pickup!=id)continue;
        q1_entity_t item{};
        if(!Q1_Entity(id,&item) || !item.solid || !item.model || !item.classname ||
           std::strcmp(item.classname,"item_health") || !item.name ||
           (std::strcmp(item.name,"maps/b_bh10.bsp") && std::strcmp(item.name,"maps/b_bh25.bsp")))continue;
        float c[3];
        for(int i=0;i<3;i++)c[i]=item.origin[i]+.5f*(item.mins[i]+item.maxs[i]);
        if(std::abs(c[2]-me.origin[2])>20 || d2(me.origin,c)>152*152)continue;
        bool taken=false;
        for(auto &plan:map.plans)if(&plan!=&p && plan.pickup==id && now<plan.checkPickup)taken=true;
        if(taken)continue;
        float q[3]={0,0,me.origin[2]};
        for(int i=0;i<2;i++)q[i]=c[i]+std::clamp(me.origin[i]-c[i],-20.f,20.f);
        float dist=d2(q,me.origin);
        if(dist>=best || dist<4 || (q[0]>lo[0]-26 && q[0]<hi[0]+26 &&
           q[1]>lo[1]-26 && q[1]<hi[1]+26))continue;
        if(!walkSegment(seat,me,q) || !safeLanding(seat,me,q,19,false))continue;
        best=dist;
        chosen=id;
        std::memcpy(wait,q,12);
    }
    p.pickup=chosen;
    return chosen>=0;
}
// A stationary companion waiting beside a lift is an easy grenade target.
// Share the projectile scan between waiting seats. All escape destinations
// must be reachable on foot and stay on the same side of the lift shaft.
static bool clearBlast(int seat,const q1_entity_t &me,float now,const float *lo,
                       const float *hi,float *wait) {
    if(!(me.flags&512))return false;
    if(map.blastTime>now || now-map.blastTime>=.12f) {
        map.blastTime=now;map.blasts.clear();
        q1_state_t state{};
        if(!Q1_State(&state))return false;
        for(int i=1;i<state.entities && map.blasts.size()<64;i++) {
            q1_entity_t a{};
            if(!Q1_Entity(i,&a) || !a.solid || a.move!=10 || !a.name ||
               std::strcmp(a.name,"progs/grenade.mdl"))continue;
            Blast b{};
            for(int j=0;j<3;j++)
                b.point[j]=a.origin[j]+std::clamp(a.velocity[j]*.14f,-55.f,55.f);
            map.blasts.push_back(b);
        }
    }
    if(map.blasts.empty())return false;
    auto distanceFromBlast=[](const float *point) {
        float distance=1e30f;
        for(const auto &b:map.blasts)distance=std::min(distance,d2(point,b.point));
        return std::sqrt(distance);
    };
    float initial=distanceFromBlast(me.origin),best=initial+12;
    if(initial>168)return false;
    bool found=false;
    for(int dir=0;dir<8;dir++) {
        float angle=dir*.7853981634f;
        for(float step:{108.f,64.f}) {
            float q[3]={me.origin[0]+step*std::cos(angle),me.origin[1]+step*std::sin(angle),me.origin[2]};
            float room=distanceFromBlast(q);
            if(room<=best)continue;
            bool separated=false;
            for(int axis=0;axis<2;axis++)
                separated|=std::max(me.origin[axis],q[axis])<lo[axis]-20 ||
                           std::min(me.origin[axis],q[axis])>hi[axis]+20;
            if(!separated || !walkSegment(seat,me,q) || !safeLanding(seat,me,q,19,false))continue;
            best=room;found=true;std::memcpy(wait,q,12);
            break;
        }
    }
    return found;
}
static bool anchor(int seat,const q1_entity_t &me,const float *pos,int id) {
    float a[3]={pos[0],pos[1],pos[2]+6};
    float b[3]={pos[0],pos[1],pos[2]-6};
    q1_trace_t tr{};
    return Q1_Trace(a,b,me.mins,me.maxs,seat+1,1,&tr) && tr.hit==id &&
           tr.fraction<1 && !tr.allsolid && !tr.startsolid && tr.normal[2]>.7f &&
           tr.contents!=-4 && tr.contents!=-5;
}
// Find the bank beside the pressure room from the dry incoming samples.
// Keep the full hull outside its swept footprint while waiting for a ride.
static int roomBank(const q1_entity_t &car,float *bank) {
    auto it=map.roomEntry.find(car.source);
    if(it==map.roomEntry.end())return -1;
    const auto &n=map.nodes[it->second];
    std::memcpy(bank,n.origin,12);
    float best=1e6f,stand=0;
    int axis=0;
    for(int k=0;k<2;k++)for(int sign:{-1,1}) {
        float side=car.origin[k]+(sign>0?car.maxs[k]:car.mins[k]);
        float d=std::abs(side-bank[k]);
        if(d<best) {axis=k;best=d;stand=side+sign*36;}
    }
    if(best>50)return -1;
    bank[axis]=stand;
    return axis;
}
// A late arrival can be knocked onto the roof. Move to its near edge
// and leave at bank height instead of riding into the overhead lintel.
static bool leaveRoof(int seat,const q1_entity_t &me,q1_goal_t &out) {
    if(map.roomEntry.empty() || !(me.flags&512))return false;
    float low[3]={me.origin[0],me.origin[1],me.origin[2]-4};
    q1_trace_t tr{};
    q1_entity_t car{};
    if(!Q1_Trace(me.origin,low,me.mins,me.maxs,seat+1,1,&tr) || tr.hit<=0 ||
       !Q1_Entity(tr.hit,&car) || !map.roomEntry.count(car.source) ||
       std::abs(car.origin[2]+car.maxs[2]+24-me.origin[2])>6)return false;
    float bank[3];
    int axis=roomBank(car,bank);
    if(axis<0)return false;
    float gap=me.origin[2]-bank[2];
    bool exit=gap>=-16 && gap<68 && safeLanding(seat,me,bank,24,false);
    if(!exit) {
        bank[axis]+=bank[axis]>car.origin[axis]+car.maxs[axis]?-68:68;
        bank[2]=me.origin[2];
        if(!anchor(seat,me,bank,car.id) || !segment(seat,me.origin,bank))return false;
    }
    out.source=car.source;out.id=map.roomEntry.at(car.source);
    out.link=Q1_DOOR|Q1_PLATFORM;
    out.distance=std::sqrt(d2(bank,me.origin));
    out.status=out.distance<12?4:1;
    std::memcpy(out.point,bank,12);
    return true;
}
// A floor button can raise an entire flight of steps. Check support
// along the live run, including the step onto the fixed upper floor.
static bool stairsUp(int seat,const q1_entity_t &me,const q1_entity_t &button,
                     const float *a,const float *b) {
    float z=a[2];
    int samples=int(std::ceil(std::sqrt(d2(a,b,0))/10));
    if(samples<1 || samples>68)return false;
    int last=-1,risers=0;
    for(int i=1;i<=samples;++i) {
        float top[3]={a[0]+(b[0]-a[0])*i/samples,a[1]+(b[1]-a[1])*i/samples,z+18.5f};
        float low[3]={top[0],top[1],z-18.5f};
        q1_trace_t tr{};
        if(!Q1_Trace(top,low,me.mins,me.maxs,seat+1,1,&tr) || tr.fraction==1 ||
           tr.allsolid || tr.startsolid || tr.normal[2]<.7f ||
           tr.contents==-4 || tr.contents==-5)return false;
        if(tr.hit>0 && tr.hit!=button.id && tr.hit!=last) {
            q1_entity_t step{};
            if(!Q1_Entity(tr.hit,&step) || !step.classname || std::strcmp(step.classname,"door") ||
               !step.targetname || std::strcmp(button.target,step.targetname) || step.velocity[2])
                return false;
            ++risers;last=tr.hit;
        }
        z=tr.end[2];
    }
    return risers>=2 && std::abs(z-b[2])<10;
}
static void carCenter(const q1_entity_t &car,float *center) {
    for(int k=0;k<2;k++)center[k]=car.origin[k]+.5f*(car.mins[k]+car.maxs[k]);
    center[2]=car.origin[2]+car.maxs[2]+24;
}
static bool liftButton(const Graph::Lift &lift,const q1_entity_t &car) {
    q1_entity_t button{},relay{};
    if(!car.targetname || !*car.targetname || !Q1_Entity(lift.panel,&button) ||
       !button.classname || std::strcmp(button.classname,"func_button") ||
       !button.target || !*button.target || button.solid!=4 || button.health>0)return false;
    if(!lift.relay)return !std::strcmp(button.target,car.targetname);
    return Q1_Entity(lift.relay,&relay) && relay.solid==1 && relay.health<=0 &&
           relay.classname && !std::strcmp(relay.classname,"trigger_multiple") &&
           relay.target && relay.targetname && !std::strcmp(button.target,relay.targetname) &&
           !std::strcmp(relay.target,car.targetname);
}
static bool clearTransfer(int seat,const q1_entity_t &me,const float *from,const float *to,int car) {
    if(std::abs(from[2]-to[2])>18 || d2(from,to,0)>156*156)return false;
    float z=std::max(from[2],to[2])+.5f;
    float a[3]={from[0],from[1],z},b[3]={to[0],to[1],z};
    if(!segment(seat,from,a) || !segment(seat,a,b))return false;
    int n=int(std::ceil(std::sqrt(d2(a,b,0))/8));
    for(int i=1;i<=n;++i) {
        float sample[3]={a[0]+(b[0]-a[0])*i/n,a[1]+(b[1]-a[1])*i/n,z};
        if(!safeLanding(seat,me,sample,20,false))return false;
    }
    return car>0?anchor(seat,me,to,car):safeLanding(seat,me,to,19,false);
}
// Link stages survive a short loss of a nearby static floor (boarding and
// riding). They can only produce steering targets, never a new position.
// Measure a continuous player-sized lane over the sill. The bottom of
// the opening can itself be part of the brush. Test both margins as
// well as the centre, with actors present, before committing to a run.
static bool sillLane(int seat,const Graph::Sill &s,const float *center,int brush,float &lane) {
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
    int x=s.axis,y=1-x;
    for(int k=0;k<=int(s.width/8);++k) {
        float offset=8.f*((k+1)/2)*(k%2?1.f:-1.f);
        if(std::abs(offset)>s.width*.5f-22)break;
        bool clear=true;
        for(float margin:{0.f,5.f,-5.f}) {
            float a[3]={center[0],center[1],s.floor+36},b[3];
            a[y]+=offset+margin;
            std::memcpy(b,a,12);b[2]=s.floor-4;
            q1_trace_t tr{};
            if(!Q1_Trace(a,b,mi,ma,seat+1,0,&tr) || tr.startsolid || tr.allsolid ||
               tr.fraction>=1 || tr.normal[2]<.85f || (tr.hit!=0 && tr.hit!=brush) ||
               tr.contents!=-1) {clear=false;break;}
            a[2]=b[2]=tr.end[2]+.5f;
            a[x]-=s.approach-9;b[x]+=s.approach-9;
            if(!Q1_Trace(a,b,mi,ma,seat+1,0,&tr) || tr.startsolid || tr.allsolid || tr.fraction<1)
                {clear=false;break;}
        }
        if(clear) {lane=center[y]+offset;return true;}
    }
    return false;
}
static bool shaftExit(int seat,const q1_entity_t &me,const q1_entity_t &mover,
                      const float *lo,const float *hi,float *wait,bool shelter=false) {
    float best=1e30f;
    for(int side=0;side<4;side++) {
        int axis=side/2;
        float q[3]={me.origin[0],me.origin[1],me.origin[2]};
        q[axis]=(side&1)?hi[axis]+36:lo[axis]-36;
        float dist=d2(q,me.origin);
        // Prefer a side recess to the open approach for a fragile idle
        // blocker on a wide car. Keep the nearer exit as a fallback.
        if(shelter && hi[axis]-lo[axis]<.65f*(hi[1-axis]-lo[1-axis]))dist+=128*128;
        if(dist>=best)continue;
        bool reach=segment(seat,me.origin,q);
        // A JA hull resting by a returned car can overlap its Quake
        // bounds by a fraction of a unit. A startsolid trace still
        // permits backing out on that same face. Check the car, the
        // outward sweep and the remaining clearance independently.
        if(!reach && mover.solid==4 && mover.classname && !std::strcmp(mover.classname,"plat")) {
            const float sign=(side&1)?1.f:-1.f;
            const float face=(side&1)?hi[axis]-me.mins[axis]:lo[axis]-me.maxs[axis];
            const float overlap=(face-me.origin[axis])*sign;
            float step[3]={me.origin[0],me.origin[1],me.origin[2]};
            step[axis]=face+sign;
            q1_trace_t tr{};
            reach=overlap>=0 && overlap<=2 &&
                  Q1_Trace(me.origin,q,me.mins,me.maxs,seat+1,0,&tr) &&
                  tr.hit==mover.id && tr.startsolid && !tr.allsolid && tr.fraction==1 &&
                  segment(seat,step,q) && safeLanding(seat,me,q,24,false);
            // JA can stand against a recessed corner that the wider VM
            // hull intersects on two faces. Back out diagonally toward
            // the open middle of the hall. Never cross the car centre.
            if(!reach && overlap>=0 && overlap<=16 && (me.flags&512)) {
                int along=1-axis;
                float corner[3]={q[0],q[1],q[2]};
                float mid=(lo[along]+hi[along])*.5f;
                corner[along]+=std::clamp(mid-corner[along],-28.f,28.f);
                step[along]=corner[along];
                const float zero[3]={};
                if(d2(corner,me.origin)<best &&
                   Q1_Trace(me.origin,corner,me.mins,me.maxs,seat+1,0,&tr) &&
                   tr.hit==mover.id && tr.startsolid && !tr.allsolid && tr.fraction==1 &&
                   Q1_Trace(me.origin,corner,zero,zero,seat+1,1,&tr) &&
                   !tr.startsolid && !tr.allsolid && tr.fraction==1 &&
                   segment(seat,step,corner) && safeLanding(seat,me,corner,19,false)) {
                    std::memcpy(q,corner,12);dist=d2(q,me.origin);reach=true;
                }
            }
        }
        if(!reach) {
            // Recessed lift beds can be a single walking step below
            // the hall. Trace both the rise and the entire raised hull.
            float high[3]={me.origin[0],me.origin[1],me.origin[2]+18};
            q[2]=high[2];
            // The path can cross a lip and then go down a few units
            // on the far side. Measure the landing from the original
            // feet, not the top of the temporary upward sweep.
            reach=segment(seat,me.origin,high) && segment(seat,high,q) &&
                  safeLanding(seat,me,q,36,false);
            q[2]=me.origin[2];
        }
        if(reach && (!(me.flags&512) || safeLanding(seat,me,q,24,false))) {
            best=dist;
            std::memcpy(wait,q,12);
        }
    }
    return best<1e30f;
}

static bool interact(Plan &p,int seat,const q1_entity_t &me,float now,int abilities,q1_goal_t &out) {
    if(p.special<0)return false;
    auto &edge=map.links[p.special];
    auto dest=map.nodes[edge.to].origin;
    q1_entity_t mover{};
    // Returning platforms can wait a full cycle before the next ride.
    // The static cost includes travel in units at 320 units/sec.
    float limit=(edge.flags&Q1_TELEPORT)?2.f:std::clamp(10.f+2.f*edge.cost/320.f,12.f,60.f);
    if(edge.flags==trainCircuit)limit=std::clamp(10.f+2.f*edge.cost/320.f,35.f,175.f);
    auto done=[&](bool success) {
        claim(p,seat,-1,0);
        p.special=-1;p.phase=0;p.progress=now;p.expires=0;
        if(!success) { p.avoid=edge.to;p.until=now+3;++p.attempts; }
        return false;
    };
    if(p.phase!=5 && !(edge.flags&Q1_STEP) && d2(me.origin,dest)<27*27)return done(true);
    if(!original(edge.source,mover) || now-p.entered>limit || p.entered>now)return done(false);
    float lo[3],hi[3],center[3];
    for(int i=0;i<3;i++) {
        lo[i]=mover.origin[i]+mover.mins[i];hi[i]=mover.origin[i]+mover.maxs[i];
        center[i]=.5f*(lo[i]+hi[i]);
    }
    out.id=edge.to; out.source=edge.source; out.link=edge.flags; out.status=1;
    auto point=[&](const float *v) {
        std::memcpy(out.point,v,12);out.distance=std::sqrt(d2(v,me.origin));return true;
    };
    if(edge.flags==extendedDeck) {
        int x=mover.maxs[0]-mover.mins[0]<mover.maxs[1]-mover.mins[1]?0:1,y=1-x;
        float sign=mover.origin[x]>0?1.f:-1.f;
        // A powered follower can still jump onto a fully extended deck
        // when too hurt for an intentional fall. Require a live landing.
        if(!deckReady(mover,x,sign) || !(abilities&(Q1_FOLLOW_DROP|Q1_FORCEJUMP)) ||
           me.origin[2]<dest[2]-22 || now-p.entered>4)return done(false);
        if(d2(me.origin,dest)<27*27)return done(true);
        float length=hi[x]-lo[x],remaining=(me.origin[x]-dest[x])*sign;
        float pad[3]={center[0],center[1],hi[2]-me.mins[2]};
        pad[y]=dest[y];pad[x]+=sign*(length*.5f-26);
        if(!anchor(seat,me,pad,mover.id) || !safeLanding(seat,me,dest,16,false))return done(false);
        // A leaping monster can reverse direction before the runner lands.
        // On wide decks, pick a supported parallel lane during the run-up.
        if(!p.phase && (me.flags&512) && me.origin[2]>dest[2]+34 && hi[y]-lo[y]>192) {
            p.deckShift=0;
            for(int id:map.monsters) {
                q1_entity_t body{};
                if(!Q1_Entity(id,&body) || body.health<=0 || body.solid<2 || body.solid>3 ||
                   body.maxs[y]-body.mins[y]<48 || std::abs(body.origin[y]-dest[y])>80 ||
                   body.origin[2]<pad[2]-16 || body.origin[2]>me.origin[2]+128 ||
                   (body.origin[x]-dest[x])*sign<0 || (me.origin[x]-body.origin[x])*sign<0)continue;
                float shift=std::clamp((body.origin[y]<dest[y]?hi[y]-28:lo[y]+28)-dest[y],-144.f,144.f);
                float lane[3]={pad[0],pad[1],pad[2]},end[3]={dest[0],dest[1],dest[2]};
                lane[y]+=shift;end[y]+=shift;
                if(lane[y]<lo[y]+24 || lane[y]>hi[y]-24 || !anchor(seat,me,lane,mover.id) ||
                   !safeLanding(seat,me,end,16,false))continue;
                lane[2]=me.origin[2]+30;
                if(segment(seat,me.origin,lane))p.deckShift=shift;
                break;
            }
        }
        if(!p.phase && (me.flags&512) && me.origin[2]>dest[2]+34) {
            float lip[3]={me.origin[0],me.origin[1],me.origin[2]};
            lip[x]-=sign*30;
            if(remaining<length*1.5f+182 || !safeLanding(seat,me,lip,18,false)) {
                if(-sign*me.velocity[x]<175 || std::abs(me.origin[y]-dest[y])>48)return done(false);
                p.phase=1;
                out.link=Q1_JUMP;
            } else out.link=Q1_DROP;
        } else out.link=Q1_STEP;
        if(p.deckShift && me.origin[2]>dest[2]+34 && remaining>length) {
            float aim[3]={dest[0],dest[1],dest[2]};
            aim[y]+=p.deckShift;
            return point(aim);
        }
        return point(dest);
    }
    if(edge.flags==movingSill) {
        auto entry=map.sills.find(p.special);
        if(entry==map.sills.end() || !(abilities&Q1_FOLLOW_DROP) || mover.solid!=4 ||
           mover.velocity[0] || mover.velocity[1])return done(false);
        const auto &s=entry->second;
        int x=s.axis,y=1-x;
        float along=(me.origin[x]-center[x])*s.sign;
        if(along>=s.approach+6)return done(true);
        if(along< -150 || std::abs(me.origin[y]-center[y])>s.width*.5f+14 ||
           std::abs(me.origin[2]-s.floor)>60)return done(false);
        q1_entity_t plate{};
        if(!original(s.plate,plate) || plate.solid!=1)return done(false);
        auto &r=map.reservations[edge.to];
        if(p.phase==0 && r.owner!=seat && r.release>now) {
            out.status=4;return point(me.origin);
        }
        claim(p,seat,edge.to,now+.65f);
        float place[3]={center[0],center[1],s.floor};
        place[x]-=s.sign*s.approach;
        if(!p.phase) {
            float lane=0;
            if(!mover.velocity[2] && mover.origin[2]<-32 && sillLane(seat,s,center,mover.id,lane)) {
                place[y]=lane;
                if(along>=-s.approach-6 && std::abs(me.origin[y]-lane)<4 &&
                   std::abs(me.velocity[y])<37) {p.phase=1;p.rim=lane;}
            }
        }
        if(p.phase) {
            place[x]=center[x]+s.sign*(s.approach+36);
            place[y]=p.rim;
        } else out.status=2;
        return point(place);
    }
    if(edge.flags==poolTrain) {
        auto it=map.poolTrains.find(p.special);
        if(it==map.poolTrains.end() || mover.solid!=4 || !mover.classname ||
           std::strcmp(mover.classname,"train"))return done(false);
        const auto &ride=it->second;
        const auto surface=map.nodes[ride.entry].origin;
        int side=1-ride.axis;
        float board[3]={ride.center[0],ride.center[1],surface[2]};
        float deck=hi[2]-me.mins[2];
        if(d2(me.origin,board,0)>125*125 || me.origin[2]<surface[2]-150)return done(false);
        if(ride.width>=110) {
            // Share a wide deck only where the actual shaft has room.
            float lane[3]={board[0],board[1],board[2]},cap[3];
            lane[side]+=seat%2?19.f:-19.f;
            std::memcpy(cap,lane,12);cap[2]=ride.top;
            q1_trace_t tr{};
            if(Q1_Trace(lane,cap,me.mins,me.maxs,-1,2,&tr) &&
               !tr.startsolid && !tr.allsolid && tr.fraction==1)board[side]=lane[side];
        }
        bool aboard=std::abs(me.origin[2]-deck)<8 && anchor(seat,me,me.origin,mover.id);
        if(aboard)p.phase=2;
        if((p.phase==2 || p.phase==3) && me.origin[2]>=dest[2]-17 &&
           std::abs(me.origin[2]-ride.top)<25) {
            float high[3]={me.origin[0],me.origin[1],std::max(me.origin[2],dest[2])+1};
            if(segment(seat,me.origin,high) && segment(seat,high,dest) &&
               safeLanding(seat,me,dest,20,false)) {
                p.phase=3;
                return point(dest);
            }
        }
        if(aboard) {
            if(mover.velocity[2]<-1)return done(false);
            board[2]=me.origin[2];
        } else if(me.origin[2]<surface[2]+28)p.phase=1;
        return point(board);
    }
    if(edge.flags==trainCircuit) {
        auto it=map.circuits.find(p.special);
        if(it==map.circuits.end())return done(false);
        const auto &ride=it->second;
        const bool transfer=ride.island>=0;
        q1_entity_t mate{},pad{};
        if(!original(transfer?ride.next:ride.mate,mate) || !matchingCars(mover,mate) ||
           (transfer && (!original(ride.island,pad) || pad.solid!=4)))return done(false);
        out.link=Q1_PLATFORM;
        if(transfer && !p.secondCar && p.phase==3) {
            const auto front=map.nodes[ride.front].origin;
            if(me.origin[2]<front[2]-22 || now-p.checkPanel>2)return done(false);
            if(d2(me.origin,front)>22*22 || !anchor(seat,me,me.origin,pad.id))return point(front);
            p.secondCar=true;p.phase=0;p.deck=-1;
        }
        bool second=transfer && p.secondCar;
        const auto bank=map.nodes[second?ride.back:ride.bank].origin;
        const auto start=map.nodes[second?ride.board:ride.enter].origin;
        const auto finish=map.nodes[second?ride.alight:ride.leave].origin;
        if(transfer && !second)dest=map.nodes[ride.front].origin;
        if(p.phase==3) {
            if(me.origin[2]<dest[2]-22 || now-p.checkPanel>2)return done(false);
            return point(dest);
        }
        if(second && !p.phase && (!anchor(seat,me,bank,pad.id) ||
           !clearTransfer(seat,me,me.origin,bank,pad.id)))return done(false);
        bool moving=false;
        for(const auto *car:{&mover,&mate}) {
            if(transfer && (car->id==mate.id)!=second)continue;
            if(p.deck>=0 && p.deck!=car->id)continue;
            carCenter(*car,center);
            bool still=std::abs(car->velocity[0])+std::abs(car->velocity[1])+
                       std::abs(car->velocity[2])<1;
            bool on=std::abs(me.origin[2]-center[2])<7 && anchor(seat,me,me.origin,car->id);
            if(!on && !p.phase) {
                if(!still || d2(center,start)>6*6 || d2(me.origin,bank)>42*42 ||
                   !(me.flags&512) || !clearTransfer(seat,me,me.origin,center,car->id))continue;
                float seconds=Q1_MoverWait(car->id);
                if((transfer || seconds>0) && seconds<.85f)continue;
                p.phase=1;p.checkPanel=now;
            }
            if(on)p.phase=2;
            if(!p.phase)continue;
            if((p.phase==1 && (!still || now-p.checkPanel>1.5f)) ||
               (p.phase==2 && (me.origin[2]<center[2]-21 || d2(me.origin,center,0)>96*96)))
                return done(false);
            p.deck=car->id;
            out.source=car->source;
            if(p.phase==2 && on && still && d2(center,finish)<6*6 &&
               Q1_MoverWait(car->id)>.75f &&
               clearTransfer(seat,me,me.origin,dest,transfer && !second?pad.id:-1)) {
                p.phase=3;p.checkPanel=now;
                return point(dest);
            }
            moving=true;
            break;
        }
        if(moving)return point(center);
        if(d2(me.origin,bank)>(second?156*156:120*120))return done(false);
        if(d2(me.origin,bank,0)<14*14)out.status=4;
        return point(bank);
    }
    if(edge.flags==loweringRoom) {
        // The tall sides travel with this floor. Its bounding-box top
        // would put a rider on the roof. Test the deck under the touch
        // volume and walk onto it only while it is actually level.
        auto it=map.roomTriggers.find(edge.source);
        q1_entity_t pad{};
        if(it==map.roomTriggers.end() || !Q1_Entity(it->second,&pad) || pad.solid!=1 ||
           !pad.target || !mover.targetname || std::strcmp(pad.target,mover.targetname) ||
           mover.solid!=4 || mover.velocity[0] || mover.velocity[1])return done(false);
        if(!p.phase)p.rim=me.origin[2];
        float board[3]={0,0,me.origin[2]};
        for(int i=0;i<2;++i)board[i]=pad.origin[i]+.5f*(pad.mins[i]+pad.maxs[i]);
        out.link=Q1_DOOR|Q1_PLATFORM;
        const bool aboard=anchor(seat,me,me.origin,mover.id);
        if(aboard)p.phase=2;
        if(p.phase==2) {
            if(mover.velocity[2]>1)return done(false);
            if(me.origin[2]<p.rim-60 && me.origin[2]<=dest[2]+54 &&
               std::abs(mover.velocity[2])<1)return done(true);
            if(!aboard && (me.flags&512) && me.origin[2]<p.rim-48)return done(true);
        } else {
            // Knockback or momentum from leaving the roof can carry us
            // down the approach stairs. Reacquire the bank by walking.
            if((me.flags&512) && (d2(me.origin,board,0)>184*184 ||
               std::abs(me.origin[2]-pad.origin[2]-pad.maxs[2])>48))return done(false);
            if(!(me.flags&512) || std::abs(mover.velocity[2])>1 || hi[2]<me.origin[2]+32 ||
               !anchor(seat,me,board,mover.id) || !segment(seat,me.origin,board)) {
                float bank[3];
                if((me.flags&512) && roomBank(mover,bank)>=0 && d2(bank,me.origin)>14*14 &&
                   std::abs(me.origin[2]-bank[2])<=19 && walkSegment(seat,me,bank) &&
                   safeLanding(seat,me,bank,24,false))return point(bank);
                out.status=4;return point(me.origin);
            }
            p.phase=1;
        }
        if(d2(me.origin,board,0)<17*17)out.status=4;
        return point(board);
    }
    if(edge.flags&windShaft) {
        out.link=Q1_PUSH|Q1_JUMP;
        if(mover.solid!=1 || !mover.classname || std::strcmp(mover.classname,"trigger_push") ||
           now-p.entered>9)return done(false);
        const bool ground=(me.flags&512)!=0;
        if(p.phase<2 && me.origin[2]>lo[2]-24)p.phase=2;
        if(p.phase<2) {
            if(!p.phase) {
                for(const auto &other:map.plans)if(&other!=&p && other.deck==mover.id &&
                    other.reserved>=0 && map.reservations[other.reserved].release>now) {
                    out.status=4;return point(me.origin);
                }
                if(!ground || std::abs(me.origin[2]-lo[2])>84 ||
                   !clearColumn(seat,mover,me.origin[2]) ||
                   !safeLanding(seat,me,dest,20,false))return done(false);
                p.rim=me.origin[2];p.phase=1;p.deck=mover.id;
            }
            if(ground && now-p.entered>2.5f)return done(false);
        }
        claim(p,seat,edge.to,now+.45f);
        if(me.origin[2]>hi[2]+13)p.phase=3;
        if(p.phase==3) {
            // Some shafts have a horizontal outlet. Let the trigger
            // supply its impulse and replan as soon as the feet land.
            if(ground || d2(me.origin,center,0)>245*245)
                return done(me.origin[2]>hi[2]-110);
            return point(dest);
        }
        if(p.phase==2 && (ground || me.velocity[2]<-50))return done(false);
        center[2]=hi[2]+16;
        return point(center);
    }
    if(edge.flags&Q1_TELEPORT) {
        if(mover.classname && !std::strcmp(mover.classname,"trigger_teleport_silent")) {
            // Cross the selected part of the brush. The installed program
            // owns the touch, vertical offset and preservation of momentum.
            if(std::abs(me.origin[2]-dest[2])<19 && d2(me.origin,dest)<90*90)return done(true);
            if(!mover.solid)return done(false);
            for(int i=0;i<2;++i)center[i]=std::clamp(dest[i],lo[i],hi[i]);
            center[2]=std::clamp(me.origin[2],lo[2],hi[2]);
            if(d2(me.origin,center)>224*224)return done(false);
            return point(center);
        }
        if(d2(me.origin,dest)<90*90 || d2(me.origin,center)>224*224)return done(true);
        if(!mover.solid)return done(false);
        if(edge.flags==portalDrop) {
            if(me.health<=15 || !(abilities&Q1_FOLLOW_DROP))return done(false);
            if(!arrivalReady(seat,now,edge,mover)) {
                out.status=4;
                return point(me.origin);
            }
            claim(p,seat,edge.to,now+.65f);
        }
        return point(center);
    }
    const float top=hi[2]+24;
    if(edge.flags==Q1_PLATFORM && mover.classname &&
       (!std::strcmp(mover.classname,"train") || !std::strcmp(mover.classname,"func_train"))) {
        // A vertical train can visit several landings in either direction.
        // Keep clear of the shaft until the motion stops, ride through
        // intermediate calls and leave only at this link's destination.
        if(mover.solid!=4 || std::hypot(mover.velocity[0],mover.velocity[1])>1 ||
           std::abs(dest[0]-center[0])>194 || std::abs(dest[1]-center[1])>194)return done(false);
        const bool still=std::abs(mover.velocity[2])<1;
        const bool level=std::abs(me.origin[2]-top)<16;
        const bool inside=me.origin[0]>lo[0]+10 && me.origin[0]<hi[0]-10 &&
                          me.origin[1]>lo[1]+10 && me.origin[1]<hi[1]-10;
        const float pause=still?Q1_MoverWait(mover.id):0.f;
        auto hold=[&](){
            out.status=4;
            if(!p.phase && !inside) {
                // A zero command at the node still coasts up to a hull
                // width. Brake toward dry floor away from the train's face.
                for(int axis=0;axis<2;axis++) {
                    float side=me.origin[axis]>center[axis]?1.f:-1.f;
                    float rim=side>0?hi[axis]:lo[axis];
                    float clearance=(me.origin[axis]-rim)*side;
                    if(clearance<-3 || clearance>71)continue;
                    float q[3]={me.origin[0],me.origin[1],me.origin[2]};
                    q[axis]=rim+side*52;
                    if(clearance>=52 && side*me.velocity[axis]>=-25)break;
                    if(segment(seat,me.origin,q) && safeLanding(seat,me,q,19,false)) {
                        out.status=1;
                        return point(q);
                    }
                }
            }
            return point(me.origin);
        };
        auto passage=[&](const float *end) {
            float high[3]={end[0],end[1],std::max(end[2],me.origin[2])+1};
            float up[3]={me.origin[0],me.origin[1],high[2]};
            if(!segment(seat,me.origin,up) || !segment(seat,up,high))return false;
            for(int i=1;i<=12;i++) {
                float step[3]={up[0]+(high[0]-up[0])*i/12,up[1]+(high[1]-up[1])*i/12,high[2]};
                if(!safeLanding(seat,me,step,20,false))return false;
            }
            return true;
        };
        center[2]=top+.5f;
        bool rider=inside && level && anchor(seat,me,me.origin,mover.id);
        if(p.phase==3) {
            if(d2(dest,me.origin)<55*55 && (me.origin[0]<lo[0]-23 || me.origin[0]>hi[0]+23 ||
               me.origin[1]<lo[1]-23 || me.origin[1]>hi[1]+23))return done(true);
            if(!level || !still)return done(false);
            return point(dest);
        }
        if(rider)p.phase=2;
        if(!p.phase) {
            if(!still || !level || pause<.85f || !anchor(seat,me,center,mover.id) ||
               !passage(center))return hold();
            for(const auto &q:map.plans)if(&q!=&p && q.deck==mover.id && q.reserved>=0 &&
                map.reservations[q.reserved].release>now)return hold();
            p.phase=1;
        }
        if(!level || (!still && p.phase==1))return done(false);
        p.deck=mover.id;
        claim(p,seat,edge.to,now+.55f);
        if(p.phase==2 && still && std::abs(top-dest[2])<16 && pause>.75f && passage(dest)) {
            p.phase=3;
            return point(dest);
        }
        if(d2(me.origin,center,0)<14*14)return hold();
        return point(center);
    }
    if(edge.flags==(Q1_PLATFORM|Q1_STEP)) {
        if(mover.classname && !std::strcmp(mover.classname,"func_button")) {
            if(mover.solid!=4 || !mover.target || !*mover.target || mover.health>0)return done(false);
            center[2]=top;
            if(!p.phase) {
                if(d2(me.origin,center,0)>80*80 || std::abs(me.origin[2]-top)>32)return done(false);
                if(d2(me.origin,center,0)>19*19)return point(center);
                if(now<p.checkPanel || !stairsUp(seat,me,mover,center,dest)) {
                    if(now>=p.checkPanel)p.checkPanel=now+.10f;
                    out.status=4;
                    return point(me.origin);
                }
                p.phase=1;
            }
            if(std::abs(me.origin[2]-dest[2])<15 && d2(me.origin,dest,0)<23*23)return done(true);
            if(me.origin[2]<top-20 || d2(me.origin,center,0)>720*720)return done(false);
            return point(dest);
        }
        // Horizontal trains stop at named corners. Board only while
        // parked and only after checking the stationary landing is out.
        if(!mover.classname || (std::strcmp(mover.classname,"train") &&
           std::strcmp(mover.classname,"func_train")) || !mover.solid ||
           p.path.empty() || p.path.back()!=p.special)return done(false);
        // The leader may stop on the landing itself. Its outgoing walkway
        // still identifies the supporting door and the safe side to leave.
        const auto &stop=map.nodes[edge.to];
        if(p.path.size()<2 && stop.count!=1)return done(false);
        const auto &walk=map.links[p.path.size()>1?p.path[p.path.size()-2]:stop.first];
        if(walk.flags!=(Q1_DOOR|Q1_PLATFORM|Q1_STEP))return done(false);
        q1_entity_t deck{};
        if(!original(walk.source,deck) || deck.solid!=4)return done(false);
        auto hold=[&](){out.status=4;return point(me.origin);};
        float under[3]={me.origin[0],me.origin[1],me.origin[2]-5};
        float over[3]={under[0],under[1],me.origin[2]+2};
        q1_trace_t tr{};
        bool footing=Q1_Trace(over,under,me.mins,me.maxs,seat+1,1,&tr) &&
            !tr.allsolid && !tr.startsolid && tr.fraction<1 && tr.normal[2]>.7f;
        bool aboard=footing && tr.hit==mover.id;
        if(footing && tr.hit==deck.id && p.phase)return done(true);
        if(aboard)p.phase=2;
        const float zero[3]={};
        center[2]=top+.5f;
        const float *other=map.nodes[walk.to].origin;
        float exit[3]={};
        float span=std::sqrt(d2(dest,other,0));
        if(span<80 || std::abs(dest[2]-other[2])>2)return done(false);
        for(int i=0;i<2;++i)exit[i]=dest[i]+(other[i]-dest[i])*75/span;
        exit[2]=dest[2]+.5f;
        bool open=d2(deck.velocity,zero)<1 && anchor(seat,me,exit,deck.id);
        if(p.phase==0) {
            if(!open || d2(mover.velocity,zero)>1 || d2(me.origin,center,0)>106*106 ||
               me.origin[2]<top-18 || me.origin[2]>top+46)return hold();
            for(auto &otherPlan:map.plans)if(&otherPlan!=&p && otherPlan.deck==mover.id &&
                otherPlan.reserved>=0 && map.reservations[otherPlan.reserved].release>now)return hold();
            float above[3]={center[0],center[1],me.origin[2]};
            if(!segment(seat,me.origin,above) || !anchor(seat,me,center,mover.id))return hold();
            p.phase=1;p.deck=mover.id;
        }
        claim(p,seat,edge.to,now+.4f);
        if(p.phase==1 && !aboard && (d2(me.origin,center,0)>104*104 ||
           (d2(mover.velocity,zero)>1 && (me.flags&512))))return done(false);
        if(me.origin[2]<top-32)return done(false);
        if(p.phase==2 && open && d2(me.origin,dest,0)<36*36) {
            float high[3]={exit[0],exit[1],me.origin[2]+1};
            if(segment(seat,me.origin,high))p.phase=3;
        }
        if(p.phase==3 && open)return point(exit);
        if(d2(me.origin,center,0)<11*11 && aboard)return hold();
        return point(center);
    }
    if((edge.flags&(Q1_PLATFORM|Q1_DOOR|Q1_STEP))==(Q1_PLATFORM|Q1_DOOR|Q1_STEP)) {
        const float zero[3]={};
        if(!mover.solid || d2(mover.velocity,zero)>1 || !anchor(seat,me,dest,mover.id)) {
            out.status=4;
            return point(me.origin);
        }
        if(d2(me.origin,dest,0)<19*19 && std::abs(me.origin[2]-dest[2])<19)return done(true);
        p.phase=1;
        if((edge.flags&Q1_JUMP) && me.origin[2]<dest[2]-16) {
            float high[3]={me.origin[0],me.origin[1],dest[2]+6};
            float end[3]={dest[0],dest[1],high[2]};
            if(!segment(seat,me.origin,high) || !segment(seat,high,end))return done(false);
        } else out.link&=~Q1_JUMP;
        return point(dest);
    }
    if(edge.flags&Q1_DOOR) {
        // A sliding bridge may be retracted, moving, or fully extended.
        // Test the deck under the route rather than steering at its pivot.
        if(p.phase && d2(me.origin,dest)<56*56 && std::abs(me.origin[2]-dest[2])<19)
            return done(true);
        float mid[3];
        for(int i=0;i<2;i++)mid[i]=.5f*(me.origin[i]+dest[i]);
        mid[2]=top;
        // A rising span can be joined to a thin sliding apron at its
        // end. The midpoint leaves the main brush while stepping off.
        // Keep checking actual support through the end of the apron.
        bool rising=hi[2]-lo[2]>32 && !(edge.flags&Q1_JUMP) &&
                    std::max(hi[0]-lo[0],hi[1]-lo[1])>=160 &&
                    std::min(hi[0]-lo[0],hi[1]-lo[1])>=40;
        bool outside=mid[0]<lo[0]-12 || mid[0]>hi[0]+12 || mid[1]<lo[1]-12 || mid[1]>hi[1]+12;
        if(!mover.solid || (outside && !(p.phase && rising)) ||
           std::abs(me.origin[2]-top)>(rising?19:66) || (rising && std::abs(dest[2]-top)>19)) {
            if(p.phase && std::abs(me.origin[2]-top)>66)return done(false);
            out.status=4;return point(me.origin);
        }
        // A bank can join the deck along its side. A retracted door may
        // still overlap the midpoint. Check the whole next stride for
        // walkable support and headroom on every frame of the crossing.
        const float span=std::sqrt(d2(me.origin,dest,0));
        if(std::max(hi[0]-lo[0],hi[1]-lo[1])>=160 &&
           std::min(hi[0]-lo[0],hi[1]-lo[1])>=40 &&
           !(edge.flags&Q1_JUMP) && span>1) {
            const float zero[3]={};
            const float length=std::min(span,84.f);
            float pos[3]={me.origin[0],me.origin[1],me.origin[2]};
            float peek[3]={pos[0]+(dest[0]-pos[0])*length/span,
                           pos[1]+(dest[1]-pos[1])*length/span,pos[2]};
            bool clear=d2(mover.velocity,zero)<=1 && me.origin[2]>=top-3;
            if(clear && !segment(seat,pos,peek)) {
                pos[2]+=18;peek[2]+=18;
                clear=segment(seat,me.origin,pos) && segment(seat,pos,peek);
            }
            const int count=int(std::ceil(length/10.f));
            for(int i=1;clear && i<=count;++i) {
                float step[3]={pos[0]+(peek[0]-pos[0])*i/count,
                               pos[1]+(peek[1]-pos[1])*i/count,pos[2]};
                clear=safeLanding(seat,me,step,22,false);
            }
            if(!clear) {
                out.status=4;
                return point(me.origin);
            }
        }
        p.phase=1;
        if(d2(me.origin,dest)>84*84)out.link&=~Q1_JUMP;
        return point(dest);
    }
    if(p.deck>=0 && p.deck!=mover.id)return done(false);
    bool inside=me.origin[0]>lo[0]+8 && me.origin[0]<hi[0]-8 &&
                me.origin[1]>lo[1]+8 && me.origin[1]<hi[1]-8;
    center[2]=top;
    // A rider has priority over a bot waiting on the opposite floor. Different
    // links can share the same physical deck, even with separate exit nodes.
    bool aboard=inside && std::abs(me.origin[2]-top)<=22;
    // A flush upper landing can still be separated from a parked lift
    // by an open slot. Jump while the hull has support and forward speed.
    if(edge.flags==Q1_PLATFORM && aboard && (me.flags&512) &&
       std::abs(top-dest[2])<3 && std::abs(mover.velocity[2])<1 &&
       anchor(seat,me,me.origin,mover.id)) {
        float dx=dest[0]-me.origin[0],dy=dest[1]-me.origin[1];
        float span=std::hypot(dx,dy);
        if(span>54 && span<128 && dx*me.velocity[0]+dy*me.velocity[1]>span*135 &&
           safeLanding(seat,me,dest,12,false)) {
            float high[3]={me.origin[0],me.origin[1],top+55};
            float far[3]={dest[0],dest[1],top+55};
            if(segment(seat,me.origin,high) && segment(seat,high,far) && segment(seat,far,dest)) {
                for(float step=6;step<span;step+=6) {
                    float q[3]={me.origin[0]+dx*step/span,me.origin[1]+dy*step/span,top};
                    if(safeLanding(seat,me,q,19,false))continue;
                    out.link=Q1_JUMP;
                    return point(dest);
                }
            }
        }
    }
    // At a lower landing a touch trigger can send the car upstairs again
    // on the first frame. Aim at clear floor beyond the deck as it arrives,
    // instead of stopping at a sample still inside the trigger.
    if(p.phase==5 && (me.origin[0]<lo[0]-17 || me.origin[0]>hi[0]+17 ||
                      me.origin[1]<lo[1]-17 || me.origin[1]>hi[1]+17))return done(true);
    // At a recessed upper stop the graph may sample the side trim one
    // step below the deck. A rider pushing into that jamb holds the touch
    // trigger forever. Follow the outgoing walk lane at the rider's offset
    // until the hull clears the deck, checking support through the turn.
    if(edge.flags==Q1_PLATFORM && (aboard || p.phase==5) && (me.flags&512) &&
       std::abs(mover.velocity[2])<1 && std::abs(top-dest[2])<=18 &&
       std::abs(me.origin[2]-top)<3 && p.path.size()>1 && p.path.back()==p.special &&
       (p.phase==5 || !segment(seat,me.origin,dest))) {
        for(int i=int(p.path.size())-2;i>=0 && i>=int(p.path.size())-7;--i) {
            const auto &leg=map.links[p.path[i]];
            if((leg.flags&~Q1_STEP) &&
               !((leg.flags&~Q1_STEP)==Q1_DOOR && leg.source==edge.source))break;
            const auto floor=map.nodes[leg.to].origin;
            if(std::abs(floor[2]-top)>18 || d2(me.origin,floor,0)>141*141)break;
            for(int axis=0;axis<2;++axis) {
                if(floor[axis]>lo[axis]-20 && floor[axis]<hi[axis]+20)continue;
                float lane[3]={me.origin[0],me.origin[1],me.origin[2]};
                lane[axis]=floor[axis];
                if(std::abs(lane[1-axis]-floor[1-axis])>64 ||
                   !segment(seat,me.origin,lane) || !segment(seat,lane,floor) ||
                   overDrop(lane))continue;
                // The static world alone has a hole under the parked car.
                // Include movers in every support probe across the sill.
                int count=std::max(1,int(std::ceil(std::abs(lane[axis]-me.origin[axis])/9.f)));
                bool supported=true;
                for(int j=1;j<=count;++j) {
                    float q[3]={lane[0],lane[1],lane[2]};
                    q[axis]=me.origin[axis]+(lane[axis]-me.origin[axis])*j/count;
                    if(!safeLanding(seat,me,q,20,false)) {supported=false;break;}
                }
                if(!supported)continue;
                p.phase=5;
                out.id=leg.to;
                return point(lane);
            }
        }
    }
    if((p.phase==4 || p.phase==5 || (aboard && mover.velocity[2]<-1)) &&
       me.origin[2]>=dest[2]-9 && me.origin[2]<=dest[2]+76 &&
       p.path.size()>1 && p.path.back()==p.special) {
        for(int i=int(p.path.size())-2;i>=0 && i>=int(p.path.size())-8;i--) {
            const auto &leg=map.links[p.path[i]];
            if(leg.flags && !(leg.flags==Q1_DOOR && leg.source==edge.source))break;
            const auto floor=map.nodes[leg.to].origin;
            if(std::abs(floor[2]-dest[2])>14 || d2(me.origin,floor,0)>146*146)break;
            if(floor[0]>lo[0]-23 && floor[0]<hi[0]+23 &&
               floor[1]>lo[1]-23 && floor[1]<hi[1]+23)continue;
            float high[3]={floor[0],floor[1],me.origin[2]+1};
            if(!segment(seat,me.origin,high) || !safeLanding(seat,me,floor,14,false))break;
            p.phase=5;
            out.link=Q1_DROP;
            out.id=leg.to;
            return point(floor);
        }
    }
    // A lift can park downstairs indefinitely. A healthy follower at the
    // lip can walk off onto the actual car when the ordinary drop is safe.
    // Check the whole hull and the surface under it, including other riders.
    if(p.phase==4) {
        if(aboard) {p.phase=3;return point(dest);}
        if((me.flags&512) && (now-p.entered>1.5f || !(abilities&Q1_FOLLOW_DROP) ||
            std::abs(mover.velocity[2])>1 || std::abs(top-dest[2])>18))return done(false);
        out.link=Q1_DROP|Q1_FOLLOW_DROP;
        return point(center);
    }
    if(!p.phase && (abilities&Q1_FOLLOW_DROP) && (me.flags&512) && mover.solid==4 &&
       me.origin[2]-top>40 && me.origin[2]-top<=236 && std::abs(top-dest[2])<=18 &&
       std::abs(mover.velocity[2])<1 && d2(me.origin,center,0)<=114*114 &&
       hi[0]-lo[0]>=40 && hi[1]-lo[1]>=40 && mover.classname && !std::strcmp(mover.classname,"plat")) {
        float above[3]={center[0],center[1],me.origin[2]+1};
        float below[3]={center[0],center[1],top-8};
        q1_trace_t tr{};
        if(segment(seat,me.origin,above) && openShaft(seat,me.origin[2],edge) &&
           Q1_Trace(above,below,me.mins,me.maxs,seat+1,0,&tr) && tr.hit==mover.id &&
           tr.fraction<1 && !tr.allsolid && !tr.startsolid && tr.normal[2]>.7f &&
           std::abs(tr.end[2]-top)<3 && tr.contents!=-4 && tr.contents!=-5) {
            bool free=true;
            for(const auto &other:map.plans)
                if(&other!=&p && other.deck==mover.id && other.reserved>=0 &&
                   map.reservations[other.reserved].release>now)free=false;
            if(free) {
                claim(p,seat,edge.to,now+1.25f);
                p.phase=4;p.entered=now;p.deck=mover.id;
                out.link=Q1_DROP|Q1_FOLLOW_DROP;
                return point(center);
            }
        }
    }
    if(!aboard && !p.phase && top>me.origin[2]+80) {
        float wait[3];
        if(clearBlast(seat,me,now,lo,hi,wait) || waitingHealth(p,seat,me,now,lo,hi,wait)) {
            claim(p,seat,-1,0);p.deck=-1;
            return point(wait);
        }
    }
    // A boarding node may lie directly beneath the returning platform.
    // Move the entire hull outside its footprint before waiting. Otherwise
    // the platform crush callback reverses it before it reaches this floor.
    if(top>me.origin[2]+22 && me.origin[0]>lo[0]-24 && me.origin[0]<hi[0]+24 &&
       me.origin[1]>lo[1]-24 && me.origin[1]<hi[1]+24) {
        p.phase=0;p.deck=-1;
        claim(p,seat,-1,0);
        float wait[3];
        if(shaftExit(seat,me,mover,lo,hi,wait))return point(wait);
    }
    if(!aboard && !p.phase) {
        claim(p,seat,-1,0);
        p.deck=-1;
        if(std::abs(me.origin[2]-top)>22) {out.status=4;return point(me.origin);}
        for(const auto &other:map.plans) {
            if(&other!=&p && other.deck==mover.id && other.reserved>=0 &&
               map.reservations[other.reserved].release>now) {
                // A plan may still remember its last platform while already
                // reserving a corridor node upstairs. Only an actual rider
                // or a nearby boarder can keep a returned touch lift busy.
                int holder=int(&other-&map.plans[0]);
                q1_entity_t partner{};
                if(map.reservations[other.reserved].owner!=holder ||
                   !Q1_Entity(holder+1,&partner) || partner.health<=0)continue;
                if(edge.flags==Q1_PLATFORM && mover.classname && !std::strcmp(mover.classname,"plat") &&
                   (std::abs(partner.origin[2]-top)>64 ||
                    std::max({lo[0]-partner.origin[0],partner.origin[0]-hi[0],
                              lo[1]-partner.origin[1],partner.origin[1]-hi[1]})>100))continue;
                // A wide, stationary call-button lift can take two
                // followers in the same trip. Do not leave a rider at
                // the foot of the shaft for a whole return cycle.
                auto lift=map.buttonLifts.find(edge.source);
                // Two followers arriving together can board a touch lift
                // before it rises. Check both the approach and the shaft.
                if(edge.flags==Q1_PLATFORM && mover.classname && !std::strcmp(mover.classname,"plat") &&
                   d2(partner.origin,me.origin)<8*8 && std::hypot(me.velocity[0],me.velocity[1])<20 &&
                   std::hypot(partner.velocity[0],partner.velocity[1])<20 &&
                   (abilities&Q1_FORCEJUMP) && (me.flags&512) && dest[2]>top+36 &&
                   std::abs(mover.velocity[2])<1 && hi[0]-lo[0]>=60 && hi[1]-lo[1]>=60 &&
                   d2(me.origin,center,0)<68*68 && clearTransfer(seat,me,me.origin,center,mover.id)) {
                    float high[3]={center[0],center[1],dest[2]};
                    q1_trace_t tr{};
                    if(Q1_Trace(center,high,me.mins,me.maxs,seat+1,2,&tr) &&
                       tr.fraction==1 && !tr.allsolid && !tr.startsolid)continue;
                }
                if(lift!=map.buttonLifts.end() && liftButton(lift->second,mover) &&
                   (abilities&Q1_FOLLOW_DROP) && (me.flags&512) &&
                   hi[0]-lo[0]>=112 && hi[1]-lo[1]>=112 && std::abs(mover.velocity[2])<1 &&
                   std::abs(lift->second.bottom-top)<18 && std::abs(lift->second.top-dest[2])<18 &&
                   clearTransfer(seat,me,me.origin,center,mover.id)) {
                    float high[3]={center[0],center[1],lift->second.top};
                    q1_trace_t tr{};
                    if(Q1_Trace(center,high,me.mins,me.maxs,seat+1,2,&tr) &&
                       tr.fraction==1 && !tr.allsolid && !tr.startsolid)continue;
                }
                out.status=3;return point(me.origin);
            }
        }
    }
    p.deck=mover.id;
    claim(p,seat,edge.to,now+.4f);
    if(!p.phase) {
        if(!inside)return point(center);
        p.phase=1;
    }
    if(std::abs(top-dest[2])<=18) { p.phase=3;return point(dest); }
    if(!inside && std::abs(me.origin[2]-top)>36)return done(false);
    if(p.phase==1 && std::abs(mover.velocity[2])>.01f)p.phase=2;
    if(p.phase==1 && mover.targetname && *mover.targetname) {
        // Call only the nearby physical control. Never run its callback.
        if(!p.controller) {
            p.controller=-1;
            auto lift=map.buttonLifts.find(edge.source);
            if(lift!=map.buttonLifts.end() && std::abs(lift->second.bottom-top)<18 &&
               liftButton(lift->second,mover))
                p.controller=lift->second.panel;
            for(auto &entry:map.entities) {
                if(p.controller>0)break;
                q1_entity_t button{};
                if(!original(entry.first,button) || !button.classname || !button.target ||
                   std::strcmp(button.classname,"func_button") ||
                   std::strcmp(button.target,mover.targetname) || button.health>0)continue;
                float b[3];
                for(int i=0;i<3;i++)b[i]=button.origin[i]+.5f*(button.mins[i]+button.maxs[i]);
                if(std::abs(b[2]-top)<55 && b[0]>=lo[0]-24 && b[0]<=hi[0]+24 &&
                   b[1]>=lo[1]-24 && b[1]<=hi[1]+24) {p.controller=entry.second;break;}
            }
        }
        q1_entity_t button{};
        if(p.controller>0 && Q1_Entity(p.controller,&button) && button.solid==4 &&
           button.classname && !std::strcmp(button.classname,"func_button") && button.health<=0) {
            for(int i=0;i<2;i++)center[i]=button.origin[i]+.5f*(button.mins[i]+button.maxs[i]);
            return point(center);
        }
    }
    if(d2(me.origin,center)<18*18)out.status=4;
    return point(center);
}
enum class Result { Found, Pending, Missing };
static void cancel(int seat) {
    for(auto &s:map.searches)if(s.owner==seat)s.owner=-1;
}
static Search *workspace(int seat,float now) {
    Search *idle=nullptr;
    for(auto &s:map.searches) {
        if(now<s.last || now-s.last>.6f)s.owner=-1;
        if(s.owner==seat)return &s;
        if(s.owner<0 && !idle)idle=&s;
    }
    return idle;
}
// A named door can be opened by a one-shot trigger on its far side.
// Prefer the long way around while the brush is in this particular
// crossing. The same label can also cover an adjacent walk or the top
// of the door. Keep an only route available for timed or scripted gates.
static bool closedGate(int seat,int source,const float *a,const float *b) {
    q1_entity_t door{};
    if(!original(source,door) || door.solid!=4 || !door.classname ||
       std::strcmp(door.classname,"door") || !door.targetname || !*door.targetname ||
       door.velocity[0] || door.velocity[1] || door.velocity[2])return false;
    const float mi[3]={-16,-16,-24},ma[3]={16,16,32};
    q1_trace_t tr{};
    if(!Q1_Trace(a,b,mi,ma,seat+1,1,&tr) || tr.hit!=door.id ||
       (tr.fraction>=1 && !tr.startsolid && !tr.allsolid))return false;
    // Doors that slide into the floor often leave a small sill. Graph
    // samples at the old ground height can intersect an already open
    // door. Test the actual tread and headroom before taking a detour.
    float sill=door.origin[2]+door.maxs[2]-mi[2]-std::min(a[2],b[2]);
    return sill>18 || !wallSteps(door.id,a,b);
}
static Result search(int seat,int start,int end,float now,int abilities,int omit,Plan &plan) {
    auto &b=map.budget;
    if(b.time!=now)b={now,16384,8192,98304};
    Search *work=workspace(seat,now);
    if(!work || !b.pops || !b.nodes || b.edges<1024)return Result::Pending;
    Search &s=*work;
    bool resume=s.owner==seat && s.abilities==abilities && (s.start==start ||
        (distance(start,s.start)<=52 && segment(seat,map.nodes[start].origin,map.nodes[s.start].origin)));
    if(resume && s.last==now)return Result::Pending;
    auto t=Clock::now();
    auto &queue=s.open;
    auto &marks=s.marks;
    auto &nodes=map.nodes;
    auto &edges=map.links;
    auto &reservations=map.reservations;
    // A group of nearby teleporters can lead to entirely different floors.
    // With an unbounded Euclidean estimate, the first entrance expanded
    // can hide a much shorter route through the adjacent one. Cap the
    // estimate on maps with these drops. Keep the existing per-tick budget.
    const bool drops=(abilities&Q1_FOLLOW_DROP) && !map.portalDrops.empty();
    auto estimate=[drops](int i,int target) {
        float straight=distance(i,target);
        return drops?std::min(straight,144.f):straight;
    };
    if(!resume) {
        if(++s.epoch>1000000000) {
            s.epoch=1;
            for(auto &m:marks)m.stamp=0;
        }
        ++map.stats.searches;
        marks.resize(nodes.size());
        s.owner=seat;s.start=start;s.end=end;s.abilities=abilities;s.omit=omit;
        marks[start]={0,s.epoch,-1,-1};
        queue.clear();
        queue.push_back({estimate(start,end),start});
    } else {
        // Finish a route to the last observed position even as the leader
        // moves. Re-evaluate the endpoint after following its first stretch.
        end=s.end;
        start=s.start;
        omit=s.omit;
    }
    s.last=now;
    int epoch=s.epoch;
    bool found=false;
    int expanded=0,pops=0,links=0;
    while(!queue.empty() && pops<4096 && expanded<2048 && b.pops && b.nodes) {
        auto [score,i]=queue.front();
        auto &node=nodes[i];
        int extra=(abilities&Q1_FOLLOW_DROP) && !map.descents.empty()?map.descents[i]:-1;
        int bank=map.banks.empty()?-1:map.banks[i];
        int count=node.count+(extra>=0)+(bank>=0);
        if(count>b.edges || links+count>49152)break;
        std::pop_heap(queue.begin(),queue.end(),std::greater<Step>());
        queue.pop_back();
        ++pops;--b.pops;
        auto &cur=marks[i];
        if(cur.stamp!=epoch || score>cur.cost+estimate(i,end)+.25f)continue;
        if(i==end) { found=true;break; }
        ++expanded;--b.nodes;
        links+=count;b.edges-=count;
        for(int j=0;j<count;j++) {
            int k=j<node.count?node.first+j:(bank>=0 && j==count-1?bank:extra);
            auto &edge=edges[k];
            if(edge.to==omit || edge.cost>=1e7f || ((edge.flags&(Q1_FORCEJUMP|Q1_HAZARD))&~abilities)) continue;
            if(edge.flags==movingSill && !(abilities&Q1_FOLLOW_DROP))continue;
            if(edge.flags==hatchBank && (!(abilities&Q1_FOLLOW_DROP) ||
               !clearHatchBank(edge,node.origin,seat)))continue;
            if(edge.flags==extendedDeck) {
                q1_entity_t d{};
                if(!(abilities&(Q1_FOLLOW_DROP|Q1_FORCEJUMP)) || !original(edge.source,d))continue;
                int x=d.maxs[0]-d.mins[0]<d.maxs[1]-d.mins[1]?0:1;
                if(!deckReady(d,x,node.origin[x]>nodes[edge.to].origin[x]?1.f:-1.f))continue;
            }
            if(edge.flags&windShaft) {
                q1_entity_t jet{};
                // A retracted shutter can support the launch up to a
                // stair above its static floor. At takeoff the live hull
                // must still fit from the actual feet to the upper rim.
                if(!original(edge.source,jet) || jet.solid!=1 ||
                   !clearColumn(seat,jet,node.origin[2]+17))continue;
            }
            if(edge.flags&(solidWall|Q1_TELEPORT)) {
                q1_entity_t obj{};
                bool active=original(edge.source,obj) && obj.solid;
                if((edge.flags&solidWall)?active:!active)continue;
                if(edge.flags==portalDrop && !(abilities&Q1_FOLLOW_DROP))continue;
            }
            if((edge.flags&Q1_FOLLOW_DROP) &&
               (!(abilities&Q1_FOLLOW_DROP) || (nodes[end].origin[2]>nodes[edge.to].origin[2]+160 &&
                (edge.flags!=poolLedge || nodes[end].origin[2]>node.origin[2]-160)) ||
                !openShaft(seat,node.origin[2],edge)))continue;
            auto &next=marks[edge.to];
            float add=edge.cost;
            // A long level jump needs room to accelerate before takeoff.
            // Prefer a nearby walk around the gap, especially on the
            // first stride off a lift. Keep jump-only crossings usable.
            if(edge.flags==Q1_JUMP && edge.source<0 &&
               std::abs(node.origin[2]-nodes[edge.to].origin[2])<=18)
                add+=std::max(0.f,distance(i,edge.to)-72.f)*3.f;
            // A descending diagonal can cut across the inside of a bend.
            // Prefer walking the supported part of the bend before jumping
            // the short span. Keep the diagonal when it is the only link.
            if(edge.flags==(Q1_JUMP|Q1_DROP) && edge.source<0 &&
               node.origin[2]-nodes[edge.to].origin[2]>18) {
                const auto &landing=nodes[edge.to];
                float lateral=std::min(std::abs(node.origin[0]-landing.origin[0]),
                                       std::abs(node.origin[1]-landing.origin[1]));
                add+=2.f*lateral;
            }
            if(!edge.flags && map.overhang[edge.to] && edge.to!=end)add+=map.cell*1.5f;
            if(reservations[edge.to].release>now && reservations[edge.to].owner!=seat) add+=120;
            if(edge.flags&Q1_DIVE) add+=18;
            if(edge.flags&Q1_DOOR) add+=20;
            float cost=cur.cost+add;
            if(next.stamp==epoch && next.cost<=cost) continue;
            if((edge.flags&Q1_DOOR) && !(edge.flags&(Q1_PLATFORM|Q1_TELEPORT|solidWall)) &&
               closedGate(seat,edge.source,node.origin,nodes[edge.to].origin)) {
                cost+=6400;
                if(next.stamp==epoch && next.cost<=cost)continue;
            }
            next={cost,epoch,i,k};
            queue.push_back({cost+estimate(edge.to,end),edge.to});
            std::push_heap(queue.begin(),queue.end(),std::greater<Step>());
        }
    }
    map.stats.expanded+=expanded;
    float elapsed=std::chrono::duration<float,std::milli>(Clock::now()-t).count();
    map.stats.peakMs=std::max(map.stats.peakMs,elapsed);
    if(!found && !queue.empty())return Result::Pending;
    s.owner=-1;
    plan.from=start;plan.end=end;plan.expires=now+(found?1.3f:.6f);
    plan.followUntil=0;
    plan.path.clear();
    if(!found) {
        ++map.stats.failed;
        if(omit>=0) {
            plan.until=0;
            return search(seat,start,end,now,abilities,-1,plan);
        }
        return Result::Missing;
    }
    for(int i=end;i!=start && i>=0;i=marks[i].parent) plan.path.push_back(marks[i].link);
    if(resume && plan.path.size()>16) {
        plan.followUntil=now+1.6f;
        plan.expires=now+4;
    }
    return Result::Found;
}
}
extern "C" void Q1_NavClear() { map=Graph{}; }
// A shorter stroke is safe only when the full hull fits and the water
// between the two nodes is continuous. Never cut across a damaging pool.
static bool clearSwim(int seat,const float *from,const float *to) {
    float length2=d2(from,to);
    if(length2>120*120 || !segment(seat,from,to))return false;
    const float zero[3]={};
    int samples=int(std::ceil(std::sqrt(length2)/12));
    for(int k=1;k<samples;++k) {
        float p[3];
        for(int d=0;d<3;++d)p[d]=from[d]+(to[d]-from[d])*k/samples;
        q1_trace_t tr{};
        if(!Q1_Trace(p,p,zero,zero,-1,2,&tr) || tr.contents!=-3)return false;
    }
    return true;
}

static bool swimLeg(const q1_link_t &edge) {
    const auto &next=map.nodes[edge.to];
    return (next.flags&Q1_SWIM) && !(next.flags&Q1_HAZARD) &&
           !(edge.flags&~(Q1_SWIM|Q1_DIVE|Q1_DOOR|Q1_STEP)) && edge.cost<1e7f;
}
// A 3D pool can consume the whole per-frame search budget while the
// swimmer is only a short pipe away from air. Measure directed distances
// *backwards* from all candidate surfaces once. Ignoring moving obstacles
// here gives a lower bound. The live search still checks the actual hull,
// door positions and eye contents before it commits to a route.
static void measureAir() {
    const int size=int(map.nodes.size());
    std::vector<Step> open;
    map.toAir.assign(size,1e7f);
    for(int i=0;i<size;++i) {
        int flags=map.nodes[i].flags;
        if((flags&(Q1_SWIM|Q1_DIVE|Q1_HAZARD))==Q1_SWIM) {
            map.toAir[i]=0;open.push_back({0.f,i});
        }
    }
    if(open.empty())return;
    std::vector<int> begin(size+1);
    // Count incoming edges, then fill each range from the back.
    // After the second pass begin[i] is the start of that range.
    auto visit=[&](auto add) {
        for(int i=0;i<size;++i) {
            const auto &n=map.nodes[i];
            if((n.flags&(Q1_SWIM|Q1_HAZARD))!=Q1_SWIM)continue;
            for(int k=n.first;k<n.first+n.count;++k)
                if(swimLeg(map.links[k]))add(i,map.links[k].to);
        }
    };
    visit([&](int,int j){++begin[j];});
    for(int i=1;i<=size;++i)begin[i]+=begin[i-1];
    std::vector<int> from(begin.back());
    visit([&](int i,int j){from[--begin[j]]=i;});
    std::make_heap(open.begin(),open.end(),std::greater<Step>());
    while(!open.empty()) {
        auto [cost,i]=open.front();
        std::pop_heap(open.begin(),open.end(),std::greater<Step>());
        open.pop_back();
        if(cost>map.toAir[i])continue;
        for(int k=begin[i];k<begin[i+1];++k) {
            int j=from[k];
            float d=cost+distance(i,j);
            if(d>1120 || d>=map.toAir[j])continue;
            map.toAir[j]=d;
            open.push_back({d,j});
            std::push_heap(open.begin(),open.end(),std::greater<Step>());
        }
    }
}

// An elevator can seal one end of a submerged tunnel. Find the closest
// reachable pocket using just directed swim edges. A surface on the other
// side of a closed door or directly inside a train is not breathable.
extern "C" int Q1_NavAir(int seat,float *dest) {
    if(!map.cell || !dest || unsigned(seat)>=Q1_SEATS)return 0;
    q1_state_t state{};
    q1_player_t player{};
    q1_entity_t self{};
    if(!Q1_State(&state) || !Q1_Player(seat,&player) || player.dead || player.water!=3 ||
       !Q1_Entity(seat+1,&self) || self.health<=0)return 0;
    int start=nearest(self.origin,true);
    if(start<0 || !(map.nodes[start].flags&Q1_SWIM) ||
       (map.nodes[start].flags&Q1_HAZARD))return 0;
    auto &s=map.air;
    auto &marks=s.marks;
    auto &queue=s.open;
    if(++s.epoch>1000000000) {
        s.epoch=1;
        for(auto &m:marks)m.stamp=0;
    }
    marks.resize(map.nodes.size());
    queue.clear();
    marks[start]={0,s.epoch,-1,-1};
    if(map.toAir[start]>1120)return 0;
    queue.push_back({map.toAir[start],start});
    int checks=0,links=0;
    for(int count=0;!queue.empty() && count<2048 && links<24576 && checks<512;++count) {
        auto [estimate,i]=queue.front();
        std::pop_heap(queue.begin(),queue.end(),std::greater<Step>());
        queue.pop_back();
        float cost=marks[i].cost;
        if(estimate>cost+map.toAir[i])continue;
        const auto &node=map.nodes[i];
        const float *from=i==start?self.origin:node.origin;
        if(i!=start && !(node.flags&Q1_DIVE)) {
            const float zero[3]={};
            float eye[3];
            for(int j=0;j<3;++j)eye[j]=from[j]+player.view[j];
            q1_trace_t tr{};
            checks+=2;
            if(Q1_Trace(eye,eye,zero,zero,-1,2,&tr) && tr.contents==-1 &&
               segment(seat,from,from)) {
                // A moving car can block an interior sample too, even
                // where the baked link has no door annotation.
                int j=i;
                while(j!=start && checks<512) {
                    int parent=marks[j].parent;
                    const float *prev=parent==start?self.origin:map.nodes[parent].origin;
                    ++checks;
                    if(!segment(seat,prev,map.nodes[j].origin))break;
                    j=parent;
                }
                if(j!=start)continue;
                // Commit the checked course itself. A second ordinary
                // search may prefer a shorter path through the submerged
                // car, or take an edge reserved by a swimmer ahead.
                Q1_NavRelease(seat);
                auto &plan=map.plans[seat];
                plan.from=start;plan.end=i;
                plan.progress=plan.time=state.time;
                plan.expires=plan.airUntil=state.time+1.4f;
                for(int at=i;at!=start;at=marks[at].parent)
                    plan.path.push_back(marks[at].link);
                std::memcpy(dest,from,12);
                return 1;
            }
        }
        for(int k=node.first;k<node.first+node.count && checks<512 && links<24576;++k) {
            ++links;
            const auto &edge=map.links[k];
            const auto &next=map.nodes[edge.to];
            if(!swimLeg(edge))continue;
            float d=cost+distance(i,edge.to);
            auto &m=marks[edge.to];
            if(d+map.toAir[edge.to]>1120.25f || (m.stamp==s.epoch && m.cost<=d))continue;
            // The very first grid sample can overlap the mover by a
            // fraction of a unit. Check from the real swimmer instead.
            // A step usable by a walker can clip a swimmer's hull
            // diagonally. Reject it before it becomes the common parent
            // of every route to the surface.
            if(i==start || (edge.flags&(Q1_DOOR|Q1_STEP)) || !(next.flags&Q1_DIVE)) {
                ++checks;
                if(!segment(seat,from,next.origin))continue;
            }
            m={d,s.epoch,i,k};
            queue.push_back({d+map.toAir[edge.to],edge.to});
            std::push_heap(queue.begin(),queue.end(),std::greater<Step>());
        }
    }
    return 0;
}
extern "C" void Q1_NavRelease(int seat) {
    if(unsigned(seat)>=Q1_SEATS)return;
    auto &plan=map.plans[seat];
    cancel(seat);
    claim(plan,seat,-1,0);plan=Plan{};
}
extern "C" int Q1_NavStats(q1_nav_stats_t *stats) {
    if(!stats) return 0;
    *stats=map.stats;return map.cell>0;
}
extern "C" int Q1_NavLoad(q1_blob_t data) {
    Q1_NavClear();
    if(!data.bytes || data.length<sizeof(q1_nav_header_t))return 0;
    q1_nav_header_t h;
    std::memcpy(&h,data.bytes,sizeof h);
    if(h.magic!=0x314e3151 || h.version!=1 || !h.nodes || h.nodes>750000 || h.edges>10000000 ||
       h.collision!=Q1_CollisionID() || h.cell<12 || h.cell>48 ||
       data.length!=sizeof h+sizeof(q1_node_t)*h.nodes+sizeof(q1_link_t)*h.edges)return 0;
    try {
        Graph g{};
        g.nodes.resize(h.nodes);g.links.resize(h.edges);g.reservations.resize(h.nodes);
        g.cell=h.cell;g.stats.nodes=h.nodes;g.stats.edges=h.edges;
        auto p=static_cast<const unsigned char *>(data.bytes)+sizeof h;
        std::memcpy(g.nodes.data(),p,h.nodes*sizeof(q1_node_t));
        if(h.edges)std::memcpy(g.links.data(),p+h.nodes*sizeof(q1_node_t),h.edges*sizeof(q1_link_t));
        int at=0;
        for(int i=0;i<int(h.nodes);i++) {
            auto &n=g.nodes[i];
            if(n.first!=at || n.count<0 || n.count>1024 || unsigned(at+n.count)>h.edges)return 0;
            at+=n.count;
            for(float x:n.origin) if(!std::isfinite(x) || std::abs(x)>1048576)return 0;
            if(n.flags!=stationMark)
                g.byCell[{int(std::round(n.origin[0]/h.cell)),int(std::round(n.origin[1]/h.cell))}].push_back(i);
        }
        if(unsigned(at)!=h.edges)return 0;
        for(auto &e:g.links)
            if(unsigned(e.to)>=h.nodes || !(e.cost>0 && e.cost<=1e8f) || e.source< -1 || e.flags<0 || e.flags>=4096)
                return 0;
        q1_state_t state{};
        if(Q1_State(&state))for(int i=1;i<state.entities;i++) {
            q1_entity_t e{};
            if(Q1_Entity(i,&e) && e.source>=0) {
                g.entities[e.source]=i;
                if(e.classname && !std::strcmp(e.classname,"item_health"))g.health.push_back(i);
                if(e.classname && !std::strncmp(e.classname,"monster_",8))g.monsters.push_back(i);
            }
        }
        checkGeometry(g);
        map=std::move(g);
        findShafts();
        findLedges();
        findPoolTrains();
        findSills();
        findDeckJumps();
        measureAir();
        return 1;
    } catch(...) {Q1_NavClear();return 0;}
}
extern "C" int Q1_NavRoute(int seat,const float *dest,int abilities,int previous,q1_goal_t *out) {
    if(!map.cell || !dest || !out || unsigned(seat)>=Q1_SEATS) return 0;
    q1_entity_t e{}; q1_state_t state{};
    if(!Q1_Entity(seat+1,&e) || !Q1_State(&state)) return 0;
    *out={};out->id=-1;out->source=-1;
    auto &plan=map.plans[seat];
    float now=state.time;
    plan.time=now;
    if(e.health<=0) { Q1_NavRelease(seat);return 0; }
    abilities&=~Q1_JUMP_READY;
    if(e.health<=15)abilities&=~Q1_FOLLOW_DROP;
    if(leaveRoof(seat,e,*out)) {
        plan.special=-1;plan.phase=0;plan.expires=0;
        return 1;
    }
    // Saving on a circuit loses the transient steering plan. Reacquire
    // only with the actual deck underfoot. A target closer to the first
    // bank mid-ride is no reason to walk into open water.
    if(plan.special<0 && (e.flags&512) && !map.circuits.empty()) {
        for(const auto &pair:map.circuits) {
            const auto &edge=map.links[pair.first];
            const auto &ride=pair.second;
            const auto bank=map.nodes[ride.bank].origin;
            bool toward=d2(map.nodes[edge.to].origin,dest)<d2(bank,dest);
            bool transfer=ride.island>=0;
            for(int id:{edge.source,transfer?ride.next:ride.mate,ride.island}) {
                if(id<0)continue;
                q1_entity_t car{};
                if(!original(id,car))continue;
                float center[3];carCenter(car,center);
                bool pad=id==ride.island;
                if(std::abs(e.origin[2]-center[2])<7 && anchor(seat,e,e.origin,car.id)) {
                    if(!pad && !toward && id!=ride.next && d2(center,map.nodes[ride.enter].origin)<36 &&
                       std::hypot(car.velocity[0],car.velocity[1])<1 && std::abs(car.velocity[2])<1 &&
                       !anchor(seat,e,dest,car.id))continue;
                    plan.special=pair.first;plan.phase=pad?0:2;plan.deck=pad?-1:car.id;
                    plan.secondCar=pad || id==ride.next;plan.entered=now;
                    break;
                }
                if(!(abilities&Q1_FOLLOW_DROP) || d2(e.origin,bank)>105*105 ||
                   !anchor(seat,e,dest,car.id) || !clearTransfer(seat,e,e.origin,bank,-1))continue;
                // There may be no static target node for a moving leader.
                plan.special=pair.first;plan.phase=0;plan.deck=-1;
                plan.secondCar=false;plan.entered=now;
                break;
            }
            if(plan.special>=0)break;
        }
    }
    if(plan.special<0 && !map.poolTrains.empty() && (e.flags&512)) {
        for(const auto &pair:map.poolTrains) {
            const auto &edge=map.links[pair.first];
            q1_entity_t car{};
            if(!original(edge.source,car) || car.velocity[2]<-1 ||
               std::abs(e.origin[2]-car.origin[2]-car.maxs[2]+e.mins[2])>7 ||
               !anchor(seat,e,e.origin,car.id))continue;
            plan.special=pair.first;plan.phase=2;plan.entered=now;
            break;
        }
    }
    if(interact(plan,seat,e,now,abilities,*out))return 1;
    if(plan.panel && rideDoor(plan,seat,e,now,abilities,dest,*out))return 1;
    if(descent(plan,seat,e,now,abilities,*out))return 1;
    if(((abilities&Q1_FOLLOW_DROP) && joinFloor(seat,e,dest,*out)) || onBridge(seat,e,dest,*out)) {
        Q1_NavRelease(seat);
        return 1;
    }
    if(plan.abilities!=abilities) {
        cancel(seat);
        plan.abilities=abilities;plan.expires=0;
    }
    // While the goal is directly above a sealed pool, aim for its
    // underwater touch switch. Stop diverting as soon as it fires.
    float switchPoint[3],still[3]={};
    if(!map.swimSwitches.empty() && (abilities&Q1_FOLLOW_DROP) && dest[2]>e.origin[2]) {
        q1_player_t swimmer{};
        if(Q1_Player(seat,&swimmer) && swimmer.water==3)for(auto pair:map.swimSwitches) {
            q1_entity_t lid{},plate{};
            if(!original(pair.first,lid) || !original(pair.second,plate) || lid.solid!=4 ||
               plate.solid!=1 || d2(lid.origin,still)>1 || d2(lid.velocity,still)>1 ||
               dest[2]<lid.maxs[2] || e.origin[2]>lid.mins[2] ||
               dest[0]<lid.mins[0] || dest[0]>lid.maxs[0] ||
               dest[1]<lid.mins[1] || dest[1]>lid.maxs[1])continue;
            float above[3]={dest[0],dest[1],lid.maxs[2]+32};
            float below[3]={dest[0],dest[1],lid.mins[2]-40};
            q1_trace_t hit{};
            if(!Q1_Trace(above,below,e.mins,e.maxs,seat+1,1,&hit) ||
               hit.startsolid || hit.hit!=lid.id)continue;
            for(int j=0;j<3;++j)switchPoint[j]=plate.origin[j]+(plate.mins[j]+plate.maxs[j])*.5f;
            if(switchPoint[2]>=lid.mins[2] || d2(e.origin,switchPoint)>960*960)continue;
            dest=switchPoint;break;
        }
    }
    int target=nearest(dest,false),start=nearest(e.origin,true);
    bool raised=(start<0 || (!map.roomTriggers.empty() && e.origin[2]-map.nodes[start].origin[2]>=18))
                && raisedFloor(seat,e,start);
    // A passenger can ride another bot's lift before reaching the
    // boarding waypoint. Replan on the upper floor while it is level.
    if(start>=0 && (e.flags&512) && !plan.path.empty() && (abilities&Q1_FORCEJUMP) &&
       std::abs(map.nodes[start].origin[2]-e.origin[2])<16 && std::abs(dest[2]-e.origin[2])<=18) {
        const auto &walk=map.links[plan.path.back()];
        if(!walk.flags && e.origin[2]-map.nodes[walk.to].origin[2]>96)plan.expires=0;
    }
    // A teleporter can fire on the approach step, before the explicit
    // portal link is reached. Discard the old corridor immediately so we
    // don't turn around and re-enter a nearby return portal. Do this
    // while airborne as well, before waiting for a new floor sample.
    if(!plan.path.empty() && now>=plan.progress && now-plan.progress<.24f &&
       d2(e.origin,plan.last,0)>160*160) {
        cancel(seat);
        claim(plan,seat,-1,0);
        plan.path.clear();plan.expires=0;
        plan.blockRef=0;plan.passUntil=0;
    }
    // On the way down, a node on a nearby upper ledge can be closer
    // than the landing. Steering for it may send a follower straight
    // back into another portal. Wait for contact in a known exit shaft.
    if((abilities&Q1_FOLLOW_DROP) && !(e.flags&512) && e.velocity[2]<-145 &&
       !map.portalDrops.empty() && start>=0) {
        for(const auto &pair:map.portalDrops) {
            q1_entity_t exit{};
            if(!Q1_Entity(pair.second,&exit) || d2(exit.origin,e.origin,0)>72*72 ||
               e.origin[2]>exit.origin[2] || e.origin[2]<exit.origin[2]-428)continue;
            cancel(seat);
            plan.path.clear();plan.expires=0;
            out->status=4;out->link=portalDrop;out->source=pair.first;
            std::memcpy(out->point,e.origin,12);return 1;
        }
    }
    if(target<0 || start<0) {out->status=-1;return 0;}
    if(now<plan.progress || d2(e.origin,plan.last)>28*28) {
        std::memcpy(plan.last,e.origin,12); plan.progress=now; plan.attempts=0;
    }
    if(now-plan.progress>1.3f && previous>=0) {
        plan.avoid=previous;plan.until=now+3;plan.progress=now;plan.expires=0;
        ++plan.attempts;
    }
    bool changed=plan.end<0 || (plan.end!=target && (plan.path.size()<16 || now>=plan.followUntil) &&
        (plan.path.empty() || distance(plan.end,target)>72 || now+1.f>plan.expires));
    if(changed || now>=plan.expires || (plan.path.empty() && plan.from!=start)) {
        // Never exclude the actual goal or the only exit from a narrow passage.
        int omit=plan.until>now && plan.avoid!=target?plan.avoid:-1;
        Result result=search(seat,start,target,now,abilities,omit,plan);
        if(result==Result::Pending) {
            plan.expires=0;
            plan.progress=now;
            out->status=3;
            std::memcpy(out->point,e.origin,12);
            return 1;
        }
        if(result==Result::Missing) {out->status=-2;return 0;}
    }
    auto &path=plan.path;
    // At a broad rim, a sidestep around a monster may already have put
    // the follower at an equally good take-off. Avoid walking back through
    // the monster. Rejoin only an uninterrupted walk on the same landing.
    if((abilities&Q1_FOLLOW_DROP) && (e.flags&512) && !map.descents.empty() &&
       start>=0 && map.descents[start]>=0 && path.size()>1) {
        int adjacent=map.descents[start];
        const auto &link=map.links[adjacent];
        if(link.flags==dryLedge && std::abs(e.origin[2]-map.nodes[start].origin[2])<3 &&
           d2(e.origin,map.nodes[start].origin)<21*21 && (plan.avoid!=link.to || now>=plan.until)) {
            for(int j=int(path.size())-1;j>=0 && j>=int(path.size())-6;--j) {
                const auto &leg=map.links[path[j]];
                if(!leg.flags)continue;
                if(leg.flags!=dryLedge || leg.to==link.to)break;
                const auto floor=map.nodes[link.to].origin,planned=map.nodes[leg.to].origin;
                if(std::abs(floor[2]-planned[2])>2 || d2(floor,planned)>80*80)break;
                auto landing=e;
                std::memcpy(landing.origin,floor,12);
                if(!walkSegment(seat,landing,planned) || !openShaft(seat,e.origin[2],link))break;
                plan.descent=adjacent;plan.rim=e.origin[2];plan.entered=now;
                if(descent(plan,seat,e,now,abilities,*out))return 1;
                break;
            }
        }
    }
    // Keep speed along the clear portions of an emergency swim. Braking
    // for every grid point can consume the last seconds of air. Take a
    // shorter chord only through ordinary water with a clear full hull.
    // Keep a submerged follower moving through long bends as well.
    // Preserve the first door, jump or surface approach. Only skip
    // ordinary dive nodes when the entire stroke fits through water.
    bool escape=plan.airUntil>now;
    if(plan.end==target && path.size()>1 && !escape && (abilities&Q1_FOLLOW_DROP) &&
       (map.nodes[start].flags&Q1_DIVE)) {
        q1_player_t swimmer{};
        if(Q1_Player(seat,&swimmer) && swimmer.water==3) {
            int last=-1;
            for(int j=0;j<int(path.size()) && j<=5;++j) {
                const auto &leg=map.links[path[path.size()-j-1]];
                const auto &point=map.nodes[leg.to];
                if(!swimLeg(leg) || !(point.flags&Q1_DIVE) || (leg.flags&Q1_DOOR) ||
                   d2(e.origin,point.origin)>120*120)break;
                last=j;
            }
            for(int j=last;j>0;--j) {
                const auto &point=map.nodes[map.links[path[path.size()-j-1]].to];
                if(clearSwim(seat,e.origin,point.origin)) {
                    path.resize(path.size()-j);break;
                }
            }
        }
    }
    if(escape && plan.end==target && path.size()>1) {
        int skip=0;
        for(int j=1;j<int(path.size()) && j<=5;++j) {
            const auto &leg=map.links[path[path.size()-j-1]];
            const auto &point=map.nodes[leg.to];
            if(!(point.flags&Q1_SWIM) || (point.flags&Q1_HAZARD) ||
               (leg.flags&~(Q1_SWIM|Q1_DIVE|Q1_DOOR|Q1_STEP)) ||
               d2(e.origin,point.origin)>120*120 || std::abs(e.origin[2]-point.origin[2])>36)break;
            if(clearSwim(seat,e.origin,point.origin))skip=j;
        }
        path.resize(path.size()-skip);
    }
    while(!path.empty()) {
        const auto &edge=map.links[path.back()];
        const auto &n=map.nodes[edge.to];
        float weight=raised && std::abs(n.origin[2]-map.nodes[start].origin[2])<36?0.f:1.1f;
        if(d2(e.origin,n.origin,weight)>=21*21 || (edge.flags&(Q1_PLATFORM|Q1_TELEPORT|Q1_FOLLOW_DROP|windShaft)))break;
        if(path.size()>1 && d2(e.origin,n.origin)>8*8) {
            const auto &next=map.links[path[path.size()-2]];
            // Reach the bend before turning into a wall or launching a jump.
            if((next.flags&(Q1_PLATFORM|Q1_JUMP|Q1_TELEPORT|Q1_FOLLOW_DROP)) ||
               (!(next.flags&(Q1_STEP|Q1_DROP)) &&
                !raised && !walkSegment(seat,e,map.nodes[next.to].origin)))break;
        }
        path.pop_back();
    }
    if(path.empty()) {
        if(start!=target && d2(e.origin,dest)>100*100) {out->status=-2;return 0;}
        std::memcpy(out->point,dest,12);
        out->distance=std::sqrt(d2(e.origin,dest));out->id=target;out->status=2;
        return 1;
    }
    // The exported low-floor samples can lie inside the swept bounds
    // of a tall platform. If the route is about to board this very car,
    // give it room to descend before attempting the last approach steps.
    // The ordinary lift controller handles waiting, boarding and the ride.
    const auto &ahead=map.links[path.back()];
    // A rider can snap to a rim node whose route drops to the shaft
    // floor and immediately rides the same car up. Resume at the lift
    // link only when the live hull is supported by that raised car.
    if((ahead.flags&Q1_DROP) && path.size()>1 && (e.flags&512)) {
        const auto &ride=map.links[path[path.size()-2]];
        q1_entity_t car{};
        if(ride.flags==Q1_PLATFORM && original(ride.source,car) && car.solid &&
           car.classname && !std::strcmp(car.classname,"plat") &&
           std::abs(e.origin[2]-map.nodes[ride.to].origin[2])<=18 &&
           map.nodes[ahead.to].origin[2]<e.origin[2]-24 &&
           anchor(seat,e,e.origin,car.id))
            path.pop_back();
    }
    if(ahead.flags==Q1_DOOR && ahead.source>=0 && path.size()>1) {
        for(int i=int(path.size())-2;i>=0 && i>=int(path.size())-6;--i) {
            const auto &leg=map.links[path[i]];
            if(leg.source!=ahead.source)break;
            if(leg.flags==Q1_DOOR)continue;
            if(leg.flags!=Q1_PLATFORM)break;
            q1_entity_t lift{};
            if(!original(leg.source,lift) || !lift.solid || !lift.classname ||
               std::strcmp(lift.classname,"plat") || lift.origin[2]+lift.maxs[2]+24<e.origin[2]+22 ||
               e.origin[0]<=lift.origin[0]+lift.mins[0]-24 || e.origin[0]>=lift.origin[0]+lift.maxs[0]+24 ||
               e.origin[1]<=lift.origin[1]+lift.mins[1]-24 || e.origin[1]>=lift.origin[1]+lift.maxs[1]+24 ||
               !deckAccess(e.origin,lift))break;
            path.resize(i+1);
            break;
        }
    }
    // Smooth only uninterrupted, level walking. Preserve jump launch, boarding
    // and interaction positions, including short approach links.
    int arrival=-1;
    if(!map.portalDrops.empty() && path.size()>1) {
        // The hull touches the brush before its centre does. Check and
        // reserve the far side before taking the last approach steps.
        for(int i=int(path.size())-2;i>=0 && i>=int(path.size())-6;--i) {
            const auto &leg=map.links[path[i]];
            if(leg.flags==portalDrop) {
                if(d2(e.origin,map.nodes[map.links[path[i+1]].to].origin)>96*96)break;
                q1_entity_t door{};
                if(!(abilities&Q1_FOLLOW_DROP) || !original(leg.source,door) ||
                   !arrivalReady(seat,now,leg,door)) {
                    out->id=leg.to;out->link=leg.flags;out->source=leg.source;out->status=4;
                    std::memcpy(out->point,e.origin,12);
                    return 1;
                }
                arrival=leg.to;
                break;
            }
            if(leg.flags&(Q1_PLATFORM|Q1_TELEPORT|Q1_FOLLOW_DROP))break;
        }
    }
    for(int n=0;n<3 && path.size()>1;n++) {
        auto &a=map.links[path.back()],&b=map.links[path[path.size()-2]];
        if(a.flags || b.flags) break;
        float *p=map.nodes[b.to].origin;
        if(d2(e.origin,p)>100*100 || !walkSegment(seat,e,p))break;
        path.pop_back();
    }
    auto &edge=map.links[path.back()];
    auto &node=map.nodes[edge.to];
    if(edge.flags&Q1_FOLLOW_DROP) {
        plan.descent=path.back();plan.rim=e.origin[2];plan.entered=now;
        return descent(plan,seat,e,now,abilities,*out);
    }
    if(edge.flags&(Q1_PLATFORM|Q1_TELEPORT|windShaft)) {
        plan.special=path.back();plan.phase=0;plan.deck=-1;plan.entered=now;plan.controller=0;
        plan.secondCar=false;
        if(interact(plan,seat,e,now,abilities,*out))return 1;
        return 0;
    }
    if((edge.flags&Q1_DROP) && rideDoor(plan,seat,e,now,abilities,dest,*out,edge.to))return 1;
    if(edge.flags==hatchBank && !clearHatchBank(edge,e.origin,seat)) {
        plan.expires=0;out->status=-2;return 0;
    }
    out->id=edge.to; out->link=edge.flags==hatchBank?(Q1_SWIM|Q1_STEP):edge.flags&~solidWall; out->source=edge.source;
    out->status=plan.attempts>2?-3:1;
    out->distance=std::sqrt(d2(e.origin,node.origin));std::memcpy(out->point,node.origin,12);
    auto &r=map.reservations[edge.to];
    if((node.count<5 || (edge.flags&(Q1_DOOR|Q1_PLATFORM))) && r.release>now && r.owner!=seat)
        out->status=3;
    else if(arrival>=0)claim(plan,seat,arrival,now+.65f);
    else claim(plan,seat,edge.to,now+.30f);
    return 1;
}

#include "steer.inc"
