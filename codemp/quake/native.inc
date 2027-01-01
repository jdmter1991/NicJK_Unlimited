/* GPL-2.0. Imported actors keep all of their supplied think, damage, death
 * and use callbacks. Only their native collision proxies are in g_entities. */
#include "native.h"

extern "C" float Q1_Gravity() { return loaded?sv_gravity.value:800.f; }
extern "C" void Q1_ApplyHeal(int seat,int amount) {
    if(amount<=0 || !activeSeat(seat) || cfg.rules==Q1_CLASSIC || stats.pending || stats.intermission)return;
    auto &v=pool[seat+1].v;
    if(!v.deadflag && v.health>0 && v.health<100)
        v.health=std::min(100.f,v.health+float(std::min(100,amount)));
}
extern "C" int Q1_Pose(int seat,const q1_pose_t *p) {
    if(!activeSeat(seat) || cfg.rules==Q1_CLASSIC) return 0;
    nativeController[seat]=p && cfg.rules==Q1_JA;
    if(!p || stats.pending || stats.intermission) return 1;
    auto &e=pool[seat+1]; auto &v=e.v;
    if(v.deadflag || v.health<=0 || v.fixangle) return 1;
    if(cfg.rules==Q1_HYBRID) {
        // Only accept native healing. The original hull, angles, buttons,
        // triggers, gravity, velocities and pushers remain authoritative.
        Q1_ApplyHeal(seat,p->heal);
        return 1;
    }
    for(int k=0;k<3;k++) {
        if(!std::isfinite(p->origin[k]) || std::fabs(p->origin[k])>1048576 ||
           !std::isfinite(p->velocity[k]) || !std::isfinite(p->angles[k])) return 0;
    }
    return guard([&]{
        VectorCopy(p->origin,v.origin); VectorCopy(p->velocity,v.velocity);
        VectorCopy(p->angles,v.v_angle);
        v.angles[YAW]=p->angles[YAW]; v.angles[PITCH]=-p->angles[PITCH]/3.f;
        if(p->eye>0 && p->eye<48) v.view_ofs[2]=p->eye;
        if(p->ground>=0) {
            v.flags=float(word(v.flags)|FL_ONGROUND);
            v.groundentity=EDICT_TO_PROG(PROG_TO_EDICT(p->ground));
        } else {
            v.flags=float(word(v.flags)&~FL_ONGROUND);
            v.groundentity=0;
        }
        // A successful native healing power may raise living health to its
        // normal maximum, but cannot create or erase superhealth.
        Q1_ApplyHeal(seat,p->heal);
        SV_LinkEdict(&e,false);
    });
}
extern "C" int Q1_Impact(int seat,int ref) {
    if(!activeSeat(seat) || !nativeController[seat] || stats.pending || stats.intermission) return 0;
    auto *e=PROG_TO_EDICT(ref);
    if(e==pool || e->free || !e->v.touch || client(e) || e->v.solid<SOLID_BBOX) return 0;
    return guard([&]{
        selectPlayer(seat);
        if(sv_player->v.health>0) SV_Impact(sv_player,e);
        syncKeys(-1);
    });
}
static bool controlTarget(edict_t *e) {
    return isClass(e,"func_button") || isClass(e,"func_door") || isClass(e,"func_door_secret") ||
           isClass(e,"door") || isClass(e,"door_secret") ||
           isClass(e,"trigger_multiple") || isClass(e,"trigger_once") || isClass(e,"func_breakable");
}
static bool canMoveTarget(edict_t *e) {
    if(!(word(e->v.flags)&FL_MONSTER) || e->v.health<=0 || e->v.movetype==MOVETYPE_NONE ||
        e->v.movetype==MOVETYPE_PUSH || e->v.movetype==MOVETYPE_NOCLIP) return false;
    string name=PR_GetString(e->v.classname);
    return name.find("boss")==string::npos && name.find("oldone")==string::npos &&
        name.find("dragon")==string::npos && name.find("armagon")==string::npos &&
        e->v.size[0]<96 && e->v.size[1]<96;
}
extern "C" int Q1_Strike(int seat,int ref,int mode,int amount,const float *dir) {
    if(!activeSeat(seat) || cfg.rules==Q1_CLASSIC || stats.pending || stats.intermission ||
       mode<0 || mode>Q1_USE || amount<0 || amount>100000) return 0;
    auto *e=PROG_TO_EDICT(ref);
    auto *player=&pool[seat+1];
    if(e==pool || e->free || player->v.health<=0 || e->v.health< -100000) return 0;
    vec3_t normal{};
    if(dir) {
        for(int i=0;i<3;i++) if(!std::isfinite(dir[i])) return 0;
        VectorCopy(dir,normal);
        VectorNormalize(normal);
    }
    if(mode==Q1_REFLECT) {
        if(e->v.movetype!=MOVETYPE_FLYMISSILE || e->v.owner==EDICT_TO_PROG(player) ||
           !dir || !e->v.touch || VectorLength(normal)<.99f) return 0;
        return guard([&]{
            float speed=VectorLength(e->v.velocity);
            if(speed>0) {
                // A homing missile steers again on its next QuakeC think.
                // Return its lock to the firing monster only when it was
                // tracking the defender. Preserve unrelated script targets.
                auto *shooter=PROG_TO_EDICT(e->v.owner);
                if(e->v.enemy==EDICT_TO_PROG(player) && shooter!=pool && !shooter->free &&
                   (word(shooter->v.flags)&FL_MONSTER) && shooter->v.health>0)
                    e->v.enemy=e->v.owner;
                VectorScale(normal,speed,e->v.velocity);
                e->v.owner=EDICT_TO_PROG(player);
                e->v.angles[YAW]=anglemod(std::atan2(normal[1],normal[0])*57.29578f);
                e->v.angles[PITCH]=anglemod(std::asin(std::clamp(normal[2],-1.f,1.f))*57.29578f);
            }
        });
    }
    if(mode==Q1_USE && !controlTarget(e)) return 0;
    if(mode!=Q1_USE && mode!=Q1_STRIKE) {
        if(!dir || !canMoveTarget(e)) return 0;
        return guard([&]{
            float impulse=std::clamp(float(amount),0.f,480.f);
            if(mode==Q1_GRIP) {
                // Short lift against regular actors only. A map mover or a
                // scripted boss cannot be taken away from its mechanism.
                e->v.velocity[2]=impulse;
            } else {
                VectorMA(e->v.velocity,mode==Q1_PULL?-impulse:impulse,normal,e->v.velocity);
                e->v.velocity[2]=std::clamp(e->v.velocity[2]+100.f,60.f,300.f);
            }
            e->v.flags=float(word(e->v.flags)&~FL_ONGROUND);
        });
    }
    if(damageFunction<=0 || !e->v.takedamage || !amount) return 0;
    if(client(e) && e!=player && !cfg.friendlyFire &&
       (cfg.mode==Q1_COOP || (cfg.mode==Q1_TDM && (seatOf(e)&1)==(seat&1)))) return 0;
    return guard([&]{
        int regs[RESERVED_OFS];
        std::memcpy(regs,rawGlobals,sizeof regs);
        int self=g.self,other=g.other,act=lookup(globals,"activator");
        int saved=act>=0?rawGlobals[act]:0;
        selectPlayer(seat);
        rawGlobals[OFS_PARM0]=ref;
        rawGlobals[OFS_PARM1]=rawGlobals[OFS_PARM2]=EDICT_TO_PROG(player);
        G_FLOAT(OFS_PARM3)=float(amount);
        call(damageFunction,4);
        std::memcpy(rawGlobals,regs,sizeof regs);
        g.self=self; g.other=other;
        if(act>=0) rawGlobals[act]=saved;
        syncKeys(-1);
    });
}
