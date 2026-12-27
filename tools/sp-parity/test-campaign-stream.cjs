// Run node test-campaign-stream.cjs <g_ICARUScb.c> <fresh.cpp> and compile with assertions.
'use strict';
const fs=require('node:fs'),assert=require('node:assert/strict');
const [file,out]=process.argv.slice(2),src=fs.readFileSync(file,'latin1').replaceAll('\r','');
const a=src.indexOf('static int G_VoiceMp3Ms('),b=src.indexOf('\n}',a);
assert(a>0&&b>a);
assert(src.includes('G_VoiceMp3Ms( data, len, G_CampaignIsAcademy() && !Q_stricmpn( name, "sound/chars/", 12 ) )'));
fs.writeFileSync(out,`#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
typedef bool qboolean;const bool qtrue=true,qfalse=false;
typedef unsigned char byte;
${src.slice(a,b+2)}
static std::vector<byte> makeClip(int frames,int tagFrames,int mode=3){
 std::vector<byte> data(417*frames+128);
 for(int i=0;i<frames;i++){byte *p=data.data()+417*i;p[0]=255;p[1]=251;p[2]=144;p[3]=mode<<6;}
 byte *tag=data.data()+417*frames;
 memcpy(tag,"TAG",3);
 if(tagFrames>0)std::snprintf((char*)tag+63,29,"#UNCOMP %d",tagFrames*2304);
 return data;
}
static int duration(int n,bool stream){return stream?int(ceil(n*1152*1000.0/44100)):int(n*1152*1000.0/44100+0.5);}
int main(int argc,char **argv){
 auto ms=[](std::vector<byte> data,bool stream=true){return G_VoiceMp3Ms(data.data(),int(data.size()),stream);};
 assert(ms({})==0&&ms({0xff,0xfb,0x90,0xc0})==0);
 assert(ms(makeClip(15,15))==duration(15,false));
 assert(ms(makeClip(16,16))==duration(17,true));
 assert(ms(makeClip(100,100))==duration(101,true));
 assert(ms(makeClip(101,100))==duration(101,true));
 assert(ms(makeClip(100,100),false)==duration(100,false));
 assert(ms(makeClip(100,100,0))==duration(100,false));
 assert(ms(makeClip(100,0))==duration(100,false));
 assert(ms(makeClip(100,150))==duration(100,false));
 if(argc==2&&std::strcmp(argv[1],"--measure")==0){
#ifdef _WIN32
  _setmode(_fileno(stdin),_O_BINARY);
#endif
  int n;
  while(std::fread(&n,4,1,stdin)==1){
   if(n<1||n>4*1024*1024)return 2;
   std::vector<byte> bytes(n);
   if(std::fread(bytes.data(),1,n,stdin)!=n)return 3;
   std::printf("%d %d\\n",ms(bytes,false),ms(bytes,true));std::fflush(stdout);
  }
 }
}
`,{flag:'wx'});
