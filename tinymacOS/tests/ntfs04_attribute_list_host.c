/* NTFS-04: genuine nonresident ATTRIBUTE_LIST extents across FILE records. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../storage/foreignfs.c"
static u8 *disk;
static size_t disk_len;
static unsigned owned;
static long budget=-1;
static ForeignFs fs;
static void *take(void *ctx,size_t n){(void)ctx;if(!budget)return NULL;if(budget>0)budget--;void*p=malloc(n);if(p)owned++;return p;}
static void drop(void *ctx,void*p){(void)ctx;assert(p&&owned);owned--;free(p);}
static int read_image(void *ctx,u64 at,void*out,size_t n){(void)ctx;if(at>disk_len||n>disk_len-at)return -1;memcpy(out,disk+at,n);return 0;}
static void mount_image(void){assert(!fv_mount_alloc(&fs,NULL,disk_len,read_image,take,drop));}
static int select_payload(FvNode*out){FvNode root;assert(!fv_root(&fs,&root));return fv_lookup(&fs,&root,"multi-list.bin:ads00",out);}
static void failed_lookup(void){FvNode n;unsigned baseline=owned;assert(select_payload(&n)<0);assert(owned==baseline);}
static void put16(size_t at,unsigned v){disk[at]=v;disk[at+1]=v>>8;}
static void put64(size_t at,unsigned long long v){for(unsigned i=0;i<8;i++)disk[at+i]=(u8)(v>>(i*8));}
int main(int argc,char**argv){
 assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));disk_len=ftell(f);rewind(f);disk=malloc(disk_len);assert(disk&&fread(disk,1,disk_len,f)==disk_len);fclose(f);
 mount_image();unsigned baseline=owned;FvNode n;assert(!select_payload(&n));assert(n.size==13);u8 result[32]={0};assert(fv_read(&fs,&n,0,result,sizeof result)==13);assert(!memcmp(result,"NTFS04-CLOSED",13));assert(owned==baseline);
 /* Exhaust every transient allocation point in a lookup through the list's
  * base and extension extents. Failures must be clean; then it must succeed. */
 int reached=0;for(long b=0;b<80;b++){budget=b;int r=select_payload(&n);assert(owned==baseline);if(!r){reached=1;break;}assert(r<0);}assert(reached);budget=-1;
 puts("PASS NTFS-04 genuine 608-byte nonresident ATTRIBUTE_LIST: base extent in FILE 40, continuation in FILE 41, extension lookup closes dependencies and returns selected ADS payload");
 /* A continuation pointing back to the base record at a nonzero VCN is a
  * dependency cycle. */
 size_t list=7000u*512u, second=list+32;unsigned long long saved_ref=0;for(unsigned i=0;i<8;i++)saved_ref|=(unsigned long long)disk[second+16+i]<<(8*i);unsigned saved_instance=disk[second+24]|(unsigned)disk[second+25]<<8;
 put64(second+16,40ull|(1ull<<48));put16(second+24,1);failed_lookup();put64(second+16,saved_ref);put16(second+24,saved_instance);
 puts("PASS NTFS-04 cycle/self-dependency rejected without allocation leaks");
 /* Move the continuation mapping and its list reference from VCN 1 to VCN 2,
  * yielding a real missing VCN 1 rather than merely a bad instance match. */
 unsigned long long saved_low=0,saved_ext_low=0,saved_ext_high=0;for(unsigned i=0;i<8;i++){saved_low|=(unsigned long long)disk[second+8+i]<<(8*i);saved_ext_low|=(unsigned long long)disk[16u*512u+41u*8192u+88u+16u+i]<<(8*i);saved_ext_high|=(unsigned long long)disk[16u*512u+41u*8192u+88u+24u+i]<<(8*i);}
 put64(second+8,2);put64(16u*512u+41u*8192u+88u+16u,2);put64(16u*512u+41u*8192u+88u+24u,2);failed_lookup();
 put64(second+8,saved_low);put64(16u*512u+41u*8192u+88u+16u,saved_ext_low);put64(16u*512u+41u*8192u+88u+24u,saved_ext_high);
 puts("PASS NTFS-04 missing VCN gap rejected although the referenced extension itself is otherwise well formed");
 /* Sequence numbers are part of MFT references, not advisory metadata. */
 put64(second+16,41ull|(2ull<<48));put16(second+24,2);failed_lookup();put64(second+16,saved_ref);put16(second+24,saved_instance);
 puts("PASS NTFS-04 stale extension sequence rejected");
 fv_release(&fs);assert(!owned);free(disk);puts("PASS NTFS-04 allocator-failure cleanup and all malformed dependency cases");return 0;
}
