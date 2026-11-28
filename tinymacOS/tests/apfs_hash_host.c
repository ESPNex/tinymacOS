#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "base.h"
#include "../storage/apfs_hash.h"
int main(void){
 static u8 data[65536];for(unsigned j=0;j<sizeof data;j++)data[j]=(j*17+23)&255;
 unsigned sizes[]={0,1,3,55,56,63,64,111,112,127,128,129,4096,65536};
 for(unsigned type=1;type<=4;type++)for(unsigned k=0;k<sizeof sizes/sizeof sizes[0];k++){
  u8 hash[64];unsigned n=apfs_hash_a(type,data,sizes[k],hash);printf("%u %u ",type,sizes[k]);for(unsigned j=0;j<n;j++)printf("%02x",hash[j]);puts("");
 }return 0;
}
