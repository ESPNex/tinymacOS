#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* APFS filename rules: what APFS accepts, refuses, and considers equal. */
#include <stdlib.h>
#include <string.h>
#include "base.h"
#include "foreign_volume.h"
#include "fs_names.h"
static int checks,fails;
#define CHECK(c) do{checks++;if(!(c)){fails++;printf("  FAIL %s\n",#c);}}while(0)
int main(void){
 puts("== APFS: case-insensitive matching, case preserved");
 CHECK(fs_name_equal("Readme.txt","README.TXT",1)==1);
 CHECK(fs_name_equal("Readme.txt","README.TXT",0)==0);   /* case-sensitive variant */
 puts("== APFS: normalization-insensitive");
 CHECK(fs_name_equal("caf\xc3\xa9","cafe\xcc\x81",1)==1);          /* NFC vs NFD */
 CHECK(fs_name_equal("caf\xc3\xa9","cafe\xcc\x81",0)==1);          /* both variants */
 puts("== APFS: full case folding, not ASCII-only");
 CHECK(fs_name_equal("Stra\xc3\x9f" "e","STRASSE",1)==1);             /* ss folding */
 puts("== APFS: 255 UTF-16 code units, not 47 bytes");
 CHECK(fs_name_check("a")==FS_NAME_OK);
 {char b[300];memset(b,'a',255);b[255]=0;CHECK(fs_name_check(b)==FS_NAME_OK);}
 {char b[300];memset(b,'a',256);b[256]=0;CHECK(fs_name_check(b)==FS_NAME_TOO_LONG);}
 {char b[300];memset(b,'a',100);b[100]=0;CHECK(fs_name_check(b)==FS_NAME_OK);}  /* was >47 */
 puts("== APFS: UTF-16 counts astral characters as two units");
 {char b[600];int n=0;for(int i=0;i<128;i++)n+=sprintf(b+n,"\xf0\x9f\x98\x80");b[n]=0;
  CHECK(fs_name_check(b)==FS_NAME_TOO_LONG);}  /* 128 emoji = 256 units */
 puts("== APFS: refuses what APFS refuses");
 CHECK(fs_name_check("")==FS_NAME_INVALID);
 CHECK(fs_name_check(".")==FS_NAME_INVALID);
 CHECK(fs_name_check("..")==FS_NAME_INVALID);
 CHECK(fs_name_check("bad\xc0\xaf")==FS_NAME_INVALID);      /* overlong */
 CHECK(fs_name_check("lone\xed\xa0\x80")==FS_NAME_INVALID); /* surrogate */
 puts("== hash22: same key for names APFS considers the same entry");
 {u32 a,b,c;
  CHECK(!fs_name_hash("caf\xc3\xa9",1,&a)&&!fs_name_hash("cafe\xcc\x81",1,&b)&&a==b);
  CHECK(!fs_name_hash("A",0,&a)&&!fs_name_hash("a",0,&c)&&a!=c);}
 puts("== stored-field fit: no truncation aliasing");
 {char b[300];memset(b,'a',47);b[47]=0;CHECK(fs_name_fits_stored(b,48));
  memset(b,'a',48);b[48]=0;CHECK(!fs_name_fits_stored(b,48));}
 printf("%d checks, %d failures\n",checks,fails);
 return fails?1:0;
}
