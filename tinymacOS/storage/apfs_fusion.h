/* SPDX-License-Identifier: MIT
 * Original checkpoint-local read-only Fusion middle-tree resolver.
 * HDD keys include the tier2 address marker; values address cached SSD blocks.
 * DIRTY mappings are authoritative: errors NEVER fall back to stale HDD data.
 * WBC is not replayed/mutated: the committed middle tree is the read index.
 */
typedef struct {Apfs*a;u64 path[APFS_DEPTH],remaining,last_end,query,mapped,span;int seen,found;} AFusionWalk;
static int fusion_walk_a(AFusionWalk*w,u64 physical,unsigned depth,int expected){
 Apfs*a=w->a;u64 marker=APFS_TIER2_BYTES/a->block;
 if(depth>=APFS_DEPTH||!w->remaining--||!physical||physical>=marker)return -1;
 for(unsigned j=0;j<depth;j++)if(w->path[j]==physical)return -1;w->path[depth]=physical;
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;int result=-1;ANode n;
 if(!depth&&!object_a(a,physical,b,2)&&!al4(b+36)){
  const u8*f=b+a->block-40;if(al2(b+32)!=7||al2(b+34)||al4(b+28)!=21||al4(f+4)!=a->block||al4(f+8)!=8||al4(f+12)!=16||!(al4(f)&16)||al8(f+32)!=1)goto done;
  result=0;goto done;
 }
 if(node_a(a,physical,b,&n,8,16,!depth,expected)||!(n.flags&4)||al4(b+28)!=21)goto done;
 if(!depth){const u8*f=b+a->block-40;u64 count=al8(f+32);if(al4(f+4)!=a->block||al4(f+8)!=8||al4(f+12)!=16||!(al4(f)&16)||!count||count>a->blocks)goto done;w->remaining=count-1;}
 u64 previous=0;
 for(unsigned j=0;j<n.n;j++){
  ARecord r;if(record_a(&n,j,&r)||r.kn!=8)goto done;u64 key=al8(r.k);if(key<marker||(j&&key<=previous))goto done;previous=key;
  if(n.flags&2){
   u64 cached=al8(r.v);u32 length=al4(r.v+8),flags=al4(r.v+12);
   if(r.vn!=16||!cached||cached>=marker||!length||(flags&~3u)||!physical_range_a(a,key,length)||!physical_range_a(a,cached,length)||(w->seen&&key<w->last_end))goto done;
   w->seen=1;w->last_end=key+length;
   if(w->query>=key&&w->query-key<length){if(w->found++)goto done;w->mapped=cached+w->query-key;w->span=length-(w->query-key);}
  }else{if(r.vn!=8||fusion_walk_a(w,al8(r.v),depth+1,n.level-1))goto done;}
 }
 result=0;
 done:a->io->free(a->io->context,b);return result;
}
static int fusion_lookup_a(Apfs*a,u64 query,u64*mapped,u64*span){
 if(!a->fusion||!a->fusion_tree)return -1;
 AFusionWalk w={.a=a,.remaining=a->blocks,.query=query,.mapped=query,.span=1};
 if(fusion_walk_a(&w,a->fusion_tree,0,-1))return -1;*mapped=w.mapped;*span=w.span;return 0;
}
