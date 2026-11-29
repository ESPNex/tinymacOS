/* SPDX-License-Identifier: MIT
 * APFS native extensions. All byte layouts follow Apple File System Reference;
 * owned scratch and unchanged positional source callbacks, no host mounts.
 */
typedef struct {Apfs*a;u64 path[APFS_DEPTH],remaining;unsigned subtype;int physical;int(*visit)(Apfs*,const ARecord*,void*);void*arg;} AFixedWalk;
static int fixed_walk_a(AFixedWalk*w,u64 physical,unsigned depth,int expected){
 Apfs*a=w->a;if(depth>=APFS_DEPTH||!w->remaining--)return -1;for(unsigned j=0;j<depth;j++)if(w->path[j]==physical)return -1;w->path[depth]=physical;
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;ANode n;int result=-1;
 if(node_a(a,physical,b,&n,16,16,!depth,expected)||al4(b+28)!=w->subtype)goto done;
 if(!depth){const u8*f=b+a->block-40;u64 count=al8(f+32);if(al4(f+4)!=a->block||al4(f+8)!=16||al4(f+12)!=16||!!(al4(f)&16)!=w->physical||!count||count>a->blocks)goto done;w->remaining=count-1;}
 u64 last_id=0,last_at=0;
 for(unsigned j=0;j<n.n;j++){
  ARecord r;if(record_a(&n,j,&r)||r.kn!=16)goto done;u64 id=al8(r.k),at=al8(r.k+8);if(j&&(id<last_id||(id==last_id&&at<=last_at)))goto done;last_id=id;last_at=at;
  if(n.flags&2){if(r.vn!=16)goto done;result=w->visit(a,&r,w->arg);if(result)goto done;}
  else{u64 child;if(r.vn!=8)goto done;child=al8(r.v);if(!w->physical&&map_a(a,a->volume_omap,child,&child))goto done;if(fixed_walk_a(w,child,depth+1,n.level-1))goto done;}
 }result=0;
 done:a->io->free(a->io->context,b);return result;
}
typedef struct {ExtentQ*q;u64 last_id,last_end;int seen;} AFext;
static int fext_visit_a(Apfs*a,const ARecord*r,void*arg){
 AFext*f=arg;ExtentQ*q=f->q;u64 id=al8(r->k),start=al8(r->k+8),raw=al8(r->v),length=raw&0x00ffffffffffffffull,physical=al8(r->v+8);
 if(!id||raw>>56||!length||start%a->block||length%a->block||!arange(start,length,~(u64)0)||(physical&&!physical_range_a(a,physical,length/a->block)))return -1;
 if(f->seen&&(id<f->last_id||(id==f->last_id&&start<f->last_end)))return -1;f->seen=1;f->last_id=id;f->last_end=start+length;
 if(id!=q->stream||q->at<start||q->at-start>=length)return 0;if(q->found++)return -1;q->end=start+length;q->physical=physical?physical*a->block+(q->at-start):0;return 0;
}
static int fext_find_a(Apfs*a,ExtentQ*q){
 u64 root=a->fext;if(!root||(!a->fext_physical&&map_a(a,a->volume_omap,root,&root)))return -1;
 AFext arg={.q=q};AFixedWalk w={.a=a,.remaining=a->blocks,.subtype=31,.physical=a->fext_physical,.visit=fext_visit_a,.arg=&arg};return fixed_walk_a(&w,root,0,-1);
}
/* A synthetic ..snapshots component is explicit and cannot hide an ordinary
 * .snapshots directory. Names are read from type11 records and cross-checked
 * against type1 metadata before selecting the real snapshot superblock/XID. */
static int snap_walk_a(Apfs*a,int(*visit)(Apfs*,const ARecord*,void*),void*arg){
 if(!a->snap_meta)return 0;Apfs view=*a;view.root=a->snap_meta;view.sealed=0;view.physical=a->snap_physical;
 if(!view.physical&&map_a(a,a->volume_omap,view.root,&view.root))return -1;
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;ANode n;int r=node_a(&view,view.root,b,&n,0,0,1,-1)||al4(b+28)!=16;a->io->free(a->io->context,b);if(r)return -1;
 AWalk w={.a=&view,.remaining=view.blocks,.visit=visit,.arg=arg};return walk_node_a(&w,view.root,0,-1,NULL);
}
typedef struct {const char*name;u64 xid,super;ForeignEntry*out;int cap,skip,n,found,metadata;} ASnap;
static int snap_visit_a(Apfs*a,const ARecord*r,void*arg){
 ASnap*q=arg;if(r->kn<8)return -1;u64 id=al8(r->k)&APFS_ID_MASK;unsigned type=al8(r->k)>>60;
 if(!q->metadata){
  if(type!=11)return 0;if(id!=APFS_ID_MASK||r->kn<11||r->vn!=8)return -1;unsigned n=al2(r->k+8);if(n!=r->kn-10||utf8_a(r->k+10,n)||!al8(r->v)||al8(r->v)>a->xid)return -1;
  const char*name=(const char*)r->k+10;
  if(q->name){if(!eq(name,q->name))return 0;if(q->found++)return -1;q->xid=al8(r->v);return 0;}
  if(q->skip){q->skip--;return 0;}if(q->n>=q->cap)return 1;ForeignEntry*e=q->out+q->n++;*e=(ForeignEntry){.dir=1,.ro=1};strset(e->name,name,sizeof e->name);return q->n==q->cap?1:0;
 }
 if(type!=1||id!=q->xid)return 0;
 if(q->found++||r->kn!=8||r->vn<51||al4(r->v+44))return -1;unsigned n=al2(r->v+48);if(n!=r->vn-50||utf8_a(r->v+50,n)||!eq((const char*)r->v+50,q->name))return -1;
 q->super=al8(r->v+8);return q->super&&physical_range_a(a,q->super,1)?0:-1;
}
static int snapshot_list_a(Apfs*a,ForeignEntry*out,int cap,int skip){ASnap q={.out=out,.cap=cap,.skip=skip};if(!cap)return 0;return snap_walk_a(a,snap_visit_a,&q)<0?-1:q.n;}
static int snapshot_path_a(Apfs*a,const char**inner){
 const char*p=*inner;while(*p=='/')p++;static const char marker[]="..snapshots";size_t n=sizeof marker-1;if(memcmp(p,marker,MIN(strlen(p),n))||strlen(p)<n||(p[n]&&p[n]!='/'))return 0;p+=n;while(*p=='/')p++;
 if(!*p){a->snapshot_catalog=1;*inner="/";return 0;}
 char name[1021];unsigned used=0;while(*p&&*p!='/'){if(used>=sizeof name-1)return -1;name[used++]=*p++;}name[used]=0;if(eq(name,".")||eq(name,".."))return -1;
 ASnap q={.name=name};if(snap_walk_a(a,snap_visit_a,&q)||q.found!=1)return -1;q.found=0;q.metadata=1;if(snap_walk_a(a,snap_visit_a,&q)||q.found!=1)return -1;
 u8 uuid[16],group[16];memcpy(uuid,a->uuid,16);memcpy(group,a->group,16);a->xid=q.xid;
 if(volume_object_a(a,q.super,0)||memcmp(uuid,a->uuid,16)||memcmp(group,a->group,16))return -1;a->snapshot_xid=q.xid;*inner=*p?p:"/";return 0;
}
static int nonzero_a(const u8*p,unsigned n){for(unsigned j=0;j<n;j++)if(p[j])return 1;return 0;}
static char*firm_path_a(Apfs*a,AFile*f,const char*suffix){
 if(a->snapshot_xid||a->role!=1||!(a->optional&16)||!nonzero_a(a->group,16))return NULL;
 u64 size;if(xattr_read_a(a,f->id,"com.apple.fs.firmlink",0,NULL,0,&size)||!size||size>=PATHLEN)return NULL;
 char*target=a->io->alloc(a->io->context,size+1);if(!target)return NULL;
 if(xattr_read_a(a,f->id,"com.apple.fs.firmlink",0,target,size,NULL)!=(i64)size){a->io->free(a->io->context,target);return NULL;}
 if(!target[size-1])size--;target[size]=0;if(!size||strlen(target)!=size){a->io->free(a->io->context,target);return NULL;}
 char*next=foreign_link_path(a->io,"/",1,target,size,suffix);a->io->free(a->io->context,target);if(!next)return NULL;
 u8 group[16];memcpy(group,a->group,16);int selected=-1;
 for(unsigned slot=0;slot<APFS_VOLUMES;slot++)if(a->fs_oid[slot]){
  u64 physical;if(map_a(a,a->container_omap,a->fs_oid[slot],&physical))goto bad;
  u8*b=a->io->alloc(a->io->context,a->block);if(!b)goto bad;int ok=!object_a(a,physical,b,13)&&!memcmp(b+32,"APSB",4);int partner=ok&&al2(b+964)==64&&!memcmp(group,b+1008,16)&&(al8(b+40)&16);a->io->free(a->io->context,b);if(!ok)goto bad;
  if(partner){if(selected>=0)goto bad;selected=slot;}
 }
 if(selected<0||volume_a(a,selected)||a->role!=64||memcmp(group,a->group,16))goto bad;return next;
 bad:a->io->free(a->io->context,next);return NULL;
}
