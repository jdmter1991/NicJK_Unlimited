"""Exercise MapForge placements and native FX lifetimes without any game files."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests/saber_styles'))
from check_restore import compile_test


def main():
    source = (ROOT / 'codemp/cgame/cg_mapfx.c').read_text(encoding="latin-1")
    key = (ROOT / 'codemp/swtorfx/swfx_key.h').read_text()
    limits = '\n'.join(line for line in source.splitlines() if line.startswith('#define MAPFX_MAX'))
    start = source.index('#define SWMAP_ACTIVE')
    end = source.index('static qboolean SWMap_Load', start)
    frame = source.index('static void SWMap_Frame', end)
    finish = source.index('\n}', frame) + 2
    compile_test(PRELUDE + key.replace('#pragma once', '') + '\n' + limits + '\n'
                 + source[start:end] + source[frame:finish] + CASES)


PRELUDE = r"""
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
# define Q_stricmp _stricmp
# define Q_stricmpn _strnicmp
#else
# include <strings.h>
# define Q_stricmp strcasecmp
# define Q_stricmpn strncasecmp
#endif
typedef float vec3_t[3],matrix3_t[3][3];
typedef int qboolean;
enum { qfalse=0, qtrue=1 };
#define Com_sprintf snprintf
#define Com_Printf printf
#define VectorCopy(a,b) memcpy((b),(a),sizeof(vec3_t))
#define VectorScale(a,k,b) do {int h;for(h=0;h<3;h++) (b)[h]=(a)[h]*(k);}while(0)
#define DotProduct(a,b) ((a)[0]*(b)[0]+(a)[1]*(b)[1]+(a)[2]*(b)[2])
#define CrossProduct(a,b,c) do {int h;for(h=0;h<3;h++) \
 (c)[h]=(a)[(h+1)%3]*(b)[(h+2)%3]-(a)[(h+2)%3]*(b)[(h+1)%3];}while(0)
static float DistanceSquared(const vec3_t a, const vec3_t b) {
    vec3_t v={a[0]-b[0],a[1]-b[1],a[2]-b[2]};return DotProduct(v,v);
}
static struct { int time; struct { vec3_t vieworg; } refdef;
                struct { unsigned char areamask[1]; } *snap; } cg;
static int available=256,playing,visible=1,lost,calls,killed,missing;
static int CG_SwtorFx_Register(const char *p){assert(p[0]=='/');return ++calls==missing?0:calls;}
static void CG_SwtorFx_Kill(int h){assert(h>0);killed++;}
static int CG_SwtorFx_Free(void){return available;}
static int CG_SwtorFx_Alive(int h){return h!=lost;}
static int CG_SwtorFx_PlayMap(int id,const vec3_t pos, const matrix3_t axes,int seed){
    assert(id==1 && pos[0]==400 && axes[1][1]==-2 && axes[2][2]==0.5f && seed==1234);
    return ++playing;
}
static float Q_flrand(float a,float b){return (a+b)*.5f;}
static int CG_MapFX_Debug(void){return 0;}
static int inPVS(const vec3_t a,const vec3_t b,const unsigned char *mask){
    (void)a;(void)b;(void)mask;return visible;
}
static struct {
    int (*R_InPVS)(const vec3_t,const vec3_t,const unsigned char *);
} imports={inPVS},*trap=&imports;
"""

CASES = r"""
#define START "swmap 1\nmap demo\nunits 310\nsource 0000000000000000\n"
#define LEGACY "fallback maps/demo.tfx\n"
#define PATH "/art/fx/fxspec/test/blue spark.fxspec"
#define RIGHT "1 0 0 0 1 0 0 0 1"
#define SCALE "1 -2 0.5"
#define DELAYS "0.12 0.04 1 2"
#define SEED "12345678000004d2"
static char data[65536],entry[512],modified[512];
static void row(const char *path,const char *axes,const char *scale,const char *times,int change) {
    char p[512];
    uint64_t k;
    snprintf(p,sizeof p,"/resources%s",path);
    k=SWFX_Lookup3(p,strlen(p));
    snprintf(modified,sizeof modified,"fx \"%s\" %08x%08x 400 0 0 %s %s %s " SEED "\n",
             path,(unsigned)(k>>32),(unsigned)k+(unsigned)change,axes,scale,times);
}
static int parse(const char *head,const char *first,const char *second){
    SWMap_Clear();calls=0;
    snprintf(data,sizeof data,"%s%s%s",head,first,second);
    return SWMap_Parse(data,"maps/demo");
}
static void reject(void) {
    assert(!parse(START "effects 2\n",entry,modified) && !calls && !swCount);
}
int main(void) {
    int i,old;
    cg.snap=calloc(1,sizeof *cg.snap);assert(cg.snap);
    row(PATH,RIGHT,SCALE,DELAYS,0);
    memcpy(entry,modified,sizeof entry);
    assert(parse(START "effects 1\n",entry,"") && swCount==1 && calls==1);
    assert(parse(START LEGACY "effects 2\n",entry,entry) && swCount==2 && calls==1);
    assert(!parse(START "effects 2\n",entry,"") && !calls);
    assert(!parse(START "effects 1\n",entry,entry) && !calls);
    assert(!parse(START "effects 32769\n",entry,"") && !calls);
    assert(!parse(START "fallback maps/else.tfx\neffects 1\n",entry,"") && !calls);
    assert(!parse(START "effects 1\n",entry,"unexpected\n") && !calls);
    row(PATH,RIGHT,SCALE,DELAYS,1);reject();
    row("/art/fx/fxspec/../test.fxspec",RIGHT,SCALE,DELAYS,0);reject();
    row(PATH,"1 0 0 0 1 0 0 0 -1",SCALE,DELAYS,0);reject();
    row(PATH,"1 0 0 1 0 0 0 0 1",SCALE,DELAYS,0);reject();
    row(PATH,RIGHT,"nan 1 2",DELAYS,0);reject();
    row(PATH,RIGHT,"1 2 0",DELAYS,0);reject();
    row(PATH,RIGHT,SCALE,"0 0 2 1",0);reject();
    row("/art/fx/fxspec/test/second.fxspec",RIGHT,SCALE,DELAYS,0);
    missing=2;assert(!parse(START "effects 2\n",entry,modified) && calls==2 && !swCount);
    missing=0;assert(parse(START LEGACY "effects 1\n",entry,""));
    assert(swRows[0].delay==120 && swRows[0].jitter==40);
    cg.time=900;SWMap_Frame(1000000);assert(playing==1 && swRows[0].wait==140);
    cg.time=920;SWMap_Frame(1000000);assert(playing==1 && !killed);
    lost=1;cg.time=1039;SWMap_Frame(1000000);assert(playing==1 && !swRows[0].handle);
    cg.time=1040;SWMap_Frame(1000000);assert(playing==2);
    cg.time=800;SWMap_Frame(1000000);assert(killed==1 && playing==3);
    visible=0;SWMap_Frame(1000000);assert(killed==2 && !swRows[0].handle);
    visible=1;cg.time=1050;SWMap_Frame(1000000);assert(playing==4);
    cg.refdef.vieworg[0]=300;SWMap_Frame(1000000);assert(killed==3);
    cg.refdef.vieworg[0]=-300;cg.time+=300;SWMap_Frame(1000000);assert(playing==4);
    cg.refdef.vieworg[0]=0;cg.time+=300;SWMap_Frame(100);assert(playing==4);
    SWMap_Stop();available=64;SWMap_Frame(1000000);assert(playing==4);
    available=256;old=playing;
    for(i=1;i<=SWMAP_ACTIVE;++i)swRows[i]=swRows[0];
    swCount=SWMAP_ACTIVE+1;
    SWMap_Frame(1000000);assert(playing-old==SWMAP_ACTIVE && !swRows[SWMAP_ACTIVE].handle);
    SWMap_Clear();assert(!swCount && !swPlaying && killed==3+SWMAP_ACTIVE);
    free(cg.snap);
    puts("Native map parser, fallback, axes, lifetimes, view filters and playback limits passed");
    return 0;
}
"""


if __name__ == '__main__':
    main()
