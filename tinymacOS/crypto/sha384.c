/* SPDX-License-Identifier: MIT
 * FIPS 180-4 SHA-384. Round constants are the public FIPS constants, also
 * cross-checked against OpenCore 1.0.8 Sha2.c. No platform acceleration. */
#include "sha384.h"
static const u64 k384[80] = {
  0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL,
  0xe9b5dba58189dbbcULL, 0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL,
  0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL, 0xd807aa98a3030242ULL,
  0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
  0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL,
  0xc19bf174cf692694ULL, 0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL,
  0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL, 0x2de92c6f592b0275ULL,
  0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
  0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL,
  0xbf597fc7beef0ee4ULL, 0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
  0x06ca6351e003826fULL, 0x142929670a0e6e70ULL, 0x27b70a8546d22ffcULL,
  0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
  0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL,
  0x92722c851482353bULL, 0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL,
  0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL, 0xd192e819d6ef5218ULL,
  0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
  0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL,
  0x34b0bcb5e19b48a8ULL, 0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL,
  0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL, 0x748f82ee5defb2fcULL,
  0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
  0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL,
  0xc67178f2e372532bULL, 0xca273eceea26619cULL, 0xd186b8c721c0c207ULL,
  0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL, 0x06f067aa72176fbaULL,
  0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
  0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL,
  0x431d67c49c100d4cULL, 0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL,
  0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL
};
static u64 r384(u64 x,unsigned n){return x>>n|x<<(64-n);}
static u64 be384(const u8*p){u64 v=0;for(unsigned j=0;j<8;j++)v=(v<<8)|p[j];return v;}
static void put384(u8*p,u64 v){for(unsigned j=0;j<8;j++)p[7-j]=(u8)(v>>(8*j));}
static void block384(SHA384*s,const u8*p){
 u64 w[80];for(unsigned j=0;j<16;j++)w[j]=be384(p+8*j);
 for(unsigned j=16;j<80;j++){u64 a=w[j-15],b=w[j-2];w[j]=w[j-16]+(r384(a,1)^r384(a,8)^(a>>7))+w[j-7]+(r384(b,19)^r384(b,61)^(b>>6));}
 u64 a=s->h[0],b=s->h[1],c=s->h[2],d=s->h[3],e=s->h[4],f=s->h[5],g=s->h[6],h=s->h[7];
 for(unsigned j=0;j<80;j++){u64 t=h+(r384(e,14)^r384(e,18)^r384(e,41))+((e&f)^(~e&g))+k384[j]+w[j];u64 q=(r384(a,28)^r384(a,34)^r384(a,39))+((a&b)^(a&c)^(b&c));h=g;g=f;f=e;e=d+t;d=c;c=b;b=a;a=t+q;}
 s->h[0]+=a;s->h[1]+=b;s->h[2]+=c;s->h[3]+=d;s->h[4]+=e;s->h[5]+=f;s->h[6]+=g;s->h[7]+=h;
}
void sha384_init(SHA384*s){
 static const u64 initial[8]={0xcbbb9d5dc1059ed8ull,0x629a292a367cd507ull,0x9159015a3070dd17ull,0x152fecd8f70e5939ull,0x67332667ffc00b31ull,0x8eb44a8768581511ull,0xdb0c2e0d64f98fa7ull,0x47b5481dbefa4fa4ull};
 memset(s,0,sizeof *s);memcpy(s->h,initial,sizeof initial);
}
void sha384_update(SHA384*s,const void*data,size_t n){
 const u8*p=data;u64 old=s->bytes_lo;s->bytes_lo+=n;if(s->bytes_lo<old)s->bytes_hi++;
 while(n){if(!s->used&&n>=128){block384(s,p);p+=128;n-=128;continue;}size_t k=MIN(n,128-s->used);memcpy(s->tail+s->used,p,k);s->used+=k;p+=k;n-=k;if(s->used==128){block384(s,s->tail);s->used=0;}}
}
void sha384_final(SHA384*s,u8 out[48]){
 s->tail[s->used++]=128;
 if(s->used>112){memset(s->tail+s->used,0,128-s->used);block384(s,s->tail);s->used=0;}
 memset(s->tail+s->used,0,112-s->used);put384(s->tail+112,(s->bytes_hi<<3)|(s->bytes_lo>>61));put384(s->tail+120,s->bytes_lo<<3);block384(s,s->tail);
 for(unsigned j=0;j<6;j++)put384(out+8*j,s->h[j]);memset(s,0,sizeof *s);
}
void sha384_bytes(const void*p,size_t n,u8 out[48]){SHA384 s;sha384_init(&s);sha384_update(&s,p,n);sha384_final(&s,out);}
