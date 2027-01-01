/* GPL-2.0. Server lifecycle and C boundary. Every entry point stays on the server thread. */
static bool token(const string &in,size_t &at,string &out) {
    while(at<in.size() && in[at]) {
        if((unsigned char)in[at]<=' ') { ++at; continue; }
        if(in.compare(at,2,"//")==0) { while(at<in.size() && in[at]!='\n') ++at; continue; }
        char c=in[at++];
        if(c=='{' || c=='}') { out.assign(1,c); return true; }
        size_t start=c=='"'?at:at-1;
        if(c=='"') {
            while(at<in.size() && in[at] && in[at]!='"') ++at;
            if(at>=in.size()||!in[at]) fail("unterminated entity value");
        } else {
            while(at<in.size() && (unsigned char)in[at]>' ' && in[at]!='{' && in[at]!='}') ++at;
        }
        if(at-start>8192) fail("oversized entity field");
        out=in.substr(start,at-start); if(c=='"') ++at;
        return true;
    }
    return false;
}
static void assign(edict_t *e,string key,string text) {
    while(!key.empty() && key.back()==' ') key.pop_back();
    if(key.empty() || key[0]=='_') return;
    if(key=="angle") { key="angles"; text="0 "+text+" 0"; }
    if(key=="light") key="light_lev";
    int ofs=lookup(fields,key); if(ofs<0) return;
    for(const auto &d:fieldDefs) {
        if(d.ofs!=ofs || key!=PR_GetString(d.s_name)) continue;
        switch(d.type) {
        case ev_string:
            for(size_t p=0;(p=text.find("\\n",p))!=string::npos;) text.replace(p,2,"\n");
            e->w[ofs]=intern(text); break;
        case ev_float: case ev_vector: {
            const char *p=text.c_str();
            for(int j=0;j<(d.type==ev_float?1:3);j++) {
                char *next=nullptr; float n=std::strtof(p,&next);
                if(!std::isfinite(n)) fail("nonfinite field %s",key.c_str());
                e->f[ofs+j]=n; p=next;
            }
            break;
        }
        case ev_entity: e->w[ofs]=bounded(std::strtof(text.c_str(),nullptr),0,MAX_ED-1); break;
        case ev_field: e->w[ofs]=lookup(fields,text,0); break;
        case ev_function: e->w[ofs]=lookup(functions,text,0); break;
        default: break;
        }
        return;
    }
}
static void spawnMap(const string &data) {
    int index=0;
    size_t pos=0; string key,value;
    g.time=float(sv.time); spawning=true;
    while(token(data,pos,key)) {
        if(key!="{") fail("no opening brace at entity %d",index);
        auto *e=index?allocate():pool;
        e->source=index++;
        int pairs=0;
        while(true) {
            if(!token(data,pos,key)) fail("truncated entity");
            if(key=="}") break;
            if(!token(data,pos,value) || ++pairs>4096) fail("malformed entity fields");
            assign(e,key,value);
        }
        if(e==pool && !isClass(e,"worldspawn")) fail("worldspawn must be entity zero");
        int mask=cfg.mode>=Q1_DM?SPAWNFLAG_NOT_DEATHMATCH:
                 cfg.skill==0?SPAWNFLAG_NOT_EASY:cfg.skill==1?SPAWNFLAG_NOT_MEDIUM:SPAWNFLAG_NOT_HARD;
        if(e!=pool && (word(e->v.spawnflags)&mask)) { ++stats.inhibited; release(e); continue; }
        const char *cn=PR_GetString(e->v.classname);
        int func=lookup(functions,cn);
        if(func<=0 || fn[func].first_statement<=0 || fn[func].numparms!=0) {
            if(e==pool) fail("no worldspawn function");
            ++stats.missing; Con_Printf("unhandled #%d class %.96s",e->source,cn); release(e); continue;
        }
        g.self=EDICT_TO_PROG(e); g.other=0;
        PR_ExecuteProgram(func);
    }
    if(!index) fail("no worldspawn");
    spawning=false;
    stats.track=word(pool->v.sounds);
    host_frametime=.1f; g.frametime=.1f;
    SV_Physics(); SV_Physics();
}
static void reset() {
    loaded=false; spawning=false; committing=false;
    protectFilter=nullptr;
    std::fill_n(nativeController,Q1_SEATS,false);
    used=depth=localsUsed=activeFunction=currentArgc=spawnInProgress=0;
    damageFunction=spawnFunction=0;
    checkSeat=0; nextCheck=0; nextPrompt=0;
    pendingTrigger=pendingActor=sharedKeys=0;
    std::memset(messages,0,sizeof(messages));
    std::memset(pool,0,sizeof(pool));
    sv={}; sv.edicts=pool; sv.time=1; svs={}; stats={}; stats.exitSeat=-1;
    host_client=nullptr; sv_player=nullptr; sv_gravity.value=800;
    fields.clear(); functions.clear(); globals.clear(); options.clear();
    lights={}; fn.clear(); code.clear(); fieldDefs.clear(); strings.clear();
    engineStrings.clear(); ids.clear(); events.clear();
    planes.clear(); nodes.clear(); clips.clear(); models.clear(); modelNames.clear();
    externalBrushes.clear();
    collisionId=0;
    Q1_NavClear();
}
template<typename Fn> static int guard(Fn action,bool opening=false) {
    if(!opening && !loaded) return 0;
    try {
        budget=opening?32000000:2000000;
        action(); return 1;
    } catch(const std::exception &exception) {
        const char *name="";
        if(activeFunction>0 && size_t(activeFunction)<fn.size()) {
            int s=fn[activeFunction].s_name;
            if(unsigned(s)<strings.size() && !strings.empty() && !strings.back()) name=&strings[s];
        }
        std::snprintf(errorText,sizeof(errorText),"%.40s t=%.3f self=%d %.64s: %.320s",
                      cfg.map,sv.time,g.self,name,exception.what());
        loaded=false; return 0;
    }
}
static bool validSeat(int s) { return loaded && s>=0 && s<svs.maxclients; }
static bool activeSeat(int s) { return validSeat(s)&&svs.clients[s].active; }
static void selectPlayer(int seat) {
    host_client=&svs.clients[seat]; sv_player=pool+seat+1;
    g.time=float(sv.time); g.self=EDICT_TO_PROG(sv_player); g.other=0;
}
static void switchControl(int seat,const char *name,int bot) {
    nativeController[seat]=false;
    svs.clients[seat].bot=!!bot;
    auto &v=pool[seat+1].v;
    v.netname=intern(string(name?name:"player").substr(0,40));
    svs.clients[seat].input={}; VectorCopy(v.v_angle,svs.clients[seat].input.angles);
    v.button0=v.button1=v.button2=v.impulse=0;
}
static bool safePosition(edict_t *e,float *p) {
    auto t=SV_Move(p,e->v.mins,e->v.maxs,p,MOVE_NORMAL,e);
    if(t.allsolid || t.startsolid || SV_PointContents(p)<=CONTENTS_SLIME) return false;
    for(int i=1;i<=svs.maxclients;i++) if(e!=pool+i && svs.clients[i-1].active && pool[i].v.health>0) {
        vec3_t d; VectorSubtract(pool[i].v.origin,p,d);
        if(std::abs(d[0])<33 && std::abs(d[1])<33 && std::abs(d[2])<57) return false;
    }
    return true;
}
static bool safeSpawn(edict_t *e) {
    if(safePosition(e,e->v.origin)) return true;
    // Search only a short connected disc around the actual QC-selected spawn.
    for(int radius=40;radius<=240;radius+=40) for(int j=0;j<16;j++) {
        float a=j*22.5f*deg;
        vec3_t p={e->v.origin[0]+radius*std::cos(a),e->v.origin[1]+radius*std::sin(a),e->v.origin[2]};
        // Sweep the whole standing body, including a possible 18-unit step.
        // A point ray can cross rails and leave a new player behind a gate.
        vec3_t top; VectorCopy(e->v.origin,top); top[2]+=18;
        auto rise=SV_Move(e->v.origin,e->v.mins,e->v.maxs,top,MOVE_NOMONSTERS,e);
        VectorCopy(rise.endpos,top); p[2]=top[2];
        auto line=SV_Move(top,e->v.mins,e->v.maxs,p,MOVE_NOMONSTERS,e);
        if(line.fraction<1 || line.startsolid) continue;
        vec3_t floor; VectorCopy(p,floor); floor[2]-=37;
        auto t=SV_Move(p,e->v.mins,e->v.maxs,floor,MOVE_NORMAL,e);
        if(t.fraction>=1 || t.plane.normal[2]<.7 || t.ent!=pool || !safePosition(e,t.endpos)) continue;
        bool clear=true;
        for(int k=svs.maxclients+1;k<sv.num_edicts && clear;k++) {
            auto &o=pool[k]; if(o.free || o.v.solid!=SOLID_TRIGGER) continue;
            bool overlap=true;
            for(int d=0;d<3;d++) if(t.endpos[d]+e->v.mins[d]>o.v.absmax[d] ||
                t.endpos[d]+e->v.maxs[d]<o.v.absmin[d]) overlap=false;
            if(overlap) clear=false;
        }
        if(!clear) continue;
        VectorCopy(t.endpos,e->v.origin); SV_LinkEdict(e,false); return true;
    }
    return false;
}

extern "C" const char *Q1_Error() { return errorText; }
extern "C" void Q1_Unload() { reset(); }
extern "C" int Q1_Load(const q1_config_t *config,q1_blob_t progs,q1_blob_t bsp,q1_blob_t ent) {
    return Q1_LoadProfile(config,progs,bsp,ent,nullptr,0);
}
extern "C" int Q1_LoadProfile(const q1_config_t *config,q1_blob_t progs,q1_blob_t bsp,q1_blob_t ent,
                              const q1_brush_t *brushes,int count) {
    reset(); errorText[0]=0;
    return guard([&]{
        if(!config) fail("no configuration");
        cfg=*config;
        cfg.map[sizeof(cfg.map)-1]=cfg.profile[sizeof(cfg.profile)-1]=cfg.manifest[sizeof(cfg.manifest)-1]=0;
        if(!validMap(cfg.map) || cfg.capacity<1 || cfg.capacity>Q1_SEATS || unsigned(cfg.mode)>Q1_TDM ||
           unsigned(cfg.skill)>3 || unsigned(cfg.rules)>Q1_HYBRID) fail("invalid game configuration");
        svs.maxclients=cfg.capacity; sv.num_edicts=1+cfg.capacity; rng=cfg.seed?cfg.seed:1;
        options={{"skill",float(cfg.skill)},{"registered",1},{"deathmatch",float(cfg.mode>=Q1_DM)},
                 {"coop",float(cfg.mode==Q1_COOP)},{"teamplay",float(cfg.mode==Q1_TDM)},
                 {"maxclients",float(cfg.capacity)},{"sv_gravity",800},{"sv_maxspeed",320},{"sv_aim",1}};
        loadProgram(progs);
        programId=checksum(progs.bytes,progs.length);
        damageFunction=lookup(functions,"T_Damage");
        spawnFunction=g.PutClientInServer;
        if(count<0 || count>128 || (count && !brushes)) fail("bad external collision table");
        size_t bytes=0;
        uint32_t externalHash=0;
        for(int i=0;i<count;i++) {
            const auto &b=brushes[i];
            if(!b.name || !b.bsp.bytes || b.bsp.length>16u<<20 || (bytes+=b.bsp.length)>128u<<20 ||
               std::strlen(b.name)>95 || externalBrushes.count(b.name)) fail("bad external brush");
            auto &extra=externalBrushes[b.name];
            loadCollision(b.bsp);
            extra.planes.swap(planes); extra.nodes.swap(nodes); extra.clips.swap(clips); extra.models.swap(models);
            externalHash^=checksum(b.bsp.bytes,b.bsp.length);
        }
        auto entities=loadCollision(bsp);
        collisionId=checksum(bsp.bytes,bsp.length);
        mapId=collisionId^externalHash;
        if(ent.bytes) {
            if(ent.length>16*1024*1024) fail("oversized external entities");
            entities.assign(static_cast<const char *>(ent.bytes),ent.length);
            mapId^=checksum(ent.bytes,ent.length);
        }
        g.coop=options["coop"]; g.deathmatch=options["deathmatch"]; g.teamplay=options["teamplay"];
        g.mapname=intern(cfg.map); g.serverflags=float(cfg.flags);
        pool->v.model=intern(modelNames[1]); pool->v.modelindex=1;
        pool->v.solid=SOLID_BSP; pool->v.movetype=MOVETYPE_PUSH;
        spawnMap(entities); loaded=true;
    },true);
}

extern "C" int Q1_Join(int seat,const char *name,int bot,const q1_carry_t *carry) {
    if(!validSeat(seat) || activeSeat(seat) || stats.pending==2) return 0;
    bool ok=true;
    int success=guard([&]{
        selectPlayer(seat);
        auto &c=*host_client;
        auto &e=*sv_player;
        int serial=e.serial;
        SV_UnlinkEdict(&e); std::memset(&e,0,sizeof(e)); e.serial=serial; e.source=-1;
        c={}; c.active=1;
        switchControl(seat,name,bot); e.v.colormap=float(1+seat);
        e.v.team=float(cfg.mode==Q1_TDM?1+seat%2:cfg.mode==Q1_COOP?1:seat+1);
        if(carry && carry->valid) std::memcpy(c.parms,carry->parms,sizeof(c.parms));
        else { PR_ExecuteProgram(g.SetNewParms); std::memcpy(c.parms,&g.parm1,sizeof(c.parms)); }
        std::memcpy(&g.parm1,c.parms,sizeof(c.parms));
        selectPlayer(seat);
        PR_ExecuteProgram(g.ClientConnect);
        selectPlayer(seat); PR_ExecuteProgram(g.PutClientInServer);
        if(cfg.mode==Q1_COOP && e.v.health>0 && !safeSpawn(&e)) {
            PR_ExecuteProgram(g.ClientDisconnect);
            SV_UnlinkEdict(&e); e.v={}; ++e.serial; c={}; ok=false; return;
        }
        VectorCopy(e.v.angles,e.v.v_angle);
        VectorCopy(e.v.angles,c.input.angles); e.v.fixangle=1;
        syncKeys(-1);
    });
    return success && ok;
}
extern "C" int Q1_Leave(int seat) {
    if(!activeSeat(seat)) return 0;
    return guard([&]{
        selectPlayer(seat);
        PR_ExecuteProgram(g.ClientDisconnect);
        SV_UnlinkEdict(sv_player);
        sv_player->v={}; sv_player->free=1; ++sv_player->serial;
        *host_client={};
        if(pendingActor && seat==stats.exitSeat && stats.pending==1) {
            stats.pending=0; pendingTrigger=pendingActor=0; stats.destination[0]=0;
            event(Q1_PRINT,-1,"Exit cancelled. Initiator left.");
        }
    });
}
extern "C" int Q1_Control(int seat,const char *name,int bot) {
    return activeSeat(seat) && guard([&]{switchControl(seat,name,bot);});
}
extern "C" int Q1_Carry(int seat,q1_carry_t *out) {
    if(!activeSeat(seat) || !out) return 0;
    return guard([&]{
        selectPlayer(seat); PR_ExecuteProgram(g.SetChangeParms);
        std::memcpy(out->parms,&g.parm1,64); out->valid=1;
    });
}
extern "C" int Q1_Input(int seat,const q1_usercmd_t *input) {
    if(!activeSeat(seat) || !input || stats.pending) return 0;
    auto &c=svs.clients[seat]; int impulse=c.input.impulse;
    c.input=*input;
    if(!input->impulse) c.input.impulse=impulse;
    for(float &a:c.input.angles) if(!std::isfinite(a)) a=0;
    return 1;
}
extern "C" int Q1_Step() {
    if(!loaded || stats.pending) return loaded;
    return guard([&]{
        host_frametime=1.f/Q1_TICKS; g.frametime=host_frametime;
        for(int i=0;i<svs.maxclients;i++) if(svs.clients[i].active) {
            selectPlayer(i);
            auto &v=sv_player->v;
            auto &in=host_client->input;
            if(v.fixangle) {
                VectorCopy(v.angles,in.angles); VectorCopy(v.angles,v.v_angle);
            } else VectorCopy(in.angles,v.v_angle);
            // Only the native saber or the local weapon may spend an attack.
            const bool localWeapon=cfg.rules==Q1_CLASSIC || v.deadflag || stats.intermission;
            v.button0=localWeapon && in.attack; v.button2=!nativeController[i] && in.jump;
            if(localWeapon && in.impulse>0 && in.impulse<256) v.impulse=float(in.impulse);
            in.impulse=0;
            host_client->cmd={std::clamp(in.forward,-400.f,400.f),std::clamp(in.side,-400.f,400.f),
                              std::clamp(in.up,-400.f,400.f)};
            if(cfg.mode==Q1_COOP && cfg.rules==Q1_JA && !cfg.blocking && !in.attack &&
               !stats.intermission && !v.deadflag && !in.forward && !in.side && !in.up && !in.jump)
                Q1_NavLiftNudge(i,v.velocity);
            if(!nativeController[i] || v.deadflag || stats.intermission) SV_ClientThink();
        }
        SV_Physics();
        syncKeys(-1);
    });
}
extern "C" int Q1_Confirm(int action) {
    if(!loaded || stats.pending!=1) return 0;
    return guard([&]{
        auto *e=PROG_TO_EDICT(pendingActor), *t=PROG_TO_EDICT(pendingTrigger);
        pendingActor=pendingTrigger=0; stats.pending=0; nextPrompt=sv.time+1;
        if(!action || !client(e) || e->v.health<=0 || t==pool || t->free || !t->v.touch) {
            stats.destination[0]=0; stats.exitSeat=-1; return;
        }
        g.self=EDICT_TO_PROG(t); g.other=EDICT_TO_PROG(e); g.time=float(sv.time);
        committing=true; PR_ExecuteProgram(t->v.touch); committing=false;
    });
}
extern "C" int Q1_State(q1_state_t *out) {
    if(!loaded || !out) return 0;
    *out=stats; out->time=float(sv.time); out->entities=sv.num_edicts;
    out->flags=word(g.serverflags); out->skill=cfg.skill; out->keys=sharedKeys;
    out->kills=word(g.killed_monsters); out->monsters=word(g.total_monsters);
    out->secrets=word(g.found_secrets); out->totalSecrets=word(g.total_secrets); return 1;
}
extern "C" float Q1_MoverWait(int id) {
    if(!loaded || id<=0 || id>=sv.num_edicts || pool[id].free)return 0;
    const auto &v=pool[id].v;
    if(v.movetype!=MOVETYPE_PUSH || v.nextthink<=v.ltime)return 0;
    return v.nextthink-v.ltime;
}
extern "C" int Q1_Entity(int id,q1_entity_t *out) {
    if(!loaded || !out || id<0 || id>=sv.num_edicts || pool[id].free ||
       (id>0 && id<=svs.maxclients && !activeSeat(id-1))) return 0;
    auto &e=pool[id]; auto &v=e.v;
    *out={}; out->id=id; out->ref=EDICT_TO_PROG(&e); out->source=e.source;
    out->model=word(v.modelindex); out->frame=word(v.frame); out->skin=word(v.skin);
    out->flags=word(v.flags); out->effects=word(v.effects); out->solid=word(v.solid);
    out->move=word(v.movetype); out->owner=v.owner;
    VectorCopy(v.origin,out->origin); VectorCopy(v.angles,out->angles);
    VectorCopy(v.velocity,out->velocity); VectorCopy(v.mins,out->mins); VectorCopy(v.maxs,out->maxs);
    out->health=v.health; out->damageable=v.takedamage; out->nextthink=v.nextthink;
    return guard([&]{
        out->classname=PR_GetString(v.classname); out->name=PR_GetString(v.model);
        out->target=PR_GetString(v.target); out->targetname=PR_GetString(v.targetname);
        out->destination=PR_GetString(fieldInt(&e,"map"));
    });
}
extern "C" int Q1_Player(int seat,q1_player_t *out) {
    if(!activeSeat(seat) || !out) return 0;
    auto &v=pool[seat+1].v;
    *out={}; out->active=1; out->bot=svs.clients[seat].bot; out->dead=word(v.deadflag); out->water=word(v.waterlevel);
    out->health=v.health; out->armor=v.armorvalue; out->items=word(v.items); out->weapon=word(v.weapon);
    out->currentAmmo=v.currentammo; out->frags=v.frags; out->weaponFrame=word(v.weaponframe);
    out->ammo[0]=v.ammo_shells; out->ammo[1]=v.ammo_nails; out->ammo[2]=v.ammo_rockets; out->ammo[3]=v.ammo_cells;
    VectorCopy(v.view_ofs,out->view); VectorCopy(v.punchangle,out->punch);
    out->fixangle=word(v.fixangle); VectorCopy(v.fixangle?v.angles:v.v_angle,out->angles);
    return guard([&]{ if(v.weaponmodel) out->weaponModel=modelIndex(PR_GetString(v.weaponmodel)); });
}
extern "C" int Q1_AirRemaining(int seat,float *seconds) {
    if(!seconds || !activeSeat(seat))return 0;
    auto *air=GetEdictFieldValue(pool+seat+1,"air_finished");
    if(!air || !std::isfinite(air->_float) || air->_float<=0)return 0;
    *seconds=air->_float-float(sv.time);
    return 1;
}
extern "C" int Q1_AckView(int seat) {
    if(!activeSeat(seat)) return 0;
    auto &v=pool[seat+1].v;
    if(v.fixangle) {
        VectorCopy(v.angles,svs.clients[seat].input.angles);
        VectorCopy(v.angles,v.v_angle);
        v.fixangle=0;
    }
    return 1;
}
extern "C" const char *Q1_Model(int id) { return loaded && unsigned(id)<modelNames.size()?modelNames[id].c_str():""; }
extern "C" const char *Q1_Light(int id) { return loaded && unsigned(id)<lights.size()?lights[id].c_str():""; }
extern "C" int Q1_Event(q1_event_t *out) {
    if(!out || events.empty()) return 0;
    *out=events.front(); events.pop_front(); return 1;
}
extern "C" int Q1_Trace(const float *a,const float *b,const float *mi,const float *ma,int ignore,int worldOnly,q1_trace_t *out) {
    if(!loaded || !a || !b || !mi || !ma || !out || ignore>=sv.num_edicts) return 0;
    return guard([&]{
        vec3_t start,end,mins,maxs;
        VectorCopy(a,start); VectorCopy(b,end); VectorCopy(mi,mins); VectorCopy(ma,maxs);
        auto t=worldOnly==2?SV_ClipMoveToEntity(pool,start,mins,maxs,end):
            SV_Move(start,mins,maxs,end,worldOnly?MOVE_NOMONSTERS:MOVE_NORMAL,ignore>=0?pool+ignore:nullptr);
        out->hit=t.ent?idOf(t.ent):-1; out->fraction=t.fraction;
        out->allsolid=t.allsolid; out->startsolid=t.startsolid;
        VectorCopy(t.endpos,out->end); VectorCopy(t.plane.normal,out->normal);
        out->contents=SV_PointContents(t.endpos);
    });
}
