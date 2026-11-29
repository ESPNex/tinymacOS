/* macOS 13.5 AppCryptex. Corpus and external pin are supplied, not embedded.
 * No signer/policy authentication is inferred from the Apple CDN provenance. */
#define main authored_apple_main
#include "apple_volumes_host.c"
#undef main
static u64 corrupt_at;static int corrupt;
static int sealed_read(void*x,u64 l,u32 n,void*out){
 int r=read_blocks(x,l,n,out);if(!r&&corrupt&&corrupt_at>=l*512&&corrupt_at-l*512<(u64)n*512)((u8*)out)[corrupt_at-l*512]^=1;return r;
}
int main(int argc,char**argv){
 assert(argc==4);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));bytes=st.st_size;corrupt_at=strtoull(argv[3],NULL,10);assert(corrupt_at<bytes);
 int fd=open(argv[2],O_RDONLY);ApfsSealAnchor anchor;assert(fd>=0&&read(fd,&anchor,sizeof anchor)==sizeof anchor);close(fd);
 ForeignIo io={.sectors=bytes/512,.logical_bytes=512,.read=sealed_read,.write=write_blocks,.alloc=allocate,.free=release};ApfsSealReport report;
 assert(!apfs_volume_validate(&io));assert(apfs_volume_verify_seal(&io,"/AppCryptex",NULL,&report)==-3&&!report.external_anchor_matched&&!allocations);
 ApfsSealAnchor bad=anchor;bad.root_hash[0]^=1;assert(apfs_volume_verify_seal(&io,"/AppCryptex",&bad,&report)==-3&&!report.external_anchor_matched&&!allocations);
 bad=anchor;bad.volume_uuid[0]^=1;assert(apfs_volume_verify_seal(&io,"/AppCryptex",&bad,&report)==-3&&!report.external_anchor_matched&&!allocations);
 bad=anchor;bad.snapshot_xid++;assert(apfs_volume_verify_seal(&io,"/AppCryptex",&bad,&report)==-3&&!report.external_anchor_matched&&!allocations);
 source_failure=1;assert(apfs_volume_verify_seal(&io,"/AppCryptex",&anchor,&report)<0&&!report.external_anchor_matched&&!allocations);source_failure=0;
 for(long n=0;n<8;n++){budget=n;assert(apfs_volume_verify_seal(&io,"/AppCryptex",&anchor,&report)<0&&!report.external_anchor_matched&&!allocations);}budget=-1;
 corrupt=1;assert(apfs_volume_verify_seal(&io,"/AppCryptex",&anchor,&report)<0&&!report.external_anchor_matched&&!allocations);corrupt=0;
 assert(!apfs_volume_verify_seal(&io,"/AppCryptex",&anchor,&report));assert(report.external_anchor_matched&&report.hash_segments==2001&&report.data_bytes==21069824&&!allocations);
 printf("PASS REAL MACOS13.5 SEALED AppCryptex: %llu hash segments, %llu logical padded data bytes; separate external anchor; compressed ZBM/tail + multi-segment logical byte offsets; wrong pin/UUID/snapshot, source failure, first8 OOM and compressed-data tamper rejected; no leaks; NOT Image4 signer/policy authentication\n",(unsigned long long)report.hash_segments,(unsigned long long)report.data_bytes);
 close(input);return 0;
}
