#include "fileops.h"
static int canonical(const char*p,char out[PATHLEN]){
 const char*aliases[]={"/Volumes/Macintosh HD","/Volumes/tinymacOS Live"};
 for(unsigned i=0;i<2;i++){size_t n=strlen(aliases[i]);if(strlen(p)>=n&&!memcmp(p,aliases[i],n)&&(!p[n]||p[n]=='/')){p=p[n]?p+n:"/";break;}}
 return absolutepath(out,"/",p);
}
static int insidepath(const char*p,const char*parent){size_t n=strlen(parent);return strlen(p)>=n&&!memcmp(p,parent,n)&&(!p[n]||p[n]=='/'||n==1);}
/* Each application has one event-loop transfer engine (the streaming buffer
 * was already shared). Keep traversal state off the user stack: a deep tree
 * must not multiply wide paths and directory pages on every call frame. */
typedef struct {char src[PATHLEN],dst[PATHLEN];Dirent page[16];int skip,entered,count,index;} CopyFrame;
static CopyFrame copy_frames[33];
static int copy_stream(const char*src,const char*dst,u64 size){
 if(!size)return sc(S_CREATE,dst,0,0,0)<0?-1:0;
 int input=sc(S_OPEN,src,0,0,0);if(input<0)return -1;
 if(sc(S_CREATE,dst,0,0,0)<0){sc(S_CLOSE,input,0,0,0);return -1;}
 int output=sc(S_OPEN,dst,1,0,0),failed=output<0;static u8 buffer[8192];u64 at=0;
 if(!failed)do{int take=MIN((u64)sizeof buffer,size-at),n=sc(S_READ,input,buffer,take,0);if(n!=take||sc(S_WRITE,output,buffer,take,0)!=take){failed=1;break;}at+=take;}while(at<size);
 sc(S_CLOSE,input,0,0,0);if(output>=0)sc(S_CLOSE,output,0,0,0);return failed?-1:0;
}
static int copytree(const char*src,const char*dst,unsigned depth){
 if(depth)return -1;int level=0,created=0;Dirent from,exists;
 memset(copy_frames,0,sizeof copy_frames);strset(copy_frames[0].src,src,PATHLEN);strset(copy_frames[0].dst,dst,PATHLEN);
 for(;;){CopyFrame*f=copy_frames+level;
  if(!f->entered){
   if(sc(S_STAT,f->src,&from,0,0)<0)goto bad;
   if(!sc(S_STAT,f->dst,&exists,0,0)){if(!level)return FILEOP_EXISTS;goto bad;}
   if(!from.dir){
    if(copy_stream(f->src,f->dst,from.size)<0){if(!level)created=1;goto bad;}
    if(!level)return 0;level--;continue;
   }
   if(sc(S_CREATE,f->dst,1,0,0)<0)goto bad;if(!level)created=1;f->entered=1;
  }
  if(f->index==f->count){int r=sc(S_LIST,f->src,f->page,16,f->skip);
   if(r<0||r>16||f->skip>0x7fffffff-r)goto bad;if(!r){if(!level)return 0;level--;continue;}
   f->count=r;f->index=0;f->skip+=r;
  }
  if(level==32)goto bad;Dirent*child=f->page+f->index++;
  CopyFrame*next=copy_frames+level+1;next->skip=next->entered=next->count=next->index=0;
  if(absolutepath(next->src,f->src,child->name)||absolutepath(next->dst,f->dst,child->name))goto bad;level++;
 }
 bad:if(created)sc(S_REMOVE,dst,REMOVE_RECURSIVE,0,0);return -1;
}
int fileop_copy(const char*source,const char*destination){
 char src[PATHLEN],dst[PATHLEN];if(canonical(source,src)||canonical(destination,dst))return -1;
 Dirent from;if(sc(S_STAT,src,&from,0,0)<0)return -1;
 if(eq(src,dst)||(from.dir&&insidepath(dst,src)))return FILEOP_CYCLE;
 return copytree(src,dst,0);
}
int fileop_place(const char*source,const char*folder,int move,char out[PATHLEN]){
 char src[PATHLEN],dir[PATHLEN],name[NAMELEN];Dirent from,to;
 if(canonical(source,src)||canonical(folder,dir)||sc(S_STAT,src,&from,0,0)<0||sc(S_STAT,dir,&to,0,0)<0||!to.dir||to.ro||(move&&from.ro))return -1;
 if(from.dir&&insidepath(dir,src))return FILEOP_CYCLE;
 if(absolutepath(out,dir,leaf(src)))return -1;
 if(move&&eq(src,out))return FILEOP_CYCLE;
 for(unsigned i=0;!sc(S_STAT,out,&to,0,0);i++){
  if(i>=9999)return FILEOP_EXISTS;
  strset(name,"Copia ",sizeof name);if(i){char num[16];number(num,i+1);append(name,num,sizeof name);append(name," ",sizeof name);}
  const char*base=leaf(src);int end=0,room=NAMELEN-1-strlen(name);while(base[end]){int next=text_next(base,end);if(next>room)break;end=next;}int prefix=strlen(name);memcpy(name+prefix,base,end);name[prefix+end]=0;
  if(absolutepath(out,dir,name))return -1;
 }
 return move?(int)sc(S_MOVE,src,out,0,0):fileop_copy(src,out);
}
