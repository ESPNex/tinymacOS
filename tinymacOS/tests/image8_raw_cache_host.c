/* Actual manager + HFS journal reader: backing-I/O working-set regression.
 * The source is frozen by the real ImageSource lifetime; host FD doubles only. */
#define main manager_fixture_main
#include "image8_manager_host.c"
#undef main
int main(int argc,char**argv){
 assert(argc==2);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));input_size=st.st_size;ImageRequest q;
 assert(!request(IMAGE_ATTACH,-1,&q));int id=q.disk;Device*d=NULL;for(unsigned j=0;j<COUNT(devices);j++)if(devices[j].context&&devices[j].id==id)d=devices+j;assert(d);
 ForeignIo v={.context=d,.sectors=d->size/512,.logical_bytes=512,.read=io,.alloc=probe_alloc,.free=probe_free};
 u64 begin=backing_calls,bytes_begin=backing_bytes;u8 buf[8192];ForeignEntry e;assert(!hfs_volume_stat(&v,"/Documenti/inside.txt",&e)&&e.size==70123);
 for(u64 at=0;at<e.size;at+=sizeof buf){size_t n=MIN(sizeof buf,e.size-at);assert(hfs_volume_read(&v,"/Documenti/inside.txt",at,buf,n)==(i64)n);for(size_t j=0;j<n;j++)assert(buf[j]==(u8)((at+j)*17+23));}
 assert(!hfs_volume_read(&v,"/Documenti/inside.txt",e.size,buf,1));
 printf("IO calls=%llu bytes=%llu file=%llu\n",(unsigned long long)(backing_calls-begin),(unsigned long long)(backing_bytes-bytes_begin),(unsigned long long)e.size);
#ifdef CHECK_RAW_CACHE_BOUND
 assert(backing_calls-begin<=4);assert(backing_bytes-bytes_begin<=4*65536ull);
#endif
 /* Cache entries may only be published after a complete successful fill. */
 ImageCache*c=caches;assert(c);source_error=1;assert(d->read(d->context,0x180000,buf,512)<0);source_error=0;assert(!d->read(d->context,0x180000,buf,512));
 assert(!request(IMAGE_DETACH,id,&q));clean();close(input);puts("PASS raw working-set: full journal file/EOF exact, failed-fill retry and lifetime cleanup");return 0;
}
