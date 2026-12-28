/* GPL-2.0. Checked readers for a little-endian v6 program and its collision model. */
struct Input {
    const byte *p;
    size_t size;
    Input(q1_blob_t b) : p(static_cast<const byte *>(b.bytes)),size(b.length) {
        if (!p || size>256u*1024*1024) fail("missing or oversized input");
    }
    const byte *range(int64_t at,int64_t length) const {
        if(at<0 || length<0 || at>int64_t(size) || length>int64_t(size)-at) fail("file range %lld+%lld outside %zu",
            (long long)at,(long long)length,size);
        return p+at;
    }
    template<class T> T get(int64_t at) const {
        T t; std::memcpy(&t,range(at,sizeof(t)),sizeof(t)); return t;
    }
    template<class T> void table(vector<T> &out,int at,int count,int maximum) const {
        if(count<1 || count>maximum) fail("invalid program table count %d",count);
        const byte *data=range(at,count*sizeof(T));
        out.resize(count); std::memcpy(out.data(),data,count*sizeof(T));
    }
};

static const std::map<string,int> extensions={
    {"ex_centerprint",73},{"ex_bprint",23},{"ex_sprint",24},{"ex_finaleFinished",79},
    {"ex_localsound",80},{"ex_CheckPlayerEXFlags",90},{"ex_walkpathtogoal",91},
    {"ex_bot_movetopoint",92},{"ex_bot_followentity",93}
};
static void loadProgram(Input file) {
    auto h=file.get<dprograms_t>(0);
    if(h.version!=PROG_VERSION || h.crc!=PROGHEADER_CRC)
        fail("unsupported QuakeC ABI %d/%d (expected 6/5927)",h.version,h.crc);
    if(h.entityfields<int(sizeof(entvars_t)/4) || h.entityfields>WORDS ||
       h.numglobals<int(sizeof(g)/4) || h.numglobals>65536) fail("unsupported VM layout");
    vmFields=h.entityfields; vmGlobals=h.numglobals;
    file.table(strings,h.ofs_strings,h.numstrings,16<<20);
    if(strings[0] || strings.back()!=0) fail("malformed string table");
    file.table(fn,h.ofs_functions,h.numfunctions,65536);
    file.table(code,h.ofs_statements,h.numstatements,1<<20);
    file.table(fieldDefs,h.ofs_fielddefs,h.numfielddefs,65536);
    vector<ddef_t> defs;
    file.table(defs,h.ofs_globaldefs,h.numglobaldefs,131072);
    std::memset(rawGlobals,0,sizeof(rawGlobals));
    std::memcpy(rawGlobals,file.range(h.ofs_globals,vmGlobals*4),vmGlobals*4);
    for(const auto &d:fieldDefs) {
        if(d.ofs+(d.type==ev_vector?3:1)>vmFields || d.type>ev_pointer) fail("bad field %u",d.ofs);
        fields[PR_GetString(d.s_name)]=d.ofs;
    }
    for(const auto &d:defs) {
        if(d.ofs>=vmGlobals) fail("bad global %u",d.ofs);
        globals[PR_GetString(d.s_name)]=d.ofs;
    }
    for(size_t i=1;i<fn.size();i++) {
        auto &f=fn[i];
        string n=PR_GetString(f.s_name);
        if(n.size()>512 || f.first_statement < -65535 || f.first_statement>=h.numstatements)
            fail("malformed function %zu",i);
        if(f.first_statement>0) {
            if(f.parm_start<0 || f.parm_start>vmGlobals || f.locals<0 || f.locals>vmGlobals-f.parm_start ||
               f.numparms<0 || f.numparms>8) fail("malformed function frame %s",n.c_str());
            int words=0;
            for(int j=0;j<f.numparms;j++) {
                if(f.parm_size[j]>3) fail("malformed parameter in %s",n.c_str());
                words+=f.parm_size[j];
            }
            // Original qcc can store parameters outside its saved-local area.
            if(words>vmGlobals-f.parm_start) fail("parameter overflow in %s",n.c_str());
        }
        if(!f.first_statement) {
            auto found=extensions.find(n);
            if(found!=extensions.end()) f.first_statement=-found->second;
        } else if(n=="centerprint" && f.first_statement==-90) f.first_statement=-73;
        else if(n=="bprint" && f.first_statement==-91) f.first_statement=-23;
        else if(n=="sprint" && f.first_statement==-92) f.first_statement=-24;
        functions[n]=int(i);
    }
    for(size_t pc=0;pc<code.size();pc++) {
        auto &s=code[pc];
        if(s.op>OP_BITOR) fail("unknown opcode %d at %zu",s.op,pc);
        int target=s.op==OP_GOTO?int(pc)+s.a:(s.op==OP_IF||s.op==OP_IFNOT)?int(pc)+s.b:0;
        if(target<0 || target>=h.numstatements) fail("invalid jump at %zu",pc);
        if(s.op==OP_GOTO) continue;
        if(uint16_t(s.a)>=vmGlobals || (s.op!=OP_IF && s.op!=OP_IFNOT &&
           (uint16_t(s.b)>=vmGlobals || uint16_t(s.c)>=vmGlobals))) fail("operand outside globals at %zu",pc);
    }
    if(lookup(fields,"origin")!=offsetof(entvars_t,origin)/4 || lookup(fields,"model")!=offsetof(entvars_t,model)/4)
        fail("program header does not match field offsets");
}

// The source clipnode trees retain invisible collision that cannot be inferred
// from visible polygons. Validate acyclicity and cap recursion before linking.
static void validateTree(const vector<mclipnode_t> &tree) {
    vector<int> depths(tree.size());
    auto visit=[&](auto &recur,int id,int depth)->int {
        if(id<0) {
            if(id<CONTENTS_CURRENT_DOWN) fail("invalid contents %d",id);
            return 0;
        }
        if(size_t(id)>=tree.size() || depth>192 || depths[id]==-1) fail("bad hull child or depth at %d",id);
        if(depths[id]>0) return depths[id];
        depths[id]=-1;
        const auto &n=tree[id];
        if(unsigned(n.planenum)>=planes.size()) fail("bad hull plane");
        int a=recur(recur,n.children[0],depth+1);
        int b=recur(recur,n.children[1],depth+1);
        if(max(a,b)>=192) fail("excessive hull depth");
        return depths[id]=1+max(a,b);
    };
    for(int i=0;i<int(tree.size());i++) visit(visit,i,0);
}
static string loadCollision(Input bsp) {
    int magic=bsp.get<int>(0);
    bool classic=magic==29, wide=!std::memcmp(bsp.p,"BSP2",4);
    if(!classic && !wide && std::memcmp(bsp.p,"2PSB",4)) fail("unsupported BSP header");
    struct Lump { int at,n; } l[15];
    std::memcpy(l,bsp.range(4,sizeof(l)),sizeof(l));
    for(auto &entry:l) bsp.range(entry.at,entry.n);
    auto count=[&](int i,int stride) {
        if(l[i].n%stride || l[i].n/stride>1048576) fail("bad size for BSP lump %d",i);
        return l[i].n/stride;
    };
    if(count(1,20)<1) fail("no BSP planes");
    planes.resize(count(1,20));
    for(size_t i=0;i<planes.size();i++) {
        mplane_t &p=planes[i];
        static_assert(sizeof(p)==20,"plane layout");
        p=bsp.get<mplane_t>(l[1].at+i*20);
        if(unsigned(p.type)>5 || !std::isfinite(p.dist) || !(std::abs(VectorLength(p.normal)-1.f)<.01f))
            fail("bad plane %zu",i);
    }
    const int ns=classic?24:wide?44:32, ls=classic?28:wide?44:32, cs=classic?8:12;
    const int leaves=count(10,ls);
    nodes.resize(count(5,ns)); clips.resize(count(9,cs));
    for(int h=0;h<2;h++) {
        auto &tree=h?clips:nodes;
        for(int i=0;i<int(tree.size());i++) {
            int off=h?l[9].at+i*cs:l[5].at+i*ns;
            tree[i].planenum=bsp.get<int>(off);
            for(int j=0;j<2;j++) {
                int child=classic?bsp.get<uint16_t>(off+4+2*j):bsp.get<int>(off+4+4*j);
                if(classic && child>=int(tree.size())) child-=65536;
                if(!h && child<0) {
                    if(child< -leaves) fail("invalid leaf");
                    child=bsp.get<int>(l[10].at+ls*(~child));
                    if(child>=0) fail("invalid leaf contents");
                }
                tree[i].children[j]=child;
            }
        }
        validateTree(tree);
    }
    int num=count(14,64);
    if(num<1 || num>=Q1_MODELS-1) fail("bad number of BSP models");
    models.resize(num);
    modelNames={"",string("maps/")+cfg.map+".bsp"};
    for(int i=0;i<num;i++) {
        int base=l[14].at+64*i;
        auto &m=models[i]; m.type=mod_brush;
        if(i) modelNames.push_back("*"+std::to_string(i));
        for(int j=0;j<3;j++) {
            m.mins[j]=bsp.get<float>(base+j*4)-1;
            m.maxs[j]=bsp.get<float>(base+12+j*4)+1;
            if(!(m.mins[j]>=-1048576 && m.maxs[j]<=1048576 && m.mins[j]<=m.maxs[j]))
                fail("invalid bounds for model %d",i);
        }
        for(int h=0;h<3;h++) {
            auto &t=m.hulls[h]; auto &tree=h?clips:nodes;
            t.clipnodes=tree.data(); t.planes=planes.data();
            t.firstclipnode=bsp.get<int>(base+36+4*h); t.lastclipnode=int(tree.size())-1;
            if(t.firstclipnode<CONTENTS_CURRENT_DOWN || t.firstclipnode>t.lastclipnode)
                fail("invalid root for model %d hull %d",i,h);
            t.clip_mins[0]=t.clip_mins[1]=h==0?0:h==1?-16:-32;
            t.clip_mins[2]=h?-24:0;
            t.clip_maxs[0]=t.clip_maxs[1]=-t.clip_mins[0]; t.clip_maxs[2]=h==0?0:h==1?32:64;
        }
    }
    if(models[0].hulls[0].firstclipnode!=0) fail("invalid world root");
    sv.worldmodel=models.data();
    SV_ClearWorld();
    if(l[0].n>16*1024*1024) fail("excessive entities");
    return string(reinterpret_cast<const char *>(bsp.p+l[0].at),l[0].n);
}

