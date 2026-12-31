/* GPL-2.0. Sample the exact source clip hull from the generated archive.
 * Walk and drop validity is directional. A jump is checked along a ballistic arc.
 * Dynamic prerequisites and source IDs are added by mapforge.quake.navigation. */
namespace grid {
struct Position {float v[3];};
struct Interval {float low,high;};
static vec3_t mins={-16,-16,-24},maxs={16,16,32};
static void spans(hull_t &h,int index,float x,float y,float a,float b,vector<Interval> &result,int &left) {
    if(--left<0) fail("excessive column complexity");
    if(b-a<.0005f) return;
    if(index<0) {
        if(index==CONTENTS_SOLID || index==CONTENTS_SKY) return;
        if(!result.empty() && std::abs(result.back().high-a)<.001f) result.back().high=b;
        else result.push_back({a,b});
        return;
    }
    const auto &n=h.clipnodes[index];
    const auto &p=h.planes[n.planenum];
    float base=x*p.normal[0]+y*p.normal[1]-p.dist;
    bool lo=(base+a*p.normal[2])<0, hi=(base+b*p.normal[2])<0;
    if(lo==hi) spans(h,n.children[int(lo)],x,y,a,b,result,left);
    else {
        const float split=-base/p.normal[2];
        spans(h,n.children[int(lo)],x,y,a,split,result,left);
        spans(h,n.children[int(hi)],x,y,split,b,result,left);
    }
}
static bool clear(float *a,float *b) {
    auto t=SV_ClipMoveToEntity(pool,a,mins,maxs,b);
    return !t.startsolid && !t.allsolid && t.fraction>=1;
}
static bool arc(float *a,float *b,float horizontal) {
    float dz=b[2]-a[2];
    float disc=270*270-1600*dz;
    if(disc<0) return false;
    float end=(270+std::sqrt(disc))/800;
    if(horizontal/end>306 || end>1.45f) return false;
    vec3_t previous; VectorCopy(a,previous);
    int n=int(end*36)+2;
    for(int i=1;i<=n;i++) {
        float f=i/float(n),t=end*f;
        vec3_t p={a[0]+(b[0]-a[0])*f,a[1]+(b[1]-a[1])*f,a[2]+270*t-400*t*t};
        if(!clear(previous,p)) return false;
        VectorCopy(p,previous);
    }
    return true;
}
static int path(q1_node_t &from,q1_node_t &to,float xy,bool extend) {
    auto *a=from.origin,*b=to.origin;
    float dz=b[2]-a[2];
    if((from.flags|to.flags)&Q1_SWIM) {
        if(!extend && dz<=62 && dz>=-78 && clear(a,b)) return Q1_SWIM;
        if((from.flags&Q1_SWIM) && dz>18) return -1;
    }
    if(dz>44 || dz< -220) return -1;
    if(!extend && dz<=18.05f) {
        if(dz>=-18.05f && clear(a,b)) return std::abs(dz)<1?Q1_WALK:Q1_STEP;
        const float h=std::max(a[2],b[2]);
        vec3_t start={a[0],a[1],h},end={b[0],b[1],h};
        if(clear(a,start) && clear(start,end) && clear(end,b)) return dz>=-18.05f?Q1_STEP:Q1_DROP;
    }
    if(dz>=-185 && (extend || dz>18) && arc(a,b,xy)) return Q1_JUMP|(dz< -18?Q1_DROP:0);
    return -1;
}
static int water(float *p) {
    int c=SV_PointContents(p);
    if(c==CONTENTS_LAVA || c==CONTENTS_SLIME) return Q1_SWIM|Q1_HAZARD;
    return c==CONTENTS_WATER?Q1_SWIM:0;
}
static int generate(q1_blob_t input,int cell,const char *output) {
    if(cell<12 || cell>48 || !output || !*output) fail("invalid grid settings");
    auto &w=models[0];
    auto &h=w.hulls[1];
    if(h.firstclipnode<0) fail("no standing hull");
    int left=int(std::floor(w.mins[0]/cell)),bottom=int(std::floor(w.mins[1]/cell));
    int columns=int(std::ceil(w.maxs[0]/cell))-left+1,rows=int(std::ceil(w.maxs[1]/cell))-bottom+1;
    if(columns<1 || rows<1 || (long long)rows*columns>4000000) fail("grid too large");
    vector<vector<int>> columnsAt(rows*columns);
    vector<q1_node_t> samples;
    vector<q1_link_t> links;
    vector<Interval> air;
    int bad=0;
    for(int j=0;j<rows;j++) for(int i=0;i<columns;i++) {
        float x=float((left+i)*cell),y=float((bottom+j)*cell);
        auto &ids=columnsAt[j*columns+i];
        int limit=32768;
        air.clear();
        spans(h,h.firstclipnode,x,y,w.mins[2]-64,w.maxs[2]+64,air,limit);
        for(auto span:air) {
            if(span.high-span.low<.75f) continue;
            vec3_t p={x,y,span.low+.5f},down={x,y,span.low-2};
            auto t=SV_ClipMoveToEntity(pool,p,mins,maxs,down);
            if(t.fraction>=1 || t.startsolid || t.allsolid || t.plane.normal[2]<.7f) { ++bad; continue; }
            for(int k=0;p[2]<span.high-.1f;k++,p[2]+=32) {
                if(samples.size()>=750000) fail("too many walkable positions");
                int flags=water(p);
                if(k && !flags) break;
                if(flags) {
                    vec3_t head={p[0],p[1],p[2]+22};
                    if(water(head)) flags|=Q1_DIVE;
                }
                ids.push_back(int(samples.size()));
                samples.push_back({{x,y,p[2]},0,0,flags});
            }
        }
    }
    for(int j=0;j<rows;j++) for(int i=0;i<columns;i++) for(int n:columnsAt[j*columns+i]) {
        auto &node=samples[n];
        node.first=int(links.size());
        for(int dy=-1;dy<=1;dy++) for(int dx=-1;dx<=1;dx++) {
            float stride=cell*std::sqrt(float(dx*dx+dy*dy));
            if(!stride && !(node.flags&Q1_SWIM)) continue;
            for(int hop=1;hop<=1+(stride?int(150/stride):0);hop++) {
                int row=j+dy*hop,col=i+dx*hop;
                if(row<0 || row>=rows || col<0 || col>=columns) break;
                bool connected=false,lower=false;
                for(int target:columnsAt[row*columns+col]) if(n!=target) {
                    auto &other=samples[target];
                    float dist=hop*stride,dz=other.origin[2]-node.origin[2];
                    if(!stride && std::abs(dz)>33) continue;
                    int flags=path(node,other,dist,hop>1);
                    if(flags<0) continue;
                    float cost=std::sqrt(dist*dist+dz*dz);
                    if(flags&Q1_JUMP) cost+=140;
                    if(flags&Q1_SWIM) cost*=1.8f;
                    if(dz< -72) cost+=120;
                    if(other.flags&Q1_HAZARD) cost+=4000;
                    if(links.size()>=9500000) fail("grid link budget");
                    links.push_back({target,flags|other.flags,-1,cost});
                    connected=true; lower|=dz< -22;
                }
                if(connected && (!lower || hop>1)) break;
                if(!stride || (node.flags&Q1_SWIM)) break;
                // Don't try long jumps through a wall directly ahead.
                if(hop==1 && !connected) {
                    vec3_t start={node.origin[0],node.origin[1],node.origin[2]+36};
                    vec3_t end={start[0]+dx*cell,start[1]+dy*cell,start[2]};
                    if(!clear(start,end)) break;
                }
            }
        }
        node.count=int(links.size())-node.first;
    }
    q1_nav_header_t header{0x314e3151,1,checksum(input.bytes,input.length),unsigned(cell),
                           unsigned(samples.size()),unsigned(links.size())};
    FILE *f=std::fopen(output,"wb");
    if(!f) fail("cannot create grid");
    bool ok=std::fwrite(&header,sizeof(header),1,f)==1 &&
        std::fwrite(samples.data(),sizeof(q1_node_t),samples.size(),f)==samples.size() &&
        std::fwrite(links.data(),sizeof(q1_link_t),links.size(),f)==links.size();
    if(std::fclose(f) || !ok) fail("grid output error");
    std::printf("grid %u nodes %u directed links %d rejected floors\n",header.nodes,header.edges,bad);
    return 1;
}
}
extern "C" int Q1_BuildGrid(q1_blob_t bsp,int cell,const char *output) {
    reset(); errorText[0]=0;
    return guard([&]{
        loadCollision(bsp);
        sv.num_edicts=1;
        pool->v.solid=SOLID_BSP; pool->v.movetype=MOVETYPE_PUSH; pool->v.modelindex=1;
        grid::generate(bsp,cell,output);
    },true);
}

