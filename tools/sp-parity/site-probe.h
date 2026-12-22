// Only included in the disposable BlockStream translation unit. Keep the
// runtime commands and task scheduler byte-for-byte unchanged.
#include "site-lookup.h"
struct QaBirth { const void *block; int site; };
static QaBirth births[8192];
static unsigned birthNext;
static void QA_Index(void *block,const char *data,unsigned len,unsigned at){
 unsigned hash=2166136261u;
 for(unsigned i=0;i<len;i++)hash=(hash^(unsigned char)data[i])*16777619u;
 int site=0;
 for(unsigned i=0;i<sizeof(qaSites)/sizeof(qaSites[0]);i++){
  if(qaSites[i][0]==hash&&qaSites[i][1]==len&&qaSites[i][2]==at){site=(int)qaSites[i][3];break;}
 }
 births[birthNext].block=block;births[birthNext].site=site;birthNext=(birthNext+1)%8192;
}
extern "C" int QA_Lookup(const void *block){
 for(unsigned k=1;k<=8192;k++){const QaBirth &s=births[(birthNext+8192-k)%8192];if(s.block==block)return s.site;}
 return 0;
}
