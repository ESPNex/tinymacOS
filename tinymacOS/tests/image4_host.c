/* Real pinned Apple IM4M and casy. Parser/crypto are production units.
 * External corpus required; no Apple payload is embedded in this test. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "image4.h"
#include "sha384.h"
static u8*load(const char*name,size_t*n){FILE*f=fopen(name,"rb");assert(f&&!fseek(f,0,SEEK_END));long z=ftell(f);assert(z>0&&!fseek(f,0,SEEK_SET));u8*p=malloc((size_t)z+1);assert(p&&fread(p,1,z,f)==(size_t)z&&!fclose(f));*n=z;return p;}
static int zero(const u8*p,size_t n){while(n--)if(*p++)return 0;return 1;}
typedef struct {const u8*p;size_t n,reads,total,max;u64 fail;int tamper;} Source;
static int read_source(void*arg,u64 at,void*out,size_t n){Source*s=arg;assert(at<=s->n&&n<=s->n-at&&n<=65536);s->reads++;s->total+=n;s->max=MAX(s->max,n);if(at<=s->fail&&n>s->fail-at)return -1;memcpy(out,s->p+at,n);if(s->tamper&&at+n==s->n)((u8*)out)[n-1]^=1;return 0;}
int main(int argc,char**argv){
 assert(argc==3);size_t mn,sn;u8*m=load(argv[1],&mn),*seal=load(argv[2],&sn);u8 digest[48],actual[48],root[32];const u64 now=20261118103000ull;
 sha384_bytes(seal,sn,actual);assert(!image4_manifest_digest(m,mn,IMAGE4_CRYPTEX_SEAL,1,now,digest)&&!memcmp(actual,digest,48));
 assert(!image4_manifest_digest(m,mn,IMAGE4_CRYPTEX_DMG,1,now,digest));assert(memcmp(actual,digest,48));
 assert(image4_manifest_digest(m,mn,IMAGE4_CRYPTEX_SEAL,0,now,digest)<0&&zero(digest,48));
 assert(image4_manifest_digest(m,mn,0,1,now,digest)<0&&zero(digest,48));
 assert(image4_manifest_digest(m,mn,IMAGE4_CRYPTEX_SEAL,1,20200101000000ull,digest)<0&&zero(digest,48));
 assert(image4_manifest_digest(m,mn,IMAGE4_CRYPTEX_SEAL,1,20421114000000ull,digest)<0&&zero(digest,48));
 assert(image4_manifest_digest(NULL,mn,IMAGE4_CRYPTEX_SEAL,1,now,digest)<0&&zero(digest,48));
 /* Every byte matters: policy, DER, IM4M signature or anchored certificate
  * chain must reject a single-bit substitution anywhere in this ticket. */
 for(size_t j=0;j<mn;j++){m[j]^=1;memset(digest,170,48);assert(image4_manifest_digest(m,mn,IMAGE4_CRYPTEX_SEAL,1,now,digest)<0&&zero(digest,48));m[j]^=1;}
 for(size_t j=0;j<mn;j++)assert(image4_manifest_digest(m,j,IMAGE4_CRYPTEX_SEAL,1,now,digest)<0&&zero(digest,48));
 m[mn]=0;assert(image4_manifest_digest(m,mn+1,IMAGE4_CRYPTEX_SEAL,1,now,digest)<0&&zero(digest,48));
 u8 scratch[4096];Source src={.p=seal,.n=sn,.fail=~0ull};assert(!image4_verify_payload(m,mn,IMAGE4_CRYPTEX_SEAL,1,now,&src,sn,read_source,scratch,sizeof scratch));assert(src.total==sn&&src.reads==1);
 src.total=src.reads=0;src.tamper=1;assert(image4_verify_payload(m,mn,IMAGE4_CRYPTEX_SEAL,1,now,&src,sn,read_source,scratch,sizeof scratch)<0);src.tamper=0;
 src.fail=sn-1;assert(image4_verify_payload(m,mn,IMAGE4_CRYPTEX_SEAL,1,now,&src,sn,read_source,scratch,sizeof scratch)<0);src.fail=~0ull;
 assert(image4_verify_payload(m,mn,IMAGE4_CRYPTEX_SEAL,1,now,&src,sn-1,read_source,scratch,sizeof scratch)<0);
 assert(image4_verify_payload(m,mn,IMAGE4_CRYPTEX_DMG,1,now,&src,sn,read_source,scratch,sizeof scratch)<0);
 src.reads=0;assert(image4_verify_payload(m,mn,IMAGE4_CRYPTEX_SEAL,0,now,&src,sn,read_source,scratch,sizeof scratch)<0&&!src.reads);
 assert(!image4_seal_root(seal,sn,root));static const u8 expected[]={0xfb,0xad,0x18,0x8f,0x66,0x6c,0x71,0x42,0x19,0x47,0xd4,0xbd,0xf2,0x56,0x6f,0x72,0xfa,0x4b,0x67,0xb7,0x60,0x88,0x64,0xbd,0xe3,0x99,0x4c,0x0b,0x35,0x9d,0xa1,0xe7};assert(!memcmp(root,expected,32));
 for(size_t j=0;j<sn;j++)assert(image4_seal_root(seal,j,root)<0&&zero(root,32));
 /* Noncanonical lengths/high-tag/INTEGER/BOOLEAN, invalid nesting and
  * lengths which would otherwise overflow pointer arithmetic. */
 static const u8 malformed[][16]={{0x30,0x80,0,0},{0x30,0x81,0},{0x30,0x88,255,255,255,255,255,255,255,255},{0x30,3,2,1,0},{0x30,4,1,2,255,255},{0x30,4,2,2,0,0},{0x30,3,0xff,0x80,0}};
 for(unsigned j=0;j<COUNT(malformed);j++)assert(image4_manifest_digest(malformed[j],sizeof malformed[j],IMAGE4_CRYPTEX_SEAL,1,now,digest)<0&&zero(digest,48));
 free(m);free(seal);printf("PASS Image4: real Apple anchored leaf + IM4M signature/role/platform policy; %zu per-byte mutations + %zu truncations; expiry, wrong policy/object, casy binding/tail/I/O, canonical DER, exact root parse; output cleared on all failures\n",mn,mn);
}
