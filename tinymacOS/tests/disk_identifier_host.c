/* Device-ABI range, not a fixed registry or eight-disk claim. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "disk_identifier.h"
int main(void){
 assert(disk_identifier_parse(NULL)==-1);
 const char*invalid[]={"","/","/dev/","d","di","dis","disk","disk-1","disk8s1","disk1.dmg","/dev/disk2147483648","disk999999999999999999999999999","Disk0"};
 for(unsigned j=0;j<sizeof invalid/sizeof *invalid;j++){char*s=strdup(invalid[j]);assert(s&&disk_identifier_parse(s)==-1);free(s);}
 const unsigned values[]={0,7,8,9,10,127,1000,2147483647};
 for(unsigned j=0;j<sizeof values/sizeof *values;j++){char s[64];snprintf(s,sizeof s,"disk%u",values[j]);assert(disk_identifier_parse(s)==(int)values[j]);snprintf(s,sizeof s,"/dev/disk%u",values[j]);assert(disk_identifier_parse(s)==(int)values[j]);}
 puts("PASS disk identifiers: dynamic IDs through signed-int ABI, short strings, suffix/negative/overflow refusal");
}
