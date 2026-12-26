// Compiled only in local QA copies. Never invoke a map target or an ICARUS
// script here. Movement through a volume and a button press use usercmd.
#include <stdio.h>
#ifdef SP_GAME
#define QA_MAP level.mapname
#define QA_PRINT gi.Printf
#define QA_HOSTILE TEAM_ENEMY
#define QA_TRACE(t,a,b,c,d,mask) gi.trace(t,a,b,c,d,0,mask,(EG2_Collision)0,0)
#else
#define QA_MAP (level.rawmapname + 5)
#define QA_PRINT Com_Printf
#define QA_HOSTILE NPCTEAM_ENEMY
#define QA_TRACE(t,a,b,c,d,mask) trap->Trace(t,a,b,c,d,0,mask,qfalse,0,0)
#endif
typedef struct {int id,kind;vec3_t lo,hi;} TriggerGoal;
static TriggerGoal goals[128];

// Record actual named actors at an approach and at camera entry. This is
// diagnostic only. Never create an actor to satisfy an ICARUS reference.
static void Trigger_Cast(const char *event,int id){
 int count=0;
 for(int i=1;i<ENTITYNUM_WORLD;i++){
  gentity_t *a=&g_entities[i];
  if(!a->inuse||!a->client||!a->NPC)continue;
  const char *name=a->script_targetname?a->script_targetname:a->targetname;
  if(!name||!*name)continue;
  float *p=a->client->ps.origin;
  QA_PRINT("SPEED_ACTOR %s %d %s %d %d %d %d %.1f %.1f %.1f %s\n",QA_MAP,level.time,event,id,i,a->health,a->client->ps.weapon,p[0],p[1],p[2],name);
  count++;
 }
 QA_PRINT("SPEED_CAST %s %d %s %d %d\n",QA_MAP,level.time,event,id,count);
}

static gentity_t *Trigger_Mount(gentity_t *ent){
#ifdef SP_GAME
 int v=ent->s.m_iVehicleNum;
#else
 int v=ent->client->ps.m_iVehicleNum;
#endif
 if(v<=0||v>=ENTITYNUM_WORLD)return NULL;
 gentity_t *mount=&g_entities[v];
 return mount->inuse&&mount->client&&mount->m_pVehicle&&mount->client->NPC_class==CLASS_VEHICLE?mount:NULL;
}

static int Trigger_Land(gentity_t *ent,TriggerGoal *g,vec3_t aim){
 vec3_t lo={-16,-16,-24},hi={16,16,40},p,q,spot,angle,target;
 gentity_t *mount=Trigger_Mount(ent);
 if(mount){
#ifdef SP_GAME
  VectorCopy(mount->mins,lo);VectorCopy(mount->maxs,hi);
#else
  VectorCopy(mount->r.mins,lo);VectorCopy(mount->r.maxs,hi);
#endif
 }
 float best=-1e9f;
 int found=0;
 int use=g->kind==1||g->kind==4||g->kind==11||g->kind==12;
 for(int k=0;k<3;k++)aim[k]=(g->lo[k]+g->hi[k])*.5f;
 // Try the four approaches at different heights, then inside the volume
 // as a labelled fallback. Avoid embedded positions and occupied hulls.
 // Only widen the search after the normal approaches all fail. Doors
 // and breakables can have overhangs or be recessed beyond the floor.
 for(int pass=0;pass<2&&!found;pass++)
 for(int i=0;i<(use?4:5);i++)for(int j=0;j<3;j++)for(int h=0;h<3;h++)for(int ring=0;ring<(i<4?3:1);ring++){
  trace_t floor,check,walk;
  int axis=i/2,side=i%2?1:-1;
  VectorCopy(aim,p);
  if(i<4){
   float margin=use?(ring==0?40:ring==1?56:76):(ring==0?48:ring==1?72:96);
   if(pass&&g->kind==4)margin=112+ring*72;
   if(g->kind==11&&!Q_stricmp(QA_MAP,"t3_rift")){
    if(i!=(g->id==256?1:0)||j!=1)continue;
    margin=ring==0?95:ring==1?88:76;
   }
   if(g->kind==12&&!Q_stricmp(QA_MAP,"vjun2")&&ring==2)margin=76;
   p[axis]=(side<0?g->lo[axis]:g->hi[axis])+margin*side;
   p[1-axis]+=(j-1)*(use?margin*.8f:.27f*(g->hi[1-axis]-g->lo[1-axis]));
  }
  p[2]=(h==0?g->lo[2]+48:h==1?aim[2]+4:g->hi[2]+32);
  if(pass)p[2]=(h==0?aim[2]+48:h==1?g->hi[2]-48:g->lo[2]+92);
  if(mount)p[2]+=100;
   if(i==4&&g->kind==14)p[2]+=64;
  VectorCopy(p,q);q[2]=g->lo[2]-172;
  QA_TRACE(&floor,p,lo,hi,q,MASK_PLAYERSOLID);
  if(floor.startsolid||floor.allsolid||floor.fraction>=1||floor.plane.normal[2]<.55f)continue;
  VectorCopy(floor.endpos,p);p[2]+=mount?60:2;
  if(!use&&(p[2]+36<g->lo[2]||p[2]-(g->kind==14?48:20)>g->hi[2]))continue;
  if(use&&fabsf(p[2]+ent->client->ps.viewheight-aim[2])>(g->kind==4?110:74))continue;
  VectorCopy(p,q);q[2]+=3;
  QA_TRACE(&check,p,lo,hi,q,MASK_PLAYERSOLID);
  if(check.startsolid||check.allsolid||check.fraction<1)continue;
  int occupied=0;
  for(int n=1;n<ENTITYNUM_WORLD;n++){
   gentity_t *a=&g_entities[n];
   if(!a->inuse||!a->client)continue;
   vec3_t d;VectorSubtract(a->client->ps.origin,p,d);
   if(fabsf(d[0])<50&&fabsf(d[1])<50&&fabsf(d[2])<84){occupied=1;break;}
  }
  if(occupied)continue;
  VectorCopy(p,q);
  if(i<4)q[axis]-=(use?40:66+24*ring)*side;
  QA_TRACE(&walk,p,lo,hi,q,MASK_PLAYERSOLID);
  float score=(i==4?-600:0)+walk.fraction*120-fabsf(p[2]-(use?aim[2]-24:g->lo[2]+30))*.35f
   -fabsf((float)(j-1))*5-Distance(p,ent->client->ps.origin)*.001f-ring*25;
  // Prefer a straight, in-range switch press over walking onto its model.
  if(use&&(ring||j!=1))score-=200;
  if(i==4&&(mount||g->kind==5||g->kind==13||g->kind==14||(g->kind==6&&g->id==213&&!Q_stricmp(QA_MAP,"t2_dpred"))))score+=1000;
  if(!use&&i<4&&walk.fraction<.45f)continue;
  if(score<=best)continue;
  best=score;VectorCopy(p,spot);VectorCopy(q,target);found=i<4?1:2;
 }
 // Some triggers span open air. An explicit drop test permits a clear
 // hull inside the volume without a walkable landing. Gravity stays on.
 if(!found&&g->kind==7&&!mount){
  for(int z=0;z<4;z++)for(int x=-2;x<=2;x++)for(int y=-2;y<=2;y++){
   trace_t freeHull,down;
   p[0]=aim[0]+x*.19f*(g->hi[0]-g->lo[0]);p[1]=aim[1]+y*.19f*(g->hi[1]-g->lo[1]);
   p[2]=g->hi[2]-(z+.5f)*.25f*(g->hi[2]-g->lo[2]);
   VectorCopy(p,q);q[2]+=3;
   QA_TRACE(&freeHull,p,lo,hi,q,MASK_PLAYERSOLID);
   if(freeHull.startsolid||freeHull.allsolid||freeHull.fraction<1)continue;
   int busy=0;
   for(int a=1;a<ENTITYNUM_WORLD;a++){
    gentity_t *other=&g_entities[a];vec3_t d;
    if(!other->inuse||!other->client)continue;
    VectorSubtract(other->client->ps.origin,p,d);
    if(fabsf(d[0])<50&&fabsf(d[1])<50&&fabsf(d[2])<84){busy=1;break;}
   }
   if(busy)continue;
   VectorCopy(p,q);q[2]-=768;
   QA_TRACE(&down,p,lo,hi,q,MASK_PLAYERSOLID);
   float score=-down.fraction*100-(x*x+y*y)*.5f-z;
   if(score>best){best=score;VectorCopy(p,spot);found=3;}
  }
 }
 if(!found)return 0;
 if(!use&&found==1){aim[0]=target[0];aim[1]=target[1];}
 VectorClear(angle);
 angle[YAW]=atan2f(aim[1]-spot[1],aim[0]-spot[0])*57.29578f;
 if(mount){
  // The vehicle's own next rider update relocates its driver. Do not
  // KillBox the rider or leave it detached from the vehicle.
  G_SetOrigin(mount,spot);
  VectorCopy(spot,mount->client->ps.origin);VectorClear(mount->client->ps.velocity);
  mount->client->ps.speed=0;
  mount->client->ps.eFlags^=EF_TELEPORT_BIT;
  VectorCopy(angle,mount->m_pVehicle->m_vOrientation);
#ifdef SP_GAME
  gi.linkentity(mount);
#else
  trap->LinkEntity((sharedEntity_t *)mount);
#endif
  QA_PRINT("SPEED_MOUNT %s %d %d %d %.1f %.1f %.1f\n",QA_MAP,level.time,g->id,mount->s.number,spot[0],spot[1],spot[2]);
  return found;
 }
#ifdef SP_GAME
 TeleportPlayer(ent,spot,angle);
#else
 TeleportPlayer(ent,spot,angle,1);
#endif
 return found;
}

// An upper platform leaves little room for the default melee approach.
// Keep a clear firing lane and use normal blaster inputs against the named
// retreat or finale actor. Neither combat state nor script state is changed.
static void Trigger_Rax(gentity_t *ent,usercmd_t *cmd,int id){
 playerState_t *ps=&ent->client->ps;
 vec3_t eye,d;VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;
 const char *role=id==213?"rax2":"npc_rax";
 for(int i=1;i<ENTITYNUM_WORLD;i++){
  gentity_t *u=&g_entities[i];
  if(!u->inuse||!u->NPC||!u->client||u->health<=0)continue;
  const char *name=u->script_targetname?u->script_targetname:u->targetname;
  if(!name||Q_stricmp(name,role))continue;
  vec3_t aim;trace_t tr;
  VectorCopy(u->client->ps.origin,aim);aim[2]+=9;
  QA_TRACE(&tr,eye,NULL,NULL,aim,MASK_SHOT);
  VectorSubtract(aim,eye,d);
  float flat=sqrtf(d[0]*d[0]+d[1]*d[1]);
  cmd->angles[YAW]=ANGLE2SHORT(atan2f(d[1],d[0])*57.29578f)-ps->delta_angles[YAW];
  cmd->angles[PITCH]=ANGLE2SHORT(-atan2f(d[2],flat)*57.29578f)-ps->delta_angles[PITCH];
  cmd->forwardmove=flat>330?70:flat<105?-60:0;
  cmd->rightmove=tr.fraction<1&&tr.entityNum!=i?((level.time/900)%2?62:-62):0;
  if(tr.fraction>=1||tr.entityNum==i)cmd->buttons|=ps->weapon==WP_BLASTER?BUTTON_ALT_ATTACK:BUTTON_ATTACK;
  if(level.time%500<50)QA_PRINT("QA_RAX %d %d %d %d %.1f %d %d %d %d\n",level.time,id,i,u->health,flat,tr.entityNum,ps->weapon,ps->weaponTime,cmd->buttons);
  return;
 }
}

static void Trigger_Fight(gentity_t *ent,usercmd_t *cmd,int restrictTo){
 playerState_t *ps=&ent->client->ps;
 vec3_t eye,d;VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;
 float reach=850;int target=0;
 for(int i=1;i<ENTITYNUM_WORLD;i++){
  gentity_t *other=&g_entities[i];trace_t tr;
  if(restrictTo>0&&i!=restrictTo)continue;
  if(!other->inuse||!other->client||other->health<1||!other->takedamage)continue;
  if(other->client->playerTeam!=QA_HOSTILE&&other->enemy!=ent)continue;
  float dist=Distance(eye,other->client->ps.origin);if(dist>=reach)continue;
  QA_TRACE(&tr,eye,NULL,NULL,other->client->ps.origin,MASK_SHOT);
  if(tr.fraction<1&&tr.entityNum!=i)continue;
  target=i;reach=dist;
 }
 if(!target)return;
 if(level.time%1000<50)QA_PRINT("SPEED_ENGAGE %s %d %d %d\n",QA_MAP,level.time,target,g_entities[target].health);
 VectorSubtract(g_entities[target].client->ps.origin,eye,d);
 cmd->angles[YAW]=ANGLE2SHORT(atan2f(d[1],d[0])*57.29578f)-ps->delta_angles[YAW];
 cmd->angles[PITCH]=ANGLE2SHORT(-atan2f(d[2]+12,sqrtf(d[0]*d[0]+d[1]*d[1]))*57.29578f)-ps->delta_angles[PITCH];
 cmd->forwardmove=cmd->rightmove=0;
  // Keep the low target in front during moving saber swings. Use only
  // ordinary controls, including a retreat from point-blank bites.
  if(!Q_stricmp(QA_MAP,"yavin1b") && ps->weapon==WP_SABER){
   const char *role=g_entities[target].script_targetname?g_entities[target].script_targetname:g_entities[target].targetname;
   if(role&&(!Q_stricmp(role,"howler1")||!Q_stricmp(role,"howler2"))){
    static int nextReport;
    float flat=sqrtf(d[0]*d[0]+d[1]*d[1]);
    cmd->angles[PITCH]=ANGLE2SHORT(-atan2f(d[2],flat)*57.29578f)-ps->delta_angles[PITCH];
    cmd->forwardmove=flat>78?110:flat<50?-105:0;
    cmd->rightmove=flat<105?((level.time/1700)%2?100:-100):0;
    if(flat<118&&level.time%1100<950)cmd->buttons|=BUTTON_ATTACK;
    if(level.time>=nextReport||nextReport-level.time>200){
     QA_PRINT("QA_HOWL %d %d %d %d %.1f %d %d %d %d\n",level.time,ent->health,target,g_entities[target].health,flat,ps->saberMove,ps->weaponTime,ps->torsoAnim,cmd->buttons);
     nextReport=level.time+200;
    }
    return;
   }
  }
 if(reach>73)cmd->forwardmove=120;
 else if(reach<43)cmd->forwardmove=-80;
 else cmd->rightmove=(level.time/850)%2?65:-65;
 if(ps->weapon!=WP_SABER||(reach<135&&level.time%1275<1100))cmd->buttons|=BUTTON_ATTACK;
}

// After crossing the original trigger, approach living guards and enemies feeding
// the authored counters. Never set health, invoke a target or skip the fight.
static int Trigger_CounterFight(gentity_t *ent,usercmd_t *cmd,int id,int elapsed){
 static int nextHop,nextLog,prev,lastAlive,cleared,careStart,careCount,careEnd;
 static vec3_t returnPos;
 const char *group=id==582?"unlocklastdoor":id==730?"tuskin_counter":id==544?"end_cin":"locked_2";
 playerState_t *ps=&ent->client->ps;
 int count=0,target=0,priority=2;
 float best=1e9f;
 if(elapsed<1200){
  careStart=careCount=careEnd=nextHop=nextLog=prev=cleared=lastAlive=0;
  if((id==582||id==87||id==1218||id==331)&&elapsed>=400&&elapsed<450)cmd->generic_cmd=GENCMD_FORCE_PROTECT;
  return 0;
 }
 if(id==730&&!cleared&&elapsed<15500){
  for(int i=1;i<ENTITYNUM_WORLD;i++){
   gentity_t *u=&g_entities[i];
   if(!u->inuse||!u->NPC||!u->client||!u->targetname||Q_stricmp(u->targetname,"droid"))continue;
   vec3_t p,q,low={-16,-16,-24},high={16,16,40},angles={24,180,0};
   trace_t tr;
   VectorCopy(u->client->ps.origin,p);
   // Leave the droid a clear path to its first navigation goal.
   if(nextHop&&level.time-nextHop>=2200&&level.time-nextHop<9200){
    // The blocking cart is a Force-operated toggle. Aim east from R5
    // and push only while the original cart is still under the reticle.
    vec3_t eye,aim={1946,5436,405};
    VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;
    QA_TRACE(&tr,eye,NULL,NULL,aim,MASK_SHOT);
    gentity_t *cart=tr.entityNum>=0&&tr.entityNum<ENTITYNUM_WORLD?&g_entities[tr.entityNum]:NULL;
    cmd->angles[YAW]=ANGLE2SHORT(0)-ps->delta_angles[YAW];
    cmd->angles[PITCH]=ANGLE2SHORT(7)-ps->delta_angles[PITCH];
    cmd->forwardmove=0;
    cmd->rightmove=0;
    cmd->buttons=0;
    if(cart&&cart->model&&!Q_stricmp(cart->model,"*71")&&elapsed%1500<50){
     cmd->generic_cmd=GENCMD_FORCE_THROW;
     QA_PRINT("QA_CART_PUSH %d %d\n",level.time,tr.entityNum);
    }
    if(elapsed%1000<50)QA_PRINT("QA_GATE %d %.1f %.1f %.1f\n",level.time,ps->origin[0],ps->origin[1],ps->origin[2]);
    return 1;
   }
   if(nextHop&&level.time-nextHop>=9200){
    QA_TRACE(&tr,returnPos,low,high,returnPos,MASK_PLAYERSOLID);
    if(!tr.startsolid&&!tr.allsolid){
     angles[PITCH]=0;
#ifdef SP_GAME
     TeleportPlayer(ent,returnPos,angles);
#else
     TeleportPlayer(ent,returnPos,angles,1);
#endif
     QA_PRINT("QA_R5_CLEAR %d %d\n",level.time,i);
    }
    cleared=1;nextHop=0;
    return 1;
   }
   if(!nextHop&&elapsed%500<50)QA_PRINT("QA_R5 %d %.1f %.1f %.1f\n",i,p[0],p[1],p[2]);
   if(!nextHop){
    VectorCopy(ps->origin,returnPos);returnPos[2]+=2;
    p[0]+=44;p[2]+=28;VectorCopy(p,q);q[2]-=70;
    QA_TRACE(&tr,p,low,high,q,MASK_PLAYERSOLID);
    if(tr.startsolid||tr.allsolid||tr.fraction>=1||tr.plane.normal[2]<.7f||tr.entityNum<MAX_CLIENTS)break;
    VectorCopy(tr.endpos,p);p[2]+=2;
#ifdef SP_GAME
    TeleportPlayer(ent,p,angles);
#else
    TeleportPlayer(ent,p,angles,1);
#endif
    nextHop=level.time;
    QA_PRINT("QA_DROID %d %d %.1f %.1f %.1f\n",level.time,i,p[0],p[1],p[2]);
    return 1;
   }
   cmd->angles[YAW]=ANGLE2SHORT(180)-ps->delta_angles[YAW];
   cmd->angles[PITCH]=ANGLE2SHORT(24)-ps->delta_angles[PITCH];
   cmd->forwardmove=0;cmd->rightmove=0;
   cmd->buttons=(elapsed%800<150)?BUTTON_USE:0;
   return 1;
  }
 }
 for(int i=1;i<ENTITYNUM_WORLD;i++){
  gentity_t *u=&g_entities[i];
  if(!u->inuse||!u->NPC||!u->client||u->health<=0 )continue;
  const float *pos=u->client->ps.origin;
  if(id==730&&elapsed%1000<50&&u->targetname&&!Q_stricmp(u->targetname,"droid"))
   {
    QA_PRINT("QA_LIFT %d %.1f %.1f %.1f\n",level.time,pos[0],pos[1],pos[2]);
    trace_t tr;
    vec3_t dst={2280,5440,392.1f};
    gentity_t *goal=u->NPC->goalEntity;
#ifdef SP_GAME
    gi.trace(&tr,pos,u->mins,u->maxs,dst,i,u->clipmask,(EG2_Collision)0,0);
#else
    trap->Trace(&tr,pos,u->r.mins,u->r.maxs,dst,i,u->clipmask,qfalse,0,0);
#endif
    gentity_t *hit=tr.entityNum>=0&&tr.entityNum<ENTITYNUM_WORLD?&g_entities[tr.entityNum]:NULL;
    if(hit)QA_PRINT("QA_HIT %d %d %s %d %s %s\n",level.time,hit->s.number,hit->model?hit->model:"-",hit->spawnflags,hit->target?hit->target:"-",hit->team?hit->team:"-");
    QA_PRINT("QA_PATH %d %d %.0f %.0f %.0f %d %d %.0f %d %s %s %.2f %d %.0f %.0f %.0f\n",
      level.time,goal?goal->s.number:-1,goal?goal->s.origin[0]:0,goal?goal->s.origin[1]:0,goal?goal->s.origin[2]:0,
      (int)u->NPC->last_ucmd.forwardmove,(int)u->NPC->last_ucmd.rightmove,u->client->ps.viewangles[YAW],
      tr.entityNum,hit&&hit->classname?hit->classname:"-",hit&&hit->targetname?hit->targetname:"-",tr.fraction,(int)tr.startsolid,tr.endpos[0],tr.endpos[1],tr.endpos[2]);
   }
  // The escort must pass the Tusken guards on the lower cargo deck.
  int guard=id==730&&u->client->NPC_class==CLASS_TUSKEN&&pos[0]>1670&&pos[0]<2640&&pos[1]>4380&&pos[1]<5630&&fabsf(pos[2]-392)<75;
  int rank=0;
  if(id==87){
   if(!u->targetname||!u->takedamage||u->NPC->behaviorState==BS_CINEMATIC)continue;
   if(!Q_stricmp(u->targetname,"rosh"))rank=1;
   else if(Q_stricmp(u->targetname,"vil_kothos")&&Q_stricmp(u->targetname,"dasariah_kothos"))continue;
  }else if(id==1218){
   // Only the two live combat variants, never the cinematic doubles.
   if(!u->targetname||!u->takedamage||u->NPC->behaviorState==BS_CINEMATIC||
      (Q_stricmp(u->targetname,"npc_alorals3")&&Q_stricmp(u->targetname,"npc_alorachoice1")))continue;
  }else if(id==331){
   const char *tag=u->targetname;
   const char *alias=u->script_targetname;
   if(elapsed%1000<50&&Distance(ps->origin,pos)<2400)
    QA_PRINT("SPEED_BOSS %d %d %s %s %s %d %d %d %d %d\n",level.time,i,tag?tag:"-",alias?alias:"-",u->NPC_type?u->NPC_type:"-",(int)u->takedamage,(int)u->NPC->behaviorState,(int)BS_CINEMATIC,u->health,u->enemy?u->enemy->s.number:-1);
   if(elapsed%1000<50&&Distance(ps->origin,pos)<2400)
    QA_PRINT("SPEED_TEAMS %d %d %d %d %d %d %d\n",level.time,i,(int)ent->client->playerTeam,(int)ent->client->enemyTeam,(int)u->client->playerTeam,(int)u->client->enemyTeam,(int)u->NPC->defaultBehavior);
   if(!u->takedamage||u->NPC->behaviorState==BS_CINEMATIC)continue;
   int found=0;
   for(int a=0;a<2;a++){
    const char *check=a?alias:tag;
    if(check&&(!Q_stricmp(check,"npc_tavion_firstboss_ls")||!Q_stricmp(check,"npc_tavion_firstboss_ds")
      ||!Q_stricmp(check,"tavion_ragnos")||!Q_stricmp(check,"boss_kyle")))found=1;
   }
   if(!found)continue;
  }else if(!guard&&(!u->target||(Q_stricmp(u->target,group)&&(id!=556||Q_stricmp(u->target,"locked")))))continue;
  float d=Distance(ps->origin,u->client->ps.origin);
  count++;
  if(rank<priority||(rank==priority&&d<best)){best=d;target=i;priority=rank;}
 }
 int t=level.time;
 if(t>=nextLog||target!=prev){
  QA_PRINT("QA_COUNTER %d %d %d %d %d %.1f %d\n",t,id,count,target,target?g_entities[target].health:0,best,ent->health);
  if(target)QA_PRINT("SPEED_DUEL %s %d %d %d %d\n",id==331?"kor2":id==1218?"taspir2":(id==582||id==87)?"vjun3":id==730?"t1_surprise":"t1_sour",t,id,target,g_entities[target].health);
  nextLog=t+1000;prev=target;
 }
 // The counter can start a delayed second wave or an ending script.
 // Both late-game boss routes need enough time to regenerate Force
 // between attacks. Keep the same bounded budget on both engines.
 if(elapsed>((id==331||id==1218)?360000:90000)){
  if(target)QA_PRINT("SPEED_UNFINISHED %d %d %d %d\n",t,id,target,g_entities[target].health);
  return 0;
 }
 if(!target&&id==730&&elapsed<40000)return 1;
 if(!target)return lastAlive&&t-lastAlive<4800;
 lastAlive=t;
 gentity_t *u=&g_entities[target];
 // Reposition behind a turning saber opponent using the same floor checks.
 int duel=id==582||id==1218||id==87||id==331;
 float facing=u->client->ps.viewangles[YAW]*.017453293f;
 float front=(ps->origin[0]-u->client->ps.origin[0])*cosf(facing)+(ps->origin[1]-u->client->ps.origin[1])*sinf(facing);
 if(duel&&elapsed%1000<50){
#ifdef SP_GAME
  int powers=ps->forcePowersActive,pool=ps->forcePower;
#else
  int powers=ps->fd.forcePowersActive,pool=ps->fd.forcePower;
#endif
  QA_PRINT("SPEED_DEFEND %d %d %d %d %d %d %d %d %d\n",t,id,ent->health,ps->stats[STAT_ARMOR],pool,(powers&(1<<FP_PROTECT))!=0,ps->weapon,ps->saberMove,ps->weaponTime);
 }
 // Retreat to a checked pickup approach and stop swinging long enough for
 // Force Heal to work. Use only a position this player has already visited.
#ifdef SP_GAME
 int reserve=ps->forcePower,activePowers=ps->forcePowersActive;
#else
 int reserve=ps->fd.forcePower,activePowers=ps->fd.forcePowersActive;
#endif
 int finalFight=id==1218||id==331;
 if(duel&&ps->groundEntityNum!=ENTITYNUM_NONE&&fabsf(ps->velocity[2])<5.0f&&
    !careStart&&careCount<(finalFight?14:4)&&t>careEnd&&
    ent->health<(id==331?58:73)&&(finalFight||reserve>=20)){
  // Prefer a ledge across the room from the current opponent on Korriban.
  // Keep the other routes in authored order. Recheck the floor on arrival
  // even when we have already collected the item there.
  int picks[128],count=0;
  float ranges[128];
  for(int j=0;j<128&&goals[j].id!=id;j++){
   if(goals[j].kind!=14)continue;
#ifdef SP_GAME
   if(id==1218&&ps->jumpZStart&&ps->jumpZStart>goals[j].lo[2]+120.0f)continue;
#endif
   float range=id==331?DistanceSquared(goals[j].lo,u->client->ps.origin):0.0f;
   int slot=count++;
   while(slot>0&&ranges[slot-1]<range){
    picks[slot]=picks[slot-1];ranges[slot]=ranges[slot-1];slot--;
   }
   picks[slot]=j;ranges[slot]=range;
  }
  for(int r=0;r<count;r++){
   int j=picks[r];
   vec3_t back;
   if(Trigger_Land(ent,&goals[j],back)){
    careStart=t;careCount++;nextHop=0;
    QA_PRINT("SPEED_RETREAT %d %d %d %d %.0f %.0f %.0f\n",t,id,ent->health,reserve,ps->origin[0],ps->origin[1],ps->origin[2]);
    break;
   }
  }
  careEnd=t+2600;
 }
 if(duel&&careStart){
  int delta=t-careStart;
  int healing=(activePowers&(1<<FP_HEAL))!=0;
  cmd->buttons=0;cmd->forwardmove=cmd->rightmove=cmd->upmove=0;
  if(delta%500<50)QA_PRINT("SPEED_REST %d %d %d %d %d %d %d\n",t,id,ent->health,ps->stats[STAT_ARMOR],reserve,healing,ps->weaponTime);
  if(!healing&&ent->health<99&&delta>=900&&delta%450<50&&reserve>=20)cmd->generic_cmd=GENCMD_FORCE_HEAL;
  if(delta<2200||(finalFight?delta<19500&&(ent->health<94||reserve<(id==331?51:65)||healing):delta<9500&&ent->health<99&&(healing||reserve>=20)))return 1;
  careStart=0;careEnd=t+(finalFight?1600:4000);
 }
 if(duel&&!(activePowers&(1<<FP_PROTECT))&&elapsed>4000&&elapsed%1200<50&&reserve>=50)
  cmd->generic_cmd=GENCMD_FORCE_PROTECT;
 if(t>=nextHop&&(best>110||(duel&&(front>-10||best>78)))){
  vec3_t low={-16,-16,-24},high={16,16,40},p,q,angles={0,0,0};
  for(int j=0;j<12;j++){
   float yaw=u->client->ps.viewangles[YAW]+(j%8)*45.0f;
   float rad=yaw*.017453293f,r=j<8?53:90;
   trace_t tr;
   VectorCopy(u->client->ps.origin,p);p[0]-=r*cosf(rad);p[1]-=r*sinf(rad);p[2]+=32;
   VectorCopy(p,q);q[2]-=88;
   QA_TRACE(&tr,p,low,high,q,MASK_PLAYERSOLID);
   if(tr.startsolid||tr.allsolid||tr.fraction>=1||tr.plane.normal[2]<.7f||tr.entityNum<MAX_CLIENTS)continue;
   VectorCopy(tr.endpos,p);p[2]+=2;
   QA_TRACE(&tr,p,low,high,p,MASK_PLAYERSOLID);
   if(tr.startsolid||tr.allsolid)continue;
   QA_TRACE(&tr,p,NULL,NULL,u->client->ps.origin,MASK_SHOT);
   if(tr.fraction<1&&tr.entityNum!=target)continue;
   angles[YAW]=yaw;
#ifdef SP_GAME
   TeleportPlayer(ent,p,angles);
#else
   TeleportPlayer(ent,p,angles,1);
#endif
   QA_PRINT("QA_APPROACH %d %d %d %.1f %.1f %.1f\n",t,id,target,p[0],p[1],p[2]);
   nextHop=t+(duel?280:1100);return 1;
  }
  nextHop=t+500;
 }
 Trigger_Fight(ent,cmd,target);
 if(duel&&best<105){
  cmd->angles[PITCH]=ANGLE2SHORT(8)-ps->delta_angles[PITCH];
  cmd->forwardmove=best>52?90:0;
  cmd->rightmove=(t/850)%2?58:-58;
  if(t%1200<1100)cmd->buttons|=BUTTON_ATTACK;
  return 1;
 }
 if(best<105){cmd->angles[PITCH]=ANGLE2SHORT(id==544?37:16)-ps->delta_angles[PITCH];cmd->forwardmove=best>55?65:0;cmd->rightmove=(t/850)%2?80:-80;if(t%1100<950)cmd->buttons|=BUTTON_ATTACK;}
 return 1;
}

static int Trigger_Opponent(int howlers){
 for(int i=1;i<ENTITYNUM_WORLD;i++){
  gentity_t *u=&g_entities[i];
  if(!u->inuse||!u->client||!u->NPC||u->health<=0)continue;
  const char *name=u->script_targetname?u->script_targetname:u->targetname;
  if(!name)continue;
  if(howlers){
   if(!Q_stricmp(name,"howler1")||!Q_stricmp(name,"howler2"))return i;
  }else if(!Q_stricmp(name,"npc_saberdroid"))return i;
 }
 return 0;
}

static void Speed_Input(gentity_t *ent,usercmd_t *cmd,int camera){
 static int craneReady,skipStart,n,k,last,ready,phase,report,started,wasCamera,inside,seen,button,record;
 static int lastOpponent,sceneCount,skipPressed,nextNav;
#ifdef SP_GAME
 static int nextPulse,followMaps;
#endif
 static char map[96];static vec3_t aim;
 playerState_t *ps=&ent->client->ps;
 int t=level.time;
 if(t<last||!map[0]||Q_stricmp(map,QA_MAP)){
  char name[96];
  Q_strncpyz(map,QA_MAP,sizeof(map));
  nextNav=0;
  craneReady=skipStart=lastOpponent=sceneCount=skipPressed=n=k=phase=report=started=wasCamera=inside=seen=button=record=0;
  FILE *fp=fopen(QA_FILE,"rt");
  if(fp){
   // A continuous replay has one table for each map. Scan for the current name.
   while(fscanf(fp,"%95s",name)==1){
    if(Q_stricmp(name,map))continue;
    while(n<128){
     TriggerGoal *g=&goals[n];
     if(fscanf(fp,"%d%d%f%f%f%f%f%f",&g->id,&g->kind,&g->lo[0],&g->lo[1],&g->lo[2],&g->hi[0],&g->hi[1],&g->hi[2])!=8)break;
     n++;
    }
    break;
   }
   fclose(fp);
  }
  ready=t+(!Q_stricmp(map,"yavin2")?18000:7000);
  QA_PRINT("SPEED_LOAD %s %d %d\n",map,t,n);
#ifndef SP_GAME
  QA_PRINT("SPEED_KIT %s %d %d %d %d %d %d %d %s %s\n",map,t,ps->stats[STAT_WEAPONS],ps->fd.forcePowerLevel[FP_PROTECT],ps->ammo[AMMO_METAL_BOLTS],ps->ammo[AMMO_POWERCELL],ps->ammo[AMMO_THERMAL],ps->fd.saberAnimLevel,ent->client->saber[0].name,ent->client->saber[1].name);
#endif
#ifdef SP_GAME
  followMaps=gi.Cvar_VariableIntegerValue("qaFollowMaps");
  QA_PRINT("SPEED_KIT %s %d %d %d %d %d %d %d %s %s\n",map,t,ps->stats[STAT_WEAPONS],ps->forcePowerLevel[FP_PROTECT],ps->ammo[AMMO_METAL_BOLTS],ps->ammo[AMMO_POWERCELL],ps->ammo[AMMO_THERMAL],ps->saberAnimLevel,ps->saber[0].name?ps->saber[0].name:"none",ps->dualSabers&&ps->saber[1].name?ps->saber[1].name:"none");
  nextPulse=t+1000;
  extern cvar_t *g_spskill;
  QA_PRINT("SPEED_SKILL %d\n",g_spskill->integer);
#else
  QA_PRINT("SPEED_SKILL %d\n",g_npcspskill.integer);
#endif
 }
 last=t;
#ifdef SP_GAME
 // Append just one poll. The engine is free to run its own queued
 // maptransition, including all normal save and carry-over logic.
 if(followMaps&&t>=nextPulse){
  gi.SendConsoleCommand("vstr qaPulse\n");
  nextPulse=t+500;
 }
#endif
 // A map transition can leave all 50 ms server ticks on the 25 ms phase.
 // Use elapsed time so a whole map cannot fall outside a modulo window.
 if(camera&&t>=nextNav){
  nextNav=t+50;
  for(int id=1;id<ENTITYNUM_WORLD;++id){
   gentity_t *u=&g_entities[id];
   if(!u->inuse||!u->NPC||!u->client||!u->NPC->goalEntity||!u->targetname)continue;
   if(Q_stricmpn(QA_MAP,"academy",7)&&Q_stricmp(QA_MAP,"vjun1")&&Q_stricmp(QA_MAP,"vjun2")&&Q_stricmp(QA_MAP,"yavin1"))continue;
   gentity_t *z=u->NPC->goalEntity; playerState_t *q=&u->client->ps;
#ifdef SP_GAME
   const float *p=z->currentOrigin;
#else
   const float *p=z->r.currentOrigin;
#endif
   QA_PRINT("SPEED_NAV %d %d %s %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %d %d %d %d %d %d\n",t,id,u->targetname,q->origin[0],q->origin[1],q->origin[2],q->velocity[0],q->velocity[1],q->velocity[2],q->viewangles[YAW],p[0],p[1],p[2],u->NPC->goalRadius,(int)q->speed,(int)u->NPC->desiredSpeed,(int)q->legsAnim,(int)q->groundEntityNum,(int)u->NPC->stats.walkSpeed);
  }
 }
 if(t>=report||wasCamera!=camera||record!=k){
  if(!Q_stricmp(map,"t2_dpred"))QA_PRINT("QA_SUPPLY %d %d %d %d %d\n",t,k,ps->stats[STAT_ARMOR],ps->weapon,ps->ammo[AMMO_BLASTER]);
#ifdef SP_GAME
  const int *rank=ps->forcePowerLevel;
  int energy=ps->forcePower;
#else
  const int *rank=ps->fd.forcePowerLevel;
  int energy=ps->fd.forcePower;
#endif
  QA_PRINT("SPEED_RANK %s %d %d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d %d\n",map,t,rank[FP_HEAL],rank[FP_LEVITATION],rank[FP_SPEED],rank[FP_PUSH],rank[FP_PULL],rank[FP_TELEPATHY],rank[FP_GRIP],rank[FP_LIGHTNING],rank[FP_RAGE],rank[FP_PROTECT],rank[FP_ABSORB],rank[FP_DRAIN],rank[FP_SEE],rank[FP_SABER_OFFENSE],rank[FP_SABER_DEFENSE],rank[FP_SABERTHROW],energy);
  QA_PRINT("SPEED_FRAME %s %d %d %d %d %.1f %.1f %.1f %.1f %d %d\n",map,t,camera,k,n,ps->origin[0],ps->origin[1],ps->origin[2],ps->viewangles[YAW],ent->health,ps->weapon);
#ifdef QA_ESCORT
  if(!Q_stricmp(map,"t2_rancor") && t>34000) {
   for(int a=1;a<ENTITYNUM_WORLD;a++){
    gentity_t *u=&g_entities[a];
    if(!u->inuse||!u->NPC||!u->client)continue;
    float *q=u->client->ps.origin;
    const char *nm=u->script_targetname?u->script_targetname:u->targetname;
    if((!nm||Q_stricmpn(nm,"jail",4))&&DistanceSquared(q,ps->origin)>2600*2600) continue;
    QA_PRINT("SPEED_TRACK %d %d %d %s %s %d %d %d %d %d %d %.1f %.1f %.1f %d %d %d\n",t,camera,a,u->NPC_type?u->NPC_type:"-",nm?nm:"-",u->health,u->client->ps.weapon,u->client->playerTeam,u->enemy?u->enemy->s.number:-1,u->NPC->behaviorState,u->NPC->goalEntity?u->NPC->goalEntity->s.number:-1,q[0],q[1],q[2],u->flags,u->NPC->scriptFlags,u->client->ps.legsAnim);
   }
  }
#endif
  report=t+350;record=k;
 }
 cmd->buttons=0;cmd->forwardmove=cmd->rightmove=cmd->upmove=0;
 // A single use-button edge at the requested time in the first shot.
 // This probe never approaches a level trigger or runs a script directly.
 if(n==1&&goals[0].kind==10){
  if(camera&&!wasCamera&&!started)started=t;
  if(camera&&started&&!skipPressed&&t-started>=goals[0].lo[0]){
   skipPressed=1;cmd->buttons=BUTTON_USE;
   QA_PRINT("SPEED_SKIP %s %d %d %d\n",map,t,goals[0].id,t-started);
  }
  wasCamera=camera;
  return;
 }
 if(camera){
  // Walk through the control room trigger, then skip the second shot,
  // well after the setup camera hands off to the actor's script.
  if(phase&&k<n&&goals[k].kind==15&&goals[k].id==1007&&!Q_stricmp(map,"vjun1")){
   if(!skipStart)skipStart=t;
   if(!skipPressed&&t-skipStart>=3000){
    skipPressed=1;cmd->buttons=BUTTON_USE;
    QA_PRINT("SPEED_SKIP %s %d 70 %d\n",map,t,t-skipStart);
   }
  }
  if(!wasCamera){
   // A live opponent can draw us into the boss trigger before the
   // remaining pickups. Resume from that camera, keeping its handoff
   // position and the actual count of landmarks visited.
   if(phase&&k<n&&!Q_stricmp(map,"vjun3")&&goals[k].id!=87){
    for(int boss=k+1;boss<n;boss++){
     if(goals[boss].id==87&&goals[boss].kind==0){
      QA_PRINT("SPEED_RESUME %s %d %d %d %d %d\n",map,t,k,goals[k].id,boss,goals[boss].id);
      k=boss;sceneCount=0;inside=button=lastOpponent=0;
      break;
     }
    }
   }
   Trigger_Cast("camera",phase?goals[k].id:-1);
   if(phase)sceneCount++;
  }
  if(phase)seen=1;
   wasCamera=1;ready=t+(phase&&k<n&&goals[k].kind==8?150:3000);
   if(phase&&k<n&&((goals[k].id==1218&&sceneCount==2&&!Q_stricmp(map,"taspir2"))||
      (goals[k].id==87&&sceneCount==1&&!Q_stricmp(map,"vjun3"))||
      (goals[k].id==331&&!Q_stricmp(map,"kor2"))))ready=t+150;
   // The next crane switch stays locked until the moving crate finishes.
   if(phase&&k<n&&!Q_stricmp(map,"t3_stamp")&&(goals[k].id==242||goals[k].id==241)){craneReady=t+12500;ready=t+150;}
  return;
 }
 wasCamera=0;
 if(ent->health<=0||t<ready||k>=n)return;
 TriggerGoal *g=&goals[k];
 if(!phase&&t<craneReady&&!Q_stricmp(map,"t3_stamp")&&(g->id==241||g->id==240))return;
 // The choice appears one second after the confrontation returns control.
 // Issue the same input on the game clock, independent of host log latency.
 if(phase&&sceneCount==1&&g->id==1218&&g->kind==0&&!Q_stricmp(map,"taspir2")){
  if(!button){
#ifdef SP_GAME
   // The repeating exec loop starves commands appended to the console buffer.
   gi.cvar_set("qaMercy","weapon 1");
#else
   cmd->generic_cmd=GENCMD_SABERSWITCH;
#endif
   QA_PRINT("QA_CHOICE_MERCY %d\n",t);
   button=1;
  }
  return;
 }
 if(phase&&sceneCount==1&&g->id==87&&!Q_stricmp(map,"vjun3")){
  if(Trigger_CounterFight(ent,cmd,87,t-ready)||t-ready<4500)return;
 }
 if(phase&&sceneCount==2&&g->id==1218&&!Q_stricmp(map,"taspir2")){
  if(Trigger_CounterFight(ent,cmd,1218,t-ready)||t-ready<4500)return;
 }
 if(phase&&sceneCount>=1&&sceneCount<=2&&g->id==331&&!Q_stricmp(map,"kor2")){
  if(Trigger_CounterFight(ent,cmd,331,t-ready)||t-ready<8500)return;
 }
 // The dark route is opt-in. Approach the choice actor only after
 // control returns, and stop on camera entry or actor removal.
 if(phase&&sceneCount==1&&g->kind==9&&g->id==1218&&!Q_stricmp(map,"taspir2")&&t-ready<8500){
  for(int i=1;i<ENTITYNUM_WORLD;i++){
   gentity_t *u=&g_entities[i];
   if(!u->inuse||!u->client||!u->NPC||u->health<1||!u->targetname||Q_stricmp(u->targetname,"npc_rosh3"))continue;
   vec3_t delta;
   VectorSubtract(u->client->ps.origin,ps->origin,delta);
   if(VectorLength(delta)>360)break;
   cmd->angles[YAW]=ANGLE2SHORT(atan2f(delta[1],delta[0])*57.29578f)-ps->delta_angles[YAW];
   cmd->angles[PITCH]=ANGLE2SHORT(14)-ps->delta_angles[PITCH];
   if(VectorLength(delta)>50)cmd->forwardmove=85;
   if(VectorLength(delta)<90&&t%1100<950)cmd->buttons|=BUTTON_ATTACK;
   if(t%500<50)QA_PRINT("QA_CHOICE_ATTACK %d %d %.1f\n",t,i,VectorLength(delta));
   return;
  }
 }
 if(!phase){
  Trigger_Cast("approach",g->id);
  phase=Trigger_Land(ent,g,aim);
  gentity_t *mount=Trigger_Mount(ent);
  float *loc=mount?mount->client->ps.origin:ps->origin;
  QA_PRINT("SPEED_LAND %s %d %d %d %d %.1f %.1f %.1f\n",map,t,k,g->id,phase,loc[0],loc[1],loc[2]);
  if(!phase){k++;ready=t+400;return;}
  started=t;inside=seen=button=lastOpponent=sceneCount=0;
 }
 int elapsed=t-started;
 float dx=aim[0]-ps->origin[0],dy=aim[1]-ps->origin[1],dist=sqrtf(dx*dx+dy*dy);
 int use=g->kind==1||g->kind==4||g->kind==11||g->kind==12;
 if(!inside&&!use&&ps->origin[0]>=g->lo[0]-14&&ps->origin[0]<=g->hi[0]+14&&
    ps->origin[1]>=g->lo[1]-14&&ps->origin[1]<=g->hi[1]+14&&
    ps->origin[2]+30>=g->lo[2]&&ps->origin[2]-20<=g->hi[2]){
  QA_PRINT("SPEED_INSIDE %s %d %d %d\n",map,t,k,g->id);inside=1;
 }
 // A Force-operated brush is not a use-key button. Keep the crosshair
 // on the surface and submit the same generic command as a key press.
 if(g->kind==14){
  // Let the pickup run through the normal touch handler before moving on.
  if(elapsed<850){
   if(phase==1){
    float px=(g->lo[0]+g->hi[0])*.5f-ps->origin[0],py=(g->lo[1]+g->hi[1])*.5f-ps->origin[1];
    cmd->angles[YAW]=ANGLE2SHORT(atan2f(py,px)*57.29578f)-ps->delta_angles[YAW];
    cmd->forwardmove=(px*px+py*py>15*15)?68:0;
   }
   return;
  }
  QA_PRINT("SPEED_LOADOUT %d %d %d %d %d %d %d\n",t,g->id,ps->stats[STAT_WEAPONS],ps->weapon,ps->stats[STAT_ARMOR],ps->stats[STAT_HEALTH],ps->stats[STAT_MAX_HEALTH]);
  QA_PRINT("SPEED_PICKUP %s %d %d %d %d %d\n",map,t,g->id,phase,ent->health,ps->stats[STAT_ARMOR]);
  QA_PRINT("SPEED_LEAVE %s %d %d %d %d %d %d\n",map,t,k,g->id,inside,button,seen);
  k++;phase=0;ready=t+350;return;
 }
 if(g->kind==13&&!Q_stricmp(map,"t3_stamp")){
  float distance=1e6f;
  for(int z=1;z<ENTITYNUM_WORLD;z++){
   gentity_t *u=&g_entities[z];
   if(!u->inuse||!u->NPC||!u->client||!u->targetname||Q_stricmp(u->targetname,"beast"))continue;
   vec3_t d;VectorSubtract(u->client->ps.origin,ps->origin,d);
   distance=VectorLength(d);
   cmd->angles[YAW]=ANGLE2SHORT(atan2f(d[1],d[0])*57.29578f)-ps->delta_angles[YAW];
   cmd->angles[PITCH]=ANGLE2SHORT(-8)-ps->delta_angles[PITCH];
   if(elapsed%2000<50){
    vec3_t toward,end,from;trace_t block;
    VectorCopy(u->client->ps.origin,from);
    VectorSubtract(ps->origin,from,toward);
    toward[2]=0;VectorNormalize(toward);VectorMA(from,256,toward,end);
#ifdef SP_GAME
    gi.trace(&block,from,u->mins,u->maxs,end,z,u->clipmask,(EG2_Collision)0,0);
    float width=u->maxs[0],height=u->maxs[2];
#else
    trap->Trace(&block,from,u->r.mins,u->r.maxs,end,z,u->clipmask,qfalse,0,0);
    float width=u->r.maxs[0],height=u->r.maxs[2];
#endif
    gentity_t *hit=block.entityNum>=0&&block.entityNum<ENTITYNUM_WORLD?&g_entities[block.entityNum]:NULL;
    QA_PRINT("SPEED_BLOCK %d %.0f %.0f %d %.2f %d %d %s %s %.0f %.0f %.0f %.0f %d %d\n",t,width,height,block.startsolid,block.fraction,block.entityNum,hit?hit->health:0,hit&&hit->classname?hit->classname:"-",hit&&hit->model?hit->model:"-",u->client->ps.viewangles[YAW],u->client->ps.velocity[0],u->client->ps.velocity[1],u->client->ps.speed*1.0f,u->client->ps.legsAnim,u->NPC->goalEntity?u->NPC->goalEntity->s.number:-1);
   }
   if(elapsed%1000<50)QA_PRINT("SPEED_CHASE %d %d %.0f %.0f %.0f %.1f %d %d %d %d %d\n",t,g->id,u->client->ps.origin[0],u->client->ps.origin[1],u->client->ps.origin[2],distance,u->NPC->behaviorState,u->enemy?u->enemy->s.number:-1,u->NPC->last_ucmd.forwardmove,u->NPC->last_ucmd.rightmove,ent->health);
   break;
  }
  if(elapsed<450&&elapsed>=400)cmd->generic_cmd=GENCMD_FORCE_PROTECT;
  if((g->id==374||g->id==225||g->id==276)&&elapsed>=450&&elapsed%750<650)cmd->buttons=BUTTON_ATTACK;
  if(elapsed<12000&&distance>(g->id==538?350:840))return;
  QA_PRINT("SPEED_LEAVE %s %d %d %d %d %d %d\n",map,t,k,g->id,inside,button,seen);
  k++;phase=0;ready=t+200;return;
 }
 if(g->kind==12&&!Q_stricmp(map,"vjun2")&&elapsed<1550&&elapsed%250<50){
  trace_t floor;vec3_t end;VectorCopy(ps->origin,end);end[2]-=900;
  QA_TRACE(&floor,ps->origin,NULL,NULL,end,MASK_PLAYERSOLID);
  QA_PRINT("SPEED_FOOT %d %d %.2f %.2f %.2f %d %.2f %d %.1f\n",t,g->id,ps->origin[0],ps->origin[1],ps->origin[2],ps->groundEntityNum,ps->velocity[2],floor.entityNum,floor.endpos[2]);
 }

 if(!seen&&elapsed<6500&&(g->kind==11||g->kind==12)){
  // Face the Force Sight markers before targeting the hidden stonework.
  if(!Q_stricmp(map,"t3_rift")&&(g->id==256||g->id==257)&&elapsed<2200){
   vec3_t eye,mark={g->id==256?2176.0f:2624.0f,2728,-2008},d;
   VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;VectorSubtract(mark,eye,d);
   cmd->angles[YAW]=ANGLE2SHORT(atan2f(d[1],d[0])*57.29578f)-ps->delta_angles[YAW];
   cmd->angles[PITCH]=ANGLE2SHORT(-atan2f(d[2],sqrtf(d[0]*d[0]+d[1]*d[1]))*57.29578f)-ps->delta_angles[PITCH];
   cmd->forwardmove=cmd->rightmove=0;cmd->buttons=0;
#ifdef SP_GAME
   int known=ps->forcePowerLevel[FP_SEE],active=ps->forcePowersActive&(1<<FP_SEE);
#else
   int known=ps->fd.forcePowerLevel[FP_SEE],active=ps->fd.forcePowersActive&(1<<FP_SEE);
#endif
   if(!active&&elapsed>=350&&(elapsed-350)%700<50)cmd->generic_cmd=GENCMD_FORCE_SEEING;
#ifdef SP_GAME
   if(elapsed%500<50){
    vec3_t fwd,look,mi={-1,-1,-1},ma={1,1,1},ep;trace_t tr;
    VectorCopy(ent->client->renderInfo.eyePoint,ep);
    AngleVectors(ent->client->renderInfo.eyeAngles,fwd,NULL,NULL);VectorSubtract(mark,ep,look);
    float gap=VectorNormalize(look);QA_TRACE(&tr,ep,mi,ma,mark,MASK_OPAQUE);
    QA_PRINT("SPEED_GAZE %d %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.3f %.3f\n",t,ep[0],ep[1],ep[2],ps->viewangles[0],ps->viewangles[1],ent->client->renderInfo.eyeAngles[0],ent->client->renderInfo.eyeAngles[1],gap,DotProduct(fwd,look),tr.fraction);
   }
#endif
   if(elapsed%500<50)QA_PRINT("SPEED_SIGHT %d %d %d %d\n",t,g->id,known,active);
   return;
  }
  vec3_t eye,d;trace_t sight;
  VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;
  VectorSubtract(aim,eye,d);
  cmd->angles[YAW]=ANGLE2SHORT(atan2f(d[1],d[0])*57.29578f)-ps->delta_angles[YAW];
  cmd->angles[PITCH]=ANGLE2SHORT(-atan2f(d[2],sqrtf(d[0]*d[0]+d[1]*d[1]))*57.29578f)-ps->delta_angles[PITCH];
  cmd->forwardmove=cmd->rightmove=0;cmd->buttons=0;
  if(elapsed>=550&&(elapsed-550)%2000<50){
   QA_TRACE(&sight,eye,NULL,NULL,aim,MASK_SHOT);
   const gentity_t *u=(sight.entityNum>=0&&sight.entityNum<ENTITYNUM_WORLD)?&g_entities[sight.entityNum]:NULL;
   cmd->generic_cmd=g->kind==11?GENCMD_FORCE_THROW:GENCMD_FORCE_PULL;
#ifdef SP_GAME
   int push=ps->forcePowerLevel[FP_PUSH],pull=ps->forcePowerLevel[FP_PULL],energy=ps->forcePower;
#else
   int push=ps->fd.forcePowerLevel[FP_PUSH],pull=ps->fd.forcePowerLevel[FP_PULL],energy=ps->fd.forcePower;
#endif
   QA_PRINT("SPEED_POWER %s %d %d %d %d %d %d %d %s %s %.2f\n",map,t,g->id,g->kind,push,pull,energy,sight.entityNum,u&&u->classname?u->classname:"-",u&&u->model?u->model:"-",sight.fraction);
  }
  return;
 }
 // Keep the duel alive through parries and use the player's learned powers.
 if(!seen&&g->kind==6&&g->id==1268&&!Q_stricmp(map,"hoth3")&&elapsed<100000){
  for(int z=1;z<ENTITYNUM_WORLD;z++){
   gentity_t *u=&g_entities[z];
   if(!u->inuse||!u->NPC||!u->client||u->health<=0||!u->targetname||Q_stricmp(u->targetname,"npc_alora"))continue;
   Trigger_Fight(ent,cmd,z);
   float range=Distance(ps->origin,u->client->ps.origin);
   if(range<130)cmd->rightmove=(t/1600)%2?90:-90;
   if(ent->health<72&&elapsed%3500<50)cmd->generic_cmd=GENCMD_FORCE_HEAL;
   if(elapsed%1000<50)QA_PRINT("SPEED_COLD %d %d %d %.1f %d %d\n",t,ent->health,u->health,range,ps->saberMove,cmd->buttons);
   return;
  }
 }
 // The last two stormtroopers gate the cultist on the same ledge.
 // Stay in the encounter until his script takes over, including his jump.
 // A close approach to a shielded assassin droid takes the whole burst.
 // Face one visible droid, circle at throwing range and return to it
 // between steps. Keep the Force inputs and saber attacks separate.
 if(!seen&&g->kind==6&&g->id==189&&!Q_stricmp(map,"t2_rogue")&&elapsed<95000){
  vec3_t eye,d;VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;
  int target=0,count=0;float best=1100;
  for(int z=1;z<ENTITYNUM_WORLD;z++){
   gentity_t *u=&g_entities[z];
   if(!u->inuse||!u->client||!u->NPC||u->health<=0||u->client->NPC_class!=CLASS_ASSASSIN_DROID)continue;
   float gap=Distance(u->client->ps.origin,eye);if(gap>1100)continue;
   count++;
   trace_t sight;QA_TRACE(&sight,eye,NULL,NULL,u->client->ps.origin,MASK_SHOT);
   if(sight.fraction<1&&sight.entityNum!=z)continue;
   if(gap<best){best=gap;target=z;}
  }
  if(target){
   gentity_t *u=&g_entities[target];
   VectorSubtract(u->client->ps.origin,eye,d);d[2]+=5;
   cmd->angles[YAW]=ANGLE2SHORT(atan2f(d[1],d[0])*57.29578f)-ps->delta_angles[YAW];
   cmd->angles[PITCH]=ANGLE2SHORT(-atan2f(d[2],sqrtf(d[0]*d[0]+d[1]*d[1]))*57.29578f)-ps->delta_angles[PITCH];
   cmd->forwardmove=best>440?75:best<290?-115:0;
   cmd->rightmove=(t/850)%2?90:-90;
   if(elapsed<50)cmd->generic_cmd=GENCMD_FORCE_PROTECT;
   if((ps->stats[STAT_WEAPONS]&(1<<WP_DEMP2))&&ps->ammo[AMMO_POWERCELL]>=8){
    cmd->weapon=WP_DEMP2;cmd->buttons=ps->weapon==WP_DEMP2?BUTTON_ATTACK:0;
   }else if((ps->stats[STAT_WEAPONS]&(1<<WP_CONCUSSION))&&ps->ammo[AMMO_METAL_BOLTS]>=50){
    cmd->weapon=WP_CONCUSSION;cmd->buttons=ps->weapon==WP_CONCUSSION?BUTTON_ALT_ATTACK:0;
   }else if((ps->stats[STAT_WEAPONS]&(1<<WP_THERMAL))&&ps->ammo[AMMO_THERMAL]>0){
    if(best<175&&elapsed>900&&elapsed%1500<50){
     float cx=(elapsed/1500)%2?2040.0f:1800.0f;
     TriggerGoal cover={189,13,{cx-45,1850,667},{cx+45,1940,792}};
     vec3_t back;int landed=Trigger_Land(ent,&cover,back);
     QA_PRINT("SPEED_COVER %d %d %.0f %.0f\n",t,landed,ps->origin[0],ps->origin[1]);
    }
    cmd->weapon=WP_THERMAL;
    cmd->buttons=(elapsed%1750>=250&&elapsed%1750<1000&&ps->weapon==WP_THERMAL)?BUTTON_ATTACK:0;
   }else{
    cmd->weapon=WP_SABER;
    if(elapsed%5100<2100)cmd->buttons=BUTTON_FORCE_LIGHTNING;
    else if(elapsed%5100<3350)cmd->buttons=BUTTON_ALT_ATTACK;
    else cmd->buttons=0;
   }
   if(elapsed%1000<50)QA_PRINT("SPEED_GEAR %d %d %d %d %d\n",t,ps->weapon,ps->ammo[AMMO_THERMAL],ps->stats[STAT_ARMOR],ps->weaponTime);
   if(elapsed%500<50){
    QA_PRINT("SPEED_ENGAGE %s %d %d %d\n",map,t,target,u->health);
    QA_PRINT("SPEED_GUARD %d %d %d %d %d %d %.1f %d\n",t,count,target,ent->health,u->health,u->client->ps.stats[STAT_ARMOR],best,cmd->buttons);
   }
   return;
  }
  if(elapsed%1000<50)QA_PRINT("SPEED_GUARD %d %d 0 %d\n",t,count,ent->health);
  if(count&&elapsed%3000<50)Trigger_Land(ent,g,aim);
  return;
 }
 if(!seen&&g->kind==2&&!Q_stricmp(map,"t3_bounty")&&button&&elapsed>=1100&&elapsed<2750){
  cmd->buttons=0;cmd->forwardmove=-110;cmd->rightmove=0;return;
 }

 if(!seen&&g->kind==6&&((g->id==200&&!Q_stricmp(map,"yavin1b"))||
    (g->id==1134&&!Q_stricmp(map,"t3_bounty")))&&elapsed<90000){
  if(g->id==1134&&(ps->stats[STAT_WEAPONS]&(1<<WP_CONCUSSION))){
   // Use a previously visited pickup for cover. Leave the boss and the
   // encounter running while the player uses normal Force Heal inputs.
   static int shelter,returns,nextRetreat;
   int returning=0;
   if(elapsed==0)shelter=returns=nextRetreat=0;
   if(!shelter&&returns<3&&elapsed>nextRetreat&&ent->health>0&&ent->health<62&&
      ps->groundEntityNum!=ENTITYNUM_NONE&&fabsf(ps->velocity[2])<5.0f){
    for(int j=0;j<k;j++){
     if(goals[j].kind!=14||goals[j].id!=240)continue;
#ifdef SP_GAME
     if(ps->jumpZStart&&ps->jumpZStart>goals[j].lo[2]+120.0f)continue;
#endif
     vec3_t back;
     if(Trigger_Land(ent,&goals[j],back)){
      shelter=t;returns++;
      QA_PRINT("SPEED_COVER %d %d %d\n",t,returns,ent->health);
     }
     break;
    }
   }
   if(shelter){
    int rest=t-shelter;
    cmd->buttons=0;cmd->forwardmove=cmd->rightmove=cmd->upmove=0;
    if(rest>=900&&rest%600<50&&ent->health<95)cmd->generic_cmd=GENCMD_FORCE_HEAL;
    if(rest<9500&&(rest<2200||ent->health<90))return;
    shelter=0;nextRetreat=elapsed+3200;returning=1;
   }
   if(elapsed>=400&&elapsed<450)cmd->generic_cmd=GENCMD_FORCE_PROTECT;
   // The rooftop fight can move behind the parapet. Move to the next
   // available roof only if our landing hull and floor checks allow it.
   if(returning||(elapsed>=2400&&elapsed%3000<50)){
    const int path=(elapsed/3000)%4;
    float x=path<=1?-2644.0f:-3840.0f,y=(path%2)?368.0f:-160.0f;
    TriggerGoal top={1134,13,{x-40,y-42,1096},{x+40,y+42,1270}};
    vec3_t back;int landed=Trigger_Land(ent,&top,back);
    QA_PRINT("SPEED_ROOF %d %d %.0f %.0f %.0f\n",t,landed,ps->origin[0],ps->origin[1],ps->origin[2]);
   }
   for(int i=1;i<ENTITYNUM_WORLD;i++){
    gentity_t *u=&g_entities[i];
    if(!u->inuse||!u->client||!u->NPC||u->health<1||!u->targetname||Q_stricmp(u->targetname,"bobafett"))continue;
    trace_t tr;vec3_t eye,d,to;
    VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;
    VectorCopy(u->client->ps.origin,to);to[2]+=10;
    QA_TRACE(&tr,eye,NULL,NULL,to,MASK_SHOT);
    VectorSubtract(to,eye,d);
    float gap=VectorLength(d);
    int available=ps->ammo[AMMO_METAL_BOLTS];
    int demp=available<40&&ps->ammo[AMMO_POWERCELL]>=8&&(ps->stats[STAT_WEAPONS]&(1<<WP_DEMP2));
    int rocket=available<40&&!demp&&ps->ammo[AMMO_ROCKETS]>0&&(ps->stats[STAT_WEAPONS]&(1<<WP_ROCKET_LAUNCHER));
    // Estimate flight time separately for projectiles and the instant beam.
    // Aim at the predicted position only if the sight line remains open.
    float flight=demp?gap/1800.0f:rocket?gap/900.0f:(available>=40&&(ps->origin[2]>700||available<50))?gap/3000.0f:0;
    float speed=VectorLength(u->client->ps.velocity);
    if(flight>0&&tr.entityNum==i){
     vec3_t aim; trace_t sight;
     if(flight>.65f)flight=.65f;
     VectorMA(to,flight,u->client->ps.velocity,aim);
     QA_TRACE(&sight,eye,NULL,NULL,aim,MASK_SHOT);
     if(sight.entityNum==i||sight.fraction>=.997f)VectorSubtract(aim,eye,d);
    }
    if(elapsed%500<50)QA_PRINT("SPEED_TRACK %d %d %.0f %.0f %.3f %.0f %.0f %.0f\n",t,i,gap,speed,flight,to[0],to[1],to[2]);
    cmd->angles[YAW]=ANGLE2SHORT(atan2f(d[1],d[0])*57.29578f)-ps->delta_angles[YAW];
    cmd->angles[PITCH]=ANGLE2SHORT(-atan2f(d[2],sqrtf(d[0]*d[0]+d[1]*d[1]))*57.29578f)-ps->delta_angles[PITCH];
    cmd->weapon=WP_CONCUSSION;
    // The alternate bolt is instantaneous. Fire only after settling
    // the aim, so walking between rooftops does not spend the pickup.
    vec3_t forward;
    AngleVectors(ps->viewangles,forward,NULL,NULL);
    VectorNormalize(d);
    // Crouch before firing from a roof. Take the primary shot there to
    // avoid a long backwards impulse off the parapet. The same floor,
    // line of sight, weapon and ammunition checks apply on both engines.
    int roof=ps->origin[2]>700;
    cmd->upmove=roof?-127:0;
    cmd->buttons=(gap>(roof?225:125)&&elapsed>=300&&tr.entityNum==i&&DotProduct(forward,d)>.998f&&ps->weapon==WP_CONCUSSION&&(!roof||(ps->pm_flags&PMF_DUCKED)))?
     (!roof&&available>=50?BUTTON_ALT_ATTACK:available>=40?BUTTON_ATTACK:0):0;
    cmd->forwardmove=(!roof&&gap<260?-65:0);
    cmd->rightmove=(!roof&&elapsed>700&&gap>330)?((elapsed/550)%2?60:-60):0;
    if(available<40){
     int rockets=ps->ammo[AMMO_ROCKETS];
     if(demp){
      cmd->weapon=WP_DEMP2;
      cmd->buttons=(tr.entityNum==i&&DotProduct(forward,d)>.998f&&ps->weapon==WP_DEMP2)?BUTTON_ATTACK:0;
     }else if(rocket){
      cmd->weapon=WP_ROCKET_LAUNCHER;
      cmd->buttons=(gap>230&&(gap<970||speed<105)&&tr.entityNum==i&&DotProduct(forward,d)>.997f&&ps->weapon==WP_ROCKET_LAUNCHER)?BUTTON_ATTACK:0;
     }else{
      cmd->weapon=WP_SABER;
      cmd->buttons=(tr.entityNum==i&&ps->weapon==WP_SABER&&gap<570)?BUTTON_ALT_ATTACK:0;
     }
     if(elapsed%1000<50)QA_PRINT("SPEED_BACKUP %d %d %d %d %d\n",t,rockets,cmd->weapon,ps->weapon,cmd->buttons);
    }
    if(ent->health<70&&elapsed%3500<50)cmd->generic_cmd=GENCMD_FORCE_HEAL;
    if(elapsed%500<50)QA_PRINT("SPEED_AMMO %d %d %d %d %.4f\n",t,available,ps->weaponTime,cmd->buttons,DotProduct(forward,d));
    if(elapsed%1000<50)QA_PRINT("SPEED_BOBA %d %d %d %d %d %d %d %.0f %.0f %.0f %.0f\n",t,i,ent->health,u->health,tr.entityNum,ps->weapon,cmd->buttons,gap,eye[0],eye[1],eye[2]);
    return;
   }
  }
  Trigger_Fight(ent,cmd,0);
  if(ent->health<70&&elapsed%3500<50)cmd->generic_cmd=GENCMD_FORCE_HEAL;
  if(elapsed%2000<50)Trigger_Cast("fight",g->id);
  return;
 }
 if(!seen&&elapsed<1800){
  float yaw=atan2f(dy,dx)*57.29578f;
  float pitch=use?-atan2f(aim[2]-ps->origin[2]-ps->viewheight,dist)*57.29578f:0;
  cmd->angles[YAW]=ANGLE2SHORT(yaw)-ps->delta_angles[YAW];
  cmd->angles[PITCH]=ANGLE2SHORT(pitch)-ps->delta_angles[PITCH];
  if(phase==1&&((!use&&dist>5&&(!inside||elapsed<900))||(use&&dist>43&&elapsed<(g->kind==4?1600:650))))cmd->forwardmove=80;
  if(g->kind&&g->kind<=4&&elapsed>=300&&elapsed<(g->kind==4?1800:950)){
   cmd->buttons=g->kind==4?BUTTON_ATTACK:BUTTON_USE;
   if(!button){QA_PRINT("SPEED_USE %s %d %d %d\n",map,t,k,g->id);button=1;}
  }
 }
 if(!seen&&elapsed>=1800&&elapsed<8600&&g->kind==4&&!Q_stricmp(map,"kor1")){
  // Swing across the two latch faces from floor level. Trace the aim for QA.
  vec3_t eye; trace_t sight;
  VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;
  QA_TRACE(&sight,eye,NULL,NULL,aim,MASK_SHOT);
  int hit=sight.entityNum;
  if(elapsed%500<50){
   gentity_t *u=(hit>=0&&hit<ENTITYNUM_WORLD)?&g_entities[hit]:NULL;
   QA_PRINT("QA_LATCH %d %d %d %s %d %.1f %.1f %.1f %.1f %d\n",t,g->id,hit,(u&&u->classname)?u->classname:"-",u?u->health:0,sight.fraction,eye[0],eye[1],eye[2],ps->saberMove);
  }
  cmd->angles[YAW]=ANGLE2SHORT(atan2f(dy,dx)*57.29578f)-ps->delta_angles[YAW];
  cmd->angles[PITCH]=ANGLE2SHORT((elapsed/1400)%2?12:-16)-ps->delta_angles[PITCH];
  cmd->forwardmove=dist>64?85:0;
  cmd->rightmove=(elapsed/800)%2?60:-60;
  if(elapsed%1300<1150)cmd->buttons|=BUTTON_ATTACK;
 }
 // Defeat the Reborn from t41 before crossing the last door trigger.
 if(!seen&&!Q_stricmp(map,"vjun3")&&g->id==582&&Trigger_CounterFight(ent,cmd,g->id,elapsed))return;
 if(!seen&&((!Q_stricmp(map,"t1_sour")&&(g->id==555||g->id==556||g->id==544))||(!Q_stricmp(map,"t1_surprise")&&g->id==730))&&Trigger_CounterFight(ent,cmd,g->id,elapsed))return;
 if(!seen&&g->kind==6&&!Q_stricmp(map,"t2_dpred")&&(g->id==213||g->id==2003)){
  if(elapsed<26000){Trigger_Rax(ent,cmd,g->id);return;}
 }
 if(!seen&&g->id==465&&!Q_stricmp(map,"taspir2")&&inside&&elapsed>=650){
  QA_PRINT("SPEED_LEAVE %s %d %d %d %d %d %d\n",map,t,k,g->id,inside,button,seen);
  k++;phase=0;ready=t+200;return;
 }
 if(!seen&&elapsed>900&&g->kind==6){
  Trigger_Fight(ent,cmd,0);
  if(g->id==21&&!Q_stricmp(map,"yavin1b")&&elapsed<60000){
   int howler=Trigger_Opponent(1);
   if(howler){
    if(!lastOpponent||t/2000!=lastOpponent/2000)
     QA_PRINT("SPEED_DUEL %s %d %d %d %d\n",map,t,g->id,howler,g_entities[howler].health);
    lastOpponent=t;
    return;
   }
   if(lastOpponent&&t-lastOpponent<800)return;
  }
 }
 if(seen&&g->kind==8&&t-ready<105000){
  int droid=Trigger_Opponent(0);
  if(droid){
   if(!lastOpponent||t/2000!=lastOpponent/2000)
    QA_PRINT("SPEED_DUEL %s %d %d %d %d\n",map,t,g->id,droid,g_entities[droid].health);
   lastOpponent=t;
   Trigger_Fight(ent,cmd,droid);
   // A stationary frontal attack lets the droid block repeated swings.
   if(DistanceSquared(ps->origin,g_entities[droid].client->ps.origin)<100*100)
    cmd->rightmove=(t/2400)%2?92:-92;
   return;
  }
  // The map script waits 1500 ms before enabling the next trigger.
  if(t-(lastOpponent?lastOpponent:ready)<2000)return;
 }
 if(seen||elapsed>=(g->kind==6?20000:9500)){
  Trigger_Cast("leave",g->id);
  QA_PRINT("SPEED_LEAVE %s %d %d %d %d %d %d\n",map,t,k,g->id,inside,button,seen);
  k++;phase=0;ready=t+350;
 }
}
