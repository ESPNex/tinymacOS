/* The claim under test: a partition scanner names the native filesystem by
 * asking the contract, not by a table entry. Registering a *different* backend
 * identity must change what the same bytes are called, with no edit to
 * partition.c. That is the whole point of the exercise. */
#include "fs_contract.h"
#include "partition.h"
#include <stdio.h>
#include <string.h>
static int probe_a(const void*b,u64 base){(void)base;return b&&!memcmp(b,"AAAA",4)?FS_PROBE_YES:FS_PROBE_NO;}
static const FsBackend id_a={.name="a",.probe=probe_a,.partition_fs=FS_NATIVE};
static FsMount ma={.ops=&id_a,.format_name="AlphaFS"};
static int probe_b(const void*b,u64 base){(void)base;return b&&!memcmp(b,"BBBB",4)?FS_PROBE_YES:FS_PROBE_NO;}
static const FsBackend id_b={.name="b",.probe=probe_b,.partition_fs=FS_NATIVE};
static FsMount mb={.ops=&id_b,.format_name="BetaFS"};
int main(void){
    u8 sector[512]={0}; memcpy(sector,"AAAA",4);
    int fails=0;
    fsctl_reset(); fsctl_register(&ma);
    if(fsctl_probe(sector,0,0)!=FS_CTL_OK){puts("FAIL A claim");fails++;}
    if(strcmp(filesystem_name(FS_NATIVE),"AlphaFS")){printf("FAIL A name: %s\n",filesystem_name(FS_NATIVE));fails++;}
    /* register a second backend with priority: it must not steal bytes it
       cannot read, and the walk must still find the one that can */
    fsctl_reset(); fsctl_register(&mb); fsctl_register(&ma);
    if(fsctl_probe(sector,0,0)!=FS_CTL_OK){puts("FAIL A must still be found behind B");fails++;}
    memcpy(sector,"BBBB",4);
    if(fsctl_probe(sector,0,0)!=FS_CTL_OK){puts("FAIL B claim");fails++;}
    if(strcmp(filesystem_name(FS_NATIVE),"BetaFS")){printf("FAIL B name: %s\n",filesystem_name(FS_NATIVE));fails++;}
    /* nothing registered: decline, and the table still says "unknown" not a name */
    fsctl_reset();
    if(fsctl_probe(sector,0,0)!=FS_CTL_NOENT){puts("FAIL empty must decline");fails++;}
    printf(fails?"%d failures\n":"PASS the native filesystem is whoever the backend says it is\n",fails);
    return fails!=0;
}
