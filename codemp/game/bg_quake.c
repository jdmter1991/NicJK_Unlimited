/* GPL-2.0. MapForge's private, text-only manifest and presentation table.
 * No filesystem names are interpolated from network media events. */
#ifdef _GAME
#include "g_local.h"
#else
#include "../cgame/cg_local.h"
#endif
#include "bg_quake.h"
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

int BG_Q1Name(const char *text, int length) {
    int i;
    if (!text || !*text) return 0;
    for (i=0;text[i];++i) {
        char c=text[i];
        if (i>=length-1 || !((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
             (c>='0'&&c<='9')||c=='_'||c=='-')) return 0;
    }
    return 1;
}

int BG_Q1File(const char *path,int maximum,void **out) {
    fileHandle_t f=0;
    int n=trap->FS_Open(path,&f,FS_READ);
    *out=NULL;
    if (!f) return 0;
    if (n>0 && n<=maximum && (*out=calloc(1,(size_t)n+1))) {
        trap->FS_Read(*out,n,f);
    }
    trap->FS_Close(f);
    return *out?n:0;
}

static int readMedia(q1_bank_t *b,char *raw) {
    char *line=raw,*end;
    int i;
    if (strncmp(line,"Q1A1",4)) return 0;
    line=strchr(line,'\n');
    if (!line) return 0;
    ++line;
    while (*line) {
        end=strchr(line,'\n');
        if (end) *end=0;
        if (*line=='M') {
            q1_media_t m;
            memset(&m,0,sizeof m);
            if (sscanf(line,"M %d%d%d%d%d%95s%f%f%f%f%f%f%f",&i,&m.kind,&m.flags,&m.frames,
                &m.skins,m.name,m.mins,m.mins+1,m.mins+2,m.maxs,m.maxs+1,m.maxs+2,&m.unit)!=13 ||
                i!=b->modelCount+1 || i>=Q1_MEDIA || !(m.unit>0 && m.unit<1024) ||
                m.kind<0 || m.kind>6 || m.frames<1 || m.frames>4096 || m.skins<0 || m.skins>256) return 0;
            b->models[++b->modelCount]=m;
        } else if (*line=='S') {
            char name[96]={0};
            if (sscanf(line,"S %d%95s",&i,name)!=2 || i!=b->soundCount+1 || i>=Q1_SOUND_COUNT) return 0;
            memcpy(b->sound[++b->soundCount],name,sizeof(name));
        } else if (*line=='F' || *line=='K') {
            q1_animation_t *a;
            char *p=line+1,*next;
            if (b->animCount>=Q1_ANIMS) return 0;
            a=&b->anims[b->animCount++];
            a->skin=*line=='K';
            a->model=(int)strtol(p,&p,10); a->frame=(int)strtol(p,&p,10);
            a->first=(int)strtol(p,&p,10); a->count=(int)strtol(p,&p,10);
            if (a->model!=b->modelCount || !a->model || a->count<1 || a->count>64 ||
                a->first<0 || a->first>4096 || a->frame<0 || a->frame>4096) return 0;
            for (i=0;i<a->count;i++) {
                a->times[i]=(float)strtod(p,&next);
                if (next==p || !(a->times[i]>=0 && a->times[i]<86400)) return 0;
                p=next;
            }
        } else if (*line && *line!='\r') return 0;
        if (!end) break;
        line=end+1;
    }
    return b->modelCount>0;
}

int BG_Q1Manifest(q1_bank_t *b,const char *alias,int assets) {
    void *data;
    int n;
    memset(b,0,sizeof(*b));
    if (!BG_Q1Name(alias,sizeof(b->alias)) || Q_stricmpn(alias,"q1_",3) ||
        !BG_Q1File(va("q1data/%s.qmf",alias),512,&data)) return 0;
    Q_strncpyz(b->alias,alias,sizeof b->alias);
    n=sscanf((const char *)data,"Q1M1 %23s%47s%f%64s%64s%d",b->group,b->map,
             &b->scale,b->hash,b->campaign,&b->logic);
    free(data);
    if (n!=6 || !BG_Q1Name(b->group,sizeof b->group) || !BG_Q1Name(b->map,sizeof b->map) ||
        !(b->scale>=0.5f && b->scale<=4) || strlen(b->hash)!=64 || strlen(b->campaign)!=64 ||
        strspn(b->hash,"0123456789abcdef")!=64 || strspn(b->campaign,"0123456789abcdef")!=64) return 0;
    if (!assets) return 1;
    if (!BG_Q1File(va("q1data/%s.qma",b->group),1024*1024,&data)) return 0;
    n=readMedia(b,(char *)data);
    free(data);
    return n;
}

int BG_Q1Model(const q1_bank_t *b,const char *name) {
    int i;
    if (name && *name) for (i=1;i<=b->modelCount;i++) if (!Q_stricmp(b->models[i].name,name)) return i;
    return 0;
}
int BG_Q1Sound(const q1_bank_t *b,const char *name) {
    int i;
    if (name && *name) for (i=1;i<=b->soundCount;i++) if (!Q_stricmp(b->sound[i],name)) return i;
    return 0;
}
int BG_Q1AFrame(const q1_bank_t *b,int model,int frame,int skin,int time) {
    int i,j;
    if (model<1 || model>b->modelCount || frame<0 ||
        frame>=(skin?b->models[model].skins:b->models[model].frames)) return 0;
    for (i=0;i<b->animCount;i++) {
        const q1_animation_t *a=&b->anims[i];
        if (a->model==model && a->skin==skin && a->frame==frame) {
            float duration=a->times[a->count-1];
            if (duration>0 && a->count>1) {
                float t=fmodf(time*0.001f,duration);
                for (j=0;j<a->count-1;j++) if (t<a->times[j]) return a->first+j;
                return a->first+a->count-1;
            }
            return a->first;
        }
    }
    return frame;
}
