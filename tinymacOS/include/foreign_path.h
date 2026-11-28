/* SPDX-License-Identifier: MIT */
#pragma once
#include "foreign_volume.h"
/* Build a volume-relative symlink expansion. Parent is a prefix of the old
 * absolute path. Normalize . and .. without ever escaping this volume. The
 * allocation follows the real expanded length, not Dirent/PATHLEN. */
static inline char*foreign_link_path(ForeignIo*i,const char*parent,size_t pn,const char*target,size_t tn,const char*tail){
 if(!i||!i->alloc||!i->free||!tn)return NULL;
 if(target[tn-1]==0)tn--;if(!tn)return NULL;
 for(size_t j=0;j<tn;j++)if(!target[j])return NULL;
 size_t sn=strlen(tail);if(target[0]=='/')pn=0;
 if(sn>~(size_t)0-3||pn>~(size_t)0-tn||pn+tn>~(size_t)0-sn-3)return NULL;
 size_t size=pn+tn+sn+3;char*p=i->alloc(i->context,size);if(!p)return NULL;
 size_t n=0;if(pn){memcpy(p,parent,pn);n=pn;}else p[n++]='/';
 memcpy(p+n,target,tn);n+=tn;if(sn&&tail[0]!='/')p[n++]='/';memcpy(p+n,tail,sn+1);
 size_t at=0,used=0;
 while(p[at]){while(p[at]=='/')at++;size_t start=at;while(p[at]&&p[at]!='/')at++;size_t len=at-start;if(!len)break;
  if(len==1&&p[start]=='.')continue;
  if(len==2&&p[start]=='.'&&p[start+1]=='.'){while(used&&p[used-1]!='/')used--;if(used)used--;continue;}
  p[used++]='/';memmove(p+used,p+start,len);used+=len;
 }if(!used)p[used++]='/';p[used]=0;return p;
}
