/* Actual private RO reader, authored MFT/USA/LZNT1 fixtures, not OS matrix. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../storage/foreignfs.c"
static u8*disk;static size_t length;static unsigned owned;static long budget=-1;static int failread;
static void*allocate(void*x,size_t n){(void)x;if(!budget)return NULL;if(budget>0)budget--;void*p=malloc(n);if(p)owned++;return p;}
static void release(void*x,void*p){(void)x;assert(p&&owned);owned--;free(p);}
static int source(void*x,u64 at,void*p,size_t n){(void)x;if(failread||at>length||n>length-at)return -1;memcpy(p,disk+at,n);return 0;}
static ForeignFs fs;static unsigned expected_owned;
static size_t physical_record(u64 id){
 if(!fs.mft_stream)return 16*512+id*8192;
 FvRun r;u64 v=id*fs.record/fs.cluster;assert(!nt_map(&fs,fs.mft_stream,v,&r)&&!r.sparse);
 return (r.lcn+v-r.vcn)*fs.cluster;
}
static FvNode lookup(const char*name){FvNode root,n;assert(!fv_root(&fs,&root));assert(!fv_lookup(&fs,&root,name,&n));return n;}
static void test_content(void){
 u8 out[10000];char longname[128];memset(longname,'l',100);strcpy(longname+100,"é.txt");FvNode ln=lookup(longname);assert(!strcmp(ln.name,longname)&&fv_read(&fs,&ln,0,out,4)==4&&!memcmp(out,"LONG",4));FvNode n=lookup("resident.bin");assert(n.size==6000);assert(fv_read(&fs,&n,0,out,sizeof out)==6000);for(unsigned j=0;j<6000;j++)assert(out[j]==(u8)(j*7+9));
 n=lookup("extents.bin");assert(n.size==1800);assert(fv_read(&fs,&n,0,out,sizeof out)==1800);for(unsigned j=0;j<1800;j++)assert(out[j]==(j<1600?(u8)(j*17+23):0));
 n=lookup("compressed.bin");assert(n.size==8192);assert(fv_read(&fs,&n,0,out,sizeof out)==8192);for(unsigned j=0;j<8192;j++)assert(out[j]==(j<4096?'A':'B'));
 assert(fv_read(&fs,&n,4090,out,20)==20);for(unsigned j=0;j<20;j++)assert(out[j]==(j<6?'A':'B'));assert(fv_read(&fs,&n,8192,out,1)==0);
 n=lookup("listed-resident.bin");assert(n.size==6000&&fv_read(&fs,&n,0,out,sizeof out)==6000);for(unsigned j=0;j<6000;j++)assert(out[j]==(u8)(j*11+3));
 n=lookup("external-resident.bin");assert(n.size==3500&&fv_read(&fs,&n,0,out,sizeof out)==3500);for(unsigned j=0;j<3500;j++)assert(out[j]==(u8)(j*13+5));
 assert(fv_read(&fs,&n,3493,out,20)==7);for(unsigned j=0;j<7;j++)assert(out[j]==(u8)((j+3493)*13+5));
 assert(owned==expected_owned); /* only retained large FILE scratch; no stream allocation leaks */
}
int main(int argc,char**argv){
 assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));length=ftell(f);rewind(f);disk=malloc(length);assert(disk&&fread(disk,1,length,f)==length);fclose(f);
 assert(fv_mount(&fs,NULL,length,source)<0);fv_release(&fs);
 assert(!fv_mount_alloc(&fs,NULL,length,source,allocate,release)&&fs.record==8192);expected_owned=owned;test_content();
 puts("PASS NTFS actual source reader: 8KiB FILE records with USA fixups, >4KiB resident data, base/extension resident ATTRIBUTE_LIST, cross-record nonresident extents, initialized zero tail and LZNT1 unit across two DATA records; positional/cross-4KiB/EOF reads");
 for(unsigned which=0;which<2;which++){
  FvNode listed=lookup(which?"external-resident.bin":"listed-resident.bin");long live=owned;int passed=0;
  for(long b=0;b<20;b++){budget=b;i64 r=fv_read(&fs,&listed,0,fs.small_record,1);assert(owned==live);if(r==1){passed=1;break;}assert(r<0);}assert(passed);budget=-1;
 }
 FvNode external=lookup("external-resident.bin");size_t badbase=physical_record(25)+38;disk[badbase]^=1;assert(fv_read(&fs,&external,0,fs.small_record,1)<0);disk[badbase]^=1;
 puts("PASS listed resident DATA in base/extension FILE: exact size discovery, short/offset reads, stale base refusal, allocator-failure cleanup");
 FvNode n=lookup("compressed.bin");long baseline=owned;int success=0;
 for(int b=0;b<20;b++){budget=b;i64 r=fv_read(&fs,&n,0,fs.small_record,1);assert(owned==baseline);if(r==1){success=1;break;}assert(r<0);}assert(success);budget=-1;
 failread=1;assert(fv_read(&fs,&n,0,fs.small_record,1)<0);failread=0;
 unsigned char saved=disk[1000*512+4];disk[1000*512+4]=0xff;disk[1000*512+5]=0xff;assert(fv_read(&fs,&n,0,fs.small_record,1)<0);disk[1000*512+4]=saved;disk[1000*512+5]=0x0f;
 /* Wrong sequence in extension reference (resident list in FILE16), restore USA-safe byte. */
 size_t a=physical_record(16)+88;while(le32(disk+a)!=0x20)a+=le32(disk+a+4);size_t seq=a+24+32+22;disk[seq]^=1;assert(fv_read(&fs,&n,0,fs.small_record,1)<0);disk[seq]^=1;
 /* Invalid update sequence marker must be refused before metadata is exposed. */
 disk[physical_record(16)+510]^=1;assert(fv_read(&fs,&n,0,fs.small_record,1)<0);disk[physical_record(16)+510]^=1;
 test_content();fv_release(&fs);assert(!owned);budget=0;assert(fv_mount_alloc(&fs,NULL,length,source,allocate,release)<0);fv_release(&fs);assert(!owned);
 if(strstr(argv[1],"fragmented-mft")){
  int ok=0;for(long b=0;b<20;b++){budget=b;int r=fv_mount_alloc(&fs,NULL,length,source,allocate,release);fv_release(&fs);assert(!owned);if(!r){ok=1;break;}}assert(ok);budget=-1;
  size_t parent=16*512+8192+38;disk[parent]^=1;assert(fv_mount_alloc(&fs,NULL,length,source,allocate,release)<0);fv_release(&fs);assert(!owned);disk[parent]^=1;
  puts("PASS fragmented $MFT ATTRIBUTE_LIST bootstrap: extension FILE reachable through initialized prefix, all ordinary/large/compressed reads from remote extents, stale base-reference refusal and mount OOM cleanup");
 }
 free(disk);puts("PASS NTFS allocation-failure sweep, malformed LZNT1 token, stale extent sequence, torn USA, I/O failure, remount and full ownership cleanup; no encrypted-stream support claim");
}
