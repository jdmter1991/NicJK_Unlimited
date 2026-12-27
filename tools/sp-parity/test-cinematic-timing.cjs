// Pass a source tree and a fresh output .cpp. Compile with assertions enabled.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const file=n=>fs.readFileSync(path.join(root,'codemp',n),'latin1').replaceAll('\r','');
const cam=file('cgame/cg_camera.c'),view=file('cgame/cg_view.c'),sv=file('server/sv_main.cpp');
function fn(text,s){
 const i=text.indexOf(s),j=text.indexOf('\n}',i);assert(i>=0&&j>i);
 return text.slice(i,j+2);
}
const start=sv.indexOf('if (svs.hibernation.enabled) {\n\t\tframeMsec =');
const end=sv.indexOf('// don\'t let it scale below',start);assert(start>=0&&end>start);
const shake=fn(cam,'static void CG_CampaignCameraShake( const centity_t *cent');
const screen=fn(view,'void CG_CalcScreenEffects(void)\n{');
const code=[
 '#include <cassert>','#include <cmath>',
 'typedef float vec3_t[3]; constexpr int CAMF_ON=1, GT_SINGLE_PLAYER=2;',
 'struct entityState_t {int generic1;struct {int trTime,trDuration;} pos;struct{vec3_t trDelta;} apos;};struct centity_t {entityState_t currentState;};',
 'struct {int time;struct{vec3_t vieworg,viewangles;}refdef;}cg;',
 'struct {int shake_start,shake_duration;float shake_intensity;}cgScreenEffects;',
 'int calls=0,music=0,regular=0;bool active=true;',
 'float Q_flrand(float,float){calls++;return 1.f;}float CG_CampaignCameraFOVAvg(const centity_t*){return 45.f;}',
 'void VectorAdd(vec3_t a,vec3_t b,vec3_t c){for(int i=0;i<3;i++)c[i]=a[i]+b[i];}',
 'void CG_SE_UpdateShake(vec3_t,vec3_t){regular++;}void CG_SE_UpdateMusic(){music++;}bool CG_CampaignCameraOn(){return active;}',
 shake,screen,
 'struct var{int integer;float value;};bool skip;int Cvar_VariableIntegerValue(const char*){return skip;}',
 'int step(int gametype,float scale,bool skipping,bool sleep){skip=skipping;',
 'struct{struct{bool enabled;}hibernation;}svs={{sleep}};',
 'var type={gametype,0},fps={40,0},hib={10,0},ts={0,scale};var *sv_gametype=&type,*sv_fps=&fps,*sv_hibernateFPS=&hib,*com_timescale=&ts;int frameMsec;',
 sv.slice(start,end),'return frameMsec;}',
 'int main(){centity_t c={};auto &s=c.currentState;s.generic1=CAMF_ON;',
 'auto test=[&](int t,float target){vec3_t org={},angles={};cg.time=t;calls=0;CG_CampaignCameraShake(&c,org,angles);',
 'assert(calls==(target?5:0));for(int i=0;i<3;i++){assert(fabs(org[i]-target)<.0001);assert(fabs(angles[i]-target)<.0001);}};',
 'cgScreenEffects={100,100,4};test(90,0);test(150,3);test(201,0);',
 's.pos={100,200};s.apos.trDelta[0]=8;cgScreenEffects={150,40,4};test(170,3);test(210,0);',
 's.pos={220,100};test(245,7);CG_CalcScreenEffects();assert(!regular&&music==1);',
 'active=false;CG_CalcScreenEffects();assert(regular==1&&music==2);',
 'assert(step(2,100,true,false)==50);assert(step(2,1,false,false)==25);assert(step(2,2,false,false)==50);',
 'assert(step(0,100,true,false)==2500);assert(step(2,100,true,true)==100);',
 '}'
].join('\n');
fs.writeFileSync(out,code,{flag:'wx'});
