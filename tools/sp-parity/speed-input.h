// Local QA builds only. Write the same usercmd fields as the keyboard and
// mouse. No entity, physics, task, camera or player-state writes.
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
typedef struct {vec3_t xyz; float range; int mode,ms;} speedGoal;
static speedGoal qaGoals[512];
// Choose a nearby traversable heading. Sweep a player-sized box at
// step height. The engine is still responsible for collision and jumping.
static float Speed_Heading(playerState_t *ps,float yaw,float dist,float dz,int stuck,int *jump){
 vec3_t a,b,lo={-14,-14,-5},hi={14,14,30};
 float best=-1e9f,chosen=yaw,reach=dist<152?dist:152;
 int k,first=stuck/2350%2?1:-1;
 trace_t tr;
 VectorCopy(ps->origin,a);
 if(reach<20)return yaw;
 for(k=0;k<11;k++){
  int turn=((k+1)/2)*(k%2?first:-first);
  float heading=yaw+turn*22.5f,r=heading*0.017453293f;
  float length,score;
  b[0]=a[0]+reach*cosf(r);b[1]=a[1]+reach*sinf(r);b[2]=a[2];
  QA_TRACE(&tr,a,lo,hi,b,MASK_PLAYERSOLID);
  length=tr.fraction*reach;
  if(!k&&tr.fraction>=.997f&&stuck<950)return yaw;
  if(!k&&tr.fraction<.6f&&dz>-32){
   vec3_t top,to;
   VectorCopy(a,top);VectorCopy(b,to);top[2]+=55;to[2]+=55;
   QA_TRACE(&tr,top,lo,hi,to,MASK_PLAYERSOLID);
   if(tr.fraction>.88f&&!tr.startsolid){*jump=1;return yaw;}
  }
  score=length*(1.0f-0.123f*fabsf((float)turn));
  if(stuck>850&&turn*first>0)score+=25;
  if(score>best){best=score;chosen=heading;}
 }
 return chosen;
}
static void Speed_Input(gentity_t *ent,usercmd_t *cmd,int camera){
 static int n,index,last,report,started,held,once,progress,act,inspect,timeSeen,trunk;
 static float best;
 static char map[128];
 int t=level.time, i,combat=-1;
 float dist,yaw,dz,dy,dx,speed,aim,aimPitch=0,rel,closest=205;
 vec3_t eye,delta;
 trace_t tr;
 speedGoal *g;
 playerState_t *ps=&ent->client->ps;
 if(t<last || !map[0] || Q_stricmp(map,QA_MAP)){
  FILE *fp=fopen(QA_FILE,"rt");
  char key[96];
  Q_strncpyz(map,QA_MAP,sizeof(map));
  n=index=report=started=held=progress=act=inspect=timeSeen=trunk=0;
  once=-1;best=1e9f;
  if(fp){
   if(fscanf(fp,"%95s",key)==1&&!Q_stricmp(key,map)){
    while(n<512){
     g=&qaGoals[n];
     if(fscanf(fp,"%f%f%f%f%d%d",&g->xyz[0],&g->xyz[1],&g->xyz[2],&g->range,&g->mode,&g->ms)!=6)break;
     n++;
    }
   }
   fclose(fp);
  }
  QA_PRINT("SPEED_LOAD %s %d %d\n",map,t,n);
#ifdef SP_GAME
  extern cvar_t *g_spskill;
  QA_PRINT("SPEED_SKILL %d\n",g_spskill->integer);
#else
  QA_PRINT("SPEED_SKILL %d\n",g_npcspskill.integer);
#endif
 }
 last=t;
 if(t>=report||once!=camera||timeSeen!=index){
  QA_PRINT("SPEED_FRAME %s %d %d %d %d %.1f %.1f %.1f %.1f %d %d\n",map,t,camera,index,n,ps->origin[0],ps->origin[1],ps->origin[2],ps->viewangles[YAW],ent->health,ps->weapon);
#ifndef SP_GAME
  for(i=1;i<level.num_entities;i++){
   gentity_t *a=&g_entities[i];
   if(!a->inuse||!a->client||a->s.eType!=ET_NPC)continue;
   if(a->client->NPC_class==CLASS_REMOTE&&a->NPC&&a->NPC->goalEntity){
    float *v=a->r.currentOrigin,*d=a->NPC->goalEntity->r.currentOrigin;
    QA_PRINT("SPEED_REMOTE %d %d %.1f %.1f %.1f %.1f %.1f %.1f %d %d %d\n",t,i,v[0],v[1],v[2],d[0],d[1],d[2],a->NPC->goalRadius,a->client->ps.gravity,a->client->ps.eFlags2);
   }
   if(camera&&a->client->ps.legsAnim>=BOTH_CIN_1&&a->client->ps.legsAnim<=BOTH_CIN_50){
    playerState_t *p=&a->client->ps;
    QA_PRINT("SPEED_ANIM %d %d %d %d %d %d %d\n",t,i,p->legsAnim,p->legsTimer,p->torsoTimer,p->commandTime,BG_AnimLength(a->localAnimIndex,p->legsAnim));
   }
  }
#endif
  once=camera;report=t+400;timeSeen=index;
 }
 // Only send controls during actual play. Let the original camera consume
 // an empty player command and leave all ICARUS overrides in place.
 cmd->forwardmove=cmd->rightmove=cmd->upmove=0;cmd->buttons=0;
 if(camera||ent->health<=0){held=t+450;progress=t+450;return;}
 if(!started){started=t;held=t+600;}
 if(t<held||index>=n)return;
 g=&qaGoals[index];
 dx=g->xyz[0]-ps->origin[0];dy=g->xyz[1]-ps->origin[1];dz=g->xyz[2]-ps->origin[2];
 dist=sqrtf(dx*dx+dy*dy);
 if(!progress||dist<best-24){progress=t;best=dist;}
 yaw=atan2f(dy,dx)*57.29578f;aim=yaw;
 speed=dist<55?72:127;
 if(g->mode==8&&index+1<n&&t-progress>3500){
  // An optional navigation point can be off the playable surface.
  // Try the next heading from the current position. Never skip an action.
  QA_PRINT("SPEED_DETOUR %s %d %d %.1f %.1f\n",map,t,index,dist,dz);
  index++;act=progress=inspect=0;best=1e9f;return;
 }
 if(act||(dist<g->range&&fabsf(dz)<160)){
  if(!act){act=t; QA_PRINT("SPEED_GOAL %s %d %d %d\n",map,t,index,g->mode);}
  if(t-act>=g->ms){index++;act=progress=inspect=0;best=1e9f;return;}
  speed=0;
  if(g->mode==1&&(t-act)%650<150)cmd->buttons|=BUTTON_USE;
  if(g->mode==2){
   if((t-act)%1250<1020)cmd->buttons|=BUTTON_ATTACK;
   if(dist>39)speed=85;
   // A low trunk may lie under a standing swing. Back up for the next
   // attack and try a crouched swing if the first pair missed.
   if(t-act>2400&&dz<0){
    cmd->upmove=-127;
    if(dist<54&&t-act<3250)speed=-75;
    else if(dist>48)speed=72;
    else speed=0;
   }
  }
  if(g->mode==3)cmd->upmove=127;
  if(g->mode==4)cmd->buttons|=BUTTON_ALT_ATTACK;
  if(g->mode==5)cmd->upmove=-127;
  if(g->mode==6){cmd->buttons|=BUTTON_ATTACK;speed=90;}
  aimPitch=-atan2f(dz-ps->viewheight,dist)*57.29578f;
 }else{
  int stuck=t-progress,jump=0;
  float heading=Speed_Heading(ps,yaw,dist,dz,stuck,&jump);
  if(jump)cmd->upmove=127;
  yaw=heading;
  if(stuck>750){
   if(stuck%1600<420)cmd->upmove=127;
   if(stuck%2600>1800&&stuck%2600<1950)cmd->buttons|=BUTTON_USE;
   if(stuck%1500>650)cmd->buttons|=BUTTON_ATTACK;
   if(stuck>1700)yaw+=(stuck/1950%2?1:-1)*(stuck%1950>1450?65:18);
  }else if(dz>42&&dist<120)cmd->upmove=127;
  if(g->mode==5&&dist<155)cmd->upmove=-127;
  // A running jump has to begin on the takeoff ledge, while steering
  // points across the gap. A downward collision probe would steer away.
  if((g->mode==3||g->mode==9)&&dist<(g->mode==9?600:315)&&stuck<1750){yaw=aim;speed=127;cmd->upmove=127;}
  // The short SP jump can land on the lower trail. Climb the accessible
  // bank south of the ledge, then return to the original landing marker.
  if(g->mode==3&&!Q_stricmp(map,"yavin1b")&&ps->origin[2]<435&&ps->origin[0]>-1180){
   yaw=aim=atan2f(1695-ps->origin[1],-1190-ps->origin[0])*57.29578f;
   cmd->upmove=t%800<420?127:0;
   speed=127;
  }
  if(trunk==2&&g->mode==8){
   float x=-1515-ps->origin[0],y=1650-ps->origin[1];
   if(x*x+y*y<14*14)trunk=t;
   else{yaw=aim=atan2f(y,x)*57.29578f;speed=72;cmd->upmove=0;}
  }
  if(trunk>2&&g->xyz[1]<2000&&g->xyz[0]<-1600){
   // Follow the centre of the fallen log. Its sides are open.
   yaw=aim;speed=t-trunk<350?0:100;cmd->upmove=t-trunk>=550&&t-trunk<800?127:0;
  }
 }
 VectorCopy(ps->origin,eye);eye[2]+=ps->viewheight;
 if(act&&g->mode==2&&!Q_stricmp(map,"yavin1b")&&g->xyz[1]>0){
  // Move east out of the falling tree's path as soon as the cut lands.
  QA_TRACE(&tr,eye,NULL,NULL,g->xyz,MASK_SHOT);
  if(trunk<2&&tr.entityNum>=0&&tr.entityNum<ENTITYNUM_WORLD&&
     g_entities[tr.entityNum].classname&&!Q_stricmp(g_entities[tr.entityNum].classname,"func_breakable"))trunk=1;
  else if(trunk)trunk=2;
  if(trunk==2){cmd->buttons=0;cmd->upmove=0;yaw=0;speed=ps->origin[0]<-1470?127:0;}
 }
 // Only aim at live, visible hostile NPCs. Never select allies by distance.
 if(g->mode==7)closest=850;
 if(!act||g->mode==7)for(i=1;i<ENTITYNUM_WORLD;i++){
  gentity_t *other=&g_entities[i];
  float r;
  if(!other->inuse||!other->client||other->health<1||!other->takedamage)continue;
  if(other->client->playerTeam!=QA_HOSTILE&&other->enemy!=ent)continue;
  VectorSubtract(other->client->ps.origin,eye,delta);
  r=VectorLength(delta);
  if(r>=closest)continue;
  QA_TRACE(&tr,eye,NULL,NULL,other->client->ps.origin,MASK_SHOT);
  if(tr.fraction<1&&tr.entityNum!=i)continue;
  combat=i;closest=r;
 }
 if(combat>=0){
  VectorSubtract(g_entities[combat].client->ps.origin,eye,delta);
  aim=atan2f(delta[1],delta[0])*57.29578f;
  aimPitch=-atan2f(delta[2]+12,sqrtf(delta[0]*delta[0]+delta[1]*delta[1]))*57.29578f;
  if(closest<135||ps->weapon!=WP_SABER)cmd->buttons|=BUTTON_ATTACK;
  if((closest<125&&(g->mode!=8||ent->health>75))||act||g->mode==7){
   yaw=aim;speed=127;
   if(ps->weapon==WP_SABER&&closest<105){
    // Keep the edge of the blade on the target. Jump recovery and
    // holding forward against a small droid both spoil close swings.
    cmd->upmove=0;cmd->buttons&=~BUTTON_USE;
    if(t%1275>1100)cmd->buttons&=~BUTTON_ATTACK;
    if(closest<45){yaw+=180;speed=95;}
    else if(closest<76){yaw+=((t/850)%2?90:-90);speed=65;}
    if(delta[2]<-32||delta[2]>45)cmd->upmove=delta[2]<-32?-127:127;
   }else if(closest<47)speed=0;
   if(act&&closest>130){int hop=0;yaw=Speed_Heading(ps,yaw,closest,delta[2],0,&hop);if(hop)cmd->upmove=127;}
   if(!Q_stricmp(map,"yavin1b")&&ps->origin[0]>-700&&ps->origin[0]<-430&&ps->origin[1]>4250&&ps->origin[2]>470&&closest<125){
    // Keep both feet on the narrow ambush ledge to finish the duel
    // before going down to the clearing.
    cmd->upmove=0;yaw=aim;speed=closest>69?75:0;
   }
  }
 }
 if(t>=inspect&&(act||combat>=0||t-progress>1300)){
  int id;
  QA_TRACE(&tr,eye,NULL,NULL,g->xyz,MASK_SHOT);
  id=tr.entityNum;
  QA_PRINT("SPEED_AIM %s %d point=%d range=%.1f dz=%.1f hit=%d hull=%s hp=%d fraction=%.3f opponent=%d buttons=%d enemyhp=%d distance=%.1f\n",
    map,t,index,dist,dz,id,(id>=0&&id<ENTITYNUM_WORLD&&g_entities[id].classname)?g_entities[id].classname:"-",
    (id>=0&&id<ENTITYNUM_WORLD)?g_entities[id].health:0,tr.fraction,combat,cmd->buttons,combat>=0?g_entities[combat].health:0,combat>=0?closest:0);
  inspect=t+500;
 }
 rel=(yaw-aim)*0.017453293f;
 cmd->forwardmove=(signed char)(cosf(rel)*speed);
 cmd->rightmove=(signed char)(-sinf(rel)*speed);
 cmd->angles[YAW]=ANGLE2SHORT(aim)-ps->delta_angles[YAW];
 cmd->angles[PITCH]=ANGLE2SHORT(aimPitch)-ps->delta_angles[PITCH];
}
