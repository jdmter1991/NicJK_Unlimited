/* GPL-2.0. Test binaries only. Ordinary usercmd input and snapshot telemetry.
 * The loopback driver never reads server state and accepts no command strings. */
static void Q1_TestDrive(usercmd_t &cmd) {
    if(!cl.snap.valid || !Cvar_VariableIntegerValue("cl_q1Drive")) return;
    const auto &addr=clc.serverAddress;
    if(addr.type!=NA_LOOPBACK && !(addr.type==NA_IP && addr.ip[0]==127)) return;
    const auto &ps=cl.snap.ps;
    const char *mapInfo=cl.gameState.stringData+cl.gameState.stringOffsets[26];
    if(strncmp(mapInfo,"Q1V1 ",5)) return;
    char alias[48]={},hash[65]={},slots[MAX_CLIENTS+1]={};
    int mode=0,rules=0,seats=0,epoch=0,keys=0,kills=0,enemies=0,secrets=0,total=0,runes=0;
    int fields=sscanf(mapInfo,"Q1V1 %47s%64s%d%d%d%d%d%d%d%d%d%d%32s",alias,hash,&mode,&rules,&seats,
        &epoch,&keys,&kills,&enemies,&secrets,&total,&runes,slots);
    auto member=[](char c){ return c>='a' && c<='f'?27+c-'a':c>='A' && c<='Z'?c-'A'+1:0; };
    int nativeSeat=fields==13 && ps.clientNum>=0 && ps.clientNum<MAX_CLIENTS && slots[ps.clientNum]>='A'?
        member(slots[ps.clientNum]):0;
    static int sequence=-1,previousTime=-1;
    static int forward,side,up,buttons,expiry;
    static float pitch,yaw;
    int now=Sys_Milliseconds();
    if(previousTime!=cl.snap.serverTime) {
        previousTime=cl.snap.serverTime;
        // These files are in the test process's private working directory,
        // outside the VFS and entirely inaccessible to a server or a map.
        FILE *input=fopen("q1_input.txt","rb");
        if(input) {
            int seq,f,s,u,btn,op;
            float p,y;
            if(fscanf(input,"%d %f %f %d %d %d %d %d",&seq,&p,&y,&f,&s,&u,&btn,&op)==8 &&
               p>=-89 && p<=89 && y>=-720 && y<=720 && seq!=sequence &&
               f>=-127 && f<=127 && s>=-127 && s<=127 && u>=-127 && u<=127) {
                sequence=seq; forward=f; side=s; up=u; pitch=p; yaw=y; buttons=btn;
                expiry=now+350;
                if(op==1) CL_AddReliableCommand("quake_ready",qfalse);
                if(op==2) CL_AddReliableCommand("quake_cancel",qfalse);
                if(op==3) Cbuf_AddText("screenshot\n");
                if(op==4) Cbuf_AddText("quit\n");
                if(op==5) CL_AddReliableCommand("quake_botOrder regroup",qfalse);
                if(op==6) CL_AddReliableCommand("quake_botOrder hold",qfalse);
                if(op==7) CL_AddReliableCommand("quake_botOrder follow",qfalse);
                if(op==8) cmd.generic_cmd=GENCMD_FORCE_THROW;
                if(op==9) cmd.generic_cmd=GENCMD_FORCE_PULL;
                if(op==10) cmd.generic_cmd=GENCMD_FORCE_HEAL;
                if(op==23) cmd.generic_cmd=GENCMD_FORCE_PROTECT;
                if(op==24) cmd.generic_cmd=GENCMD_FORCE_SPEED;
                if(op==21) cmd.generic_cmd=GENCMD_SABERATTACKCYCLE;
                if(op==22) cmd.generic_cmd=GENCMD_SABERSWITCH;
                if(op>=11 && op<=20) CL_AddReliableCommand(va("quake_weapon %d",op-10),qfalse);
            }
            fclose(input);
        }
        FILE *out=fopen("q1_view.txt","wb");
        if(out) {
            if(rules!=0) fprintf(out,"%s\n%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
                mapInfo,sequence,cl.snap.serverTime,ps.clientNum,nativeSeat,ps.pm_type,ps.groundEntityNum,
                ps.stats[0],ps.stats[5],ps.fd.forcePower,keys&65535,keys>>16,kills,enemies,secrets,total,
                runes,ps.weapon,ps.fd.saberAnimLevel);
            else fprintf(out,"%s\n%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
                mapInfo,sequence,cl.snap.serverTime,ps.clientNum,ps.generic1,ps.pm_type,ps.groundEntityNum,
                ps.stats[0],ps.stats[5],ps.stats[6],ps.stats[3]&65535,ps.stats[7]&65535,
                ps.stats[9],ps.stats[10],ps.stats[12],ps.stats[13],ps.stats[15],ps.stats[1],ps.stats[2]);
            fprintf(out,"%.4f %.4f %.4f %.4f %.4f %.4f %.3f %.3f %d %d %d\n",
                ps.origin[0],ps.origin[1],ps.origin[2],ps.velocity[0],ps.velocity[1],ps.velocity[2],
                ps.viewangles[0],ps.viewangles[1],ps.viewheight,cl.snap.ping,cl.snap.numEntities);
            for(int i=0;i<cl.snap.numEntities;i++) {
                const auto &e=cl.parseEntities[(cl.snap.parseEntitiesNum+i)&(MAX_PARSE_ENTITIES-1)];
                if(rules!=0 && fields==13 && e.number>=0 && e.number<MAX_CLIENTS && slots[e.number]>='A')
                    fprintf(out,"0 0 %d 0 %.1f %.1f %.1f 0 0 0\n",member(slots[e.number]),
                        e.pos.trBase[0],e.pos.trBase[1],e.pos.trBase[2]);
                if(e.generic1!=229 || !e.modelindex) continue;
                fprintf(out,"%d %d %d %d %.1f %.1f %.1f %.1f %.1f %d\n",e.constantLight,
                    e.modelindex+(e.solid==SOLID_BMODEL?1024:0),e.owner,e.frame,e.pos.trBase[0],e.pos.trBase[1],e.pos.trBase[2],
                    e.apos.trBase[0],e.apos.trBase[1],e.time);
            }
            fprintf(out,"end\n");
            fclose(out);
        }
    }
    if(now>expiry) return;
    cmd.forwardmove=(signed char)forward; cmd.rightmove=(signed char)side; cmd.upmove=(signed char)up;
    cmd.buttons=(buttons&1?BUTTON_ATTACK:0)|(buttons&2?BUTTON_ALT_ATTACK:0)|(buttons&4?BUTTON_USE:0)|
        (buttons&8?BUTTON_FORCE_LIGHTNING:0)|(buttons&16?BUTTON_BLOCK:0)|(buttons&32?BUTTON_FORCEGRIP:0);
    for(int i=0;i<2;i++) {
        int angle=ANGLE2SHORT(i==0?pitch:yaw)-ps.delta_angles[i];
        cmd.angles[i]=angle&65535;
        cl.viewangles[i]=AngleNormalize180(SHORT2ANGLE(cmd.angles[i]));
    }
}
