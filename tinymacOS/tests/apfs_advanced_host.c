/* Authored native-reader integration, no macOS interoperability claim. */
#define main ordinary_apple_main
#include "apple_volumes_host.c"
#undef main
int main(int argc,char**argv){
 assert(argc==3);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));bytes=st.st_size;
 ForeignIo io={.sectors=bytes/512,.logical_bytes=512,.read=read_blocks,.write=write_blocks,.alloc=allocate,.free=release};
 ForeignEntry e,entries[2];u8 b[8200];int snap=strstr(argv[2],"snapshot")!=NULL,firm=strstr(argv[2],"firm")!=NULL,bad=strstr(argv[2],"bad")!=NULL;
 const char*path=snap?"/Test APFS/..snapshots/Before update/hello.txt":firm?"/Test APFS/Documenti/inside.txt":"/Test APFS/café.txt";
 if(bad){assert(apfs_volume_read(&io,path,0,b,sizeof b)<0);assert(!allocations);puts("PASS advanced APFS malformed/hash/group refusal");close(input);return 0;}
 assert(!apfs_volume_validate(&io));assert(!apfs_volume_stat(&io,path,&e)&&e.ro&&!e.dir);
 if(snap){
  assert(e.size==19);assert(apfs_volume_list(&io,"/Test APFS/..snapshots",entries,2,0)==1&&!strcmp(entries[0].name,"Before update"));
  assert(!apfs_volume_list(&io,"/Test APFS/..snapshots",entries,2,1));
  assert(apfs_volume_read(&io,path,0,b,19)==19&&!memcmp(b,"SNAPSHOT_OLD_PROOF\n",19));
  assert(apfs_volume_read(&io,"/Test APFS/hello.txt",0,b,19)==19&&!memcmp(b,"APPLE_VOLUME_PROOF\n",19));
 }else{
  assert(e.size==70123);for(u64 at=0;at<70123;){size_t n=MIN((u64)sizeof b,70123-at);assert(apfs_volume_read(&io,path,at,b,n)==(i64)n);for(size_t j=0;j<n;j++)assert(b[j]==(u8)((at+j)*17+23));at+=n;}
  assert(apfs_volume_read(&io,path,65533,b,9)==9);for(unsigned j=0;j<9;j++)assert(b[j]==(u8)((65533+j)*17+23));
 }
 assert(!apfs_volume_read(&io,path,e.size,b,1));assert(!allocations);
 int reached=0;for(long n=0;n<512;n++){budget=n;int r=apfs_volume_stat(&io,path,&e);assert(!allocations);if(!r){reached=1;break;}}budget=-1;assert(reached);
 source_failure=1;assert(apfs_volume_read(&io,path,0,b,1)<0);source_failure=0;assert(!allocations);
 close(input);puts("PASS advanced APFS native stat/read/EOF/OOM/I/O/no-write paths");
}
