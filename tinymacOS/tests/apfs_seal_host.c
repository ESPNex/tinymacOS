/* Native whole-volume audit; anchor is deliberately separate from image. */
#define main ordinary_apple_main
#include "apple_volumes_host.c"
#undef main
int main(int argc,char**argv){
 assert(argc==4);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));bytes=st.st_size;
 int anchor_fd=open(argv[2],O_RDONLY);ApfsSealAnchor anchor;assert(anchor_fd>=0&&read(anchor_fd,&anchor,sizeof anchor)==sizeof anchor);close(anchor_fd);
 ForeignIo io={.sectors=bytes/512,.logical_bytes=512,.read=read_blocks,.write=write_blocks,.alloc=allocate,.free=release};ApfsSealReport report;
 assert(apfs_volume_verify_seal(&io,"/Test APFS",NULL,&report)==-3&&!report.external_anchor_matched);
 int r=apfs_volume_verify_seal(&io,"/Test APFS",&anchor,&report);
 if(strstr(argv[3],"bad")){assert(r<0&&!report.external_anchor_matched&&!allocations);puts("PASS seal: tamper/missing/overlap/remap/replaced-root/wrong-anchor rejected");close(input);return 0;}
 assert(!r&&report.external_anchor_matched&&report.hash_segments==4&&report.data_bytes==37*4096ull&&!allocations);
 anchor.root_hash[0]^=1;assert(apfs_volume_verify_seal(&io,"/Test APFS",&anchor,&report)==-3&&!report.external_anchor_matched);anchor.root_hash[0]^=1;
 source_failure=1;assert(apfs_volume_verify_seal(&io,"/Test APFS",&anchor,&report)<0);source_failure=0;assert(!allocations);
 int reached=0;for(long n=0;n<512;n++){budget=n;r=apfs_volume_verify_seal(&io,"/Test APFS",&anchor,&report);assert(!allocations);if(!r){reached=1;break;}assert(!report.external_anchor_matched);}budget=-1;assert(reached);
 close(input);puts("PASS seal: full FS tree and every fext/data-hash range matched external pin; no Apple signer/trust provisioning claim");return 0;
}
