/* SPDX-License-Identifier: MIT
 * Original bounded streaming SHA-2 adapter, FIPS180-4. No whole-file buffer.
 * SHA-256 uses the existing core. This code does not establish a trust anchor.
 */
#include "sha256.h"
static u64 ah_rot(u64 x,unsigned n){return x>>n|x<<(64-n);}
static u64 ah_be(const u8*p){u64 v=0;for(unsigned j=0;j<8;j++)v=v<<8|p[j];return v;}
typedef struct {SHA256 sha256;u64 h[8],bytes;u8 tail[128];unsigned used,type;} AHash;
static void ah_compress(AHash*c,const u8*block){
 static const u64 k[80]={
 0x428a2f98d728ae22ull,0x7137449123ef65cdull,0xb5c0fbcfec4d3b2full,0xe9b5dba58189dbbcull,0x3956c25bf348b538ull,0x59f111f1b605d019ull,0x923f82a4af194f9bull,0xab1c5ed5da6d8118ull,
 0xd807aa98a3030242ull,0x12835b0145706fbeull,0x243185be4ee4b28cull,0x550c7dc3d5ffb4e2ull,0x72be5d74f27b896full,0x80deb1fe3b1696b1ull,0x9bdc06a725c71235ull,0xc19bf174cf692694ull,
 0xe49b69c19ef14ad2ull,0xefbe4786384f25e3ull,0x0fc19dc68b8cd5b5ull,0x240ca1cc77ac9c65ull,0x2de92c6f592b0275ull,0x4a7484aa6ea6e483ull,0x5cb0a9dcbd41fbd4ull,0x76f988da831153b5ull,
 0x983e5152ee66dfabull,0xa831c66d2db43210ull,0xb00327c898fb213full,0xbf597fc7beef0ee4ull,0xc6e00bf33da88fc2ull,0xd5a79147930aa725ull,0x06ca6351e003826full,0x142929670a0e6e70ull,
 0x27b70a8546d22ffcull,0x2e1b21385c26c926ull,0x4d2c6dfc5ac42aedull,0x53380d139d95b3dfull,0x650a73548baf63deull,0x766a0abb3c77b2a8ull,0x81c2c92e47edaee6ull,0x92722c851482353bull,
 0xa2bfe8a14cf10364ull,0xa81a664bbc423001ull,0xc24b8b70d0f89791ull,0xc76c51a30654be30ull,0xd192e819d6ef5218ull,0xd69906245565a910ull,0xf40e35855771202aull,0x106aa07032bbd1b8ull,
 0x19a4c116b8d2d0c8ull,0x1e376c085141ab53ull,0x2748774cdf8eeb99ull,0x34b0bcb5e19b48a8ull,0x391c0cb3c5c95a63ull,0x4ed8aa4ae3418acbull,0x5b9cca4f7763e373ull,0x682e6ff3d6b2b8a3ull,
 0x748f82ee5defb2fcull,0x78a5636f43172f60ull,0x84c87814a1f0ab72ull,0x8cc702081a6439ecull,0x90befffa23631e28ull,0xa4506cebde82bde9ull,0xbef9a3f7b2c67915ull,0xc67178f2e372532bull,
 0xca273eceea26619cull,0xd186b8c721c0c207ull,0xeada7dd6cde0eb1eull,0xf57d4f7fee6ed178ull,0x06f067aa72176fbaull,0x0a637dc5a2c898a6ull,0x113f9804bef90daeull,0x1b710b35131c471bull,
 0x28db77f523047d84ull,0x32caab7b40c72493ull,0x3c9ebe0a15c9bebcull,0x431d67c49c100d4cull,0x4cc5d4becb3e42b6ull,0x597f299cfc657e2aull,0x5fcb6fab3ad6faecull,0x6c44198c4a475817ull};

 u64 w[80];for(unsigned j=0;j<16;j++)w[j]=ah_be(block+j*8);
 for(unsigned j=16;j<80;j++)w[j]=w[j-16]+(ah_rot(w[j-15],1)^ah_rot(w[j-15],8)^(w[j-15]>>7))+w[j-7]+(ah_rot(w[j-2],19)^ah_rot(w[j-2],61)^(w[j-2]>>6));
 u64 a=c->h[0],b=c->h[1],d=c->h[3],e=c->h[4],f=c->h[5],g=c->h[6],z=c->h[7],v=c->h[2];
 for(unsigned j=0;j<80;j++){u64 t=z+(ah_rot(e,14)^ah_rot(e,18)^ah_rot(e,41))+((e&f)^(~e&g))+k[j]+w[j],u=(ah_rot(a,28)^ah_rot(a,34)^ah_rot(a,39))+((a&b)^(a&v)^(b&v));z=g;g=f;f=e;e=d+t;d=v;v=b;b=a;a=t+u;}
 c->h[0]+=a;c->h[1]+=b;c->h[2]+=v;c->h[3]+=d;c->h[4]+=e;c->h[5]+=f;c->h[6]+=g;c->h[7]+=z;
}
static int ah_init(AHash*c,unsigned type){
 static const u64 iv[3][8]={
 {0x22312194fc2bf72cull,0x9f555fa3c84c64c2ull,0x2393b86b6f53b151ull,0x963877195940eabdull,0x96283ee2a88effe3ull,0xbe5e1e2553863992ull,0x2b0199fc2c85b8aaull,0x0eb72ddc81c52ca2ull},
 {0xcbbb9d5dc1059ed8ull,0x629a292a367cd507ull,0x9159015a3070dd17ull,0x152fecd8f70e5939ull,0x67332667ffc00b31ull,0x8eb44a8768581511ull,0xdb0c2e0d64f98fa7ull,0x47b5481dbefa4fa4ull},
 {0x6a09e667f3bcc908ull,0xbb67ae8584caa73bull,0x3c6ef372fe94f82bull,0xa54ff53a5f1d36f1ull,0x510e527fade682d1ull,0x9b05688c2b3e6c1full,0x1f83d9abfb41bd6bull,0x5be0cd19137e2179ull}};

 memset(c,0,sizeof *c);if(type<1||type>4)return -1;c->type=type;if(type==1)sha_init(&c->sha256);else memcpy(c->h,iv[type-2],sizeof c->h);return 0;
}
static int ah_update(AHash*c,const u8*p,size_t n){
 if(n>~(u64)0-c->bytes)return -1;c->bytes+=n;
 if(c->type==1){sha_update(&c->sha256,p,n);return 0;}
 while(n){unsigned take=MIN(n,128-c->used);memcpy(c->tail+c->used,p,take);c->used+=take;p+=take;n-=take;if(c->used==128){ah_compress(c,c->tail);c->used=0;}}return 0;
}
static unsigned ah_final(AHash*c,u8 out[64]){
 if(c->type==1){sha_final(&c->sha256,out);return 32;}
 unsigned used=c->used;c->tail[used++]=128;if(used>112){memset(c->tail+used,0,128-used);ah_compress(c,c->tail);used=0;}
 memset(c->tail+used,0,128-used);u64 high=c->bytes>>61,low=c->bytes<<3;
 for(unsigned j=0;j<8;j++){c->tail[119-j]=high>>(j*8);c->tail[127-j]=low>>(j*8);}ah_compress(c,c->tail);
 unsigned n=c->type==2?32:c->type==3?48:64;for(unsigned j=0;j<n;j++)out[j]=c->h[j/8]>>(56-(j%8)*8);return n;
}
static unsigned apfs_hash_a(unsigned type,const u8*p,size_t n,u8 out[64]){AHash c;return ah_init(&c,type)||ah_update(&c,p,n)?0:ah_final(&c,out);}
