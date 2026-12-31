/* GPL-2.0. Only typed game events cross the server boundary. */
static edict_t *allocate() {
    int i=svs.maxclients+1;
    for(;i<sv.num_edicts;i++) {
        const auto &e=pool[i];
        if(e.free && (e.freetime<2 || sv.time-e.freetime>.5)) break;
    }
    if(i==MAX_ED) fail("Quake entity pool exhausted");
    auto *e=&pool[i];
    int serial=(i==sv.num_edicts)?0:e->serial+1;
    if(serial>262143) fail("entity generation exhausted");
    if(i==sv.num_edicts) sv.num_edicts++;
    std::memset(e,0,sizeof(*e));
    e->source=-1; e->serial=serial; return e;
}
static void release(edict_t *e) {
    if(!e || e==pool || client(e)) fail("attempt to remove a reserved entity");
    SV_UnlinkEdict(e); e->free=1; e->freetime=float(sv.time);
    e->v.model=e->v.touch=e->v.think=0; e->v.solid=e->v.modelindex=0;
    e->v.nextthink=-1;
}
static void setBounds(edict_t *e,const float *mi,const float *ma) {
    for(int j=0;j<3;j++)
        if(!(mi[j]>=-1048576 && ma[j]<=1048576 && mi[j]<=ma[j])) fail("invalid setsize");
    VectorCopy(mi,e->v.mins); VectorCopy(ma,e->v.maxs);
    VectorSubtract(ma,mi,e->v.size); SV_LinkEdict(e,false);
}
static int modelIndex(const char *n,bool precache=false) {
    for(size_t i=0;i<modelNames.size();i++) if(modelNames[i]==n) return int(i);
    if(!precache || !spawning) fail("model not precached: %s",n);
    if(modelNames.size()>=Q1_MODELS || std::strlen(n)>128) fail("invalid model precache");
    modelNames.emplace_back(n); return int(modelNames.size())-1;
}
static void setModel(edict_t *e,const char *name) {
    int i=modelIndex(name);
    e->v.model=intern(name); e->v.modelindex=float(i);
    if(auto *m=brushFor(i)) setBounds(e,m->mins,m->maxs);
    else setBounds(e,vec3_origin,vec3_origin);
}
static int fieldInt(edict_t *e,const char *name) {
    auto *p=GetEdictFieldValue(e,name); return p?p->_int:0;
}
static bool isClass(edict_t *e,const char *name) {
    return std::strcmp(PR_GetString(e->v.classname),name)==0;
}
static void setOption(const string &name,float value) {
    // All values are local to the sandbox. Never access a real console variable.
    if(!std::isfinite(value) || name.size()>64 || options.size()>128) return;
    if(name=="skill") cfg.skill=std::clamp(word(value),0,3);
    if(name=="sv_gravity") sv_gravity.value=std::clamp(value,0.f,4000.f);
    options[name]=value;
}
static bool validMap(const string &name) {
    return !name.empty() && name.size()<41 && name.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_+-")==string::npos;
}
static void change(const string &map) {
    if(!validMap(map)) fail("invalid changelevel destination");
    if(stats.pending==2) return;
    stats.pending=2; copy(stats.destination,map.c_str());
    event(Q1_CHANGE,stats.exitSeat,map.c_str());
}
static void localCommand(string command) {
    size_t i=command.find_first_of("\n\r;");
    if(i!=string::npos && command.find_first_not_of(" \n\r;",i)!=string::npos) return;
    if(i!=string::npos) command.resize(i);
    if(command=="restart" || command=="restart ") change(cfg.map);
    else if(command.compare(0,6,"skill ")==0) setOption("skill",std::strtof(command.c_str()+6,nullptr));
    else if(command.compare(0,11,"sv_gravity ")==0) setOption("sv_gravity",std::strtof(command.c_str()+11,nullptr));
    else if(command.compare(0,12,"changelevel ")==0) change(command.substr(12));
    else if(command.compare(0,4,"map ")==0) change(command.substr(4));
    else if(command.compare(0,8,"cd play ")==0 || command.compare(0,8,"cd loop ")==0) {
        stats.track=std::clamp(std::atoi(command.c_str()+8),0,255); event(Q1_TRACK).value=stats.track;
    }
}
static void syncKeys(int seat) {
    if(cfg.mode!=Q1_COOP) return;
    if(seat>=0) sharedKeys=word(pool[1+seat].v.items)&KEY_MASK;
    for(int i=1;i<=svs.maxclients;i++) if(svs.clients[i-1].active)
        pool[i].v.items=float((word(pool[i].v.items)&~KEY_MASK)|sharedKeys);
}
static bool skipTouch(edict_t *touch,edict_t *e) {
    if(!client(e) || cfg.mode>=Q1_DM) return false;
    int slot=seatOf(e); bool bot=svs.clients[slot].bot!=0;
    // At the top the stock centre trigger perpetually postpones descent
    // for a standing rider. Let the existing timer run for a queued rider
    // below. At the bottom give that rider time to board before the
    // occupant starts another trip. QC still moves and collides the car.
    if(cfg.mode==Q1_COOP && cfg.rules==Q1_JA && !cfg.blocking &&
       e->v.groundentity && e->v.groundentity==touch->v.enemy &&
       unsigned(touch->v.touch)<fn.size() &&
       !std::strcmp(PR_GetString(fn[touch->v.touch].s_name),"plat_center_touch")) {
        auto *car=PROG_TO_EDICT(e->v.groundentity);
        if(!car->v.velocity[2]) {
            int queued=Q1_NavLiftQueued(idOf(car),slot,sv.time,touch->v.maxs[2]-touch->v.mins[2]<=8,bot);
            if((queued==1 && car->v.nextthink>car->v.ltime) || queued==2)return true;
        }
    }
    const char *name=PR_GetString(touch->v.classname);
    // The QC spawn creates a temporary teledeath at the selected point before
    // we can spread clients out. A live player's field must never kill a peer.
    if(cfg.mode==Q1_COOP && !std::strncmp(name,"teledeath",9) && client(PROG_TO_EDICT(touch->v.owner)))
        return true;
    if(bot && cfg.mode==Q1_COOP) {
        if(!std::strcmp(name,"trigger_setskill") || !std::strcmp(name,"trigger_changelevel")) return true;
        if(!std::strncmp(name,"item_",5) && std::strncmp(name,"item_key",8)) {
            for(int i=0;i<svs.maxclients;i++) if(svs.clients[i].active && !svs.clients[i].bot) {
                auto &human=pool[i+1].v;
                vec3_t diff; VectorSubtract(e->v.origin,human.origin,diff);
                if(human.health>0 && VectorLength(diff)<196 &&
                   (human.health<e->v.health || human.currentammo<e->v.currentammo)) return true;
            }
        }
    }
    if(!std::strcmp(name,"trigger_changelevel")) {
        if(stats.pending || stats.intermission || sv.time<nextPrompt) return true;
        stats.exitSeat=slot;
        const char *dest=PR_GetString(fieldInt(touch,"map"));
        if(cfg.mode==Q1_COOP && cfg.confirmExit && !committing) {
            pendingTrigger=EDICT_TO_PROG(touch); pendingActor=EDICT_TO_PROG(e);
            stats.pending=1; copy(stats.destination,dest);
            event(Q1_EXIT,slot,dest); return true;
        }
    }
    return false;
}
void PF_changeyaw() {
    auto &v=PROG_TO_EDICT(g.self)->v;
    float delta=anglemod(v.ideal_yaw-v.angles[1]+180)-180;
    v.angles[1]=anglemod(v.angles[1]+std::clamp(delta,-std::abs(v.yaw_speed),std::abs(v.yaw_speed)));
}
static float *arg(int n) { return &G_FLOAT(OFS_PARM0+n*3); }
static int intval(int n) { return rawGlobals[OFS_PARM0+n*3]; }
static float scalar(int n) { return *arg(n); }
static const char *strarg(int n) { return PR_GetString(intval(n)); }
static edict_t *entity(int n) { return PROG_TO_EDICT(intval(n)); }
static string varString(int start) {
    string s;
    for(;start<currentArgc && s.size()<1024;start++)
        s+=string(strarg(start)).substr(0,1024-s.size());
    return s;
}
static void checkClient() {
    if(sv.time>=nextCheck) {
        nextCheck=float(sv.time)+.1f;
        for(int i=0;i<svs.maxclients;i++) {
            checkSeat=(checkSeat+1)%svs.maxclients;
            auto &p=pool[checkSeat+1].v;
            if(svs.clients[checkSeat].active && p.health>0 && !(word(p.flags)&FL_NOTARGET)) break;
        }
    }
    auto *target=pool+1+checkSeat;
    rawGlobals[OFS_RETURN]=svs.clients[checkSeat].active && target->v.health>0 &&
        !(word(target->v.flags)&FL_NOTARGET)?EDICT_TO_PROG(target):0;
}
struct Message { int type, step, effect; vec3_t pos; };
static Message messages[Q1_SEATS+1];
static void writeMessage(int op) {
    int dest=word(scalar(0)), seat=dest==1?seatOf(PROG_TO_EDICT(g.msg_entity)):-1;
    if(dest==1 && seat<0) return;
    auto &m=messages[seat+1];
    if(!m.type) {
        if(op!=52) return;
        int id=word(scalar(1));
        if(id==30) { stats.intermission=1; event(Q1_INTERMISSION,seat); }
        else if(id==31 || id==34 || id==32 || id==23 || id==8 || id==26 || id==9) {
            m={}; m.type=id;
        }
    } else if(m.type==23) {
        if(!m.step) { m.effect=word(scalar(1)); m.step=1; }
        else if(op==56) {
            m.pos[(m.step-1)%3]=scalar(1);
            if(++m.step==((m.effect==5||m.effect==6||m.effect==9||m.effect==13)?7:4)) {
                auto &ev=event(Q1_PARTICLE,seat); ev.value=m.effect;
                VectorCopy(m.pos,ev.origin); m={};
            }
        } else if(op==52) m={};
    } else if(m.type==32) {
        if(!m.step++) { stats.track=word(scalar(1)); event(Q1_TRACK,seat).value=stats.track; }
        else m={};
    } else if(op==58) {
        if(m.type==31 || m.type==34) { stats.intermission=2; event(Q1_FINALE,seat,strarg(1)); }
        else if(m.type!=9) event(m.type==8?Q1_PRINT:Q1_CENTER,seat,strarg(1));
        m={};
    } else m={};
}

static void builtin(int index) {
    auto *self=PROG_TO_EDICT(g.self);
    int &result=rawGlobals[OFS_RETURN];
    float &r=G_FLOAT(OFS_RETURN);
    char temp[128];
    switch(index) {
    case 1: AngleVectors(arg(0),g.v_forward,g.v_right,g.v_up); break;
    case 2: VectorCopy(arg(1),entity(0)->v.origin); SV_LinkEdict(entity(0),false); break;
    case 3: setModel(entity(0),strarg(1)); break;
    case 4: setBounds(entity(0),arg(1),arg(2)); break;
    case 7: r=simRand()/32767.f; break;
    case 8: SV_StartSound(entity(0),word(scalar(1)),strarg(2),word(scalar(3)*255),scalar(4)); break;
    case 9: VectorCopy(arg(0),&r); VectorNormalize(&r); break;
    case 10: fail("QuakeC error: %.200s",varString(0).c_str());
    case 11:
        Con_Printf("object error %s: %.160s",PR_GetString(self->v.classname),varString(0).c_str());
        release(self); break;
    case 12: r=VectorLength(arg(0)); break;
    case 13: r=anglemod(float(int(std::atan2(arg(0)[1],arg(0)[0])/deg))); break;
    case 14: result=EDICT_TO_PROG(allocate()); break;
    case 15: if(entity(0)!=pool) release(entity(0)); break;
    case 16: {
        auto tr=SV_Move(arg(0),vec3_origin,vec3_origin,arg(1),word(scalar(2)),entity(3));
        g.trace_allsolid=float(tr.allsolid); g.trace_startsolid=float(tr.startsolid);
        g.trace_fraction=tr.fraction; g.trace_inwater=float(tr.inwater); g.trace_inopen=float(tr.inopen);
        VectorCopy(tr.endpos,g.trace_endpos); VectorCopy(tr.plane.normal,g.trace_plane_normal);
        g.trace_plane_dist=tr.plane.dist; g.trace_ent=EDICT_TO_PROG(tr.ent);
        break;
    }
    case 17: checkClient(); break;
    case 18: case 47: {
        int start=idOf(entity(0)),ofs=intval(1); result=0;
        if(index==18 && unsigned(ofs)>=unsigned(vmFields)) fail("find: invalid string field");
        for(int i=start+1;i<sv.num_edicts;i++) {
            if(pool[i].free || (i<=svs.maxclients && !svs.clients[i-1].active)) continue;
            if(index==18 && std::strcmp(PR_GetString(pool[i].w[ofs]),strarg(2))) continue;
            result=EDICT_TO_PROG(pool+i); break;
        }
        break;
    }
    case 19: case 76: case 68: case 77: result=intval(0); break;
    case 20: case 75: modelIndex(strarg(0),true); result=intval(0); break;
    case 21: { // stuffcmd: only typed local music cues, no console execution
        string cmd=strarg(1);
        if(cmd.compare(0,8,"cd play ")==0 || cmd.compare(0,8,"cd loop ")==0) localCommand(cmd);
        break;
    }
    case 22: {
        result=0;
        for(int i=1;i<sv.num_edicts;i++) {
            auto &e=pool[i]; if(e.free || e.v.solid==SOLID_NOT) continue;
            vec3_t d; for(int j=0;j<3;j++) d[j]=arg(0)[j]-e.v.origin[j]-.5f*(e.v.mins[j]+e.v.maxs[j]);
            if(VectorLength(d)<=scalar(1)) { e.v.chain=result; result=EDICT_TO_PROG(&e); }
        }
        break;
    }
    case 23: event(Q1_PRINT,-1,varString(0).c_str()); break;
    case 24: case 73:
        if(client(entity(0))) event(index==73?Q1_CENTER:Q1_PRINT,seatOf(entity(0)),varString(1).c_str());
        break;
    case 25: case 28: case 29: case 30: case 31: break;
    case 26:
        if(scalar(0)==float(word(scalar(0)))) std::snprintf(temp,sizeof(temp),"%d",word(scalar(0)));
        else std::snprintf(temp,sizeof(temp),"%5.1f",scalar(0));
        result=intern(temp); break;
    case 27:
        std::snprintf(temp,sizeof(temp),"'%5.1f %5.1f %5.1f'",arg(0)[0],arg(0)[1],arg(0)[2]);
        result=intern(temp); break;
    case 32: {
        if(!(word(self->v.flags)&(FL_ONGROUND|FL_SWIM|FL_FLY))) { r=0; break; }
        float yaw=scalar(0)*deg;
        vec3_t d={std::cos(yaw)*scalar(1),std::sin(yaw)*scalar(1),0};
        int oldSelf=g.self,oldOther=g.other;
        r=float(SV_movestep(self,d,true)); g.self=oldSelf; g.other=oldOther; break;
    }
    case 34: {
        auto &v=self->v;
        vec3_t end; VectorCopy(v.origin,end); end[2]-=256;
        auto t=SV_Move(v.origin,v.mins,v.maxs,end,MOVE_NORMAL,self);
        if(t.fraction>=1 || t.allsolid) { r=0; break; }
        VectorCopy(t.endpos,v.origin); SV_LinkEdict(self,false);
        v.flags=float(word(v.flags)|FL_ONGROUND); v.groundentity=EDICT_TO_PROG(t.ent); r=1; break;
    }
    case 35: {
        int style=bounded(scalar(0),0,255);
        if(style>=64) break;
        string pattern=strarg(1);
        if(pattern.size()>63) fail("lightstyle too long");
        if(lights[style]!=pattern) {
            lights[style]=pattern; event(Q1_LIGHT,-1,pattern.c_str()).value=style;
        }
        break;
    }
    case 36: r=std::round(scalar(0)); break;
    case 37: r=std::floor(scalar(0)); break;
    case 38: r=std::ceil(scalar(0)); break;
    case 40: r=float(SV_CheckBottom(entity(0))); break;
    case 41: r=float(SV_PointContents(arg(0))); break;
    case 43: r=std::fabs(scalar(0)); break;
    case 44: VectorCopy(g.v_forward,&r); break; // modern free aim
    case 45: {
        auto it=options.find(strarg(0)); r=it==options.end()?0.f:it->second; break;
    }
    case 46: localCommand(strarg(0)); break;
    case 48: {
        auto &p=event(Q1_PARTICLE); p.value=-1; p.channel=word(scalar(2));
        p.volume=scalar(3); VectorCopy(arg(0),p.origin); VectorCopy(arg(1),p.direction); break;
    }
    case 49: PF_changeyaw(); break;
    case 51: {
        auto *v=arg(0);
        (&r)[1]=anglemod(float(int(std::atan2(v[1],v[0])/deg)));
        r=anglemod(float(int(std::atan2(v[2],std::hypot(v[0],v[1]))/deg)));
        (&r)[2]=0; break;
    }
    case 52: case 53: case 54: case 55: case 56: case 57: case 58: case 59:
        writeMessage(index); break;
    case 67: SV_MoveToGoal(); break;
    case 69: {
        // Preserve the static presentation, remove it from QC searches and physics.
        auto *e=entity(0);
        if(e==pool || client(e)) fail("bad makestatic");
        e->v.solid=SOLID_NOT; e->v.movetype=MOVETYPE_NONE; e->v.nextthink=-1;
        e->v.touch=0; e->v.classname=intern("q1_static"); SV_LinkEdict(e,false); break;
    }
    case 70: change(strarg(0)); break;
    case 72: setOption(strarg(0),std::strtof(strarg(1),nullptr)); break;
    case 74: {
        auto &s=event(Q1_AMBIENT,-1,strarg(1)); VectorCopy(arg(0),s.origin);
        s.volume=scalar(2); s.attenuation=scalar(3); break;
    }
    case 78: {
        int seat=seatOf(entity(0)); if(seat<0) fail("setspawnparms called on nonclient");
        std::memcpy(&g.parm1,svs.clients[seat].parms,64); break;
    }
    case 79: r=stats.intermission==2 && !committing?0.f:1.f; break;
    case 80: if(client(entity(0))) {
        auto &s=event(Q1_SOUND,seatOf(entity(0)),strarg(1)); s.volume=1; s.attenuation=0;
        VectorCopy(entity(0)->v.origin,s.origin);
    } break;
    // The EX navigation API is optional. NicJK owns companion decisions.
    case 90: case 91: case 92: case 93: case 99: r=0; break;
    case 401: if(client(entity(0))) entity(0)->v.team=float((word(scalar(1))&15)+1); break;
    default: fail("unavailable QuakeC builtin %d",index);
    }
}

