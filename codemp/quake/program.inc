/* GPL-2.0. v6 execution. References are handles, including those held in globals.
 * No global value can name host memory. No content-supplied command is evaluated. */
#include "native.h"
static q1_protect_t protectFilter;
extern "C" void Q1_SetProtect(q1_protect_t filter) { protectFilter=filter; }
static int currentArgc, localsUsed;
static int locals[32768];
static int checkSeat;
static float nextCheck;
static int pendingTrigger, pendingActor;
static double nextPrompt;
static bool committing;
static int damageFunction, spawnFunction, spawnInProgress;
static constexpr int KEY_MASK=(1<<17)|(1<<18);
static void builtin(int index);
static void call(int number,int argc);
static void syncKeys(int seat);
static int word(float v) {
    return std::isfinite(v) && double(v)>=-2147483648. && double(v)<2147483648.?int(v):0;
}
static void run(int pc) {
    auto *w=rawGlobals;
    auto *f=reinterpret_cast<float *>(w);
    for(;;) {
        if(--budget<0) fail("QuakeC instruction limit");
        if(unsigned(pc)>=code.size()) fail("PC outside program");
        const auto &s=code[pc++];
        const int a=uint16_t(s.a), b=uint16_t(s.b), c=uint16_t(s.c);
        switch(s.op) {
        case OP_DONE: case OP_RETURN:
            std::memmove(w+OFS_RETURN,w+a,12); return;
        case OP_MUL_F: f[c]=f[a]*f[b]; break;
        case OP_MUL_V: f[c]=DotProduct(f+a,f+b); break;
        case OP_MUL_FV: VectorScale(f+b,f[a],f+c); break;
        case OP_MUL_VF: VectorScale(f+a,f[b],f+c); break;
        case OP_DIV_F: f[c]=f[a]/f[b]; break;
        case OP_ADD_F: f[c]=f[a]+f[b]; break;
        case OP_ADD_V: VectorAdd(f+a,f+b,f+c); break;
        case OP_SUB_F: f[c]=f[a]-f[b]; break;
        case OP_SUB_V: VectorSubtract(f+a,f+b,f+c); break;
        case OP_EQ_F: f[c]=f[a]==f[b]; break;
        case OP_NE_F: f[c]=f[a]!=f[b]; break;
        case OP_EQ_V: f[c]=VectorCompare(f+a,f+b); break;
        case OP_NE_V: f[c]=!VectorCompare(f+a,f+b); break;
        case OP_EQ_E: case OP_EQ_FNC: f[c]=w[a]==w[b]; break;
        case OP_NE_E: case OP_NE_FNC: f[c]=w[a]!=w[b]; break;
        case OP_EQ_S: f[c]=!std::strcmp(PR_GetString(w[a]),PR_GetString(w[b])); break;
        case OP_NE_S: f[c]=std::strcmp(PR_GetString(w[a]),PR_GetString(w[b]))!=0; break;
        case OP_LE: f[c]=f[a]<=f[b]; break;
        case OP_GE: f[c]=f[a]>=f[b]; break;
        case OP_LT: f[c]=f[a]<f[b]; break;
        case OP_GT: f[c]=f[a]>f[b]; break;
        case OP_NOT_F: f[c]=!f[a]; break;
        case OP_NOT_ENT: case OP_NOT_FNC: f[c]=!w[a]; break;
        case OP_NOT_V: f[c]=!f[a]&&!f[a+1]&&!f[a+2]; break;
        case OP_NOT_S: f[c]=!PR_GetString(w[a])[0]; break;
        case OP_AND: f[c]=f[a]&&f[b]; break;
        case OP_OR: f[c]=f[a]||f[b]; break;
        case OP_BITAND: f[c]=float(word(f[a])&word(f[b])); break;
        case OP_BITOR: f[c]=float(word(f[a])|word(f[b])); break;
        case OP_LOAD_F: case OP_LOAD_V: case OP_LOAD_S: case OP_LOAD_ENT:
        case OP_LOAD_FLD: case OP_LOAD_FNC: case OP_ADDRESS: {
            auto *e=PROG_TO_EDICT(w[a]);
            const int ofs=w[b], len=s.op==OP_LOAD_V?3:1;
            if(ofs<0 || ofs>vmFields-len) fail("field offset %d",ofs);
            if(s.op==OP_ADDRESS) {
                if(e==pool && !spawning) {
                    if(w[a]) { w[c]=-1; break; }
                    fail("store to world after spawn");
                }
                // Encode slot, generation and field, never an address.
                w[c]=int(uint32_t(w[a])*WORDS+ofs);
            } else std::memcpy(w+c,e->w+ofs,len*4);
            break;
        }
        case OP_STORE_F: case OP_STORE_V: case OP_STORE_S: case OP_STORE_ENT:
        case OP_STORE_FLD: case OP_STORE_FNC:
            std::memmove(w+b,w+a,s.op==OP_STORE_V?12:4); break;
        case OP_STOREP_F: case OP_STOREP_V: case OP_STOREP_S: case OP_STOREP_ENT:
        case OP_STOREP_FLD: case OP_STOREP_FNC: {
            uint32_t p=w[b];
            int id=(p/WORDS)&(MAX_ED-1), ofs=p&(WORDS-1), count=s.op==OP_STOREP_V?3:1;
            if(p==UINT32_MAX) break;
            if(id>=sv.num_edicts || ofs>vmFields-count || (!id&&!spawning)) fail("bad field store");
            if(uint32_t(pool[id].serial&1023)!=p/WORDS/MAX_ED) break;
            int before=word(pool[id].v.items)&KEY_MASK;
            std::memcpy(pool[id].w+ofs,w+a,4*count);
            if(cfg.mode==Q1_COOP && id>0 && id<=svs.maxclients && !spawnInProgress &&
               ofs==offsetof(entvars_t,items)/4 && before!=(word(pool[id].v.items)&KEY_MASK)) syncKeys(id-1);
            break;
        }
        case OP_IF: if(w[a]) pc+=s.b-1; break;
        case OP_IFNOT: if(!w[a]) pc+=s.b-1; break;
        case OP_GOTO: pc+=s.a-1; break;
        case OP_STATE: {
            auto *self=PROG_TO_EDICT(g.self);
            if(self==pool && !spawning) fail("invalid state owner");
            self->v.nextthink=g.time+.1f; self->v.frame=f[a]; self->v.think=w[b]; break;
        }
        default:
            if(s.op<OP_CALL0 || s.op>OP_CALL8) fail("bad opcode %d",s.op);
            call(w[a],s.op-OP_CALL0);
        }
    }
}

static void call(int number,int argc) {
    if(number<=0 || size_t(number)>=fn.size()) fail("invalid function %d",number);
    if(number==damageFunction && argc>=3) {
        auto *victim=PROG_TO_EDICT(rawGlobals[OFS_PARM0]);
        auto *attacker=PROG_TO_EDICT(rawGlobals[OFS_PARM2]);
        if(client(victim) && client(attacker) && victim!=attacker && cfg.mode==Q1_COOP && !cfg.friendlyFire) return;
        if(client(victim)) {
            // Apply JA protection before the local program processes armor.
            // World damage, scripted traps, self hits and PvP do not qualify.
            if(argc>=4 && protectFilter && cfg.mode<Q1_DM && cfg.rules!=Q1_CLASSIC &&
               victim->v.takedamage && !victim->v.deadflag && victim->v.health>0 &&
               !(word(victim->v.flags)&FL_GODMODE) && attacker!=pool && !attacker->free &&
               !client(attacker) && (word(attacker->v.flags)&FL_MONSTER)) {
                auto *inv=GetEdictFieldValue(victim,"invincible_finished");
                float &points=G_FLOAT(OFS_PARM3);
                if((!inv || inv->_float<=g.time) && points>=1.f && points<10000.f)
                    points-=float(std::clamp(protectFilter(seatOf(victim),int(points)),0,int(points)));
            }
            auto &hit=event(Q1_DAMAGE,seatOf(victim),PR_GetString(attacker->v.classname));
            hit.entity=EDICT_TO_PROG(attacker);
            hit.value=argc>3?word(reinterpret_cast<float *>(rawGlobals)[OFS_PARM3]):0;
            VectorCopy(attacker->v.origin,hit.origin);
        }
    }
    if(number==spawnFunction) ++spawnInProgress;
    auto &routine=fn[number];
    if(++depth>64) fail("call depth exceeded");
    int previous=activeFunction; activeFunction=number;
    int args=currentArgc; currentArgc=argc;
    if(routine.first_statement<=0) {
        if(!routine.first_statement) fail("unresolved extension %s",PR_GetString(routine.s_name));
        builtin(-routine.first_statement);
    } else {
        const int count=routine.locals, base=routine.parm_start;
        if(localsUsed+count>int(sizeof(locals)/4)) fail("locals stack exhausted");
        std::memcpy(locals+localsUsed,rawGlobals+base,count*4);
        localsUsed+=count;
        for(int p=0,k=base;p<routine.numparms;p++) {
            int n=routine.parm_size[p];
            std::memmove(rawGlobals+k,rawGlobals+OFS_PARM0+p*3,n*4); k+=n;
        }
        run(routine.first_statement);
        localsUsed-=count;
        std::memcpy(rawGlobals+base,locals+localsUsed,count*4);
    }
    activeFunction=previous; currentArgc=args; --depth;
    if(number==spawnFunction) --spawnInProgress;
}

static void PR_ExecuteProgram(int function) {
    // Movement invoked by a builtin may call back into the VM. The outer
    // function still owns the original activator and parameter registers.
    if(!depth) { call(function,0); return; }
    int saved[RESERVED_OFS]; std::memcpy(saved,rawGlobals,sizeof(saved));
    int self=g.self, other=g.other, act=lookup(globals,"activator");
    int old=act>=0?rawGlobals[act]:0; float time=g.time;
    call(function,0);
    std::memcpy(rawGlobals,saved,sizeof(saved));
    g.self=self; g.other=other; g.time=time;
    if(act>=0) rawGlobals[act]=old;
}
#include "builtins.inc"

