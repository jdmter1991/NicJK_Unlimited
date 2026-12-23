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
 int use=g->kind==1||g->kind==4;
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
   p[axis]=(side<0?g->lo[axis]:g->hi[axis])+margin*side;
   p[1-axis]+=(j-1)*(use?margin*.8f:.27f*(g->hi[1-axis]-g->lo[1-axis]));
  }
  p[2]=(h==0?g->lo[2]+48:h==1?aim[2]+4:g->hi[2]+32);
  if(pass)p[2]=(h==0?aim[2]+48:h==1?g->hi[2]-48:g->lo[2]+92);
  if(mount)p[2]+=100;
  VectorCopy(p,q);q[2]=g->lo[2]-172;
  QA_TRACE(&floor,p,lo,hi,q,MASK_PLAYERSOLID);
  if(floor.startsolid||floor.allsolid||floor.fraction>=1||floor.plane.normal[2]<.55f)continue;
  VectorCopy(floor.endpos,p);p[2]+=mount?60:2;
  if(!use&&(p[2]+36<g->lo[2]||p[2]-20>g->hi[2]))continue;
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
  if(i==4&&(mount||g->kind==5||(g->kind==6&&g->id==213&&!Q_stricmp(QA_MAP,"t2_dpred"))))score+=1000;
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
 static int nextHop,nextLog,prev,lastAlive,cleared;
 static vec3_t returnPos;
 const char *group=id==582?"unlocklastdoor":id==730?"tuskin_counter":id==544?"end_cin":"locked_2";
 playerState_t *ps=&ent->client->ps;
 int count=0,target=0,priority=2;
 float best=1e9f;
 if(elapsed<1200){nextHop=nextLog=prev=cleared=lastAlive=0;return 0;}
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
  }else if(!guard&&(!u->target||(Q_stricmp(u->target,group)&&(id!=556||Q_stricmp(u->target,"locked")))))continue;
  float d=Distance(ps->origin,u->client->ps.origin);
  count++;
  if(rank<priority||(rank==priority&&d<best)){best=d;target=i;priority=rank;}
 }
 int t=level.time;
 if(t>=nextLog||target!=prev){
  QA_PRINT("QA_COUNTER %d %d %d %d %d %.1f %d\n",t,id,count,target,target?g_entities[target].health:0,best,ent->health);
  if(target)QA_PRINT("SPEED_DUEL %s %d %d %d %d\n",id==1218?"taspir2":(id==582||id==87)?"vjun3":id==730?"t1_surprise":"t1_sour",t,id,target,g_entities[target].health);
  nextLog=t+1000;prev=target;
 }
 // The counter can start a delayed second wave or an ending script.
 if(elapsed>90000){
  if(target)QA_PRINT("SPEED_UNFINISHED %d %d %d %d\n",t,id,target,g_entities[target].health);
  return 0;
 }
 if(!target&&id==730&&elapsed<40000)return 1;
 if(!target)return lastAlive&&t-lastAlive<4800;
 lastAlive=t;
 gentity_t *u=&g_entities[target];
 // Reposition behind a turning saber opponent using the same floor checks.
 int duel=id==582||id==1218||id==87;
 float facing=u->client->ps.viewangles[YAW]*.017453293f;
 float front=(ps->origin[0]-u->client->ps.origin[0])*cosf(facing)+(ps->origin[1]-u->client->ps.origin[1])*sinf(facing);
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
   nextHop=t+(duel?350:1100);return 1;
  }
  nextHop=t+500;
 }
 Trigger_Fight(ent,cmd,target);
 if(duel&&best<105){
  cmd->angles[PITCH]=ANGLE2SHORT(8)-ps->delta_angles[PITCH];
  cmd->forwardmove=best>52?90:0;
  cmd->rightmove=(t/850)%2?25:-25;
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
 static int n,k,last,ready,phase,report,started,wasCamera,inside,seen,button,record;
 static int lastOpponent,sceneCount,skipPressed;
 static char map[96];static vec3_t aim;
 playerState_t *ps=&ent->client->ps;
 int t=level.time;
 if(t<last||!map[0]||Q_stricmp(map,QA_MAP)){
  char name[96];
  Q_strncpyz(map,QA_MAP,sizeof(map));
  skipPressed=n=k=phase=report=started=wasCamera=inside=seen=button=record=0;
  FILE *fp=fopen(QA_FILE,"rt");
  if(fp){
   if(fscanf(fp,"%95s",name)==1&&!Q_stricmp(name,map)){
    while(n<128){
     TriggerGoal *g=&goals[n];
     if(fscanf(fp,"%d%d%f%f%f%f%f%f",&g->id,&g->kind,&g->lo[0],&g->lo[1],&g->lo[2],&g->hi[0],&g->hi[1],&g->hi[2])!=8)break;
     n++;
    }
   }
   fclose(fp);
  }
  ready=t+(!Q_stricmp(map,"yavin2")?18000:7000);
  QA_PRINT("SPEED_LOAD %s %d %d\n",map,t,n);
#ifdef SP_GAME
  extern cvar_t *g_spskill;
  QA_PRINT("SPEED_SKILL %d\n",g_spskill->integer);
#else
  QA_PRINT("SPEED_SKILL %d\n",g_npcspskill.integer);
#endif
 }
 last=t;
 if(t>=report||wasCamera!=camera||record!=k){
  if(!Q_stricmp(map,"t2_dpred"))QA_PRINT("QA_SUPPLY %d %d %d %d %d\n",t,k,ps->stats[STAT_ARMOR],ps->weapon,ps->ammo[AMMO_BLASTER]);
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
  if(!wasCamera){
   Trigger_Cast("camera",phase?goals[k].id:-1);
   if(phase)sceneCount++;
  }
  if(phase)seen=1;
   wasCamera=1;ready=t+(phase&&k<n&&goals[k].kind==8?150:3000);
  return;
 }
 wasCamera=0;
 if(ent->health<=0||t<ready||k>=n)return;
 TriggerGoal *g=&goals[k];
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
 int use=g->kind==1||g->kind==4;
 if(!inside&&!use&&ps->origin[0]>=g->lo[0]-14&&ps->origin[0]<=g->hi[0]+14&&
    ps->origin[1]>=g->lo[1]-14&&ps->origin[1]<=g->hi[1]+14&&
    ps->origin[2]+30>=g->lo[2]&&ps->origin[2]-20<=g->hi[2]){
  QA_PRINT("SPEED_INSIDE %s %d %d %d\n",map,t,k,g->id);inside=1;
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
