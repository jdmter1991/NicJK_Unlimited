/* GPL-2.0. Snapshot at a quiescent fixed step. Times stay in the VM clock
 * domain. Engine milliseconds, links, input queues and callbacks in flight are
 * never serialized. A candidate is decoded and validated before replacing state. */
static constexpr size_t MAX_STATE=48u<<20;
static uint32_t checksum(const void *p,size_t n) {
    auto *b=static_cast<const byte *>(p);
    uint32_t value=2166136261u;
    while(n--) value=(value^*b++)*16777619u;
    return value;
}
struct Writer {
    vector<byte> data;
    void put(const void *p,size_t n) {
        if(n>MAX_STATE-data.size()) fail("snapshot too large");
        auto *s=static_cast<const byte *>(p);
        data.insert(data.end(),s,s+n);
    }
    template<class T> void add(const T &v) { put(&v,sizeof(v)); }
    void text(const string &s) { add(uint32_t(s.size())); put(s.data(),s.size()); }
};
struct Reader {
    const byte *data;
    size_t left;
    void read(void *p,size_t n) {
        if(n>left) fail("truncated snapshot");
        std::memcpy(p,data,n); data+=n; left-=n;
    }
    template<class T> T get() { T v; read(&v,sizeof(v)); return v; }
    string text(size_t maximum=8192) {
        auto n=get<uint32_t>();
        if(n>maximum || n>left || std::memchr(data,0,n)) fail("bad snapshot string");
        string out(reinterpret_cast<const char *>(data),n);
        data+=n; left-=n; return out;
    }
    int number(int lo,int hi) {
        int value=get<int>();
        if(value<lo || value>hi) fail("snapshot value out of range");
        return value;
    }
};
static void identity(Writer &w) {
    w.add(uint32_t(0x02533151)); // Q1S v2. Preserve area order and trigger membership.
    w.add(programId); w.add(mapId);
    w.text(cfg.map); w.text(cfg.profile); w.text(cfg.manifest);
    w.add(cfg.mode); w.add(cfg.rules); w.add(cfg.capacity);
    w.add(vmGlobals); w.add(vmFields);
}
extern "C" size_t Q1_Save(void *data,size_t maxBytes) {
    if(!loaded || depth || used || spawning || committing) return 0;
    try {
        Writer w; identity(w);
        w.add(cfg.skill); w.add(cfg.flags); w.add(rng); w.add(sv.time); w.add(stats);
        w.add(sharedKeys); w.add(pendingTrigger); w.add(pendingActor); w.add(nextPrompt);
        w.add(checkSeat); w.add(nextCheck); w.add(messages);
        w.put(rawGlobals,vmGlobals*4);
        w.add(int(engineStrings.size()));
        for(const auto &s:engineStrings) w.text(s);
        for(const auto &s:lights) w.text(s);
        w.add(int(options.size()));
        for(const auto &v:options) { w.text(v.first); w.add(v.second); }
        for(int i=0;i<svs.maxclients;i++) {
            const auto &c=svs.clients[i];
            w.add(c.active); w.add(c.bot); w.add(c.parms);
        }
        w.add(sv.num_edicts);
        for(int i=0;i<sv.num_edicts;i++) {
            const auto &e=pool[i];
            w.add(e.serial); w.add(e.source); w.add(e.free); w.add(e.freetime);
            w.add(e.oldframe); w.add(e.oldthinktime); w.add(e.sendinterval);
            w.put(e.w,vmFields*4);
        }
        // A QC routine can change solid or bounds without relinking. Reinserting
        // by entity number can change simultaneous pickups or trigger order.
        w.add(sv_numareanodes);
        for(int i=0;i<sv_numareanodes;i++) {
            for(auto *head:{&sv_areanodes[i].solid_edicts,&sv_areanodes[i].trigger_edicts}) {
                int count=0;
                for(auto *l=head->next;l!=head;l=l->next) {
                    if(++count>sv.num_edicts) fail("cycle in area list");
                    w.add(idOf(EDICT_FROM_AREA(l)));
                }
                w.add(int(0));
            }
        }
        w.add(checksum(w.data.data(),w.data.size()));
        if(data) {
            if(maxBytes<w.data.size()) return 0;
            std::memcpy(data,w.data.data(),w.data.size());
        }
        return w.data.size();
    } catch(const std::exception &exception) {
        copy(errorText,exception.what()); return 0;
    }
}
extern "C" int Q1_Restore(q1_blob_t b) {
    if(!loaded || depth || used || !b.bytes || b.length<8 || b.length>MAX_STATE) return 0;
    try {
        Reader r{static_cast<const byte *>(b.bytes),b.length-4};
        uint32_t digest; std::memcpy(&digest,r.data+r.left,4);
        if(checksum(r.data,r.left)!=digest) fail("snapshot checksum mismatch");
        Writer expected; identity(expected);
        if(expected.data.size()>r.left || std::memcmp(expected.data.data(),r.data,expected.data.size()))
            fail("snapshot version, campaign, map, content, rules or party capacity mismatch");
        r.data+=expected.data.size(); r.left-=expected.data.size();
        int skill=r.number(0,3), flags=r.get<int>(); auto seed=r.get<unsigned>();
        auto time=r.get<double>(); auto state=r.get<q1_state_t>();
        int keys=r.get<int>(),trigger=r.get<int>(),who=r.get<int>();
        auto prompt=r.get<double>(); int check=r.number(0,svs.maxclients-1); float next=r.get<float>();
        Message msg[Q1_SEATS+1]; r.read(msg,sizeof(msg));
        if(!std::isfinite(time) || time<1 || !std::isfinite(prompt) || !std::isfinite(next) ||
           (keys&~KEY_MASK) || state.destination[sizeof(state.destination)-1] ||
           (state.destination[0] && !validMap(state.destination))) fail("invalid world snapshot");
        for(const auto &m:msg) if(m.step<0 || m.step>8) fail("bad temporary event state");
        vector<int> words(vmGlobals); r.read(words.data(),words.size()*4);
        int n=r.number(0,65536);
        std::deque<string> savedStrings;
        std::map<string,int> savedIds;
        for(int i=0;i<n;i++) {
            savedStrings.push_back(r.text()); savedIds[savedStrings.back()]=~i;
        }
        decltype(lights) savedLights;
        for(auto &s:savedLights) s=r.text(63);
        std::map<string,float> vars;
        n=r.number(0,129);
        for(int i=0;i<n;i++) {
            string key=r.text(64); float value=r.get<float>();
            if(!std::isfinite(value)) fail("invalid option");
            vars[key]=value;
        }
        client_t clients[Q1_SEATS]={};
        for(int i=0;i<svs.maxclients;i++) {
            clients[i].active=r.number(0,1); clients[i].bot=r.number(0,1);
            r.read(clients[i].parms,sizeof(clients[i].parms));
        }
        n=r.number(1+svs.maxclients,MAX_ED);
        vector<edict_t> ed(n); vector<bool> linked(n);
        for(int i=0;i<n;i++) {
            auto &e=ed[i];
            e.serial=r.number(0,262143); e.source=r.get<int>(); e.free=r.number(0,1); e.freetime=r.get<float>();
            e.oldframe=r.get<int>(); e.oldthinktime=r.get<float>(); e.sendinterval=r.number(0,1);
            r.read(e.w,vmFields*4);
            if(!i && (e.free || e.serial || e.v.modelindex!=1)) fail("invalid world entity");
            if(e.free) continue;
            for(int j=0;j<3;j++)
                if(!std::isfinite(e.v.origin[j]) || !std::isfinite(e.v.velocity[j]) ||
                   !std::isfinite(e.v.mins[j]) || !std::isfinite(e.v.maxs[j])) fail("invalid entity vector");
            if(e.v.solid==SOLID_BSP && !brushFor(word(e.v.modelindex)))
                fail("bad brush model %g entity %d source %d movetype %g model %s",e.v.modelindex,i,
                     e.source,e.v.movetype,Q1_Model(word(e.v.modelindex)));
            for(const auto &d:fieldDefs) {
                int v=e.w[d.ofs];
                if(d.type==ev_string && (v<0?size_t(~v)>=savedStrings.size():size_t(v)>=strings.size()))
                    fail("bad entity string %d",i);
                if(d.type==ev_function && unsigned(v)>=fn.size()) fail("bad entity callback %d",i);
                if(d.type==ev_entity && (v<0 || (v&(MAX_ED-1))>=n)) fail("bad entity reference %d",i);
            }
            if(i && i<=svs.maxclients) VectorCopy(e.v.v_angle,clients[i-1].input.angles);
        }
        if(r.get<int>()!=sv_numareanodes) fail("area tree changed");
        vector<vector<int>> area(sv_numareanodes*2);
        for(auto &list:area) {
            while(int id=r.number(0,n-1)) {
                if(linked[id] || ed[id].free) fail("invalid saved area membership");
                linked[id]=true; list.push_back(id);
            }
        }
        if(r.left) fail("trailing snapshot data");
        // No more parsing or allocation after the commit point.
        cfg.skill=skill; cfg.flags=flags; rng=seed; sv.time=time; stats=state;
        sharedKeys=keys; pendingTrigger=trigger; pendingActor=who; nextPrompt=prompt;
        checkSeat=check; nextCheck=next; std::memcpy(messages,msg,sizeof(msg));
        std::memcpy(rawGlobals,words.data(),words.size()*4);
        engineStrings.swap(savedStrings); ids.swap(savedIds); lights.swap(savedLights); options.swap(vars);
        auto gravity=options.find("sv_gravity");
        sv_gravity.value=gravity==options.end()?800:std::clamp(gravity->second,0.f,4000.f);
        std::memcpy(svs.clients,clients,sizeof(clients));
        events.clear(); host_client=nullptr; sv_player=nullptr;
        std::fill_n(nativeController,Q1_SEATS,false);
        sv.num_edicts=n; std::memcpy(pool,ed.data(),ed.size()*sizeof(edict_t));
        SV_ClearWorld();
        for(int i=0;i<sv_numareanodes;i++) {
            for(int id:area[2*i]) InsertLinkBefore(&pool[id].area,&sv_areanodes[i].solid_edicts);
            for(int id:area[2*i+1]) InsertLinkBefore(&pool[id].area,&sv_areanodes[i].trigger_edicts);
        }
        errorText[0]=0;
        return 1;
    } catch(const std::exception &exception) {
        copy(errorText,exception.what()); return 0;
    }
}

