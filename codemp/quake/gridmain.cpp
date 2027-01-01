/* GPL-2.0. MapForge's collision sampler. */
#include "nav.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
int main(int argc,char **argv) {
    if(argc!=4) {
        std::fprintf(stderr,"usage: q1grid file.bspq output.qng cell\n"); return 2;
    }
    std::ifstream input(argv[1],std::ios::binary|std::ios::ate);
    if(!input || input.tellg()<=0 || input.tellg()>256*1024*1024) return 3;
    std::vector<char> data(size_t(input.tellg()));
    input.seekg(0);
    if(!input.read(data.data(),data.size())) return 4;
    if(!Q1_BuildGrid({data.data(),data.size()},std::atoi(argv[3]),argv[2])) {
        std::fprintf(stderr,"grid failed %s\n",Q1_Error()); return 1;
    }
    return 0;
}
