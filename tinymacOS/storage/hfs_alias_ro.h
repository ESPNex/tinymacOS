/* SPDX-License-Identifier: MIT
 * Original Finder alias resolver: alis resource ID0, AliasRecord v2. CNID +
 * creation dates and volume identity, never arbitrary host/network paths.
 * Bounds follow the classic Resource Manager and Alias Manager layouts.
 * v3/bookmarks/network/recursive disk-image aliases are explicitly unsupported.
 */
static int ha_range(u64 at,u64 n,u64 limit){return at<=limit&&n<=limit-at;}
static int ha_read(Hfs*h,HFile*f,u64 at,void*p,size_t n){return forkread(h,&f->resource,at,p,n,0);}
static int ha_resource(Hfs*h,HFile*f,u64*offset,u32*size){
 u8 b[32],copy[16];u64 total=f->resource.size;if(total<16||ha_read(h,f,0,b,16))return -1;
 u64 data=hb4(b),map=hb4(b+4),dn=hb4(b+8),mn=hb4(b+12);memcpy(copy,b,16);
 if(data<16||map<16||!ha_range(data,dn,total)||!ha_range(map,mn,total)||mn<28||(data<map+mn&&map<data+dn)||ha_read(h,f,map,b,28)||memcmp(copy,b,16))return -1;
 u32 types=hb2(b+24),names=hb2(b+26);if(types<28||types>mn-2||names<28||names>mn||ha_read(h,f,map+types,b,2))return -1;
 u32 count=(u32)hb2(b)+1;if(count>(mn-types-2)/8)return -1;int found=0;
 for(u32 k=0;k<count;k++){
  if(ha_read(h,f,map+types+2+k*8,b,8))return -1;int alias=!memcmp(b,"alis",4);u32 entries=(u32)hb2(b+4)+1;u64 refs=(u64)types+hb2(b+6);
  if(refs<types+2+(u64)count*8||!ha_range(refs,(u64)entries*12,mn))return -1;
  for(u32 j=0;j<entries;j++){
   if(ha_read(h,f,map+refs+(u64)j*12,b,12))return -1;u32 name=hb2(b+2);if(name!=65535){u8 len;if(names+name>=mn||ha_read(h,f,map+names+name,&len,1)||len>mn-names-name-1)return -1;}
   u32 relative=(u32)b[5]<<16|(u32)b[6]<<8|b[7];if(!ha_range(relative,4,dn))return -1;u8 len[4];if(ha_read(h,f,data+relative,len,4))return -1;u32 length=hb4(len);if(!ha_range(relative+4ull,length,dn))return -1;
   if(alias&&hb2(b)==0){if(found++||length<150||length>65535)return -1;*offset=data+relative+4;*size=length;}
  }
 }return found==1?0:-1;
}
typedef struct {u32 id,parent;HFile file;int found;} HIdQuery;
static int ha_id_record(Hfs*h,const u8*p,unsigned n,void*arg){
 HIdQuery*q=arg;HFile f;u32 parent;int r=catalogue_record(h,p,n,&parent,&f);if(r<0)return -1;if(r||f.id!=q->id)return 0;if(q->found++)return -1;q->file=f;q->parent=parent;return 0;
}
static int ha_id(Hfs*h,u32 id,HIdQuery*q){*q=(HIdQuery){.id=id};return scan_h(h,&h->cat,0,ha_id_record,q)||q->found!=1?-1:0;}
static int ha_mac_name(char*out,const u8*p,unsigned n){unsigned used=0;for(unsigned j=0;j<n;j++)if(utf8_h(out,&used,p[j]<128?p[j]:macroman_h[p[j]-128]))return -1;out[used]=0;return 0;}
static int ha_unicode_name(char*out,const u8*p,unsigned n){
 if(n<2||hb2(p)!=(n-2)/2||(n&1))return -1;unsigned used=0;
 for(unsigned j=2;j<n;j+=2){u32 c=hb2(p+j);if(c>=0xd800&&c<=0xdbff){if(j+3>=n)return -1;u32 d=hb2(p+j+2);if(d<0xdc00||d>0xdfff)return -1;c=0x10000+((c-0xd800)<<10)+d-0xdc00;j+=2;}if(utf8_h(out,&used,c))return -1;}
 out[used]=0;return 0;
}
static int ha_follow(Hfs*h,HFile*f,unsigned*links){
 while(f->alias){
  if(!h->plus||++*links>40)return -1;u64 at=0;u32 size=0;if(ha_resource(h,f,&at,&size))return -1;
  u8*b=h->io->alloc(h->io->context,size);if(!b)return -1;int result=-1;
  if(ha_read(h,f,at,b,size)||hb2(b+4)!=size||hb2(b+6)!=2||hb2(b+8)>1||b[10]>27||b[50]>63||hb2(b+44)==1||hb2(b+44)>5||hb4(b+38)!=h->created||(hb2(b+42)!=h->signature))goto done;
  char volume[1021];if(ha_mac_name(volume,b+11,b[10]))goto done;
  u32 target=hb4(b+114),created=hb4(b+118);unsigned kind=hb2(b+8);int ended=0,unicode=0;u32 pos=150;
  while(pos+2<=size){
   u32 tag=hb2(b+pos);pos+=2;if(tag==65535){if(pos==size||(size-pos==2&&!hb2(b+pos)))ended=1;break;}
   if(pos+2>size)goto done;u32 n=hb2(b+pos);pos+=2;if(n>size-pos)goto done;
   if((tag>=3&&tag<=5)||tag==9||tag==10||tag==20)goto done;
   if(tag==15){if(unicode++||ha_unicode_name(volume,b+pos,n))goto done;}
   if(tag==16||tag==17){if(n!=8||hb8(b+pos)>>16!=(tag==16?h->created:created))goto done;}
   if(n+(n&1)>size-pos)goto done;pos+=n+(n&1);
  }
  if(!ended||target<2)goto done;HIdQuery root,q;if(ha_id(h,2,&root)||!root.file.dir||same_h(h,root.file.name,volume)!=1||ha_id(h,target,&q)||q.file.created!=created||q.file.dir!=(int)kind||q.file.private_data)goto done;
  /* An otherwise valid CNID must not grant entry to the private hardlink
   * catalogue. Follow ancestry with an on-disk-size termination budget. */
  u32 parent=q.parent;u64 budget=h->catalogue.size/8;while(parent!=1&&parent!=2){HIdQuery ancestor;if(!budget--||ha_id(h,parent,&ancestor)||!ancestor.file.dir||ancestor.file.private_data)goto done;parent=ancestor.parent;}
  *f=q.file;if(follow_hard_h(h,f))goto done;result=0;
done:h->io->free(h->io->context,b);if(result)return -1;
 }
 return 0;
}
