/* Real, unmodified Apple DMGs supplied externally, never generated fixtures.
 * Independent reference bytes must be extracted by another implementation.
 * Reuse host platform doubles only; parser/manager/codecs/HFS are production. */
#define main image8_authored_fixture_main
#include "image8_manager_host.c"
#undef main
#include "sha256.h"
static Device*real_device;
typedef struct {u64 base,sectors;} RealView;
static int real_medium_io(int disk,u64 l,u32 n,void*p,int write){(void)disk;return write?-1:real_device->read(real_device->context,l*512,p,(size_t)n*512);}
static int real_volume_io(void*context,u64 l,u32 n,void*p){RealView*v=context;return !n||l>v->sectors||n>v->sectors-l?-1:real_medium_io(0,v->base+l,n,p,0);}
int main(int argc,char**argv){
 assert(argc==4);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));input_size=st.st_size;
 ImageRequest q;int result=request(IMAGE_VERIFY,-1,&q);printf("VERIFY result=%d message=%s\n",result,q.message);fflush(stdout);assert(!result);clean();
 result=request(IMAGE_ATTACH,-1,&q);printf("ATTACH result=%d message=%s\n",result,q.message);fflush(stdout);assert(!result);int id=q.disk;
 for(unsigned i=0;i<COUNT(devices);i++)if(devices[i].id==id&&devices[i].context)real_device=devices+i;assert(real_device);
 DiskMap*map=calloc(1,sizeof *map);assert(map);Medium m={.io=real_medium_io,.z=real_device->size/512,.logical_bytes=512};assert(partition_scan_image(&m,map)&&map->safe);
 RealView view={0};int found=0;for(int i=0;i<map->count;i++)if(filesystem_hfs(map->part[i].fs)){assert(!found);view=(RealView){map->part[i].start,map->part[i].sectors};found=1;}free(map);assert(found);
 ForeignIo volume={.context=&view,.sectors=view.sectors,.logical_bytes=512,.read=real_volume_io,.alloc=probe_alloc,.free=probe_free};ForeignEntry entry;assert(!hfs_volume_stat(&volume,"/",&entry)&&entry.dir);
 ForeignEntry entries[16];int n=hfs_volume_list(&volume,"/",entries,16,0);assert(n>0);for(int j=0;j<n;j++)printf("ROOT %s size=%llu dir=%d\n",entries[j].name,(unsigned long long)entries[j].size,entries[j].dir);
 assert(!hfs_volume_stat(&volume,argv[2],&entry)&&!entry.dir&&entry.ro);int reference=open(argv[3],O_RDONLY);assert(reference>=0&&!fstat(reference,&st)&&(u64)st.st_size==entry.size);
 SHA256 hash;sha_init(&hash);u8 actual[4096],expected[4096];
 for(u64 at=0;at<entry.size;at+=sizeof actual){size_t take=MIN(sizeof actual,entry.size-at);assert(hfs_volume_read(&volume,argv[2],at,actual,take)==(i64)take);assert(pread(reference,expected,take,at)==(ssize_t)take&&!memcmp(actual,expected,take));sha_update(&hash,actual,take);}
 u8 sha[32];char hex[65];sha_final(&hash,sha);sha_hex(sha,hex);printf("PASS REAL APPLE DMG %s: verified UDIF CRC, actual partition map/HFS root/stat/full file read; file=%s size=%llu SHA256=%s independently extracted bytes exact\n",argv[1],argv[2],(unsigned long long)entry.size,hex);close(reference);
 assert(!request(IMAGE_DETACH,id,&q));clean();close(input);return 0;
}
