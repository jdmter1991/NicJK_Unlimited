/* GPL-2.0. Steering for the shared Quake server and the input regression runner.
 * Uses the same collision as the pawns. A route is never a position change. */
namespace {
static bool safeLanding(int seat,const q1_entity_t &self,const float *p,float depth,bool swim) {
    float a[3]={p[0],p[1],p[2]}, b[3]={p[0],p[1],p[2]-depth};
    q1_trace_t tr{};
    // A trace starting at foot height is *inside* the next stair on an
    // ascent. Retry from the top of a legal step before declaring a ledge.
    for(int pass=0;pass<2;pass++,a[2]+=18.f) {
        if(!Q1_Trace(a,b,self.mins,self.maxs,seat+1,1,&tr))return false;
        if(tr.startsolid || tr.allsolid)continue;
        float contact[3]={tr.end[0],tr.end[1],tr.end[2]+self.mins[2]+2};
        q1_trace_t under{};
        const float zero[3]={};
        if(!Q1_Trace(contact,contact,zero,zero,seat+1,2,&under) ||
           under.contents==-4 || under.contents==-5)return false;
        return (tr.fraction<1 && tr.normal[2]>=.65f) || swim;
    }
    return false;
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
}

extern "C" int Q1_NavMove(int seat,const float *dest,int abilities,int previous,int aiming,
                           q1_usercmd_t *out,q1_goal_t *goal) {
    if(!dest || !out || !goal || unsigned(seat)>=Q1_SEATS)return 0;
    *goal={};goal->id=-1;goal->source=-1;goal->status=-1;
    q1_entity_t self{};q1_player_t player{};
    if(!Q1_Entity(seat+1,&self) || !Q1_Player(seat,&player) || player.dead)return 0;
    for(int d=0;d<3;d++) if(!std::isfinite(dest[d]))return 0;
    const bool routed=Q1_NavRoute(seat,dest,abilities,previous,goal)!=0;
    // A direct approach is valid only on a visible walkable surface.
    if(!routed) {
        if(!segment(seat,self.origin,dest))return 0;
        std::memcpy(goal->point,dest,12);
        goal->distance=std::sqrt(d2(self.origin,dest));
    }
    if(goal->status==3 || goal->status==4) {
        out->forward=out->side=0;
        return 1;
    }
    int link=goal->link;
    const bool swimming=player.water>=2;
    const bool walking=(self.flags&512)!=0;
    float x=goal->point[0]-self.origin[0],y=goal->point[1]-self.origin[1];
    float distance=std::hypot(x,y);
    float speed=320;
    if(swimming || (link&Q1_SWIM)) {
        float rise=goal->point[2]-self.origin[2];
        out->up=std::clamp(rise*9.f,-200.f,200.f);
        out->jump=(rise>32);
        if(distance<3)return 1;
    }
    if(link&Q1_JUMP)out->jump=walking;
    if((link&Q1_PLATFORM) && !(link&Q1_DOOR))speed=std::clamp(distance*5.f,55.f,270.f);
    else if(goal->status==2)speed=std::clamp(distance*5.f,56.f,320.f);
    else if(distance<43 && !(link&(Q1_JUMP|Q1_DROP)))speed=std::clamp(distance*8.f,96.f,300.f);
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
        float check=std::min(std::max(distance,15.f),speed*.085f+8);
        float forward[3]={self.origin[0]+x*check,self.origin[1]+y*check,self.origin[2]};
        float depth=(link&Q1_DROP)?236.f:84.f;
        if(!safeLanding(seat,self,forward,depth,false)) {
            // If a wall clips the lookahead in a corridor try a shorter step.
            forward[0]=self.origin[0]+x*10;forward[1]=self.origin[1]+y*10;
            if(!safeLanding(seat,self,forward,depth,false)) {
                if(goal->status!=-3)goal->status=-4;
                out->forward=out->side=0;
                return 0;
            }
            speed=std::min(speed,160.f);
        }
    }
    return aimMove(x,y,speed,aiming!=0,*out);
}

