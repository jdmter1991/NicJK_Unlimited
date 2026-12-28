/* GPL-2.0. Shared, bounded, directed routes. Rebuild transient plans after a save. */
#include "nav.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <queue>
#include <vector>
namespace {
using Clock=std::chrono::steady_clock;
using Cell=std::pair<int,int>;
using Step=std::pair<float,int>;
struct Plan {
    int end=-1,from=-1,avoid=-1,attempts=0;
    int reserved=-1,special=-1,phase=0,controller=0,deck=-1;
    float entered=0;
    float expires=0,progress=0,until=0;
    float last[3]{};
    std::vector<int> path;
};
struct Mark {
    float cost;
    int stamp,parent,link;
};
struct Reservation {int owner;float release;};
struct Graph {
    int cell=0,epoch=0;
    q1_nav_stats_t stats{};
    std::vector<q1_node_t> nodes;
    std::vector<q1_link_t> links;
    std::vector<Mark> marks;
    std::vector<Reservation> reservations;
    std::map<Cell,std::vector<int>> byCell;
    std::map<int,int> entities;
    Plan plans[Q1_SEATS];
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
    return Q1_Trace(a,b,mi,ma,seat+1,1,&tr) && tr.fraction==1 && !tr.allsolid && !tr.startsolid;
}
static bool original(int source,q1_entity_t &out) {
    auto it=map.entities.find(source);
    return it!=map.entities.end() && Q1_Entity(it->second,&out) && out.source==source;
}
static void claim(Plan &plan,int seat,int node,float until) {
    if(plan.reserved>=0 && map.reservations[plan.reserved].owner==seat)
        map.reservations[plan.reserved]={};
    plan.reserved=node;
    if(node>=0)map.reservations[node]={seat,until};
}
// Link stages survive a short loss of a nearby static floor (boarding and
// riding). They can only produce steering targets, never a new position.
static bool interact(Plan &p,int seat,const q1_entity_t &me,float now,q1_goal_t &out) {
    if(p.special<0)return false;
    auto &edge=map.links[p.special];
    auto dest=map.nodes[edge.to].origin;
    q1_entity_t mover{};
    // Returning platforms can wait a full cycle before the next ride.
    // The static cost includes travel in units at 320 units/sec.
    float limit=(edge.flags&Q1_TELEPORT)?2.f:std::clamp(10.f+2.f*edge.cost/320.f,12.f,60.f);
    auto done=[&](bool success) {
        claim(p,seat,-1,0);
        p.special=-1;p.phase=0;p.progress=now;p.expires=0;
        if(!success) { p.avoid=edge.to;p.until=now+3;++p.attempts; }
        return false;
    };
    if(d2(me.origin,dest)<27*27)return done(true);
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
    if(edge.flags&Q1_TELEPORT) {
        if(d2(me.origin,dest)<90*90 || d2(me.origin,center)>224*224)return done(true);
        if(!mover.solid)return done(false);
        return point(center);
    }
    const float top=hi[2]+24;
    if(edge.flags&Q1_DOOR) {
        // A sliding bridge may be retracted, moving, or fully extended.
        // Test the deck under the route rather than steering at its pivot.
        if(p.phase && d2(me.origin,dest)<56*56 && std::abs(me.origin[2]-dest[2])<19)
            return done(true);
        float mid[3];
        for(int i=0;i<2;i++)mid[i]=.5f*(me.origin[i]+dest[i]);
        mid[2]=top;
        if(!mover.solid || mid[0]<lo[0]-12 || mid[0]>hi[0]+12 ||
           mid[1]<lo[1]-12 || mid[1]>hi[1]+12 || std::abs(me.origin[2]-top)>66) {
            if(p.phase && std::abs(me.origin[2]-top)>66)return done(false);
            out.status=4;return point(me.origin);
        }
        p.phase=1;
        if(d2(me.origin,dest)>84*84)out.link&=~Q1_JUMP;
        return point(dest);
    }
    if(p.deck>=0 && p.deck!=mover.id)return done(false);
    auto &reservation=map.reservations[edge.to];
    if(reservation.release>now && reservation.owner!=seat) {out.status=3;return point(me.origin);}
    p.deck=mover.id;
    claim(p,seat,edge.to,now+.4f);
    bool inside=me.origin[0]>lo[0]+8 && me.origin[0]<hi[0]-8 &&
                me.origin[1]>lo[1]+8 && me.origin[1]<hi[1]-8;
    center[2]=top;
    if(!p.phase) {
        if(std::abs(me.origin[2]-top)>22) {out.status=4;return point(me.origin);}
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
            for(auto &entry:map.entities) {
                q1_entity_t button{};
                if(!original(entry.first,button) || std::strcmp(button.classname,"func_button") ||
                   std::strcmp(button.target,mover.targetname) || button.health>0)continue;
                float b[3];
                for(int i=0;i<3;i++)b[i]=button.origin[i]+.5f*(button.mins[i]+button.maxs[i]);
                if(std::abs(b[2]-top)<55 && b[0]>=lo[0]-24 && b[0]<=hi[0]+24 &&
                   b[1]>=lo[1]-24 && b[1]<=hi[1]+24) {p.controller=entry.second;break;}
            }
        }
        q1_entity_t button{};
        if(p.controller>0 && Q1_Entity(p.controller,&button)) {
            for(int i=0;i<2;i++)center[i]=button.origin[i]+.5f*(button.mins[i]+button.maxs[i]);
            return point(center);
        }
    }
    if(d2(me.origin,center)<18*18)out.status=4;
    return point(center);
}
static bool search(int seat,int start,int end,float now,int abilities,int omit,Plan &plan) {
    auto t=Clock::now();
    if(++map.epoch>1000000000) {
        map.epoch=1;
        for(auto &m:map.marks)m.stamp=0;
    }
    ++map.stats.searches;
    std::priority_queue<Step,std::vector<Step>,std::greater<Step>> queue;
    auto &marks=map.marks;
    auto &nodes=map.nodes;
    auto &edges=map.links;
    auto &reservations=map.reservations;
    int epoch=map.epoch;
    marks[start]={0,epoch,-1,-1};
    queue.push({distance(start,end),start});
    bool found=false;
    int expanded=0;
    while(!queue.empty() && expanded<8192) {
        auto [score,i]=queue.top(); queue.pop();
        auto &cur=marks[i];
        if(cur.stamp!=epoch || score>cur.cost+distance(i,end)+.25f)continue;
        if(i==end) { found=true;break; }
        ++expanded;
        auto &node=nodes[i];
        for(int k=node.first;k<node.first+node.count;k++) {
            auto &edge=edges[k];
            if(edge.to==omit || edge.cost>=1e7f || ((edge.flags&(Q1_FORCEJUMP|Q1_HAZARD))&~abilities)) continue;
            auto &next=marks[edge.to];
            float add=edge.cost;
            if(reservations[edge.to].release>now && reservations[edge.to].owner!=seat) add+=120;
            if(edge.flags&Q1_DIVE) add+=18;
            if(edge.flags&Q1_DOOR) add+=20;
            float cost=cur.cost+add;
            if(next.stamp==epoch && next.cost<=cost) continue;
            next={cost,epoch,i,k};
            queue.push({cost+distance(edge.to,end),edge.to});
        }
    }
    ++map.stats.failed;
    map.stats.expanded+=expanded;
    float elapsed=std::chrono::duration<float,std::milli>(Clock::now()-t).count();
    map.stats.peakMs=std::max(map.stats.peakMs,elapsed);
    plan.from=start; plan.end=end; plan.expires=now+(found?1.3f:.6f);
    plan.path.clear();
    if(!found)return false;
    --map.stats.failed;
    for(int i=end;i!=start && i>=0;i=marks[i].parent) plan.path.push_back(marks[i].link);
    return true;
}
}
extern "C" void Q1_NavClear() { map=Graph{}; }
extern "C" void Q1_NavRelease(int seat) {
    if(unsigned(seat)>=Q1_SEATS)return;
    auto &plan=map.plans[seat];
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
        g.nodes.resize(h.nodes);g.links.resize(h.edges);g.marks.resize(h.nodes);g.reservations.resize(h.nodes);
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
            g.byCell[{int(std::round(n.origin[0]/h.cell)),int(std::round(n.origin[1]/h.cell))}].push_back(i);
        }
        if(unsigned(at)!=h.edges)return 0;
        for(auto &e:g.links)
            if(unsigned(e.to)>=h.nodes || !(e.cost>0 && e.cost<=1e8f) || e.source< -1 || e.flags<0 || e.flags>=4096)
                return 0;
        q1_state_t state{};
        if(Q1_State(&state))for(int i=1;i<state.entities;i++) {
            q1_entity_t e{};
            if(Q1_Entity(i,&e) && e.source>=0)g.entities[e.source]=i;
        }
        map=std::move(g);return 1;
    } catch(...) {return 0;}
}
extern "C" int Q1_NavRoute(int seat,const float *dest,int abilities,int previous,q1_goal_t *out) {
    if(!map.cell || !dest || !out || unsigned(seat)>=Q1_SEATS) return 0;
    q1_entity_t e{}; q1_state_t state{};
    if(!Q1_Entity(seat+1,&e) || !Q1_State(&state)) return 0;
    *out={};out->id=-1;out->source=-1;
    auto &plan=map.plans[seat];
    float now=state.time;
    if(e.health<=0) { Q1_NavRelease(seat);return 0; }
    if(interact(plan,seat,e,now,*out))return 1;
    int target=nearest(dest,false),start=nearest(e.origin,true);
    if(target<0 || start<0) {out->status=-1;return 0;}
    if(now<plan.progress || d2(e.origin,plan.last)>28*28) {
        std::memcpy(plan.last,e.origin,12); plan.progress=now; plan.attempts=0;
    }
    if(now-plan.progress>1.3f && previous>=0) {
        plan.avoid=previous;plan.until=now+3;plan.progress=now;plan.expires=0;
        ++plan.attempts;
    }
    bool changed=plan.end<0 || (plan.end!=target &&
        (plan.path.empty() || distance(plan.end,target)>72 || now+1.f>plan.expires));
    if(changed || now>=plan.expires || (plan.path.empty() && plan.from!=start)) {
        if(!search(seat,start,target,now,abilities,plan.until>now?plan.avoid:-1,plan)) {
            out->status=-2;return 0;
        }
    }
    auto &path=plan.path;
    while(!path.empty()) {
        const auto &edge=map.links[path.back()];
        const auto &n=map.nodes[edge.to];
        if(d2(e.origin,n.origin,1.1f)>=21*21 || (edge.flags&(Q1_PLATFORM|Q1_TELEPORT)))break;
        path.pop_back();
    }
    if(path.empty()) {
        if(start!=target && d2(e.origin,dest)>100*100) {out->status=-2;return 0;}
        std::memcpy(out->point,dest,12);
        out->distance=std::sqrt(d2(e.origin,dest));out->id=target;out->status=2;
        return 1;
    }
    // Smooth only uninterrupted, level walking. Preserve jump launch, boarding
    // and interaction positions, including short approach links.
    for(int n=0;n<3 && path.size()>1;n++) {
        auto &a=map.links[path.back()],&b=map.links[path[path.size()-2]];
        if(a.flags || b.flags) break;
        float *p=map.nodes[b.to].origin;
        if(d2(e.origin,p)>100*100 || !segment(seat,e.origin,p))break;
        path.pop_back();
    }
    auto &edge=map.links[path.back()];
    auto &node=map.nodes[edge.to];
    if(edge.flags&(Q1_PLATFORM|Q1_TELEPORT)) {
        plan.special=path.back();plan.phase=0;plan.deck=-1;plan.entered=now;plan.controller=0;
        if(interact(plan,seat,e,now,*out))return 1;
        return 0;
    }
    out->id=edge.to; out->link=edge.flags; out->source=edge.source;
    out->status=plan.attempts>2?-3:1;
    out->distance=std::sqrt(d2(e.origin,node.origin));std::memcpy(out->point,node.origin,12);
    auto &r=map.reservations[edge.to];
    if((node.count<5 || (edge.flags&(Q1_DOOR|Q1_PLATFORM))) && r.release>now && r.owner!=seat)
        out->status=3;
    else claim(plan,seat,edge.to,now+.30f);
    return 1;
}

#include "steer.inc"
