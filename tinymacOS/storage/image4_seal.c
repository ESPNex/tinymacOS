/* SPDX-License-Identifier: MIT
 * Apple Image4-authenticated APFS audit. Caller retains IMMUTABLE primary
 * source throughout. No trust is inferred from a certificate in the image.
 * v1 deliberately supports raw APFS AppCryptex, not arbitrary signed boot
 * manifests, encrypted images, personalized tickets or compressed UDIF.
 */
#include "foreign_volume.h"
#include "image4.h"
static int seal_image_bytes(void*context,u64 at,void*out,size_t n){
 ForeignIo*io=context;u8*p=out;
 if(!io||!io->read||io->sectors>~0ull/512||at>io->sectors*512||n>io->sectors*512-at)return -1;
 while(n){unsigned offset=at%512;size_t take;
  if(!offset&&n>=512){unsigned blocks=MIN(n/512,128u);take=blocks*512;if(io->read(io->context,at/512,blocks,p))return -1;}
  else{u8 sector[512];take=MIN(n,512-offset);if(io->read(io->context,at/512,1,sector))return -1;memcpy(p,sector+offset,take);}
  at+=take;p+=take;n-=take;
 }return 0;
}
typedef struct {const u8*bytes;size_t size;} SealPacket;
static int seal_packet_bytes(void*context,u64 at,void*out,size_t n){SealPacket*p=context;if(at>p->size||n>p->size-at)return -1;memcpy(out,p->bytes+at,n);return 0;}
int apfs_volume_verify_image4(ForeignIo*io,const char*path,const void*manifest,size_t mn,const void*seal,size_t sn,u32 policy,u64 now,u8*scratch,size_t cap,ApfsSealReport*out){
 if(!out)return -1;*out=(ApfsSealReport){0};
 if(!io||!io->read||io->write||!io->alloc||!io->free||!path||io->sectors>~0ull/512||!seal)return -1;
 SealPacket packet={seal,sn};u8 root[32];
 /* Bind the exact original casy IM4P packet, then the entire raw container.
  * Metadata identity is read only AFTER the signed payload digest matches. */
 if(image4_verify_payload(manifest,mn,IMAGE4_CRYPTEX_SEAL,policy,now,&packet,sn,seal_packet_bytes,scratch,cap)||image4_seal_root(seal,sn,root))return -1;
 if(image4_verify_payload(manifest,mn,IMAGE4_CRYPTEX_DMG,policy,now,io,io->sectors*512,seal_image_bytes,scratch,cap))return -1;
 ApfsSealAnchor anchor;if(apfs_volume_seal_identity(io,path,&anchor)||anchor.hash_type!=1||anchor.hash_size!=32||memcmp(root,anchor.root_hash,32))return -1;
 /* Full metadata and data-hash audit remains mandatory, in addition to the
  * complete signed-container digest. No partially verified report escapes. */
 ApfsSealReport result={0};if(apfs_volume_verify_seal(io,path,&anchor,&result))return -1;*out=result;return 0;
}
