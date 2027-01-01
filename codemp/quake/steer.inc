/* GPL-2.0. Steering for the shared Quake server and the input regression runner.
 * Uses the same collision as the pawns. A route is never a position change. */
namespace {
static bool safeLanding(int seat,const q1_entity_t &self,const float *p,float depth,bool swim) {
    float a[3]={p[0],p[1],p[2]}, b[3]={p[0],p[1],p[2]-depth};
    q1_trace_t tr{};
    // A trace starting at foot height is *inside* the next stair on an
    // ascent. A low lintel may also block the full 18-unit step even
    // when the body fits between the sill and the lintel. Probe the
    // interior of that range before declaring a ledge.
    for(float lift:{0.f,18.f,9.f,13.5f,4.5f}) {
        a[2]=p[2]+lift;
        if(!Q1_Trace(a,b,self.mins,self.maxs,seat+1,1,&tr))return false;
        if(tr.startsolid || tr.allsolid)continue;
        float contact[3]={tr.end[0],tr.end[1],tr.end[2]+self.mins[2]+2};
        q1_trace_t under{};
        const float zero[3]={};
        if(!Q1_Trace(contact,contact,zero,zero,seat+1,2,&under) ||
           under.contents==-4 || under.contents==-5)return false;
        if(depth>528 && p[2]-tr.end[2]>520 && under.contents!=-3)return false;
        return (tr.fraction<1 && tr.normal[2]>=.65f) || swim;
    }
    return false;
}
// JA can rest against a bevel where the original expanded Quake hull
// overlaps the wall. Only walk out along a clear, level strip of floor.
static bool clearHullEdge(int seat,const q1_entity_t &self,float x,float y) {
    const float zero[3]={};
    q1_trace_t tr{};
    if(!Q1_Trace(self.origin,self.origin,self.mins,self.maxs,seat+1,1,&tr) ||
       !tr.startsolid)return false;
    float end[3]={self.origin[0]+x*23,self.origin[1]+y*23,self.origin[2]};
    if(!safeLanding(seat,self,end,12,false) ||
       !Q1_Trace(self.origin,end,zero,zero,seat+1,1,&tr) ||
       tr.startsolid || tr.allsolid || tr.fraction<1)return false;
    // Trace backwards from clear space. Require a face pointing toward
    // our exit, never allow the route to cross a thin wall or a gap.
    if(!Q1_Trace(end,self.origin,self.mins,self.maxs,seat+1,1,&tr) ||
       tr.startsolid || tr.allsolid || tr.fraction<.2f || tr.fraction>=1 ||
       tr.normal[0]*x+tr.normal[1]*y<.7f)return false;
    for(int i=0;i<=6;++i) {
        float p[3]={self.origin[0]+x*i*4,self.origin[1]+y*i*4,self.origin[2]+self.mins[2]+4};
        float q[3]={p[0],p[1],p[2]-10};
        if(!Q1_Trace(p,q,zero,zero,seat+1,1,&tr) || tr.startsolid || tr.allsolid ||
           tr.fraction>=1 || tr.normal[2]<.7f || tr.contents!=-1)return false;
    }
    return true;
}
// A target on a grid boundary can be a fraction of a unit inside a wall.
// Prefer a small correction into open space over repeatedly ramming the
// corner. Only turn if the whole hull fits and both steps have a floor.
static bool clearBend(int seat,const q1_entity_t &self,float &x,float &y) {
    for(float angle:{.25f,.53f,.93f,1.35f}) {
        float c=std::cos(angle),s=std::sin(angle);
        for(float side:{1.f,-1.f}) {
            float dx=x*c-y*s*side,dy=y*c+x*s*side;
            float p[3]={0,0,self.origin[2]};
            bool supported=true;
            for(int step=9;step<=24;step+=5) {
                p[0]=self.origin[0]+step*dx;p[1]=self.origin[1]+step*dy;
                if(!safeLanding(seat,self,p,22,false)) {supported=false;break;}
            }
            if(!supported)continue;
            if(!segment(seat,self.origin,p)) {
                float high[3]={self.origin[0],self.origin[1],self.origin[2]+18};
                p[2]+=18;
                if(!segment(seat,self.origin,high) || !segment(seat,high,p))continue;
            }
            x=dx;y=dy;
            return true;
        }
    }
    return false;
}
// Water nodes on the lip of a ramp are reachable in plan view before
// the swimmer's feet clear the wall. Find the face below that lip and
// keep pressing into it so the normal water jump can take effect.
static bool shore(int seat,const q1_entity_t &self,const float *goal,float &x,float &y) {
    float best=12.f;
    for(int axis:{0,1})for(float sign:{-1.f,1.f}) {
        float low[3]={self.origin[0],self.origin[1],self.origin[2]};
        low[axis]+=12*sign;
        q1_trace_t tr{};
        if(!Q1_Trace(self.origin,low,self.mins,self.maxs,seat+1,1,&tr) ||
           tr.fraction==1 || tr.startsolid || tr.allsolid || sign*tr.normal[axis]>-.7f)continue;
        float high[3]={self.origin[0],self.origin[1],goal[2]+10};
        low[2]=high[2];
        if(!segment(seat,self.origin,high) || !segment(seat,high,low) ||
           !safeLanding(seat,self,low,26,false))continue;
        float cost=std::abs(tr.end[axis]-goal[axis]);
        if(cost>=best)continue;
        best=cost;x=-tr.normal[0]*22;y=-tr.normal[1]*22;
    }
    return best<12;
}
// A floor node can be exactly on the last supported hull position. Bias
// steering slightly inward before rounding or momentum carries the feet
// outside the rail. A wall counts as support here, not as open air.
static void ledgeMargin(int seat,const q1_entity_t &self,float &x,float &y) {
    float lateral[2]={-y,x};
    for(float side:{1.f,-1.f}) {
        float margin[3]={self.origin[0]+lateral[0]*side*9,self.origin[1]+lateral[1]*side*9,self.origin[2]};
        if(!segment(seat,self.origin,margin) || safeLanding(seat,self,margin,38,false))continue;
        float dx=x-lateral[0]*side*.42f,dy=y-lateral[1]*side*.42f;
        float p[3]={self.origin[0]+dx*13,self.origin[1]+dy*13,self.origin[2]};
        if(segment(seat,self.origin,p) && safeLanding(seat,self,p,22,false)) {
            float scale=1.f/std::hypot(dx,dy);
            x=dx*scale;y=dy*scale;
        }
        break;
    }
}
// Navigation traces ignore other actors so a brief obstruction cannot
// disconnect a room. At walking distance, however, try to pass a blocking
// body on the open side. Retain the same side until the hull is clear.
// A monster standing one riser up can overlap the raised hull even
// though the bot's feet are free. Step sideways on the current tread
// only if there is also a clear way up beside the monster.
static bool clearRiser(int seat,const q1_entity_t &self,const float *goal,float &x,float &y) {
    float high[3]={self.origin[0],self.origin[1],goal[2]};
    q1_trace_t tr{};
    q1_entity_t body{};
    if(!Q1_Trace(high,goal,self.mins,self.maxs,seat+1,0,&tr) ||
       (!tr.startsolid && tr.fraction==1) || tr.hit<=0 || !Q1_Entity(tr.hit,&body) ||
       body.health<=0 || body.solid<2 || body.solid>3)return false;
    int step=std::abs(goal[0]-high[0])>std::abs(goal[1]-high[1])?0:1,side=1-step;
    float sign=body.origin[side]>high[side]?-1.f:1.f;
    float shift=sign>0 ? body.origin[side]+body.maxs[side]-self.mins[side]-high[side]
                       : high[side]+self.maxs[side]-body.origin[side]-body.mins[side];
    if(shift<0 || shift>48)return false;
    float p[3]={self.origin[0],self.origin[1],self.origin[2]};
    p[side]+=sign*(shift+10);
    if(!Q1_Trace(self.origin,p,self.mins,self.maxs,seat+1,0,&tr) ||
       tr.startsolid || tr.allsolid || tr.fraction!=1 || !walkSegment(seat,self,p) ||
       !safeLanding(seat,self,p,19,false))return false;
    high[side]=p[side];
    if(!Q1_Trace(p,high,self.mins,self.maxs,seat+1,0,&tr) ||
       tr.startsolid || tr.allsolid || tr.fraction!=1)return false;
    p[2]=goal[2];p[step]=goal[step];
    if(!Q1_Trace(high,p,self.mins,self.maxs,seat+1,0,&tr) ||
       tr.startsolid || tr.allsolid || tr.fraction!=1 || !safeLanding(seat,self,p,19,false))return false;
    x=side==0?sign:0;y=side==1?sign:0;
    return true;
}
static bool aimMove(float dx,float dy,float speed,bool aim,q1_usercmd_t &input);
// A wide body can seal a narrow stair or corridor. Break sideways while
// there is still space on the approach and let it move out of the choke.
static bool dodgeWide(int seat,const q1_entity_t &self,float x,float y,float distance,
                      int link,q1_usercmd_t &out,bool aiming) {
    auto &p=map.plans[seat];
    bool active=p.time<p.dodgeUntil;
    if(!active) {
        if(link || distance<25 || p.time<p.dodgeReady || std::max(std::abs(x),std::abs(y))<.96f)return false;
        int f=std::abs(x)>std::abs(y)?0:1,s=1-f;
        float sign=(f?y:x)>0?1.f:-1.f;
        float a[3]={self.origin[0],self.origin[1],self.origin[2]+14};
        float b[3]={a[0],a[1],a[2]};
        b[f]+=sign*72;
        q1_trace_t tr{};q1_entity_t body{};
        if(!Q1_Trace(a,b,self.mins,self.maxs,seat+1,0,&tr) || tr.hit<=0 || tr.startsolid ||
           tr.fraction<.4f || !Q1_Entity(tr.hit,&body) || !body.classname ||
           std::strncmp(body.classname,"monster_",8) || body.health<=0 || body.solid<2 ||
           body.solid>3 || body.maxs[s]-body.mins[s]<48 ||
           std::abs(body.origin[s]-a[s])>26 || std::abs(body.velocity[f])>180)return false;
        p.dodge[f]=0;p.dodge[s]=body.origin[s]<a[s]?1.f:-1.f;
    }
    float q[3]={self.origin[0]+p.dodge[0]*32,self.origin[1]+p.dodge[1]*32,self.origin[2]};
    if(!walkSegment(seat,self,q) || !safeLanding(seat,self,q,19,false)) {
        p.dodgeUntil=0;return false;
    }
    if(!active) {
        p.dodgeUntil=p.time+.30f;
        p.dodgeReady=p.time+2.f;
    }
    return aimMove(p.dodge[0],p.dodge[1],320.f,aiming,out);
}
static bool passActor(int seat,const q1_entity_t &self,float &x,float &y,float distance) {
    Plan &plan=map.plans[seat];
    // At running speed the next two commands can carry us into melee
    // before a short waypoint. Start a flank early for an injured runner.
    bool evade=self.health>0 && self.health<=30 &&
        self.velocity[0]*x+self.velocity[1]*y>50;
    float reach=std::min(distance,evade?86.f:42.f);
    float ahead[3]={self.origin[0]+reach*x,self.origin[1]+reach*y,self.origin[2]};
    q1_trace_t tr{};
    q1_entity_t other{};
    if(plan.blockRef && plan.time<plan.passUntil && plan.time>=plan.passUntil-1.f &&
       Q1_Entity(plan.blockId,&other) && other.ref==plan.blockRef && other.health>0 &&
       other.solid>=2 && other.solid<=3 && d2(other.origin,self.origin)<105*105) {
        float u=plan.heading[0],v=plan.heading[1];
        float forward=(other.origin[0]-self.origin[0])*u+(other.origin[1]-self.origin[1])*v;
        // Once beside the body, finish crossing its flank instead of
        // turning immediately back into the same box at the next waypoint.
        bool fleeing=self.health<=30 && other.classname && !std::strncmp(other.classname,"monster_",8);
        if(forward>(fleeing?-34:-8) && u*x+v*y>(fleeing?-.45f:.15f)) {
            float q[3]={self.origin[0]+u*29,self.origin[1]+v*29,self.origin[2]};
            if(Q1_Trace(self.origin,q,self.mins,self.maxs,seat+1,0,&tr) &&
               !tr.allsolid && !tr.startsolid && tr.fraction==1 && safeLanding(seat,self,q,24,false)) {
                q[0]=self.origin[0]+u*13;q[1]=self.origin[1]+v*13;
                if(safeLanding(seat,self,q,24,false)) {x=u;y=v;return true;}
            }
        }
    }
    if(!Q1_Trace(self.origin,ahead,self.mins,self.maxs,seat+1,0,&tr) ||
       tr.hit<=0 || tr.fraction==1 || !Q1_Entity(tr.hit,&other) ||
       other.solid<2 || other.solid>3 || !other.ref || other.health<=0) {
        plan.blockRef=0;
        return false;
    }
    bool monster=other.classname && !std::strncmp(other.classname,"monster_",8);
    if(reach*tr.fraction>42 && !monster)return false;
    float offset=(other.origin[1]-self.origin[1])*x-(other.origin[0]-self.origin[0])*y;
    bool same=plan.blockRef==other.ref && plan.time<plan.passUntil;
    int side=same?plan.passSide:(offset<0?1:-1);
    float hx=same?plan.heading[0]:x,hy=same?plan.heading[1]:y;
    // At contact, even a small component into the actor makes a
    // lateral trace start against its hull. Slide along the hit face.
    // Keep the shorter clearance check for ordinary player-sized bodies.
    // A wide monster can extend past that check even at full separation.
    bool wide=std::max(other.maxs[0]-other.mins[0],other.maxs[1]-other.mins[1])>48;
    if(((wide && tr.fraction<.16f) || (monster && evade)) && !same && -tr.normal[0]*x-tr.normal[1]*y>.8f &&
       std::abs(tr.normal[2])<.001f) {
        hx=-tr.normal[0];hy=-tr.normal[1];
    }
    float best=0,bx=0,by=0;
    int chosen=0;
    for(int dir:{side,-side}) {
        float u=-hy*dir,v=hx*dir;
        float reachSide=wide?64.f:50.f;
        float tangent[3]={self.origin[0]+u*reachSide,self.origin[1]+v*reachSide,self.origin[2]};
        q1_trace_t open{};
        if(!Q1_Trace(self.origin,tangent,self.mins,self.maxs,seat+1,0,&open) ||
           open.startsolid || open.allsolid || open.fraction*reachSide<20)continue;
        float space=open.fraction*reachSide;
        float score=space+(dir==side?(same?40.f:14.f):0.f);
        bool floor=true;
        for(float t=8;t<=std::min(32.f,space);t+=8) {
            float q[3]={self.origin[0]+u*t,self.origin[1]+v*t,self.origin[2]};
            if(!safeLanding(seat,self,q,23,false)) {floor=false;break;}
        }
        if(!floor)continue;
        // A wide first step can still put the bot beside a second body
        // or right on the edge of a catwalk. Inspect the lane beyond the
        // blocker before choosing a side. Keep the short-step fallback in
        // confined spaces where neither side offers a full lane.
        float shift=std::min(space-2.f,wide?60.f:48.f);
        float flank[3]={self.origin[0]+u*shift,self.origin[1]+v*shift,self.origin[2]};
        float beyond[3]={flank[0]+hx*78,flank[1]+hy*78,flank[2]};
        q1_trace_t lane{};
        if(safeLanding(seat,self,flank,23,false) &&
           Q1_Trace(flank,beyond,self.mins,self.maxs,seat+1,0,&lane) &&
           !lane.startsolid && !lane.allsolid && lane.fraction>.38f) {
            float run=78*lane.fraction;
            for(float t=20;t<=run;t+=18) {
                float margin[3]={flank[0]+hx*t+u*12,flank[1]+hy*t+v*12,flank[2]};
                if(!safeLanding(seat,self,margin,23,false))break;
                score+=9;
            }
        }
        if(score<=best)continue;
        best=score;chosen=dir;bx=u;by=v;
    }
    if(!chosen)return false;
    if(!same) {
        plan.heading[0]=hx;plan.heading[1]=hy;
        plan.passUntil=plan.time+.85f;
    }
    plan.blockId=tr.hit;plan.blockRef=other.ref;plan.passSide=chosen;
    x=bx;y=by;
    return true;
}

static bool aimMove(float dx,float dy,float speed,bool aim,q1_usercmd_t &input) {
    const float radians=3.14159265359f/180.f;
    float d=std::hypot(dx,dy);
    if(!(d>.02f))return false;
    dx/=d;dy/=d;
    if(!aim) {
        input.angles[0]=0;
        input.angles[1]=std::atan2(dy,dx)/radians;
        input.angles[2]=0;
    }
    const float yaw=input.angles[1]*radians;
    const float c=std::cos(yaw),s=std::sin(yaw);
    input.forward=(dx*c+dy*s)*speed;
    input.side=(dx*s-dy*c)*speed;
    return true;
}

// A door lift can cover part of the approach under a low ceiling.
// Check the full vertical sweep of a rider at this edge. When somebody
// is already calling the lift, brake on the landing before touching
// the moving edge. Do not recall it or stop a party already on board.
static bool waitBesideLift(int seat,const q1_entity_t &self,const float *leader,float *stand) {
    if(!(self.flags&512))return false;
    for(const auto &pair:map.buttonLifts) {
        const auto &lift=pair.second;
        if(std::abs(self.origin[2]-lift.bottom)>25 || leader[2]<lift.bottom-26)continue;
        q1_entity_t car{};
        if(!original(pair.first,car) || car.solid!=4 || !liftButton(lift,car) ||
           car.velocity[0] || car.velocity[1])continue;
        float ridingHeight=car.origin[2]+car.maxs[2]-self.mins[2];
        bool returning=ridingHeight>self.origin[2]+22 &&
                       std::abs(leader[2]-lift.top)<64;
        if(leader[2]>lift.top-27 && !returning)continue;
        float gap=-1e6f,rim=0,sign=0;
        int axis=0;
        bool near=true;
        float edge[3]={self.origin[0],self.origin[1],lift.bottom+17};
        for(int k=0;k<2;k++) {
            float lo=car.origin[k]+car.mins[k],hi=car.origin[k]+car.maxs[k];
            if((!returning && (leader[k]<lo-12 || leader[k]>hi+12)) || hi-lo<36)near=false;
            float off=std::max(lo-self.origin[k],self.origin[k]-hi);
            if(off>gap) {
                gap=off;axis=k;
                sign=self.origin[k]>.5f*(lo+hi)?1.f:-1.f;
                rim=sign>0?hi:lo;
            }
            if(hi-lo>=36)edge[k]=std::clamp(self.origin[k],lo+18,hi-18);
        }
        // Give the pathfinder room to choose another route if the goal
        // is on a different floor but well away from this lift.
        if(!near || gap>(returning?96:138) || gap<-4 ||
           (returning && d2(edge,leader,0)>850*850))continue;
        edge[axis]=rim;
        float high[3]={edge[0],edge[1],lift.top};
        q1_trace_t tr{};
        if(!Q1_Trace(edge,high,self.mins,self.maxs,seat+1,2,&tr) ||
           (!tr.startsolid && !tr.allsolid && tr.fraction==1))continue;
        float q[3]={self.origin[0],self.origin[1],self.origin[2]};
        if(gap<68) {
            for(float d:{84.f,65.f,46.f}) {
                if(d<=gap)break;
                q[axis]=rim+d*sign;
                if(safeLanding(seat,self,q,24,false) && walkSegment(seat,self,q))break;
                q[axis]=self.origin[axis];
            }
        }
        std::memcpy(stand,q,12);
        return true;
    }
    return false;
}
}

// A visible enemy across a pressure gate must not cancel the party
// route while a follower is lining up on the trigger. Keep the leader
// as the movement goal only when the two are on opposite banks.
extern "C" int Q1_NavCrossingSill(int seat,int leader) {
    if(map.sills.empty() || unsigned(seat)>=Q1_SEATS || unsigned(leader)>=Q1_SEATS ||
       seat==leader)return 0;
    q1_entity_t h{},self{};
    if(!Q1_Entity(leader+1,&h) || !Q1_Entity(seat+1,&self) || h.health<=0 || self.health<=0)return 0;
    for(const auto &pair:map.sills) {
        const auto &s=pair.second;
        const auto &link=map.links[pair.first];
        q1_entity_t door{};
        if(!original(link.source,door) || door.solid!=4)continue;
        int x=s.axis,y=1-x;
        float mid=(door.maxs[x]+door.mins[x])*.5f;
        float along=(self.origin[x]-mid)*s.sign;
        if(along< -180 || along>s.approach+6 || (h.origin[x]-mid)*s.sign<s.approach ||
           self.origin[y]<door.mins[y]-20 || self.origin[y]>door.maxs[y]+20 ||
           std::abs(self.origin[2]-s.floor)>60 || std::abs(h.origin[2]-s.floor)>60)continue;
        return 1;
    }
    return 0;
}

// A target which appears while clearing a shaft must not cancel the
// boarding plan. Include riders restored from a save without a plan.
// Only respond to a live boarding request. A route cached before death,
// takeover or a map change must never commandeer a companion.
static bool waitingCar(int seat,float now,q1_entity_t &car) {
    const auto &p=map.plans[seat];
    if(p.phase || unsigned(p.special)>=map.links.size() || now<p.time || now-p.time>.25f)return false;
    const auto &link=map.links[p.special];
    q1_entity_t rider{};
    return link.flags==Q1_PLATFORM && original(link.source,car) && car.solid==4 &&
           car.classname && !std::strcmp(car.classname,"plat") &&
           Q1_Entity(seat+1,&rider) && rider.health>0 &&
           car.origin[2]+car.maxs[2]+24>rider.origin[2]+22;
}

extern "C" int Q1_NavLiftQueued(int id,int occupant,float now,int lowTrigger,int bot) {
    if(unsigned(occupant)>=Q1_SEATS)return 0;
    // A second rider touching the pad cannot shorten or restart an
    // existing boarding window. Only a stationary human can start one.
    if(lowTrigger)for(const auto &p:map.plans)
        if(p.boardingCar==id && now>=p.boardingAt && now-p.boardingAt<.85f)return 2;
    if(bot)return 0;
    // A bottom-only trigger never records a held top. With a stationary
    // rider aboard it can reverse on the first frame at the bottom.
    // Grant one short boarding window per trip for a nearby waiting bot.
    if(lowTrigger) {
        auto &stamp=map.plans[occupant].boardingAt;
        if(map.plans[occupant].boardingCar==id && now>=stamp && now-stamp<3.f)
            return 0;
        q1_entity_t h{};
        if(!Q1_Entity(occupant+1,&h) || std::hypot(h.velocity[0],h.velocity[1])>5)return 0;
        for(int i=0;i<Q1_SEATS;i++) {
            const auto &p=map.plans[i];
            q1_entity_t rider{},car{};
            if(i==occupant || now<p.time || now-p.time>.25f || p.phase ||
               unsigned(p.special)>=map.links.size())continue;
            const auto &link=map.links[p.special];
            if(link.flags==Q1_PLATFORM && original(link.source,car) && car.id==id &&
               Q1_Entity(i+1,&rider) && rider.health>0 && d2(rider.origin,h.origin)<160*160 &&
               std::abs(rider.origin[2]-h.origin[2])<22 && !anchor(i,rider,rider.origin,id)) {
                map.plans[occupant].boardingCar=id;stamp=now;return 2;
            }
        }
        return 0;
    }
    for(int i=0;i<Q1_SEATS;i++) {
        q1_entity_t car{};
        if(i==occupant)continue;
        auto &p=map.plans[i];
        if(now-p.entered<.25f || now-p.entered>5.f || now<p.time || now-p.time>.25f ||
           p.phase || unsigned(p.special)>=map.links.size())continue;
        const auto &link=map.links[p.special];
        q1_entity_t rider{};
        if(link.flags!=Q1_PLATFORM || !original(link.source,car) || car.id!=id ||
           !Q1_Entity(i+1,&rider) || rider.health<=0)continue;
        if(car.origin[2]+car.maxs[2]+24>rider.origin[2]+22) {
            q1_entity_t h{};
            if(!Q1_Entity(occupant+1,&h) || h.health<=0 ||
               std::hypot(h.velocity[0],h.velocity[1])>5 ||
               !anchor(occupant,h,h.origin,id))continue;
            p.returningCar=id;p.returningSeat=occupant;p.returnTrip=p.entered;
            return 1;
        }
        // A rider boarding an unrelated bottom stop must leave immediately.
        if(p.returningCar==id && p.returningSeat==occupant &&
           p.returnTrip==p.entered && !anchor(i,rider,rider.origin,id))return 2;
    }
    return 0;
}

extern "C" int Q1_NavLiftHelp(int seat,int leader) {
    q1_state_t now{};q1_entity_t car{},h{},me{};
    if(unsigned(seat)>=Q1_SEATS || unsigned(leader)>=Q1_SEATS || leader==seat ||
       !Q1_State(&now) || !Q1_Entity(leader+1,&h) || h.health<=0 || !(h.flags&512))return 0;
    if(waitingCar(seat,now.time,car) && std::abs(car.velocity[2])<1 &&
       anchor(leader,h,h.origin,car.id))return 1;
    // At the rim, healing must not cancel an otherwise safe approach.
    if(!Q1_Entity(seat+1,&me) || me.health<=0 ||
       (me.health>15 && d2(me.origin,h.origin,0)>116*116) ||
       me.origin[2]-h.origin[2]<236 || d2(me.origin,h.origin,0)>896*896)return 0;
    float below[3]={h.origin[0],h.origin[1],h.origin[2]-6};
    q1_trace_t tr{};
    if(!Q1_Trace(h.origin,below,h.mins,h.maxs,leader+1,1,&tr) || tr.hit<=0 ||
       !Q1_Entity(tr.hit,&car) || car.solid!=4 || !car.classname ||
       std::strcmp(car.classname,"door") || !car.targetname || !*car.targetname ||
       std::abs(car.velocity[2])>1 || !anchor(leader,h,h.origin,car.id))return 0;
    const float eye[3]={h.origin[0],h.origin[1],h.origin[2]+22},zero[3]={};
    for(const auto &pair:map.entities) {
        q1_entity_t button{};
        if(!Q1_Entity(pair.second,&button) || !button.target ||
           std::strcmp(button.target,car.targetname) || !liftButton({0,0,pair.second,0},car))continue;
        float c[3];
        for(int k=0;k<3;k++)c[k]=button.origin[k]+.5f*(button.mins[k]+button.maxs[k]);
        if(std::abs(c[2]-eye[2])<36 && d2(eye,c)<140*140 &&
           Q1_Trace(eye,c,zero,zero,leader+1,1,&tr) && !tr.startsolid && !tr.allsolid &&
           (tr.fraction==1 || tr.hit==pair.second))return 2;
    }
    return 0;
}

// Passive shaft clearance for an idle blocker. Only a fresh boarding
// request can engage it. Recheck the swept hull and support each step.
extern "C" int Q1_NavLiftNudge(int seat,float *velocity) {
    q1_state_t now{};q1_entity_t me{};
    if(!velocity || unsigned(seat)>=Q1_SEATS || !Q1_State(&now) ||
       !Q1_Entity(seat+1,&me) || me.health<=0 || !(me.flags&512) ||
       std::abs(velocity[2])>1 || std::hypot(velocity[0],velocity[1])>160)return 0;
    for(int i=0;i<Q1_SEATS;i++) {
        q1_entity_t car{};
        if(i==seat || !waitingCar(i,now.time,car))continue;
        float lo[3],hi[3],wait[3];
        for(int k=0;k<3;k++) {
            lo[k]=car.origin[k]+car.mins[k];hi[k]=car.origin[k]+car.maxs[k];
        }
        if(hi[2]<me.origin[2]+me.maxs[2] || lo[2]>me.origin[2]+192 ||
           std::max({lo[0]-me.origin[0],me.origin[0]-hi[0],
                     lo[1]-me.origin[1],me.origin[1]-hi[1]})>=19 ||
           !shaftExit(seat,me,car,lo,hi,wait,me.health<=15))continue;
        float dx=wait[0]-me.origin[0],dy=wait[1]-me.origin[1];
        float rate=std::min(4.f,148.f/std::max(1.f,std::hypot(dx,dy)));
        velocity[0]=dx*rate;velocity[1]=dy*rate;
        return 1;
    }
    return 0;
}

extern "C" int Q1_NavYieldLift(int seat,q1_usercmd_t *out) {
    q1_state_t now{};q1_entity_t me{};
    if(!out || unsigned(seat)>=Q1_SEATS || !Q1_State(&now) ||
       !Q1_Entity(seat+1,&me) || me.health<=0 || !(me.flags&512))return 0;
    for(int i=0;i<Q1_SEATS;i++) {
        q1_entity_t car{};
        if(i==seat || !waitingCar(i,now.time,car))continue;
        float lo[3],hi[3],wait[3];
        for(int k=0;k<3;k++) {
            lo[k]=car.origin[k]+car.mins[k];hi[k]=car.origin[k]+car.maxs[k];
        }
        if(hi[2]+24<=me.origin[2]+22)continue;
        auto &plan=map.plans[seat];
        float gap=std::max({lo[0]-me.origin[0],me.origin[0]-hi[0],
                            lo[1]-me.origin[1],me.origin[1]-hi[1]});
        if(gap>=24) {
            // Don't steer straight back to the boarding node while the
            // car is still overhead. Only pause the bot that just yielded,
            // and only while a teammate still has a fresh boarding request.
            if(plan.yieldedCar!=car.id || now.time<plan.yieldedAt ||
               now.time-plan.yieldedAt>5.f || gap>96 || car.velocity[2]>1)continue;
            out->forward=out->side=out->up=0;out->jump=0;
            return 1;
        }
        if(!shaftExit(seat,me,car,lo,hi,wait))continue;
        plan.yieldedCar=car.id;plan.yieldedAt=now.time;
        return aimMove(wait[0]-me.origin[0],wait[1]-me.origin[1],240,false,*out);
    }
    return 0;
}

extern "C" int Q1_NavAtLift(int seat,int leader) {
    if(unsigned(seat)>=Q1_SEATS || unsigned(leader)>=Q1_SEATS || seat==leader)return 0;
    q1_entity_t h{},me{};
    if(!Q1_Entity(leader+1,&h) || !Q1_Entity(seat+1,&me) || h.health<=0 || me.health<=0)return 0;
    const auto &p=map.plans[seat];
    if(p.special>=0 && unsigned(p.special)<map.links.size()) {
        const auto &link=map.links[p.special];
        q1_entity_t car{};
        if(link.flags==Q1_PLATFORM && original(link.source,car) && car.solid==4 &&
           car.classname && !std::strcmp(car.classname,"plat"))return 1;
    }
    if(!(me.flags&512) || h.origin[2]<me.origin[2]+38)return 0;
    for(float dz:{-6.f,480.f}) {
        float end[3]={me.origin[0],me.origin[1],me.origin[2]+dz};
        q1_trace_t tr{};q1_entity_t car{};
        if(!Q1_Trace(me.origin,end,me.mins,me.maxs,seat+1,1,&tr) ||
           tr.hit<=0 || !Q1_Entity(tr.hit,&car) || car.solid!=4 ||
           !car.classname || std::strcmp(car.classname,"plat"))continue;
        if(dz<0 || car.origin[2]+car.maxs[2]-me.mins[2]<=h.origin[2]+32)return 1;
    }
    return 0;
}

extern "C" int Q1_NavOnTrain(int seat,int leader) {
    if(unsigned(seat)>=Q1_SEATS || unsigned(leader)>=Q1_SEATS ||
       seat==leader || (map.circuits.empty() && map.poolTrains.empty()))return 0;
    const auto &p=map.plans[seat];
    if(p.special>=0 && (map.links[p.special].flags==trainCircuit || map.links[p.special].flags==poolTrain))return 1;
    q1_entity_t h{},self{};
    if(!Q1_Entity(leader+1,&h) || !Q1_Entity(seat+1,&self) || h.health<=0 ||
       self.health<=0 || !(self.flags&512))return 0;
    for(const auto &pair:map.circuits) {
        const auto &ride=pair.second;
        const auto bank=map.nodes[ride.bank].origin;
        for(int id:{map.links[pair.first].source,ride.mate,ride.next,ride.island}) {
            q1_entity_t car{};
            if(id<0 || !original(id,car) || car.solid!=4)continue;
            auto on=[&](int i,const q1_entity_t &actor) {
                if(std::abs(actor.origin[2]-car.origin[2]-car.maxs[2]+actor.mins[2])>7)return false;
                for(int k=0;k<2;k++)
                    if(actor.origin[k]<car.origin[k]+car.mins[k]-16 ||
                       actor.origin[k]>car.origin[k]+car.maxs[k]+16)return false;
                return anchor(i,actor,actor.origin,car.id);
            };
            if(on(seat,self) || ((h.flags&512) && d2(bank,self.origin)<140*140 && on(leader,h)))return 1;
        }
    }
    return 0;
}

extern "C" int Q1_NavEscort(int seat,int leader,int seats,float yaw,float *dest) {
    if(!dest || seats<=0 || seats>Q1_SEATS || unsigned(seat)>=unsigned(seats) ||
       unsigned(leader)>=unsigned(seats) || seat==leader || !std::isfinite(yaw))return 0;
    q1_entity_t h{},self{};
    if(!Q1_Entity(leader+1,&h) || !Q1_Entity(seat+1,&self) || h.health<=0 ||
       self.health<=0 || !(h.flags&512) || !(self.flags&512))return 0;
    if(waitBesideLift(seat,self,h.origin,dest))return 1;
    // A formation lane can be supported at this instant yet straddle the
    // seam when the car departs. Keep the follower on its own landing
    // while the leader boards. The lift route owns the next trip.
    for(const auto &pair:map.trainStops) {
        if(std::none_of(pair.second.begin(),pair.second.end(),[&](float height) {
            return std::abs(height-self.origin[2])<19;
        }))continue;
        q1_entity_t car{};
        if(!original(pair.first,car) || car.solid!=4 ||
           std::hypot(car.velocity[0],car.velocity[1])>1)continue;
        float gap=-1e6f,rim=0,sign=0;
        int axis=0;
        bool near=true;
        for(int k=0;k<2;k++) {
            float lo=car.origin[k]+car.mins[k],hi=car.origin[k]+car.maxs[k];
            if(h.origin[k]<lo-104 || h.origin[k]>hi+104)near=false;
            float off=std::max(lo-self.origin[k],self.origin[k]-hi);
            if(off>gap) {
                gap=off;axis=k;
                sign=self.origin[k]>.5f*(lo+hi)?1.f:-1.f;
                rim=sign>0?hi:lo;
            }
        }
        if(!near || gap>158 || gap<-6)continue;
        float q[3]={self.origin[0],self.origin[1],self.origin[2]};
        if(gap<64) {
            for(float distance:{78.f,60.f,42.f}) {
                if(distance<=gap)break;
                q[axis]=rim+distance*sign;
                if(safeLanding(seat,self,q,19,false) && walkSegment(seat,self,q))break;
                q[axis]=self.origin[axis];
            }
        }
        std::memcpy(dest,q,12);
        return 1;
    }
    // Two rear lanes, then space along the sides in front of a wall. A
    // narrow corridor has a single-file fallback. Never aim through the
    // leader at an unseen room, an unsupported lip or a hazardous floor.
    // At a spawn wall the leader and a returning party member can occupy
    // all rear positions on one side. Try a wider flank before crossing
    // into the other rider's lane. Keep it outside the forward firing line.
    static constexpr int lanes[][2]={{-72,52},{-32,68},{0,76},{-88,0},{24,64},{-48,36},{-60,0},{56,84}};
    const float rad=yaw*.01745329252f,fx=std::cos(rad),fy=std::sin(rad);
    // Looking around from a stopped position should not send nearby
    // companions across each other. Keep an existing clear flank while
    // leaving the leader's forward corridor open.
    auto &flank=map.flanks[seat];
    const float dx=flank.spot[0]-h.origin[0],dy=flank.spot[1]-h.origin[1];
    const float gap=std::hypot(dx,dy);
    if(flank.leader==leader && d2(self.origin,flank.spot)<40*40 &&
       gap>=54 && gap<=104 && std::abs(flank.spot[2]-h.origin[2])<12 &&
       std::hypot(h.velocity[0],h.velocity[1])<24 &&
       (dx*fx+dy*fy<0 || std::abs(dx*fy-dy*fx)>46) &&
       safeLanding(seat,self,flank.spot,19,false) && !overDrop(flank.spot) &&
       walkSegment(seat,h,flank.spot) && walkSegment(seat,self,flank.spot)) {
        bool clear=true;
        for(int other=0;other<seats;other++) {
            if(other==seat || other==leader)continue;
            q1_entity_t mate{};
            if(Q1_Entity(other+1,&mate) && mate.health>0 && d2(flank.spot,mate.origin)<42*42)
                clear=false;
        }
        if(clear) {
            std::memcpy(dest,flank.spot,12);
            return 1;
        }
    }
    flank.leader=-1;
    for(int pass=0;pass<2;pass++) {
        const float side=bool(seat&1)!=bool(pass)?1.f:-1.f;
        for(const auto &lane:lanes) {
            if(pass && !lane[1])continue;
            float spot[3]={h.origin[0]+lane[0]*fx+side*lane[1]*fy,
                           h.origin[1]+lane[0]*fy-side*lane[1]*fx,h.origin[2]};
            if(!safeLanding(seat,self,spot,19,false) || overDrop(spot))continue;
            bool taken=false;
            for(int other=0;other<seats;other++) {
                if(other==seat || other==leader)continue;
                q1_entity_t mate{};
                if(Q1_Entity(other+1,&mate) && mate.health>0 && d2(spot,mate.origin)<42*42) {
                    taken=true;
                    break;
                }
            }
            if(taken || !walkSegment(seat,h,spot))continue;
            flank.leader=leader;
            std::memcpy(flank.spot,spot,12);
            std::memcpy(dest,spot,12);
            return 1;
        }
    }
    return 0;
}

// A monster can knock a player off a bridge into slime. Ordinary routes
// correctly disallow entering this pool, so use the nearest reachable dry
// lip as an immediate movement goal until the player gets out.
extern "C" int Q1_NavEscape(int seat,q1_usercmd_t *out,q1_goal_t *goal) {
    if(!out || !goal || unsigned(seat)>=Q1_SEATS)return 0;
    q1_entity_t me{};q1_player_t player{};
    if(!Q1_Player(seat,&player) || player.dead || !player.water ||
       !Q1_Entity(seat+1,&me) || me.health<=0)return 0;
    const float zero[3]={};
    float foot[3]={me.origin[0],me.origin[1],me.origin[2]+me.mins[2]+2};
    q1_trace_t tr{};
    if(!Q1_Trace(foot,foot,zero,zero,-1,2,&tr) || (tr.contents!=-4 && tr.contents!=-5))return 0;
    float best=241,point[3]={},x=0,y=0;
    static constexpr float dir[][2]={{1,0},{-1,0},{0,1},{0,-1},
        {.707107f,.707107f},{-.707107f,.707107f},{.707107f,-.707107f},{-.707107f,-.707107f}};
    for(auto &d:dir) {
        float side[3]={me.origin[0]+240*d[0],me.origin[1]+240*d[1],me.origin[2]};
        if(!Q1_Trace(me.origin,side,me.mins,me.maxs,seat+1,1,&tr) || tr.hit!=0 ||
           tr.allsolid || tr.startsolid || tr.fraction>=1 || tr.fraction*240>=best ||
           d[0]*tr.normal[0]+d[1]*tr.normal[1]>-.7f)continue;
        const float reach=tr.fraction*240;
        float base[3]={tr.end[0],tr.end[1],me.origin[2]};
        float high[3]={base[0],base[1],base[2]+58};
        float land[3]={high[0]+44*d[0],high[1]+44*d[1],high[2]};
        float low[3]={land[0],land[1],base[2]-10};
        if(!segment(seat,base,high) || !segment(seat,high,land) ||
           !Q1_Trace(land,low,me.mins,me.maxs,seat+1,1,&tr) ||
           tr.startsolid || tr.allsolid || tr.hit!=0 || tr.fraction==1 ||
           tr.normal[2]<.7f || tr.contents!=-1 || tr.end[2]-base[2]>53)continue;
        const float z=tr.end[2];
        foot[0]=tr.end[0];foot[1]=tr.end[1];foot[2]=z+me.mins[2]+2;
        if(!Q1_Trace(foot,foot,zero,zero,-1,2,&tr) || tr.contents!=-1)continue;
        x=d[0];y=d[1];best=reach;
        point[0]=base[0]+18*x;point[1]=base[1]+18*y;point[2]=z;
    }
    if(best>240)return 0;
    Q1_NavRelease(seat);
    *goal={};goal->id=goal->source=-1;goal->status=1;goal->link=Q1_SWIM;
    std::memcpy(goal->point,point,sizeof point);
    goal->distance=std::sqrt(d2(me.origin,point));
    *out={};
    out->up=player.water>=2?(best<60?200.f:28.f):0.f;
    out->jump=best<30 && player.water<3 && point[2]-me.origin[2]>16;
    return aimMove(x,y,320,false,*out);
}

// A downward Force jump joins two dry, flat runways above a damaging
// channel. Confirm the whole route on live collision. No ordinary jump,
// shallow-water, drop or lift link is allowed to use this controller.
static bool dryLane(int seat,const q1_entity_t &self,const float *p) {
    const float zero[3]={};
    float a[3]={p[0],p[1],p[2]+5},b[3]={p[0],p[1],p[2]-5};
    q1_trace_t tr{};
    if(!Q1_Trace(a,b,self.mins,self.maxs,seat+1,1,&tr) || tr.hit!=0 ||
       tr.fraction==1 || tr.allsolid || tr.startsolid || tr.normal[2]<.85f)return false;
    float foot[3]={tr.end[0],tr.end[1],tr.end[2]+self.mins[2]+2};
    return Q1_Trace(foot,foot,zero,zero,-1,2,&tr) && tr.contents==-1;
}
// Wait on the solid bank while a triggered bridge withdraws. Follow
// the returning edge once a full lane overlaps both banks. Re-evaluate
// the actual support every think, including after a party reload.
static bool followSpan(int seat,const q1_entity_t &self,const float *dest,bool aiming,
                       q1_usercmd_t &cmd,q1_goal_t &goal) {
    if(map.spans.empty() || !(self.flags&512))return false;
    q1_state_t now{};
    if(!Q1_State(&now))return false;
    for(const auto &span:map.spans) {
        int x=span.axis,y=1-x;
        q1_entity_t car{},plate{};
        if(!original(span.deck,car) || !original(span.plate,plate) || car.solid!=4 ||
           plate.solid!=1 || std::abs(car.velocity[x])>.1f || std::abs(car.velocity[2])>.1f ||
           std::abs(car.origin[x])>.1f || std::abs(car.origin[2])>.1f)continue;
        float top=car.maxs[2]-self.mins[2],lo=car.mins[x],hi=car.maxs[x];
        float full=hi-lo,mid=(car.mins[y]+car.maxs[y])*.5f;
        float sign=dest[x]>self.origin[x]?1.f:-1.f;
        float start=sign>0?lo:hi,along=sign*(self.origin[x]-start);
        float lead=sign*(dest[x]-start);
        if(along< -118 || along>full+18 || lead<16 || lead>full+360 ||
           std::abs(self.origin[2]-top)>5 || std::abs(dest[2]-top)>80 ||
           self.origin[y]<car.mins[y]-20 || self.origin[y]>car.maxs[y]+20 ||
           dest[y]<car.mins[y]-64 || dest[y]>car.maxs[y]+64)continue;
        float remaining=plate.nextthink-now.time;
        float offset=car.origin[y];
        float side=(car.maxs[y]-car.mins[y])*.5f;
        float lane=mid+std::clamp(offset,-side+36,side-36);
        bool returning=offset*car.velocity[y]<0;
        bool away=std::abs(offset)>2 && !returning;
        bool crossing=along>164;
        float a[3]={0,0,top+.5f},b[3]={0,0,top+.5f};
        // Stagger the queue along the bank so followers don't converge
        // on one coordinate when the deck returns.
        a[x]=start-sign*(34+40*(seat%2));b[x]=start+sign*(full+34);
        a[y]=b[y]=lane;
        if(!dryLane(seat,self,a) || !dryLane(seat,self,b) || !segment(seat,a,b))continue;
        bool ready=remaining>0 && !away && std::abs(lane-mid-offset)<side-18;
        if(ready && !crossing) {
            for(int i=1;i<=16;++i) {
                float foot[3]={a[0],a[1],a[2]};
                foot[x]=start+sign*full*(i-.5f)/16;
                if(!safeLanding(seat,self,foot,8,false)) {ready=false;break;}
            }
        }
        bool go=crossing || (ready && remaining>(full-along)/245.f-1.24f);
        if(go) {
            if(away)lane=mid+std::clamp(offset,-side+22,side-22);
            a[x]=start+sign*std::min(full+34,along+150);
            a[y]=lane;
        } else if(lead>full && remaining<=0 && !offset && !car.velocity[y]) {
            // Tap a nearby plate from the entry side to start another
            // cycle if the party reached this bank too late.
            float edge=sign>0?plate.mins[x]:plate.maxs[x];
            if(std::abs(edge-start)<155)a[x]=edge-sign*4;
        }
        float v[3]={a[0]-self.origin[0],a[1]-self.origin[1],0};
        float dist=std::hypot(v[0],v[1]);
        if(dist>1 && !segment(seat,self.origin,a))continue;
        goal={};goal.id=-1;goal.source=span.deck;goal.link=Q1_DOOR|Q1_PLATFORM;
        goal.distance=dist;goal.status=dist>6?1:4;
        std::memcpy(goal.point,a,12);
        cmd.forward=cmd.side=cmd.up=0;cmd.jump=0;
        if(!go)for(int i=0;i<2;++i)v[i]-=self.velocity[i]*.08f;
        float speed=go?320.f:std::min(300.f,std::hypot(v[0],v[1])*7.f);
        if(std::hypot(v[0],v[1])>1)aimMove(v[0],v[1],speed,aiming,cmd);
        return true;
    }
    return false;
}
static bool leapLane(int seat,const q1_entity_t &self,const float *end,float distance,bool span=false,bool shortHop=false) {
    float fall=self.origin[2]-end[2];
    if(distance<(shortHop?96:210) || distance>435 || (span?std::abs(fall)>18:fall<24 || fall>110))return false;
    float last[3]={self.origin[0],self.origin[1],self.origin[2]};
    for(int k=1;k<=24;k++) {
        float t=k/24.f;
        float air=shortHop?t:std::max(0.f,(t*distance-52.f)/(distance-52.f));
        float p[3]={self.origin[0]+(end[0]-self.origin[0])*t,
                    self.origin[1]+(end[1]-self.origin[1])*t,
                    self.origin[2]+.5f+air*(504.f*(1.f-air)-fall)};
        if(!segment(seat,last,p))return false;
        if(!shortHop && t*distance<=52 && !dryLane(seat,self,p))return false;
        if((1.f-t)*distance<=(shortHop?6:32)) {
            float land[3]={p[0],p[1],end[2]};
            if(!dryLane(seat,self,land))return false;
        }
        std::memcpy(last,p,sizeof p);
    }
    return true;
}
// A switch can permanently lower the span behind a party. A respawned
// Jedi may follow across that gap, but only on the already selected
// crossing, toward a leader beyond it. Keep the waiting behaviour on
// moving bridges, unpowered routes and when either bank is unsafe.
static bool joinAcrossSpan(int seat,const q1_entity_t &self,const float *leader,int abilities,
                           q1_usercmd_t &out,q1_goal_t &goal) {
    auto &p=map.plans[seat];
    const int ready=Q1_FORCEJUMP|Q1_JUMP_READY;
    if(goal.link!=(Q1_DOOR|Q1_PLATFORM) || goal.status!=4 || (abilities&ready)!=ready ||
       goal.id<0 || p.special<0 || p.phase || p.time-p.entered<.95f || p.time<p.checkSpan)return false;
    q1_entity_t deck{};
    const float zero[3]={};
    const float *end=map.nodes[goal.id].origin;
    if(!original(goal.source,deck) || !deck.solid || d2(deck.velocity,zero)>1 ||
       deck.maxs[2]-deck.mins[2]<40 || deck.origin[2]+deck.maxs[2]+24>end[2]-64 ||
       !deck.classname || std::strcmp(deck.classname,"door") ||
       std::abs(self.origin[2]-end[2])>18)return false;
    const float length=std::sqrt(d2(self.origin,end,0));
    if(length<220 || length>425)return false;
    const float x=(end[0]-self.origin[0])/length,y=(end[1]-self.origin[1])/length;
    const float along=(leader[0]-end[0])*x+(leader[1]-end[1])*y;
    if(along<-8)return false;
    for(const auto &q:map.plans)if(&q!=&p && q.leap>=0 && q.span==goal.source &&
        p.time-q.beganLeap<2.75f)return false;
    if(!dryLane(seat,self,self.origin))return false;
    // Reach running speed before the lip. Back up on solid floor only.
    float runway[3]={self.origin[0]+x*61,self.origin[1]+y*61,self.origin[2]};
    if(!dryLane(seat,self,runway)) {
        float back[3]={self.origin[0],self.origin[1],self.origin[2]};
        q1_trace_t tr{};
        for(int i=1;i<=5;i++) {
            back[0]-=x*6;back[1]-=y*6;
            if(!dryLane(seat,self,back))return false;
        }
        if(!Q1_Trace(self.origin,back,self.mins,self.maxs,seat+1,0,&tr) ||
           tr.allsolid || tr.startsolid || tr.fraction<1)return false;
        std::memcpy(goal.point,back,12);goal.distance=30;
        out={};aimMove(-x,-y,115,false,out);
        return true;
    }
    if(!leapLane(seat,self,end,length,true)) {
        p.checkSpan=p.time+.35f;
        return false;
    }
    p.span=goal.source;p.leap=goal.id;p.runway=length;p.beganLeap=p.time;
    p.launched=false;p.special=-1;p.expires=0;
    return false;
}
static bool guideLeap(int seat,const q1_entity_t &me,int abilities,q1_usercmd_t &out,q1_goal_t &goal) {
    auto &plan=map.plans[seat];
    q1_state_t now{};
    if(plan.leap<0 || !Q1_State(&now))return false;
    const auto &land=map.nodes[plan.leap];
    const float dx=land.origin[0]-me.origin[0],dy=land.origin[1]-me.origin[1];
    float distance=std::hypot(dx,dy);
    bool grounded=(me.flags&512)!=0;
    float age=now.time-plan.beganLeap;
    if(age<0 || age>2.75f || me.origin[2]<land.origin[2]-16 ||
       (grounded && plan.launched && age>.42f) || (!(abilities&Q1_FORCEJUMP) && !plan.launched)) {
        plan.leap=-1;plan.expires=0;plan.span=-1;
        return false;
    }
    out={};goal={};goal.id=plan.leap;goal.source=plan.span;
    goal.status=1;goal.link=Q1_JUMP|Q1_FORCEJUMP;
    std::memcpy(goal.point,land.origin,12);goal.distance=distance;
    float check=std::min(distance,38.f);
    float ahead[3]={me.origin[0]+dx*check/std::max(1.f,distance),
                    me.origin[1]+dy*check/std::max(1.f,distance),me.origin[2]};
    if(!plan.launched && (plan.runway-distance>=70.f || !dryLane(seat,me,ahead) || age>.47f)) {
        float speed=(me.velocity[0]*dx+me.velocity[1]*dy)/std::max(1.f,distance);
        if(!grounded || !(abilities&Q1_JUMP_READY) || speed<138) {
            plan.leap=-1;plan.expires=0;plan.span=-1;
            goal.status=-4;
            return true;
        }
        plan.launched=true;
    }
    // At level banks cut thrust earlier. A full climb can overshoot
    // a central island and require a second, possibly lowered, span.
    // At speed a short descending hop only needs the initial jump impulse.
    const bool fastHop=plan.runway<=160 && std::hypot(me.velocity[0],me.velocity[1])>165.f;
    out.jump=plan.launched && age<(fastHop?.10f:plan.span>=0?.62f:.87f) && distance>86;
    // At a recessed landing the hull must descend below the lintel
    // before entering. Brake horizontally while the arc is too high.
    if(plan.launched && plan.runway<=160 && distance>8) {
        float above[3]={land.origin[0],land.origin[1],land.origin[2]+112};
        q1_trace_t roof{};
        if(Q1_Trace(land.origin,above,me.mins,me.maxs,seat+1,2,&roof) &&
           !roof.startsolid && !roof.allsolid && roof.fraction<1 && roof.normal[2]<-.7f) {
            out.jump=grounded && age<.10f;
            const float vz=me.velocity[2],height=me.origin[2]-roof.end[2]+6;
            const float disc=vz*vz+1600.f*height;
            if(!grounded && disc>0) {
                const float until=(vz+std::sqrt(disc))/800.f;
                const float speed=(me.velocity[0]*dx+me.velocity[1]*dy)/distance;
                if(until>0 && speed*until>distance-20) {
                    aimMove(-dx,-dy,320.f,false,out);
                    return true;
                }
            }
        }
    }
    aimMove(dx-me.velocity[0]*.08f,dy-me.velocity[1]*.08f,
            std::clamp(distance*7,48.f,320.f),false,out);
    return true;
}

// A route can be exactly tangent to a passage corner. Approaching a few
// hundredths of a unit wide makes the next move hit the end face head-on.
// Swim parallel to that face first. Require clearance to the original node
// and stay in ordinary water. Never steer through a closed mover.
static bool swimCorner(int seat,const q1_entity_t &self,float *point) {
    q1_trace_t tr{};
    if(!Q1_Trace(self.origin,point,self.mins,self.maxs,seat+1,1,&tr) ||
       tr.hit!=0 || tr.fraction>.55f || tr.startsolid || tr.allsolid ||
       std::abs(tr.normal[2])>.15f)return false;
    const float zero[3]={};
    for(float width:{8.f,16.f,24.f})for(float sign:{-1.f,1.f}) {
        float delta=width*sign;
        float q[3]={self.origin[0]+delta*tr.normal[1],self.origin[1]-delta*tr.normal[0],self.origin[2]};
        if(!segment(seat,self.origin,q) || !segment(seat,q,point))continue;
        q1_trace_t water{};
        if(!Q1_Trace(q,q,zero,zero,-1,2,&water) || water.contents!=-3)continue;
        std::memcpy(point,q,12);
        return true;
    }
    return false;
}

// Step off toward the near part of an occupied lower car. A running
// jump can reach the far switch, reverse the car and expose both riders.
static bool lowerDeck(int seat,const q1_entity_t &me,const float *dest,int aiming,
                      q1_usercmd_t &cmd,q1_goal_t &goal) {
    float drop=me.origin[2]-dest[2];
    if(!(me.flags&512) || drop<236 || drop>272.25f ||
       d2(me.origin,dest,0)>116*116)return false;
    for(int i=0;i<Q1_SEATS;i++) {
        q1_entity_t h{},car{};
        if(i==seat || !Q1_Entity(i+1,&h) || d2(h.origin,dest)>12*12 ||
           Q1_NavLiftHelp(seat,i)!=2)continue;
        float top[3]={h.origin[0],h.origin[1],me.origin[2]};
        float bottom[3]={top[0],top[1],h.origin[2]-4};
        q1_trace_t tr{};
        if(!segment(seat,me.origin,top) ||
           !Q1_Trace(top,bottom,me.mins,me.maxs,seat+1,0,&tr) ||
           tr.startsolid || tr.allsolid || tr.hit<=0 || tr.normal[2]<.9f ||
           std::abs(tr.end[2]-h.origin[2])>2 || tr.contents<=-3 ||
           !Q1_Entity(tr.hit,&car) || car.solid!=4 ||
           car.velocity[0] || car.velocity[1] || car.velocity[2] ||
           !anchor(i,h,h.origin,car.id))continue;
        goal.status=1;goal.link=Q1_PLATFORM;goal.source=car.source;
        std::memcpy(goal.point,h.origin,12);
        goal.distance=std::sqrt(d2(me.origin,h.origin));
        cmd.jump=0;cmd.up=0;
        return aimMove(dest[0]-me.origin[0],dest[1]-me.origin[1],120,aiming,cmd);
    }
    return false;
}

// A staircase may wind all the way around a ledge already in reach of
// levitation. Only shorten a walking route with no outstanding mover.
static bool climbLedge(int seat,const q1_entity_t &self,const float *dest,int abilities,
                       bool begin,q1_usercmd_t &cmd,q1_goal_t &goal) {
    auto &p=map.plans[seat];
    q1_state_t now{};
    if(!(abilities&Q1_FORCEJUMP) || !Q1_State(&now))return false;
    if(begin) {
        float rise=dest[2]-self.origin[2];
        if(!(abilities&Q1_JUMP_READY) || now.time<p.climbRetry || !(self.flags&512) ||
           rise<112 || rise>244 || d2(self.origin,dest,0)>160*160 ||
           p.special>=0 || p.path.empty() || !dryLane(seat,self,self.origin))return false;
        for(int i:p.path) {
            const auto &leg=map.links[i];
            if(!(leg.flags&~(Q1_STEP|Q1_JUMP)))continue;
            // Some open doors sink completely beneath the staircase.
            q1_entity_t door{};
            if(leg.flags!=Q1_DOOR || !original(leg.source,door) ||
               !door.classname || std::strcmp(door.classname,"door") ||
               std::abs(door.velocity[2])+std::abs(door.velocity[0])+std::abs(door.velocity[1])>1 ||
               door.origin[2]>=-1 ||
               door.origin[2]+door.maxs[2]>map.nodes[leg.to].origin[2]+self.mins[2]+3)return false;
        }
        float high[3]={self.origin[0],self.origin[1],dest[2]+10};
        float end[3]={dest[0],dest[1],high[2]};
        if(!dryLane(seat,self,dest) || !segment(seat,self.origin,high) ||
           !segment(seat,high,end))return false;
        if(std::hypot(self.velocity[0],self.velocity[1])>32) {
            cmd={};goal.link=Q1_FORCEJUMP|Q1_JUMP;
            return true;
        }
        std::memcpy(p.climbPoint,dest,sizeof p.climbPoint);
        p.climbUntil=now.time+1.9f;p.climbRetry=now.time+4;
    } else if(p.climbUntil<=now.time || p.climbUntil-now.time>1.91f) {
        p.climbUntil=0;
        return false;
    }
    const float *point=p.climbPoint;
    float dx=point[0]-self.origin[0],dy=point[1]-self.origin[1],dz=point[2]-self.origin[2];
    if(d2(point,dest)>96*96 || ((self.flags&512) && p.climbUntil-now.time<1.6f)) {
        p.climbUntil=p.expires=0;
        return false;
    }
    cmd={};goal={};goal.id=goal.source=-1;goal.status=1;goal.link=Q1_FORCEJUMP|Q1_JUMP;
    std::memcpy(goal.point,point,12);goal.distance=std::hypot(dx,dy);
    cmd.jump=dz>6 && self.velocity[2]>=0;
    if(dz>76)return true;
    aimMove(dx-self.velocity[0]*.08f,dy-self.velocity[1]*.08f,
            std::min(320.f,goal.distance*6),false,cmd);
    return true;
}
extern "C" int Q1_NavMove(int seat,const float *dest,int abilities,int previous,int aiming,
                           q1_usercmd_t *out,q1_goal_t *goal) {
    if(!dest || !out || !goal || unsigned(seat)>=Q1_SEATS)return 0;
    *goal={};goal->id=-1;goal->source=-1;goal->status=-1;
    q1_entity_t self{};q1_player_t player{};
    if(!Q1_Entity(seat+1,&self) || !Q1_Player(seat,&player) || player.dead)return 0;
    for(int d=0;d<3;d++) if(!std::isfinite(dest[d]))return 0;
    if(guideLeap(seat,self,abilities,*out,*goal))return 1;
    if(!player.water && map.plans[seat].climbUntil>0 &&
       climbLedge(seat,self,dest,abilities,false,*out,*goal))return 1;
    if((abilities&(Q1_FOLLOW_DROP|Q1_FOLLOW_CAR)) && !player.water &&
       lowerDeck(seat,self,dest,aiming,*out,*goal))return 1;
    abilities&=~Q1_FOLLOW_CAR;
    if((abilities&Q1_FOLLOW_DROP) && !player.water && followSpan(seat,self,dest,aiming,*out,*goal)) {
        Q1_NavRelease(seat);
        return 1;
    }
    if((abilities&Q1_FOLLOW_DROP) && !player.water &&
       waitBesideLift(seat,self,dest,goal->point)) {
        float dx=goal->point[0]-self.origin[0],dy=goal->point[1]-self.origin[1];
        goal->distance=std::hypot(dx,dy);
        goal->link=Q1_PLATFORM;
        goal->status=goal->distance>12?1:4;
        out->forward=out->side=out->up=0;out->jump=0;
        if(goal->status==1)aimMove(dx,dy,std::min(260.f,goal->distance*6.f),aiming,*out);
        return 1;
    }
    const bool routed=Q1_NavRoute(seat,dest,abilities,previous,goal)!=0;
    if(routed && !player.water && goal->status==1 && !(goal->link&~Q1_STEP) &&
       climbLedge(seat,self,dest,abilities,true,*out,*goal))return 1;
    // A direct approach is valid only on a visible walkable surface.
    if(!routed) {
        if((self.flags&512) && !player.water && map.cell) {
            float vx=self.velocity[0],vy=self.velocity[1];
            float rate=std::hypot(vx,vy);
            if(rate>76) {
                // Input is held between bot thinks. Coasting to a stop can
                // take us past a lip even when the next command is zero.
                float lead=std::min(rate*.22f,64.f)/rate;
                float ahead[3]={self.origin[0]+lead*vx,self.origin[1]+lead*vy,self.origin[2]};
                if(segment(seat,self.origin,ahead) && !safeLanding(seat,self,ahead,30,false)) {
                    out->jump=0;out->up=0;goal->status=-4;
                    return aimMove(-vx,-vy,std::min(rate,200.f),aiming,*out);
                }
            }
            // Some trapdoors settle into stairs well above the baked
            // landing. Walk one checked tread toward the goal, then
            // let the graph take over as soon as the floor is in range.
            if(goal->status==-2 && dest[2]<self.origin[2]-18 && rate<76) {
                float dx=dest[0]-self.origin[0],dy=dest[1]-self.origin[1];
                float run=std::hypot(dx,dy);
                if(run>=36) {
                    float step[3]={self.origin[0]+32*dx/run,self.origin[1]+32*dy/run,self.origin[2]};
                    q1_entity_t tread[2]{};
                    bool safe=segment(seat,self.origin,step);
                    for(int i=0;i<2 && safe;i++) {
                        const float *p=i?step:self.origin;
                        float below[3]={p[0],p[1],p[2]-20};
                        q1_trace_t tr{};
                        safe=Q1_Trace(p,below,self.mins,self.maxs,seat+1,0,&tr) &&
                             !tr.startsolid && !tr.allsolid && tr.hit>0 && tr.normal[2]>.9f &&
                             tr.contents==-1 && Q1_Entity(tr.hit,&tread[i]) &&
                             tread[i].solid==4 && tread[i].classname &&
                             !std::strcmp(tread[i].classname,"door") &&
                             std::abs(tread[i].velocity[2])<1 &&
                             (i ? p[2]-tr.end[2]>=3 && p[2]-tr.end[2]<=18.5f : tr.fraction<.1f);
                    }
                    if(safe && tread[0].id!=tread[1].id && safeLanding(seat,self,step,19,false)) {
                        goal->status=1;goal->link=Q1_STEP;goal->source=tread[1].source;
                        goal->distance=32;std::memcpy(goal->point,step,12);
                        return aimMove(dx,dy,135,aiming,*out);
                    }
                }
            }
            if(dest[2]>self.origin[2]+64)return 0;
        }
        if(!segment(seat,self.origin,dest))return 0;
        std::memcpy(goal->point,dest,12);
        goal->distance=std::sqrt(d2(self.origin,dest));
    }
    int link=goal->link;
    const bool swimming=player.water>=2;
    const bool walking=(self.flags&512)!=0;
    if(walking && !player.water && goal->status==4) {
        if(joinAcrossSpan(seat,self,dest,abilities,*out,*goal))return 1;
        if(guideLeap(seat,self,abilities,*out,*goal))return 1;
    }
    bool boarding=false;
    float x=goal->point[0]-self.origin[0],y=goal->point[1]-self.origin[1];
    float distance=std::hypot(x,y);
    float speed=320;
    if(link==movingSill && map.plans[seat].special>=0) {
        out->forward=out->side=out->up=0;out->jump=out->attack=0;
        if(out->impulse==101)out->impulse=0;
        if(goal->status==4)return 1;
        if(goal->status==2) {
            x-=self.velocity[0]*.065f;y-=self.velocity[1]*.065f;
            speed=std::min(161.f,std::hypot(x,y)*7.f);
        }
        if(std::hypot(x,y)>1)aimMove(x,y,speed,aiming,*out);
        return 1;
    }
    if(link==poolTrain && map.plans[seat].special>=0) {
        const auto &ride=map.plans[seat];
        out->forward=out->side=out->up=0;out->jump=out->attack=0;
        if(out->impulse==101)out->impulse=0;
        out->angles[0]=0;
        if(swimming && ride.phase<2)
            out->up=std::clamp((goal->point[2]-self.origin[2])*6.f-self.velocity[2]*.74f+10.f,-100.f,210.f);
        float lead=swimming?.17f:.09f;
        x-=self.velocity[0]*lead;y-=self.velocity[1]*lead;
        distance=std::hypot(x,y);
        if(distance>3)aimMove(x,y,std::clamp(distance*7.f,28.f,ride.phase==3?280.f:180.f),0,*out);
        return 1;
    }
    if(link==Q1_PLATFORM && map.plans[seat].special>=0 &&
       map.links[map.plans[seat].special].flags==trainCircuit) {
        const auto &ride=map.plans[seat];
        out->forward=out->side=out->up=0;out->jump=0;
        // A throw or a cast can commit native JA movement to the view
        // direction during the short step between the platform and land.
        // Face the landing first. Attack from a stable ride, not the rim.
        if(ride.phase!=2 || distance>22) {
            aiming=0;
            out->attack=0;
            if(out->impulse==101)out->impulse=0;
        }
        if(goal->status==4 || swimming)return 1;
        // The pusher already carries the rider through the bends. Damp
        // only the rider's own momentum, then walk off at the dwell.
        x-=self.velocity[0]*.105f;
        y-=self.velocity[1]*.105f;
        distance=std::hypot(x,y);
        if(distance>5)aimMove(x,y,std::clamp(distance*7.f,38.f,ride.phase==2?140.f:250.f),aiming,*out);
        return 1;
    }
    if(link==(Q1_PUSH|Q1_JUMP) && map.plans[seat].special>=0 &&
       (map.links[map.plans[seat].special].flags&windShaft)) {
        const auto &ride=map.plans[seat];
        // Walk onto the launch spot first. The ordinary jump just
        // reaches the brush. The installed touch code controls the
        // rest of the velocity, including any horizontal outlet.
        out->jump=0;out->up=out->side=out->forward=0;
        if(goal->status==4 || swimming)return 1;
        float rate=std::hypot(self.velocity[0],self.velocity[1]);
        if(walking && ride.phase==1 && distance<=19 && rate<100)
            out->jump=std::fmod(std::max(0.f,ride.time-ride.entered),.55f)<.32f;
        float brake=ride.phase==3?.045f:.12f;
        x-=self.velocity[0]*brake;
        y-=self.velocity[1]*brake;
        distance=std::hypot(x,y);
        if(distance>2)aimMove(x,y,std::clamp(distance*7.f,38.f,320.f),aiming,*out);
        return 1;
    }
    if(link==(Q1_FORCEJUMP|Q1_JUMP) && goal->source<0) {
        *out={};
        if(!walking || player.water || !(abilities&Q1_JUMP_READY)) {
            goal->status=4;
            return 1;
        }
        auto &plan=map.plans[seat];
        if(!leapLane(seat,self,goal->point,distance)) {
            plan.avoid=goal->id;plan.until=plan.time+3;plan.expires=0;
            goal->status=-4;
            return 1;
        }
        plan.leap=goal->id;plan.beganLeap=plan.time;
        plan.runway=distance;plan.launched=false;
        return guideLeap(seat,self,abilities,*out,*goal);
    }
    if(link&Q1_FOLLOW_DROP) {
        x-=self.velocity[0]*.1f;
        y-=self.velocity[1]*.1f;
        distance=std::hypot(x,y);
        speed=std::clamp(distance*7.f,50.f,210.f);
    }
    if(swimming && (link&Q1_SWIM) && (link&Q1_DOOR) && goal->source>=0 && distance<=65) {
        // The sampled floor under a parked lift can be slightly below the
        // live deck. Swimming has no automatic step up. Aim just above the
        // lip only if the whole hull fits both under the roof and over it.
        q1_entity_t car{};
        if(original(goal->source,car) && car.solid==4 && car.classname &&
           !std::strcmp(car.classname,"plat") && std::abs(car.velocity[2])<1) {
            float deck=car.origin[2]+car.maxs[2]-self.mins[2];
            float delta=deck-goal->point[2];
            if(delta>0 && delta<=18 && std::abs(deck-self.origin[2])<=20) {
                float high[3]={self.origin[0],self.origin[1],deck+4};
                float entry[3]={goal->point[0],goal->point[1],deck+4};
                float low[3]={entry[0],entry[1],deck-3};
                q1_trace_t tr{};
                if(segment(seat,self.origin,high) && segment(seat,high,entry) &&
                   Q1_Trace(entry,low,self.mins,self.maxs,seat+1,1,&tr) &&
                   tr.hit==car.id && !tr.allsolid && !tr.startsolid && tr.fraction<1 &&
                   tr.normal[2]>.7f && tr.contents!=-4 && tr.contents!=-5) {
                    goal->point[2]=entry[2];
                    boarding=true;
                }
            }
        }
    }
    if(goal->status==3 || goal->status==4) {
        out->forward=out->side=out->up=0;
        // Hold the queue position. A swimmer can still rise to clear the
        // verified deck while a teammate has the next node reserved.
        if(swimming && goal->status==3) {
            if(boarding)
                out->up=std::clamp((goal->point[2]-self.origin[2]) * 9.f-self.velocity[2]*.72f,10.f,160.f);
            else if(goal->id<0)
                out->up=std::clamp(12.f-self.velocity[2]*.5f,10.f,65.f);
        }
        out->jump=0;
        return 1;
    }
    if(swimming || ((link&Q1_SWIM) && link!=floodedHatch)) {
        // Swim diagonally up as soon as the lip is clear. A surface node
        // is the first place with air at eye height. Slowing to a halt on
        // the submerged sample immediately below it costs a full breath.
        auto &course=map.plans[seat];
        const bool emergency=player.water==3 && !aiming && routed && course.airUntil>course.time &&
                             course.end>=0 && d2(dest,map.nodes[course.end].origin)<.01f;
        if(emergency && dest[2]>self.origin[2]+2 && clearSwim(seat,self.origin,dest)) {
            std::memcpy(goal->point,dest,12);
            goal->distance=std::sqrt(d2(self.origin,dest));
            const float dx=dest[0]-self.origin[0],dy=dest[1]-self.origin[1];
            const float scale=320.f/goal->distance;
            out->jump=0;
            out->angles[0]=0;
            out->up=(dest[2]-self.origin[2])*scale;
            if(!aimMove(dx,dy,std::hypot(dx,dy)*scale,false,*out))out->forward=out->side=0;
            return 1;
        }
        // Do not brake on the last floor sample before an ascent. Only
        // carry speed when the full coast is clear, including the space
        // past the sample. Keep precise steering at walls and bends.
        if(emergency && course.path.size()>1 &&
           (link&Q1_SWIM) && !(link&~(Q1_SWIM|Q1_DIVE|Q1_STEP|Q1_DOOR)) &&
           distance>=12 && distance<60 && std::abs(goal->point[2]-self.origin[2])<16) {
            const float dx=x/distance,dy=y/distance;
            const float along=dx*self.velocity[0]+dy*self.velocity[1];
            const float across=dx*self.velocity[1]-dy*self.velocity[0];
            if(along>64 && std::abs(across)<50) {
                const float length=std::max(40.f,distance);
                const float coast[3]={self.origin[0]+length*dx,self.origin[1]+length*dy,goal->point[2]};
                const auto &next=map.links[course.path[course.path.size()-2]];
                const float *turn=map.nodes[next.to].origin;
                float nx=turn[0]-goal->point[0],ny=turn[1]-goal->point[1];
                // Braking starts before the turn. Even clear water
                // beyond it can leave us behind the corner of the wall.
                bool straight=dx*nx+dy*ny>=.6f*std::hypot(nx,ny);
                const float zero[3]={};
                q1_trace_t tr{};
                if(straight && clearSwim(seat,self.origin,coast) && Q1_Trace(coast,coast,zero,zero,-1,2,&tr) &&
                   tr.contents==-3) {
                    out->jump=0;
                    out->up=std::clamp((goal->point[2]-self.origin[2])*9.f-self.velocity[2]*.72f,-150.f,150.f);
                    return aimMove(x,y,std::sqrt(320.f*320.f-out->up*out->up),false,*out);
                }
            }
        }
        if(player.water==3 && (link&Q1_SWIM) && !(link&Q1_HAZARD) &&
           distance>4 && distance<=(emergency?120:54) && std::abs(goal->point[2]-self.origin[2])<36 &&
           swimCorner(seat,self,goal->point)) {
            x=goal->point[0]-self.origin[0];
            y=goal->point[1]-self.origin[1];
            goal->distance=distance=std::hypot(x,y);
        }
        // A body can fill a whole narrow channel at the planned depth.
        // Keep swimming towards the bend while passing underneath or
        // above it. Check both legs against live bodies and the water.
        if(!emergency && player.water==3 && (link&Q1_DIVE) && !(link&~(Q1_SWIM|Q1_DIVE|Q1_STEP)) &&
           distance>12 && distance<=121 && std::abs(goal->point[2]-self.origin[2])<84) {
            q1_trace_t tr{};q1_entity_t body{};
            auto clear=[&](const float *from,const float *to) {
                return clearSwim(seat,from,to) &&
                    Q1_Trace(from,to,self.mins,self.maxs,seat+1,0,&tr) &&
                    !tr.startsolid && !tr.allsolid && tr.fraction==1 && tr.contents==-3;
            };
            const float *via=nullptr;
            if(course.swimUntil>course.time) {
                if(d2(self.origin,course.swimBeyond)<=15*15)course.swimUntil=0;
                else if(clear(self.origin,course.swimBeyond)) {
                    via=course.swimBeyond;
                    std::memcpy(course.swimCorner,via,12);
                }
                else if(d2(self.origin,course.swimCorner)>8*8 &&
                        clear(self.origin,course.swimCorner) && clear(course.swimCorner,course.swimBeyond))
                    via=course.swimCorner;
                else course.swimUntil=0;
            }
            if(!via && Q1_Trace(self.origin,goal->point,self.mins,self.maxs,seat+1,0,&tr) &&
               tr.hit>0 && tr.fraction<.4f && Q1_Entity(tr.hit,&body) && body.health>0 &&
               body.solid>=2 && body.solid<=3 && body.ref) {
                bool vertical=false;
                for(float depth:{body.origin[2]+body.mins[2]-self.maxs[2]-8,
                                 body.origin[2]+body.maxs[2]-self.mins[2]+8}) {
                    if(std::abs(depth-self.origin[2])>96)continue;
                    float a[3]={self.origin[0],self.origin[1],depth};
                    float b[3]={goal->point[0],goal->point[1],depth};
                    if(!clear(self.origin,a) || !clear(a,b))continue;
                    vertical=true;
                    goal->point[2]=depth;
                    goal->distance=std::sqrt(d2(self.origin,goal->point));
                    break;
                }
                // In shallow tunnels neither depth is available. Swim
                // sideways only if there is a clear lane past the body.
                if(!vertical && std::hypot(self.velocity[0],self.velocity[1])<35) {
                    int f=std::abs(x)>std::abs(y)?0:1,s=1-f;
                    float sign=goal->point[f]>self.origin[f]?1.f:-1.f;
                    for(float shift:{40.f,-40.f,64.f,-64.f,88.f,-88.f}) {
                        float a[3]={self.origin[0],self.origin[1],self.origin[2]};
                        a[s]+=shift;
                        float b[3]={a[0],a[1],a[2]};
                        b[f]+=sign*60;
                        if(!clear(self.origin,a) || !clear(a,b))continue;
                        std::memcpy(course.swimCorner,a,sizeof a);
                        std::memcpy(course.swimBeyond,b,sizeof b);
                        course.swimUntil=course.time+.95f;
                        via=course.swimCorner;
                        break;
                    }
                }
            }
            if(via) {
                std::memcpy(goal->point,via,12);
                x=via[0]-self.origin[0];y=via[1]-self.origin[1];
                goal->distance=distance=std::hypot(x,y);
            }
        } else course.swimUntil=0;
        float rise=goal->point[2]-self.origin[2];
        bool leaving=player.water>0 && player.water<3 && rise>=15 && rise<=52 &&
                     distance<15 && (link&Q1_SWIM) && shore(seat,self,goal->point,x,y);
        if(leaving) {
            distance=std::hypot(x,y);
        } else if(swimming) {
            // Brake in three dimensions. Keep lateral input small when diving
            // down a shaft instead of swimming into the far wall at full speed.
            rise-=std::clamp(self.velocity[2]*.08f,-12.f,12.f);
            x-=self.velocity[0]*.08f;
            y-=self.velocity[1]*.08f;
            distance=std::hypot(x,y);
        }
        out->up=std::clamp(rise*9.f,-200.f,200.f);
        out->jump=leaving || (rise>32 && player.water<3) ||
            (rise>18 && player.water==1 && walking && (link&Q1_SWIM));
        if(distance<3) {out->forward=out->side=0;return 1;}
    }
    if(link&Q1_JUMP)out->jump=walking;
    // At a bend the last walking step can leave us almost stationary.
    // Use the remaining dry lip to build forward speed before takeoff.
    if(walking && !player.water && link==(Q1_JUMP|Q1_DROP) && goal->source<0 &&
       distance>96 && distance<192 && self.origin[2]-goal->point[2]>18 &&
       x*self.velocity[0]+y*self.velocity[1]<distance*181.f) {
        // A short platform may never provide a full running start. A Force-ready
        // follower can take the descending link with less horizontal speed.
        const bool shortHop=(abilities&Q1_JUMP_READY) && (abilities&Q1_FORCEJUMP) && distance<=160;
        if(shortHop && goal->id>=0 && x*self.velocity[0]+y*self.velocity[1]>=distance*92.f &&
           leapLane(seat,self,goal->point,distance,false,true)) {
            auto &plan=map.plans[seat];
            plan.leap=goal->id;plan.beganLeap=plan.time;plan.span=-1;
            plan.runway=distance;plan.launched=true;
            return guideLeap(seat,self,abilities,*out,*goal);
        }
        float lip[3]={self.origin[0]+x*29/distance,self.origin[1]+y*29/distance,self.origin[2]};
        float back[3]={self.origin[0]-x*26/distance,self.origin[1]-y*26/distance,self.origin[2]};
        if(dryLane(seat,self,lip) && segment(seat,self.origin,lip)) {
            out->jump=0;
            return aimMove(x/distance,y/distance,320.f,aiming!=0,*out);
        }
        if(dryLane(seat,self,back) && walkSegment(seat,self,back)) {
            out->jump=0;
            return aimMove(-x/distance,-y/distance,145.f,aiming!=0,*out);
        }
        // A blocked run-up can leave the bot sliding sideways or even
        // backwards. Recover a supported stance before another attempt.
        if((abilities&Q1_FORCEJUMP) && x*self.velocity[0]+y*self.velocity[1]<distance*64.f) {
            out->jump=0;
            for(float stride:{12.f,-12.f}) {
                float step[3]={self.origin[0]+x*stride/distance,self.origin[1]+y*stride/distance,self.origin[2]};
                if(dryLane(seat,self,step) && walkSegment(seat,self,step))
                    return aimMove(x*stride,y*stride,stride>0?320.f:128.f,aiming!=0,*out);
            }
            out->forward=out->side=0;
            return 1;
        }
    }
    if((link&Q1_PLATFORM) && !(link&Q1_DOOR)) {
        // A touch lift can reverse the instant it reaches the floor.
        // Cross its sill at running speed before braking on the deck.
        q1_entity_t car{};
        bool boarding=walking && !swimming && distance>65 && goal->source>=0 &&
            original(goal->source,car) && car.classname && !std::strcmp(car.classname,"plat") &&
            std::abs(car.velocity[2])>1 && std::abs(car.origin[2]+car.maxs[2]-self.mins[2]-self.origin[2])<=22;
        speed=std::clamp(distance*5.f,55.f,boarding?320.f:270.f);
    }
    else if(goal->status==2)speed=std::clamp(distance*5.f,56.f,320.f);
    else if(distance<43 && !(link&(Q1_JUMP|Q1_DROP)))speed=std::clamp(distance*8.f,96.f,300.f);
    if(swimming)speed=std::min(speed,320.f*distance/std::hypot(distance,out->up/9.f));
    // Brake into precise boarding positions and tight turns. Keep horizontal
    // velocity on long jumps and use regular air steering for corrections.
    if(walking && !(link&(Q1_JUMP|Q1_DROP|Q1_TELEPORT))) {
        float t=std::min(.075f,.4f*distance/(1.f+std::hypot(self.velocity[0],self.velocity[1])));
        x-=t*self.velocity[0];y-=t*self.velocity[1];
    }
    float d=std::hypot(x,y);
    if(d<.05f)return 1;
    x/=d;y/=d;
    if(walking && !swimming && !(link&(Q1_SWIM|Q1_TELEPORT)) && !out->jump) {
        // Keep the short contact slide for a body at the destination.
        // A running dodge here would carry us out of arrival range.
        if(!(link&~Q1_STEP) && goal->status==1 && d2(self.origin,dest)>140*140 &&
           dodgeWide(seat,self,x,y,distance,link,*out,aiming!=0))return 1;
        if(link==Q1_STEP && distance<25 && goal->point[2]>self.origin[2]+5 &&
           goal->point[2]<=self.origin[2]+18 && std::hypot(self.velocity[0],self.velocity[1])<24 &&
           clearRiser(seat,self,goal->point,x,y))return aimMove(x,y,230.f,aiming!=0,*out);
        if(!link && goal->status!=2)ledgeMargin(seat,self,x,y);
        float check=std::min(std::max(distance,15.f),speed*.085f+8);
        if(!link && goal->status!=2) {
            // Even the first graph edge can cut over the inside of a corner.
            // A valid distant endpoint alone would miss a gap in mid-step.
            for(float step=6;step<check;step+=5) {
                float p[3]={self.origin[0]+x*step,self.origin[1]+y*step,self.origin[2]};
                if(safeLanding(seat,self,p,24,false))continue;
                if(step==6 && !player.water && distance>=23 && (abilities&Q1_FOLLOW_DROP) &&
                   clearHullEdge(seat,self,x,y)) {
                    goal->status=1;
                    return aimMove(x,y,155.f,aiming!=0,*out);
                }
                if(clearBend(seat,self,x,y)) {
                    speed=std::min(speed,200.f);
                    break;
                }
                if(goal->status!=-3)goal->status=-4;
                out->forward=out->side=0;
                return 0;
            }
        }
        float forward[3]={self.origin[0]+x*check,self.origin[1]+y*check,self.origin[2]};
        float depth=link==floodedHatch?1016.f:(link&Q1_FOLLOW_DROP)?528.f:(link&Q1_DROP)?236.f:84.f;
        if(!safeLanding(seat,self,forward,depth,false)) {
            // If a wall clips the lookahead in a corridor try a shorter step.
            forward[0]=self.origin[0]+x*10;forward[1]=self.origin[1]+y*10;
            if(!safeLanding(seat,self,forward,depth,false) &&
               ((link&(Q1_DROP|Q1_JUMP|Q1_HAZARD)) || !clearBend(seat,self,x,y))) {
                if(goal->status!=-3)goal->status=-4;
                out->forward=out->side=0;
                return 0;
            }
            speed=std::min(speed,160.f);
        }
    }
    // At a flooded exit the bot can be waist deep on a level floor.
    // A solid monster can occupy the bank even when the path traces are
    // clear. Use the same supported flanks as a walker. Leave steep rises,
    // deep diving, boarding and the last edge of a jump to their handlers.
    // Let the water slide carry us around a glancing contact. An early
    // sidestep here would reverse a moving swimmer at each short node.
    const auto &p=map.plans[seat];
    bool wading=player.water==2 && (link&Q1_SWIM) && !(link&~(Q1_SWIM|Q1_DIVE|Q1_STEP)) &&
                (p.time-p.progress>.35f || std::hypot(self.velocity[0],self.velocity[1])<24 ||
                 (p.blockRef && p.time<p.passUntil)) &&
                std::abs(goal->point[2]-self.origin[2])<10 &&
                std::abs(self.velocity[2])<55 && safeLanding(seat,self,self.origin,23,false);
    if(((!link && walking && !swimming) || wading) && distance>14 && !out->jump &&
       passActor(seat,self,x,y,distance))
        speed=std::min(245.f,speed);
    return aimMove(x,y,speed,aiming!=0,*out);
}
