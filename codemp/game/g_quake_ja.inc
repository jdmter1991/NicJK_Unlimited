/* GPL-2.0. Native player, lightsaber and Force adapter. Included in g_quake.c.
 * Pmove is the sole walk integrator for a live native pawn. The VM owns
 * doors, monster logic, player health, pickups, triggers and level exits. */
static int jediSpawnSlot=-1;
int GQ_Jedi(void) { return qs.active && qs.party.game.rules!=Q1_CLASSIC; }
int GQ_Hybrid(void) { return qs.active && qs.party.game.rules==Q1_HYBRID; }
int GQ_Campaign(void) { return qs.active && campaign(); }
static int controlled(int slot) {
    return slot>=0 && slot<level.maxclients && qs.slots[slot].state==Q1_PLAY &&
        owner(qs.slots[slot].seat)==slot;
}
int GQ_Ally(int a,int b) {
    if (!GQ_Jedi() || !controlled(a) || !controlled(b)) return 0;
    return qs.party.game.mode==Q1_COOP ||
        (qs.party.game.mode==Q1_TDM && !((qs.slots[a].seat^qs.slots[b].seat)&1));
}
int GQ_NativeSpawn(int slot) { return GQ_Jedi() && slot==jediSpawnSlot; }
int GQ_Freeze(int slot) {
    if (!qs.active || slot<0 || slot>=level.maxclients) return 0;
    if (!GQ_Jedi() || !controlled(slot) || qs.err || qs.moving || qs.paused || qs.world.pending ||
        qs.world.intermission || qs.player[qs.slots[slot].seat].dead) return 1;
    return 0;
}
static void jaLocation(int seat,vec3_t origin) {
    VectorScale(qs.ed[seat+1].origin,qs.bank.scale,origin);
    origin[2]+=24.f*(1.f-qs.bank.scale);
}
void GQ_SpawnPose(int slot,vec3_t origin,vec3_t angles) {
    int seat=qs.slots[slot].seat;
    jaLocation(seat,origin);
    VectorCopy(qs.player[seat].angles,angles);
}
static void jaForceLevel(playerState_t *ps,int power,int value) {
    if (g_forcePowerDisable.integer&(1<<power)) return;
    if (ps->fd.forcePowerLevel[power]<value) ps->fd.forcePowerLevel[power]=value;
    ps->fd.forcePowerBaseLevel[power]=ps->fd.forcePowerLevel[power];
    ps->fd.forcePowersKnown|=1<<power;
}
void GQ_Equip(int slot) {
    gentity_t *ent=&g_entities[slot];
    playerState_t *ps=&ent->client->ps;
    int i,seat=qs.slots[slot].seat;
    q1_player_t *p=&qs.player[seat];
    static const int powers[]={FP_LEVITATION,FP_PUSH,FP_PULL,FP_SPEED,FP_LIGHTNING,FP_GRIP,FP_HEAL,FP_PROTECT,FP_SEE};
    if (campaign() && setting("g_quakeForcePreset",1,0,1)) {
        for (i=0;i<ARRAY_LEN(powers);i++) jaForceLevel(ps,powers[i],2);
        jaForceLevel(ps,FP_SABER_OFFENSE,3);
        jaForceLevel(ps,FP_SABER_DEFENSE,3);
        jaForceLevel(ps,FP_SABERTHROW,3);
    }
    if (ps->fd.forcePowerLevel[FP_SABER_OFFENSE] && !(g_weaponDisable.integer&(1<<WP_SABER))) {
        if (campaign() && setting("g_quakeSaberOnly",1,0,1)) ps->stats[STAT_WEAPONS]=0;
        ps->stats[STAT_WEAPONS]|=1<<WP_SABER;
        ps->weapon=WP_SABER;
        ps->saberHolstered=0;
        if (ps->fd.saberAnimLevel<=SS_NONE)
            ps->fd.saberAnimLevel=ps->fd.saberAnimLevelBase=ps->fd.saberDrawAnimLevel=SS_MEDIUM;
    }
    ps->stats[STAT_HEALTH]=ent->health=(int)p->health;
    ps->stats[STAT_ARMOR]=(int)p->armor;
    ps->stats[STAT_MAX_HEALTH]=100;
    ps->fd.forcePower=ps->fd.forcePowerMax>0?ps->fd.forcePowerMax:100;
    ps->eFlags&=~EF_INVULNERABLE;
    ent->client->invulnerableTimer=0;
}
static int jaTimedPower(int id) {
    return id==FP_SPEED || id==FP_PROTECT || id==FP_ABSORB || id==FP_SEE || id==FP_RAGE;
}
static void jaCapture(int seat,int travel) {
    int i,slot=owner(seat);
    q1_loadout_t *s=&qs.gear.seat[seat];
    playerState_t *ps;
    if (!GQ_Jedi() || slot<0 || !controlled(slot) || !g_entities[slot].client) return;
    ps=&g_entities[slot].client->ps;
    memset(s,0,sizeof *s);
    if (!qs.player[seat].active || qs.player[seat].dead) return;
    s->member=qs.party.members[seat].id;
    s->style=Com_Clampi(0,63,ps->fd.saberAnimLevel);
    s->holster=Com_Clampi(0,2,ps->saberHolstered);
    s->selected=Com_Clampi(0,NUM_FORCE_POWERS-1,ps->fd.forcePowerSelected);
    s->force=Com_Clampi(0,10000,ps->fd.forcePower);
    s->regen=Com_Clampi(0,600000,ps->fd.forcePowerRegenDebounceTime-level.time);
    s->owned=ps->stats[STAT_WEAPONS];
    s->weapon=Com_Clampi(0,255,ps->weapon);
    s->weaponTime=travel?0:Com_Clampi(0,600000,ps->weaponTime);
    s->block=travel?0:Com_Clampi(0,10000,ps->saberBlockTime-level.time);
    for (i=0;i<NUM_FORCE_POWERS && i<32;i++) {
        s->rank[i]=Com_Clampi(0,3,ps->fd.forcePowerLevel[i]);
        if (jaTimedPower(i) && (ps->fd.forcePowersActive&(1<<i)))
            s->duration[i]=Com_Clampi(0,3600000,ps->fd.forcePowerDuration[i]-level.time);
        s->cooldown[i]=Com_Clampi(0,3600000,ps->fd.forcePowerDebounce[i]-level.time);
    }
    for (i=0;i<MAX_AMMO && i<32;i++) s->ammo[i]=Com_Clampi(0,100000,ps->ammo[i]);
}
static void jaRecord(int travel) {
    int i;
    if (!GQ_Jedi()) return;
    for (i=0;i<cap();i++) if (onSeat(i)) jaCapture(i,travel);
}
static void jaRestore(int slot,int seat) {
    q1_loadout_t *s=&qs.gear.seat[seat];
    playerState_t *ps=&g_entities[slot].client->ps;
    int i;
    if (!s->member || s->member!=qs.party.members[seat].id || qs.player[seat].dead) return;
    for (i=0;i<NUM_FORCE_POWERS && i<32;i++) {
        if (s->rank[i] && s->rank[i]<=3 && !(g_forcePowerDisable.integer&(1<<i))) {
            ps->fd.forcePowerLevel[i]=ps->fd.forcePowerBaseLevel[i]=s->rank[i];
            ps->fd.forcePowersKnown|=1<<i;
        }
        if (jaTimedPower(i) && s->duration[i]>0 && ps->fd.forcePowerLevel[i]) {
            ps->fd.forcePowerDuration[i]=level.time+s->duration[i];
            ps->fd.forcePowersActive|=1<<i;
        }
        ps->fd.forcePowerDebounce[i]=s->cooldown[i]?level.time+s->cooldown[i]:0;
    }
    ps->fd.forcePower=Com_Clampi(0,ps->fd.forcePowerMax>0?ps->fd.forcePowerMax:100,s->force);
    ps->fd.forcePowerRegenDebounceTime=level.time+s->regen;
    if (s->selected<NUM_FORCE_POWERS && ps->fd.forcePowerLevel[s->selected]) ps->fd.forcePowerSelected=s->selected;
    if (ps->weapon==WP_SABER) {
        ps->saberHolstered=s->holster;
        if (s->style>SS_NONE && s->style<=SS_STRONG && s->style<=ps->fd.forcePowerLevel[FP_SABER_OFFENSE] &&
            ps->fd.saberAnimLevel<=SS_STRONG)
            ps->fd.saberAnimLevel=ps->fd.saberAnimLevelBase=ps->fd.saberDrawAnimLevel=s->style;
    }
    if (!setting("g_quakeSaberOnly",1,0,1)) {
        int mask=s->owned&~g_weaponDisable.integer&((1<<WP_NUM_PLAYER_WEAPONS)-1);
        ps->stats[STAT_WEAPONS]|=mask;
        if (s->weapon>WP_NONE && s->weapon<WP_NUM_PLAYER_WEAPONS && (mask&(1<<s->weapon))) ps->weapon=s->weapon;
        for (i=0;i<MAX_AMMO && i<32;i++) ps->ammo[i]=s->ammo[i];
    }
    ps->saberBlockTime=s->block?level.time+s->block:0;
    ps->weaponTime=s->weaponTime;
    trap->Print("Q1 JA restored member=%d force=%d style=%d saber=%d\n",s->member,ps->fd.forcePower,
        ps->fd.saberAnimLevel,ps->saberHolstered);
}
static void jaSpawn(int slot) {
    int seat=qs.slots[slot].seat;
    gentity_t *ent=&g_entities[slot];
    playerState_t *ps=&ent->client->ps;
    if (jediSpawnSlot!=-1 || !controlled(slot)) return;
    jediSpawnSlot=slot;
    qs.slots[slot].gripRef=0;
    ent->r.svFlags&=~SVF_NOCLIENT;
    ent->client->sess.spectatorState=SPECTATOR_NOT;
    ent->client->sess.sessionTeam=TEAM_FREE;
    ps->persistant[PERS_TEAM]=TEAM_FREE;
    ClientSpawn(ent);
    jediSpawnSlot=-1;
    if (qs.slots[slot].wasDead) memset(&qs.gear.seat[seat],0,sizeof(q1_loadout_t));
    else jaRestore(slot,seat);
    qs.slots[slot].wasDead=qs.player[seat].dead;
    qs.slots[slot].lastHealth=(int)qs.player[seat].health;
    qs.slots[slot].reset=1;
    trap->Print("Q1 JA spawn slot=%d member=%d weapon=%d saber=%d style=%d force=%x level=%d model=%d\n",
        slot,qs.party.members[seat].id,ps->weapon,ps->saberEntityNum,ps->fd.saberAnimLevel,
        ps->fd.forcePowersKnown,ps->fd.forcePowerLevel[FP_SABER_OFFENSE],ent->ghoul2!=NULL);
}
void GQ_PreMove(int slot) {
    playerState_t *ps;
    if (!GQ_Jedi() || !controlled(slot)) return;
    ps=&g_entities[slot].client->ps;
    if (Q1_Gravity()!=800.f || qs.bank.scale!=1.f)
        ps->gravity=(int)(Q1_Gravity()*qs.bank.scale+.5f);
}
static int jaProxyRef(int number) {
    gentity_t *a;
    if (number<MAX_CLIENTS || number>=level.num_entities) return 0;
    a=&g_entities[number];
    return a->inuse && a->s.generic1==Q1_PRESENT && a->s.eType==ET_GENERAL &&
        a->classname && !strcmp(a->classname,"q1_proxy")?a->s.constantLight:0;
}
static void jaPose(int slot,int seat) {
    gentity_t *ent=&g_entities[slot];
    playerState_t *ps=&ent->client->ps;
    connection_t *c=&qs.slots[slot];
    q1_pose_t pose;
    if (c->reset || c->wasDead || qs.world.intermission || qs.world.pending) return;
    VectorScale(ps->origin,1.f/qs.bank.scale,pose.origin);
    pose.origin[2]+=24.f*(1.f-1.f/qs.bank.scale);
    VectorScale(ps->velocity,1.f/qs.bank.scale,pose.velocity);
    VectorCopy(ps->viewangles,pose.angles);
    pose.ground=ps->groundEntityNum==ENTITYNUM_NONE?-1:jaProxyRef(ps->groundEntityNum);
    pose.eye=(ps->viewheight+24.f)/qs.bank.scale-24.f;
    pose.heal=ent->health-c->lastHealth;
    c->lastHealth=ent->health;
    Q1_Pose(seat,&pose);
}
static void jaTouch(gentity_t *a,gentity_t *other,trace_t *trace) {
    int slot=other->s.number,ref=jaProxyRef(a->s.number);
    if (!ref || !controlled(slot) || !GQ_Jedi()) return;
    if (Q1_Impact(qs.slots[slot].seat,ref) && a->r.bmodel && setting("g_quakeDebug",0,0,2)>1)
        trap->Print("Q1 JA physical touch slot=%d ref=%d\n",slot,ref);
}
int GQ_Damage(int target,int attacker,int damage,int mod,const vec3_t direction) {
    int ref,seat;
    if (!GQ_Jedi()) return 0;
    ref=jaProxyRef(target);
    if (!ref && !controlled(target)) return 0;
    if (controlled(target)) {
        if (mod==MOD_FALLING || mod==MOD_WATER || mod==MOD_SLIME || mod==MOD_LAVA || mod==MOD_CRUSH) return 1;
        if (!controlled(attacker)) return 0;
        ref=qs.ed[qs.slots[target].seat+1].ref;
    }
    if (!controlled(attacker) || !ref || damage<=0) return 1;
    seat=qs.slots[attacker].seat;
    if (Q1_Strike(seat,ref,Q1_STRIKE,damage,direction)) {
        if (setting("g_quakeDebug",0,0,2)) trap->Print("Q1 JA hit seat=%d ref=%d mod=%d dmg=%d\n",seat,ref,mod,damage);
    }
    return 1;
}
/* The native Force implementations call these hooks after their own
 * eligibility, cooldown, distance, visibility and trace checks. A proxy
 * never acquires a made-up client record. */
int GQ_Lightning(int slot,int target,const vec3_t direction,int reduced) {
    if (!GQ_Jedi() || !jaProxyRef(target)) return 0;
    if (!GQ_Freeze(slot)) GQ_Damage(target,slot,reduced?1:Q_irand(1,2),MOD_FORCE_DARK,direction);
    return 1;
}
int GQ_GripBegin(int slot,int target) {
    connection_t *c;
    int ref,rank;
    playerState_t *ps;
    if (!GQ_Jedi() || GQ_Freeze(slot)) return 0;
    c=&qs.slots[slot];
    c->gripRef=0;
    ref=jaProxyRef(target);
    if (!ref) return 0;
    ps=&g_entities[slot].client->ps;
    rank=ps->fd.forcePowerLevel[FP_GRIP];
    if (!rank || !Q1_Strike(c->seat,ref,Q1_GRIP,rank>1?95:0,vec3_origin)) return 0;
    c->gripRef=ref;
    c->gripUntil=level.time+(rank>1?3000:1600);
    c->gripPulse=level.time+500;
    c->gripZ=g_entities[target].r.currentOrigin[2]+(rank>1?48.f:0.f)*qs.bank.scale;
    ps->fd.forceGripEntityNum=target;
    ps->fd.forceGripDamageDebounceTime=0;
    ps->forceHandExtend=HANDEXTEND_FORCE_HOLD;
    ps->forceHandExtendTime=c->gripUntil;
    if (setting("g_quakeDebug",0,0,2)) trap->Print("Q1 JA grip seat=%d ref=%d rank=%d\n",c->seat,ref,rank);
    return 1;
}
int GQ_GripTick(int slot) {
    connection_t *c;
    playerState_t *ps;
    int i,ref,seat,rank;
    vec3_t eye,dir,delta;
    if (!GQ_Jedi() || !controlled(slot) || !(c=&qs.slots[slot])->gripRef) return 0;
    ps=&g_entities[slot].client->ps;
    ref=c->gripRef;
    if (GQ_Freeze(slot) || level.time>=c->gripUntil ||
        jaProxyRef(ps->fd.forceGripEntityNum)!=ref) return -1;
    seat=c->seat;
    rank=ps->fd.forcePowerLevel[FP_GRIP];
    VectorAdd(qs.ed[seat+1].origin,qs.player[seat].view,eye);
    AngleVectors(ps->viewangles,dir,NULL,NULL);
    for (i=cap()+1;i<qs.world.entities;i++) if (qs.ed[i].ref==ref) {
        q1_entity_t *e=&qs.ed[i];
        float dz=c->gripZ/qs.bank.scale-e->origin[2];
        VectorSubtract(e->origin,eye,delta);
        if (!rank || e->health<=0 || VectorNormalize(delta)*qs.bank.scale>MAX_GRIP_DISTANCE ||
            DotProduct(delta,dir)<.55f || !clearShot(seat,eye,e->origin,i)) return -1;
        if (rank>1 && !Q1_Strike(seat,ref,Q1_GRIP,Com_Clampi(0,125,(int)(dz*4.f)+12),dir)) return -1;
        if (c->gripPulse<=level.time) {
            c->gripPulse=level.time+500;
            if (!Q1_Strike(seat,ref,Q1_STRIKE,2+rank,dir)) return -1;
        }
        return 1;
    }
    return -1;
}
static int jaFocus(int slot,float distance,vec3_t direction) {
    int seat=qs.slots[slot].seat;
    q1_trace_t tr;
    vec3_t eye,end,zero={0};
    playerState_t *ps=&g_entities[slot].client->ps;
    AngleVectors(ps->viewangles,direction,NULL,NULL);
    VectorAdd(qs.ed[seat+1].origin,qs.player[seat].view,eye);
    VectorMA(eye,distance,direction,end);
    if (!Q1_Trace(eye,end,zero,zero,seat+1,0,&tr) || tr.hit<=0 || tr.hit>=qs.world.entities) return 0;
    return qs.ed[tr.hit].ref;
}
void GQ_Force(int slot,int power) {
    vec3_t dir;
    int ref,seat,rank;
    if (!GQ_Jedi() || GQ_Freeze(slot) || (power!=FP_PULL && power!=FP_PUSH)) return;
    rank=g_entities[slot].client->ps.fd.forcePowerLevel[power];
    seat=qs.slots[slot].seat;
    ref=jaFocus(slot,256.f+rank*128.f,dir);
    if (ref && (Q1_Strike(seat,ref,power==FP_PUSH?Q1_FORCE_PUSH:Q1_PULL,100+95*rank,dir) ||
        Q1_Strike(seat,ref,Q1_USE,30,dir)) && setting("g_quakeDebug",0,0,2))
        trap->Print("Q1 JA force seat=%d ref=%d power=%d rank=%d\n",seat,ref,power,rank);
}
static void jaInteract(int slot,int seat,usercmd_t *cmd) {
    connection_t *c=&qs.slots[slot];
    playerState_t *ps=&g_entities[slot].client->ps;
    vec3_t dir;
    if (GQ_Freeze(slot)) return;
    if ((cmd->buttons&BUTTON_USE) && c->useAfter<=level.time) {
        // The local program decides whether a hit can operate the target.
        // Never call a generic target chain or a key door's use function.
        int ref=jaFocus(slot,2048.f,dir);
        if (ref && Q1_Strike(seat,ref,Q1_USE,30,dir)) {
            c->useAfter=level.time+500;
            if (setting("g_quakeDebug",0,0,2)) trap->Print("Q1 JA control seat=%d ref=%d\n",seat,ref);
        }
    }
    if (ps->weapon==WP_SABER && !ps->saberHolstered && !ps->saberInFlight &&
        (cmd->buttons&BUTTON_BLOCK) && ps->fd.forcePowerLevel[FP_SABER_DEFENSE]>0) {
        int i;
        vec3_t eye;
        VectorAdd(qs.ed[seat+1].origin,qs.player[seat].view,eye);
        AngleVectors(ps->viewangles,dir,NULL,NULL);
        for (i=cap()+1;i<qs.world.entities;i++) {
            q1_entity_t *e=&qs.ed[i];
            vec3_t d;
            if (!e->ref || e->move!=9 || !e->model) continue;
            VectorSubtract(e->origin,eye,d);
            if (VectorNormalize(d)>64.f || DotProduct(dir,d)<.35f || DotProduct(e->velocity,d)>=0) continue;
            if (clearShot(seat,eye,e->origin,i) && Q1_Strike(seat,e->ref,Q1_REFLECT,0,dir))
                trap->Print("Q1 JA deflected missile seat=%d ref=%d\n",seat,e->ref);
        }
    }
}
static void jaBot(int slot,int seat,q1_usercmd_t *input) {
    gclient_t *cl=g_entities[slot].client;
    usercmd_t *cmd=&cl->pers.cmd;
    int i;
    memset(cmd,0,sizeof *cmd);
    cmd->serverTime=cl->lastCmdTime=level.time;
    cmd->weapon=WP_SABER;
    cmd->forwardmove=(signed char)Com_Clampi(-127,127,(int)(input->forward*.4f));
    cmd->rightmove=(signed char)Com_Clampi(-127,127,(int)(input->side*.4f));
    cmd->upmove=input->jump || input->up>0?127:input->up<0?-127:0;
    if (input->attack) cmd->buttons|=BUTTON_ATTACK;
    if (input->impulse==101) cmd->buttons|=BUTTON_FORCE_LIGHTNING;
    else if (input->impulse==102) cmd->buttons|=BUTTON_USE;
    for (i=0;i<3;i++) cmd->angles[i]=(ANGLE2SHORT(input->angles[i])-cl->ps.delta_angles[i])&65535;
}
static void jaFeedback(int slot,int seat) {
    connection_t *c=&qs.slots[slot];
    gentity_t *ent=&g_entities[slot];
    gclient_t *cl=ent->client;
    playerState_t *ps=&cl->ps;
    q1_player_t *p=&qs.player[seat];
    q1_entity_t *e=&qs.ed[seat+1];
    vec3_t dest;
    if (!p->active || !e->ref) return;
    if (c->wasDead && !p->dead && !qs.world.intermission) jaSpawn(slot);
    if (c->reset || qs.world.intermission) {
        SetClientViewAngle(ent,p->angles);
        ps->eFlags^=EF_TELEPORT_BIT;
        c->reset=0;
    }
    jaLocation(seat,dest);
    if (GQ_Hybrid()) ps->groundEntityNum=(e->flags&512)?ENTITYNUM_WORLD:ENTITYNUM_NONE;
    VectorCopy(dest,ps->origin);
    VectorScale(e->velocity,qs.bank.scale,ps->velocity);
    VectorCopy(dest,ent->r.currentOrigin);
    if (p->health<c->lastHealth && !p->dead) {
        cl->damage_blood+=c->lastHealth-(int)p->health;
        cl->damage_fromWorld=qtrue;
    }
    ent->health=c->lastHealth=ps->stats[STAT_HEALTH]=(int)p->health;
    ps->stats[STAT_ARMOR]=(int)p->armor;
    ps->persistant[PERS_SCORE]=(int)p->frags;
    if (qs.world.intermission) ps->pm_type=PM_INTERMISSION;
    else if (p->dead) {
        ps->pm_type=PM_DEAD;
        ps->eFlags|=EF_DEAD;
        if (!c->wasDead) G_SetAnim(ent,NULL,SETANIM_BOTH,BOTH_DEATH1,SETANIM_FLAG_OVERRIDE|SETANIM_FLAG_HOLD,0);
    } else if (qs.world.pending) ps->pm_type=PM_FREEZE;
    else if (ps->pm_type==PM_FREEZE || ps->pm_type==PM_INTERMISSION) ps->pm_type=PM_NORMAL;
    c->wasDead=p->dead;
    if (qs.party.game.mode==Q1_COOP && !qs.party.game.blocking) ent->r.contents=0;
    if (p->dead || qs.world.intermission || qs.world.pending) {
        BG_PlayerStateToEntityState(ps,&ent->s,qtrue);
        ps->commandTime=cl->pers.cmd.serverTime;
    }
    trap->LinkEntity((sharedEntity_t *)ent);
}
static void jaProxy(gentity_t *a,q1_entity_t *e,int model) {
    int solid=e->solid>=2;
    a->touch=solid?jaTouch:NULL;
    a->takedamage=e->damageable && e->health>0;
    a->health=(int)e->health;
    a->r.ownerNum=ENTITYNUM_NONE;
    a->r.bmodel=qfalse;
    if (model>Q1_INLINE && solid && e->solid==4) {
        // Engine traces require the real inline BSP index. cgame restores
        // the private render index only when drawing a marked bmodel.
        a->s.modelindex=model-Q1_INLINE;
        a->r.bmodel=qtrue;
        a->r.contents=CONTENTS_SOLID;
    } else if (solid) {
        a->r.contents=a->takedamage?CONTENTS_BODY:CONTENTS_SOLID;
    } else if (a->takedamage) {
        // A shootable relay can receive traces without obstructing Pmove.
        a->r.contents=CONTENTS_SHOTCLIP;
    }
}
static void sessionStatus(void) {
    char controllers[MAX_CLIENTS+1],state[MAX_STRING_CHARS],crew[Q1_SEATS*4+1];
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdef";
    int i;
    crew[0]=0;
    for (i=0;i<level.maxclients;i++) {
        connection_t *c=&qs.slots[i];
        controllers[i]=controlled(i)?alphabet[c->seat]:'-';
        if (controlled(i) && qs.party.game.mode==Q1_COOP) {
            /* Slot index and player names already exist in the normal
             * client configstrings. Send only role, ready state and HP. */
            Com_sprintf(crew+4*i,5,"%c%03d",c->bot?'B':c->ready?'R':'P',
                Com_Clampi(0,999,(int)qs.player[c->seat].health));
        } else memcpy(crew+4*i,"-000",4);
    }
    controllers[level.maxclients]=0;
    crew[4*level.maxclients]=0;
    Com_sprintf(state,sizeof state,"Q1V1 %s %s %d %d %d %d %d %d %d %d %d %d %s %s",
        qs.bank.alias,qs.bank.hash,qs.party.game.mode,qs.party.game.rules,cap(),qs.epoch,
        qs.party.game.mode==Q1_SOLO?(qs.player[0].items&393216):qs.world.keys,qs.world.kills,
        qs.world.monsters,qs.world.secrets,qs.world.totalSecrets,qs.world.flags,controllers,
        qs.party.game.mode==Q1_COOP?crew:"-");
    if (strcmp(qs.status,state)) {
        Q_strncpyz(qs.status,state,sizeof qs.status);
        trap->SetConfigstring(CS_QUAKE_LOCAL,state);
    }
}

