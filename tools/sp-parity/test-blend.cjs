// Pass g_camera.c and a fresh .cpp filename. Compile with assertions enabled.
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),src=fs.readFileSync(file,'latin1').replaceAll('\r','');
function extract(name){
 const start=src.indexOf('static int '+name+'( void )\n{');
 const end=src.indexOf('\n}',start);
 assert(start>=0&&end>start);
 return src.slice(start,end+2);
}
for(const field of ['move_time','pan_time','FOV_time','fade_time'])assert(src.includes('cam.'+field+' = Cam_BlendTime();'));
fs.writeFileSync(out,[
 '#include <cassert>',
 'struct {int time;bool newSession;} level;',
 'int firstCameraPlayerTime; bool g_inCamera,skipping;',
 'void Cam_RecordPlayerStart(){} bool G_CampaignSkippingCinematic(){return skipping;}',
 extract('Cam_ScriptTime'),extract('Cam_BlendTime'),
 'int main(){',
 'g_inCamera=true;level.time=9000;firstCameraPlayerTime=-1;assert(Cam_BlendTime()==9000);',
 'firstCameraPlayerTime=9000;',
 'for(int fresh=0;fresh<=1;fresh++){level.newSession=fresh;',
 ' for(int t=0;t<200;t+=25){level.time=9000+t;assert(Cam_BlendTime()==level.time-(1700+200*fresh+(t?50*(1+t/50):0)));}',
 '}',
 'level.time=9200;assert(Cam_BlendTime()==9150);',
 'level.time=233800;assert(Cam_ScriptTime()==233800);assert(Cam_BlendTime()==233750);',
 'skipping=true;assert(Cam_BlendTime()==233800);',
 'skipping=false;g_inCamera=false;assert(Cam_BlendTime()==233800);',
 '}'
].join('\n'),{flag:'wx'});
