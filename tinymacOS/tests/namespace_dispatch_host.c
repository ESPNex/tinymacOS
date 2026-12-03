/* The namespace must reach the backend through the contract.
 *
 * This reproduces the two decisions namespace.c makes and checks them against
 * the real dispatcher:
 *   1. a foreign-volume operation that declines (-2) falls through to the
 *      native backend, exactly as before the shift;
 *   2. a native error is NOT retried on another backend.
 * No mount, no disk: backends are fakes.
 */
#include <stdio.h>
#include <string.h>
#include "base.h"
#include "abi.h"
#include "fs_contract.h"

static int checks, fails;
#define CHECK(c) do{checks++;if(!(c)){fails++;printf("  FAIL %s:%d %s\n",__FILE__,__LINE__,#c);}}while(0)

static int native_calls, other_calls;

static int n_stat(FsMount*m,const char*p,Dirent*out){(void)m;(void)p;
 native_calls++;memset(out,0,sizeof *out);strcpy(out->name,"native");return FS_CTL_OK;}
static int o_stat(FsMount*m,const char*p,Dirent*out){(void)m;(void)p;(void)out;
 other_calls++;return FS_CTL_NOENT;}
static int o_stat_err(FsMount*m,const char*p,Dirent*out){(void)m;(void)p;(void)out;
 other_calls++;return FS_CTL_IO;}

static const FsBackend NATIVE={.name="native",.stat=n_stat};
static const FsBackend OTHER={.name="other",.stat=o_stat};
static const FsBackend OTHER_ERR={.name="other-err",.stat=o_stat_err};

int main(void){
 Dirent d;
 puts("== a declining foreign operation falls through to the native backend");
 {FsMount o={.ops=&OTHER},n={.ops=&NATIVE};
  fsctl_reset();fsctl_register(&o);fsctl_register(&n);
  native_calls=other_calls=0;
  /* this is exactly what fs_stat() does: try the volume layer, then the contract */
  int r=FS_CTL_NOENT;
  if(r==FS_CTL_NOENT)r=fsctl_stat("/x",&d);
  CHECK(r==FS_CTL_OK);
  CHECK(native_calls==1);
  CHECK(!strcmp(d.name,"native"));}

 puts("== a native backend registered first answers before any fallback");
 {FsMount n={.ops=&NATIVE},o={.ops=&OTHER};
  fsctl_reset();fsctl_register(&n);fsctl_register(&o);
  native_calls=other_calls=0;
  int r=fsctl_stat("/x",&d);
  CHECK(r==FS_CTL_OK&&native_calls==1&&other_calls==0);}

 puts("== a real error is returned, never retried on the next backend");
 {FsMount bad={.ops=&OTHER_ERR},n={.ops=&NATIVE};
  fsctl_reset();fsctl_register(&bad);fsctl_register(&n);
  native_calls=other_calls=0;
  int r=fsctl_stat("/x",&d);
  CHECK(r==FS_CTL_IO);
  CHECK(native_calls==0);}   /* the second backend was never consulted */

 puts("== no backend at all is NOENT, not a crash and not success");
 fsctl_reset();
 CHECK(fsctl_stat("/x",&d)==FS_CTL_NOENT);

 puts("== every operation the namespace uses is reachable through the contract");
 {FsMount n={.ops=&NATIVE};fsctl_reset();fsctl_register(&n);
  /* these must all exist; a missing symbol would fail to link, so this is a
     compile-and-link assertion as much as a runtime one */
  (void)fsctl_list("/",0,0,0);(void)fsctl_create("/x",0);(void)fsctl_remove("/x",0);
  (void)fsctl_move("/a","/b");(void)fsctl_touch("/x");(void)fsctl_open(0,"/x",0);
  (void)fsctl_close(0,0);(void)fsctl_read(0,0,0,0);(void)fsctl_write(0,0,0,0);
  (void)fsctl_seek(0,0,0);(void)fsctl_account(0,0,0);(void)fsctl_prefs();
  (void)fsctl_home_bind("user");(void)fsctl_snap_create("s");(void)fsctl_snap_list(0,0);
  (void)fsctl_snap_page(0,0,0);(void)fsctl_snap_restore("s");(void)fsctl_snap_delete("s");
  (void)fsctl_snap_verify("s");(void)fsctl_info(0);(void)fsctl_enc(0,"p",0);
  puts("   all 21 entry points linked and returned");}

 puts("== the displayed format name comes from the backend, not a literal");
 {FsMount n={.ops=&NATIVE};fsctl_reset();fsctl_register(&n);
  CHECK(!strcmp(fsctl_backend_name(),"native"));}
 fsctl_reset();
 CHECK(!strcmp(fsctl_backend_name(),"none"));

 puts("== the format shown to a user is declared by the backend");
 {FsMount n={.ops=&NATIVE,.format_name="TMCBFS2"};fsctl_reset();fsctl_register(&n);
  /* the code name and the shown format are different things on purpose */
  CHECK(!strcmp(fsctl_backend_name(),"native"));
  CHECK(!strcmp(fsctl_format_name(),"TMCBFS2"));}
 {FsMount n={.ops=&NATIVE};fsctl_reset();fsctl_register(&n);
  CHECK(!strcmp(fsctl_format_name(),"native"));}  /* no claim invented */
 fsctl_reset();
 CHECK(!strcmp(fsctl_format_name(),"Filesystem"));

 printf("%d checks, %d failures\n",checks,fails);
 return fails?1:0;
}
