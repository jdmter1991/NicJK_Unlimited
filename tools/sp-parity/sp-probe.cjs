const fs=require('node:fs'),path=require('node:path');
const src=fs.readFileSync(path.join(process.argv[2],'code/cgame/cg_players.cpp'),'latin1');
const insert=src.match(/^\s*CG_BreathPuffs\( cent, tempAngles, ent\.origin \);/gm);
if(!insert||insert.length!==1)throw Error('Missing SP eye sample location');
const add=String.raw`
				if (in_camera && cent->gent->s.number>0 && cent->gent->s.number<MAX_GENTITIES)
				{
					static int nextPose[MAX_GENTITIES];
					const int n = cent->gent->s.number;
					if (nextPose[n]<=cg.time || nextPose[n]>cg.time+100)
					{
						const auto &r = cent->gent->client->renderInfo;
						nextPose[n]=cg.time+100;
						if (cent->currentState.weapon==WP_SABER){
							const auto &saber=cent->gent->client->ps.saber[0];
							const auto &blade=saber.blade[0];
							Com_Printf("CAMPBLADE %d actor=%d state=%d lengths=%.1f,%.1f,%.1f style=%d\n",
								cg.time,n,blade.active?0:2,blade.length,saber.numBlades>1?saber.blade[1].length:0.0f,
								cent->gent->client->ps.saber[1].blade[0].length,cent->gent->client->ps.saberAnimLevel);
						}
						Com_Printf("CAMPFRAME %d %d id%d %d id%d %d pos=%.2f,%.2f,%.2f yaw=%.2f view=%.2f server=%.2f,%.2f,%.2f wp=%d slots=%d%d\n",
							cg.time, n, cent->gent->client->ps.legsAnim, int(r.legsFrame), cent->gent->client->ps.torsoAnim, int(r.torsoFrame),
							ent.origin[0],ent.origin[1],ent.origin[2],AngleNormalize180(tempAngles[YAW]),AngleNormalize180(cent->lerpAngles[YAW]),
							cent->gent->currentOrigin[0],cent->gent->currentOrigin[1],cent->gent->currentOrigin[2],
							cent->currentState.weapon,cent->gent->weaponModel[0]>0,cent->gent->weaponModel[1]>0);
						Com_Printf("CAMPPOSE %d %d eyes=%.2f,%.2f,%.2f yaw=%.2f pitch=%.2f hand=%.2f,%.2f,%.2f\n",
							cg.time, n, r.eyePoint[0],r.eyePoint[1],r.eyePoint[2],
							AngleNormalize180(r.eyeAngles[YAW]),AngleNormalize180(r.eyeAngles[PITCH]),
							r.handRPoint[0],r.handRPoint[1],r.handRPoint[2]);
						Com_Printf("CAMPLOOK %d %d target=%d yaw=%.1f pitch=%.1f\n",
							cg.time,n,r.lookTarget,r.lastHeadAngles[YAW],r.lastHeadAngles[PITCH]);
					}
				}
`;
const dir=process.argv[3];
fs.mkdirSync(dir,{recursive:true});
fs.writeFileSync(path.join(dir,'cg_players_probe.cpp'),src.replace(insert[0],add+insert[0]),'latin1');
const rawCam=fs.readFileSync(path.join(process.argv[2],'code/cgame/cg_camera.cpp'),'latin1');
const shake='CGCam_UpdateShake( cg.refdef.vieworg, cg.refdefViewAngles );';
if(rawCam.split(shake).length!==2)throw Error('Missing SP shake sampling point');
const cam=rawCam.replace(shake,String.raw`Com_Printf("CAMPBASE %d fov=%.2f origin=%.2f,%.2f,%.2f pitch=%.2f yaw=%.2f roll=%.2f start=%d duration=%d amplitude=%.2f\n",
        cg.time,cg.refdef.fov_x,cg.refdef.vieworg[0],cg.refdef.vieworg[1],cg.refdef.vieworg[2],
        cg.refdefViewAngles[0],cg.refdefViewAngles[1],cg.refdefViewAngles[2],
        int(client_camera.shake_start),int(client_camera.shake_duration),client_camera.shake_intensity);
    `+shake);
const enable=/void CGCam_Enable\( void \)\s*\{/;
if(!enable.test(cam)||cam.split('CGCam_Update();').length!==2)throw Error('Missing SP camera sampling point');
fs.writeFileSync(path.join(dir,'cg_camera_probe.cpp'),cam.replace(enable,m=>m+'\n\tCom_Printf("SPCLOCK map=%d server=%d\\n",cg.time,level.time);').replace('CGCam_Update();',String.raw`CGCam_Update();
    {
        static int nextLens;
        if (nextLens<=cg.time || nextLens>cg.time+1){
            nextLens=cg.time+1;
            Com_Printf("CAMPLENS %d fov=%.2f origin=%.2f,%.2f,%.2f pitch=%.2f yaw=%.2f roll=%.2f zt=%d mt=%d pt=%d\n",
                cg.time,cg.refdef.fov_x,cg.refdef.vieworg[0],cg.refdef.vieworg[1],cg.refdef.vieworg[2],
                cg.refdefViewAngles[0],cg.refdefViewAngles[1],cg.refdefViewAngles[2],int(client_camera.FOV_time),int(client_camera.move_time),int(client_camera.pan_time));
        }
    }`),'latin1');
