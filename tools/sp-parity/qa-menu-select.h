// Local menu test. Only run when the map sequence explicitly requests it.
extern qboolean Item_SetFocus(itemDef_t *item,float x,float y);
extern qboolean Item_EnableShowViaCvar(itemDef_t *item,int flag);

static void QA_ChooseMenu(int now)
{
 static int next,step,waited;
 const char *target=Cvar_VariableString("qaSpPick");
 if(!target||!target[0]||step>=12||now<next)return;
 int tier=!Q_stricmp(target,"t2_rogue")?2:!Q_stricmp(target,"t1_sour")?1:!Q_stricmp(target,"t3_bounty")?3:!Q_stricmp(target,"taspir1")?4:0;
 if(!tier)return;
 const char *pages[]={"saberMenu","saberstyleMenu","ingameGotoTier","ingameMissionSelect","ingameMissionSelect","ingameMissionSelect","ingameForceSelect","ingameForceSelect","ingameWpnSelect","ingameWpnSelect","ingameWpnSelect","ingameWpnSelect"};
 const char *names[]={"continue","continue",tier==2?"story6":tier==1?"story1":"story11",tier==2?"miss4":tier==1?"miss1":"miss5",tier==2?"accbut4":tier==1?"accbut1":"accbut5","nextscreen_button","protect_fbutton","weaponbutton","demp_button",tier>=3?"concussion_button":tier==2?"repeater_button":"brifle_button","thermal_button","beginmission"};
 menuDef_t *m=Menu_GetFocused();
 if(!m||!m->window.name)return;
 if(step==0&&tier!=3)step=tier==1?2:tier==4?8:1;
 if(step==1&&tier==3&&!Q_stricmp(m->window.name,"ingameGotoTier"))step=2;
 if(!next){next=now+800;return;}
 next=now+150;
 const char *page=m->window.name;
 if((++waited%18)==1)Com_Printf("SPEED_MENU_WAIT %d %d %s %s %s %s\n",now,step,page,names[step],Cvar_VariableString("g_saber"),Cvar_VariableString("ui_saber"));
 if(step>=3&&step<=5){
  if(Q_stricmp(page,tier==2?"ingameMissionSelect2":tier==1?"ingameMissionSelect1":"ingameMissionSelect3"))return;
 }else if(Q_stricmp(page,pages[step]))return;
 if(step<2&&Q_stricmp(Cvar_VariableString("ui_saber"),"saber_sidious_hd"))return;
 if(step>=2&&Q_stricmp(Cvar_VariableString("g_saber"),"saber_sidious_hd"))return;
 const char *name=names[step];
 for(int i=0;i<m->itemCount;i++){
  itemDef_t *x=m->items[i];
  if(!x||!x->window.name||Q_stricmp(x->window.name,name))continue;
  if(!(x->window.flags&WINDOW_VISIBLE)||(x->window.flags&(WINDOW_INACTIVE|WINDOW_DECORATION)))continue;
  if((x->cvarFlags&(CVAR_SHOW|CVAR_HIDE))&&!Item_EnableShowViaCvar(x,CVAR_SHOW))continue;
  if((x->cvarFlags&(CVAR_ENABLE|CVAR_DISABLE))&&!Item_EnableShowViaCvar(x,CVAR_ENABLE))continue;
  if(!(x->window.flags&WINDOW_HASFOCUS)&&!Item_SetFocus(x,x->window.rect.x+8,x->window.rect.y+8))continue;
  if(!(x->window.flags&WINDOW_HASFOCUS))continue;
  Com_Printf("SPEED_MENU %d %d %s %s %s %s\n",now,step,page,name,target,Cvar_VariableString("g_saber"));
  if(step==11){
   if(tier==4){
    if(!x->action||!strstr(x->action,"maptransition taspir1"))continue;
    Com_Printf("SPEED_MENU_GO %s maptransition taspir1\n",target);
   }else Com_Printf("SPEED_MENU_GO %s %s\n",target,Cvar_VariableString("tier_mapname"));
  }
  ++step; waited=0; next=now+950;
  Menu_HandleKey(m,A_ENTER,qtrue);
  Menu_HandleKey(m,A_ENTER,qfalse);
  return;
 }
}
