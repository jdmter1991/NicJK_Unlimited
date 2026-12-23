// Pass a checkout and a fresh .cpp. Compile with assertions enabled.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const [root,out]=process.argv.slice(2);
const c=fs.readFileSync(path.join(root,'codemp/game/g_camera.c'),'latin1').replaceAll('\r','');
function part(first,last){
 const a=c.indexOf(first),b=c.indexOf(last,a);
 assert(a>=0&&b>a,first);return c.slice(a,b+last.length);
}
fs.writeFileSync(out,[
 '#include <cassert>',
 'enum{CAMERA_ZOOMING=4,CAMERA_ACCEL=8};struct{int time;}level;',
 'struct{int info_state;float FOV,FOV2,viewFOV,FOV_time,FOV_duration;}cam;',
 'int Cam_BlendTime(){return level.time-50;}',
 part('static void Cam_SetFov( float fov )','\n}'),
 part('static void Cam_Zoom( float FOV, float duration )','\n}'),
 'void render(){if(false){}',part('else if ( cam.info_state & CAMERA_ZOOMING )','\n\t}'),
 'else cam.viewFOV=cam.FOV;}',
 'void start(){level.time=91750;Cam_Zoom(58,0);Cam_Zoom(60,2400);}',
 'int main(){start();level.time=94100;Cam_Zoom(80,0);render();assert(cam.viewFOV==60);',
 'level.time+=50;render();assert(cam.viewFOV==60&&cam.FOV==60&&!(cam.info_state&CAMERA_ZOOMING));',
 'start();level.time=94050;Cam_Zoom(80,0);render();assert(cam.viewFOV>60&&cam.viewFOV<61);',
 'level.time=94101;Cam_Zoom(80,0);render();assert(cam.viewFOV==80&&cam.FOV==80);',
 'level.time=3000;Cam_Zoom(80,0);Cam_Zoom(40,4000);level.time=7050;Cam_Zoom(50,0);render();assert(cam.viewFOV==50);',
 'Cam_Zoom(20,0);Cam_Zoom(50,3000);level.time+=1450;render();assert(cam.viewFOV==35);}',
].join('\n')+'\n',{flag:'wx'});
