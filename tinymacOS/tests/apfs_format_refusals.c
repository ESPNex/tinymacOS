/* Every unsafe or unsatisfiable input must be refused. A formatter that returns
 * success without writing, or writes without an allocator to hold its buffer,
 * would be indistinguishable from a working one at the call site. */
#include <stdio.h>
#include <string.h>
#include "foreign_volume.h"
int apfs_format_volume(ForeignIo*,const char*);
void retail_stop(const char*,...) {}
static int refusals=0;
static void expect(const char*what,int got,int want){
 printf("  %-46s got=%d want=%d %s\n",what,got,want,got==want?"ok":"MISMATCH");
 if(got!=want)refusals++;
}
int main(void){
 ForeignIo none={0};
 expect("null io",apfs_format_volume(NULL,"x"),FOREIGN_READ_ONLY);
 expect("no write callback",apfs_format_volume(&none,"x"),FOREIGN_READ_ONLY);
 ForeignIo io=none; io.write=(void*)1; io.flush=(void*)1; io.logical_bytes=4096;
 expect("logical_bytes != 512",apfs_format_volume(&io,"x"),FOREIGN_READ_ONLY);
 io.logical_bytes=512; expect("null label",apfs_format_volume(&io,NULL),FOREIGN_READ_ONLY);
 io.alloc=0; expect("too few sectors",apfs_format_volume(&io,"x"),FOREIGN_READ_ONLY);
 io.sectors=8*1024*1024/512; expect("no allocator",apfs_format_volume(&io,"x"),FOREIGN_READ_ONLY);
 printf("refusals=%d\n",refusals);
 return refusals;
}
