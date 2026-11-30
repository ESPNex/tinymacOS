/* SPDX-License-Identifier: MIT
 * Fixed-bound public RSA verification. 32-bit schoolbook product followed by
 * REDC (Montgomery). All operands are public; no private-key API is provided.
 * Differential host tests compare exponentiation and signatures to OpenSSL.
 */
#include "sha384.h"
#define RSA_LIMBS 128u
static int cmp_rsa(const u32*a,const u32*b,unsigned n){while(n--){if(a[n]!=b[n])return a[n]>b[n]?1:-1;}return 0;}
static void sub_rsa(u32*a,const u32*b,unsigned n){u64 borrow=0;for(unsigned j=0;j<n;j++){u64 v=(u64)b[j]+borrow;u32 old=a[j];a[j]=(u32)((u64)old-v);borrow=(u64)old<v;}}
static void double_rsa(u32*a,const u32*m,unsigned n){u32 carry=0;for(unsigned j=0;j<n;j++){u32 old=a[j];a[j]=(old<<1)|carry;carry=old>>31;}if(carry||cmp_rsa(a,m,n)>=0)sub_rsa(a,m,n);}
static void mont_rsa(u32*out,const u32*a,const u32*b,const u32*m,unsigned n,u32 inv){
 u32 t[2*RSA_LIMBS+2];memset(t,0,sizeof t);
 for(unsigned i=0;i<n;i++){
  u64 carry=0;for(unsigned j=0;j<n;j++){u64 v=(u64)a[i]*b[j]+t[i+j]+carry;t[i+j]=(u32)v;carry=v>>32;}
  unsigned j=i+n;while(carry){u64 v=(u64)t[j]+carry;t[j++]=(u32)v;carry=v>>32;}
 }
 for(unsigned i=0;i<n;i++){
  u32 q=t[i]*inv;u64 carry=0;
  for(unsigned j=0;j<n;j++){u64 v=(u64)q*m[j]+t[i+j]+carry;t[i+j]=(u32)v;carry=v>>32;}
  unsigned j=i+n;while(carry){u64 v=(u64)t[j]+carry;t[j++]=(u32)v;carry=v>>32;}
 }
 memcpy(out,t+n,n*sizeof *out);if(t[2*n]||cmp_rsa(out,m,n)>=0)sub_rsa(out,m,n);
}
/* Exposed to the host differential harness, never a general-purpose bignum. */
int rsa_public_65537(const u8*mod,size_t bytes,const u8*signature,u8*out){
 if(!mod||!signature||!out||(bytes!=256&&bytes!=512)||!(mod[0]&128)||!(mod[bytes-1]&1))return -1;
 unsigned n=bytes/4;u32 m[RSA_LIMBS],a[RSA_LIMBS],base[RSA_LIMBS],one[RSA_LIMBS];
 memset(one,0,sizeof one);one[0]=1;
 for(unsigned j=0;j<n;j++){
  unsigned at=bytes-4*(j+1);m[j]=(u32)mod[at]<<24|(u32)mod[at+1]<<16|(u32)mod[at+2]<<8|mod[at+3];
  a[j]=(u32)signature[at]<<24|(u32)signature[at+1]<<16|(u32)signature[at+2]<<8|signature[at+3];
 }
 if(cmp_rsa(a,m,n)>=0)return -1;
 u32 inverse=1;for(unsigned j=0;j<5;j++)inverse*=2-m[0]*inverse;inverse=0-inverse;
 for(unsigned j=0;j<n*32;j++)double_rsa(a,m,n);memcpy(base,a,n*4);
 for(unsigned j=0;j<16;j++)mont_rsa(a,a,a,m,n,inverse);
 mont_rsa(a,a,base,m,n,inverse);mont_rsa(a,a,one,m,n,inverse);
 for(unsigned j=0;j<n;j++)for(unsigned k=0;k<4;k++)out[bytes-4*j-1-k]=(u8)(a[j]>>(8*k));return 0;
}
int rsa_sha384_verify(const u8*mod,size_t bytes,const u8*sig,size_t sigbytes,const void*data,size_t count){
 if(!data||sigbytes!=bytes)return -1;u8 em[512],digest[48];
 if(rsa_public_65537(mod,bytes,sig,em))return -1;
 static const u8 prefix[]={0x30,0x41,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x02,0x05,0x00,0x04,0x30};
 size_t sep=bytes-sizeof prefix-sizeof digest-1;
 if(sep<10||em[0]!=0||em[1]!=1||em[sep]!=0)return -1;
 for(size_t j=2;j<sep;j++)if(em[j]!=255)return -1;
 if(memcmp(em+sep+1,prefix,sizeof prefix))return -1;
 sha384_bytes(data,count,digest);return memcmp(em+bytes-sizeof digest,digest,sizeof digest)?-1:0;
}
