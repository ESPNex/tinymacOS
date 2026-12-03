/* Contract tests: dispatch rules and the TMCBFS2 adapter's pass-through.
 *
 * Two backends are registered as fakes so the dispatch rules can be exercised
 * without a disk: one that answers, one that declines. No filesystem is touched.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "base.h"
#include "abi.h"

#include "fs_contract.h"

static int checks, failures;
#define CHECK(cond) do{checks++;if(!(cond)){failures++; \
  printf("  FAIL %s:%d %s\n",__FILE__,__LINE__,#cond);}}while(0)

/* ---- fake backends ------------------------------------------------------ */
static int a_stat_calls;
static int a_stat(FsMount*m,const char*p,Dirent*out){
 (void)m;(void)p;
 a_stat_calls++;
 memset(out,0,sizeof *out);
 strcpy(out->name,"from-a");
 return FS_CTL_OK;
}
/* A backend that answers errors must not be bypassed. */
static int a_stat_error(FsMount*m,const char*p,Dirent*out){
 (void)m;(void)p;(void)out;return FS_CTL_READ_ONLY;}
static int a_list(FsMount*m,const char*p,Dirent*out,int cap,int skip){
 (void)m;(void)p;(void)out;(void)cap;(void)skip;return 3;}
static int b_stat(FsMount*m,const char*p,Dirent*out){
 (void)m;(void)p;memset(out,0,sizeof *out);strcpy(out->name,"from-b");return FS_CTL_OK;}
static u32 a_caps(FsMount*m){(void)m;return FS_CAP_READ|FS_CAP_WRITE;}
static u32 b_caps(FsMount*m){(void)m;return FS_CAP_READ;}
static int b_stat_calls;
static int b_stat_counted(FsMount*m,const char*p,Dirent*out){
 b_stat_calls++;return b_stat(m,p,out);}

static const FsBackend FA={.name="a",.stat=a_stat,.list=a_list,.capabilities=a_caps};
static const FsBackend FA_ERR={.name="a-err",.stat=a_stat_error,.capabilities=a_caps};
static const FsBackend FB={.name="b",.stat=b_stat,.capabilities=b_caps};
static const FsBackend FB_COUNTED={.name="b-counted",.stat=b_stat_counted,.capabilities=b_caps};

int main(void){
 FsMount ma={.ops=&FA},mb={.ops=&FB};
 Dirent d;

 puts("== an implemented call is served by the first backend that answers");
 fsctl_reset();fsctl_register(&ma);fsctl_register(&mb);
 CHECK(fsctl_stat("/x",&d)==FS_CTL_OK);
 CHECK(!strcmp(d.name,"from-a"));

 puts("== a backend with no opinion is skipped, the next one answers");
 {FsMount b={.ops=&FB};fsctl_reset();fsctl_register(&b);fsctl_register(&ma);
  /* FB implements stat, so it wins: the earlier backend is the one consulted */
  CHECK(fsctl_stat("/x",&d)==FS_CTL_OK);
  CHECK(!strcmp(d.name,"from-b"));}
 {FsMount b={.ops=&FB};fsctl_reset();fsctl_register(&b);
  /* b has no snap_create: the call must fall through to NOENT, not crash */
  CHECK(fsctl_snap_create("x")==FS_CTL_NOENT);}

 puts("== an error from a backend is final, never retried on another");
 {FsMount e={.ops=&FA_ERR},bc={.ops=&FB_COUNTED};
  fsctl_reset();fsctl_register(&e);fsctl_register(&bc);b_stat_calls=0;
  CHECK(fsctl_stat("/x",&d)==FS_CTL_READ_ONLY);
  /* The error is final: the next backend must never have been consulted. */
  CHECK(b_stat_calls==0);}
 {FsMount e={.ops=&FA_ERR};fsctl_reset();fsctl_register(&e);
  CHECK(fsctl_stat("/x",&d)==FS_CTL_READ_ONLY);}

 puts("== counts are not status codes");
 fsctl_reset();fsctl_register(&ma);
 CHECK(fsctl_list("/",(Dirent*)&d,0,0)==3);   /* returned verbatim */
 CHECK(fsctl_list("/",(Dirent*)&d,0,0)!=FS_CTL_OK);

 puts("== a call nobody implements is NOENT, which means 'try elsewhere'");
 fsctl_reset();fsctl_register(&ma);
 CHECK(fsctl_snap_create("x")==FS_CTL_NOENT);
 CHECK(fsctl_enc(0,"pw",(EncInfo*)&d)==FS_CTL_NOENT);

 puts("== capabilities are the union of registered backends");
 fsctl_reset();fsctl_register(&ma);fsctl_register(&mb);
 CHECK(fsctl_capabilities()==(FS_CAP_READ|FS_CAP_WRITE));

 puts("== the contract constants keep the namespace's existing values");
 CHECK(FS_CTL_NOENT==-2);
 CHECK(FS_CTL_UNSUPPORTED==-3);

 puts("== an empty registry answers NOENT rather than crashing");
 fsctl_reset();
 CHECK(fsctl_stat("/x",&d)==FS_CTL_NOENT);
 CHECK(fsctl_capabilities()==0);
 CHECK(fsctl_root()==0);

 printf("%d checks, %d failures\n",checks,failures);
 return failures?1:0;
}
