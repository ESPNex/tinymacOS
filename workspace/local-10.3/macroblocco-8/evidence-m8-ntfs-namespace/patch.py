from pathlib import Path
p=Path('storage/ntfs_resize.c');s=p.read_text();a=s.index('static int valid_volume_path(');b=s.index('static i64 volume_call',a)
s=s[:a]+'''/* ADS selectors are explicit RO leaf components, never alternate write names. */
static int valid_volume_path(const char*p){
 if(!p||*p!='/'||strlen(p)>=PATHLEN)return 0;
 while(*p){while(*p=='/')p++;const char*s=p;int colon=0;while(*p&&*p!='/'){if(*p=='\\\\')return 0;if(*p==':')colon=1;p++;}size_t n=p-s;
  if(n>=1021||(n==1&&*s=='.')||(n==2&&s[0]=='.'&&s[1]=='.')||(colon&&*p))return 0;
 }return 1;
}
''' + s[b:]
needle='int write=q->op>=NT_VCREATE&&q->op!=NT_VREAD;if(write&&!io->write)return FOREIGN_READ_ONLY;'
assert needle in s;s=s.replace(needle,'''int write=q->op>=NT_VCREATE&&q->op!=NT_VREAD;
 if(strchr(q->path,':')||(q->op==NT_VMOVE&&strchr(q->target,':'))){if(write)return FOREIGN_READ_ONLY;if(q->op!=NT_VSTAT&&q->op!=NT_VREAD)return FOREIGN_INVALID;}
 if(write&&!io->write)return FOREIGN_READ_ONLY;''');p.write_text(s)
p=Path('compat/ntfs/volume.c');s=p.read_text();needle='static long long operation(ntfs_volume*v,NtVolumeRequest*q,int write){';assert needle in s
s=s.replace(needle,'''/* Parse a leaf :name[:$DATA] or ::$DATA without changing the request path.
 * The namespace wrapper rejects all selector mutations BEFORE mounting RW. */
static int stream_path(const char*path,char**base,ntfschar**stream,int*units){
 const char*leaf=strrchr(path,'/');leaf=leaf?leaf+1:path;const char*colon=strchr(leaf,':');if(!colon)return 0;
 if(colon==leaf){errno=EINVAL;return -1;}const char*tail=colon+1,*end=strchr(tail,':');if(!end)end=tail+strlen(tail);
 if((*end&&strcmp(end,":$DATA"))||(end==tail&&!*end)){errno=EINVAL;return -1;}
 *base=strdup(path);if(!*base){errno=ENOMEM;return -1;}(*base)[colon-path]=0;
 if(end!=tail){char*text=strdup(tail);if(!text){errno=ENOMEM;return -1;}text[end-tail]=0;*units=ntfs_mbstoucs(text,stream);free(text);if(*units<=0||*units>255){errno=EINVAL;return -1;}}
 return 1;
}
''' + needle)
s=s.replace(' n=ntfs_pathname_to_inode(v,0,q->path);',''' char*base=0;ntfschar*stream=0;int units=0,selector=stream_path(q->path,&base,&stream,&units);
 if(selector<0){result=err();goto out;}if(selector&&(write||(q->op!=NT_VSTAT&&q->op!=NT_VREAD))){result=-3;goto out;}
 n=ntfs_pathname_to_inode(v,0,base?base:q->path);''',1)
s=s.replace('if(q->op==NT_VSTAT){result=info(n,q->entries,q->readonly||!!(v->flags&VOLUME_IS_DIRTY));goto out;}','''if(q->op==NT_VSTAT){
  if(selector){if(directory(n)){result=-2;goto out;}a=ntfs_attr_open(n,AT_DATA,stream?stream:AT_UNNAMED,units);if(!a){result=err();goto out;}memset(q->entries,0,sizeof *q->entries);q->entries->size=a->data_size;q->entries->ro=1;result=0;}
  else result=info(n,q->entries,q->readonly||!!(v->flags&VOLUME_IS_DIRTY));goto out;
 }''')
s=s.replace('a=ntfs_attr_open(n,AT_DATA,AT_UNNAMED,0);if(!a){result=err();goto out;}', 'a=ntfs_attr_open(n,AT_DATA,stream?stream:AT_UNNAMED,units);if(!a){result=err();goto out;}')
s=s.replace('free(name);free(targetname);','free(name);free(targetname);free(base);free(stream);');p.write_text(s)
p=Path('fs/images.c');s=p.read_text();old='int valid=!fv_mount(f,&view,sectors*512,probe_bytes)&&f->type==fs&&!fv_root(f,&entry);image_mem_free(f);return valid;';new='int valid=!fv_mount_alloc(f,&view,sectors*512,probe_bytes,probe_alloc,probe_free)&&f->type==fs&&!fv_root(f,&entry);fv_release(f);image_mem_free(f);return valid;';assert old in s;p.write_text(s.replace(old,new))
