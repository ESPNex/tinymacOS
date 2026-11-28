/* SPDX-License-Identifier: MIT
 * Cached actual-content thumbnails: images, text and folder contents.
 * This is compositor presentation, not an input/USB/HID implementation.
 */
#include "drag_preview.h"
static u32 dl4(const u8*p){return p[0]|(u32)p[1]<<8|(u32)p[2]<<16|(u32)p[3]<<24;}
static u32 db4(const u8*p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static int read_at(int fd,u64 at,void*out,unsigned n){return sc(S_SEEK,fd,at,0,0)<0||sc(S_READ,fd,out,n,0)!=n?-1:0;}
static void fit(u32 w,u32 h,unsigned*dw,unsigned*dh,unsigned*left,unsigned*top){
 *dw=w>=h?48:MAX(1,(u64)w*48/h);*dh=h>=w?48:MAX(1,(u64)h*48/w);*left=(48-*dw)/2;*top=(48-*dh)/2;
}
static int bmp(DragPreview*p,int fd,const u8*b,size_t bytes,u64 size){
 if(bytes<54||b[0]!='B'||b[1]!='M'||dl4(b+14)<40||b[26]!=1||b[27]||dl4(b+30))return 0;
 u32 w=dl4(b+18),rawh=dl4(b+22),h=rawh&0x80000000u?0u-rawh:rawh;unsigned bits=b[28]|(unsigned)b[29]<<8;
 u32 dib=dl4(b+14);u64 at=dl4(b+10),stride=((u64)w*bits+31)/32*4;
 if(!w||w>0x7fffffffu||!h||(bits!=24&&bits!=32)||at<14ull+dib||at>size||h>(size-at)/(stride?stride:1))return 0;
 unsigned dw,dh,left,top;fit(w,h,&dw,&dh,&left,&top);
 for(unsigned y=0;y<dh;y++)for(unsigned x=0;x<dw;x++){
  u64 sy=(u64)y*h/dh;if(!(rawh&0x80000000u))sy=h-1-sy;u8 c[4];
  if(read_at(fd,at+sy*stride+((u64)x*w/dw)*(bits/8),c,bits/8))return 0;
  p->pixels[(top+y)*48+left+x]=0xff000000u|(u32)c[2]<<16|(u32)c[1]<<8|c[0];
 }return 1;
}
typedef struct {int fd;u8 b[4096];unsigned at,n;u64 consumed;} PreviewInput;
static int byte(PreviewInput*i){if(i->at==i->n){long n=sc(S_READ,i->fd,i->b,sizeof i->b,0);if(n<=0)return -1;i->n=n;i->at=0;}i->consumed++;return i->b[i->at++];}
static int qoi(DragPreview*p,int fd,const u8*b,size_t bytes,u64 size){
 if(bytes<22||memcmp(b,"qoif",4)||(b[12]!=3&&b[12]!=4)||b[13]>1)return 0;
 u32 w=db4(b+4),h=db4(b+8);if(!w||!h||(u64)w*h>16777216)return 0;
 if(sc(S_SEEK,fd,14,0,0)<0)return 0;PreviewInput input={.fd=fd};u32 table[64]={0};u8 r=0,g=0,blue=0,a=255;unsigned run=0,dw,dh,left,top;fit(w,h,&dw,&dh,&left,&top);
 for(u64 pos=0;pos<(u64)w*h;pos++){
  if(run)run--;else{
   int op=byte(&input);if(op<0)return 0;
   if(op==254||op==255){int rr=byte(&input),gg=byte(&input),bb=byte(&input),aa=op==255?byte(&input):a;if(rr<0||gg<0||bb<0||aa<0)return 0;r=rr;g=gg;blue=bb;a=aa;}
   else if(op<64){u32 c=table[op];r=c>>16;g=c>>8;blue=c;a=c>>24;}
   else if(op<128){r+=((op>>4)&3)-2;g+=((op>>2)&3)-2;blue+=(op&3)-2;}
   else if(op<192){int v=byte(&input);if(v<0)return 0;int delta=(op&63)-32;r+=delta+(v>>4)-8;g+=delta;blue+=delta+(v&15)-8;}
   else run=op&63;
   table[(3*r+5*g+7*blue+11*a)&63]=(u32)a<<24|(u32)r<<16|(u32)g<<8|blue;
  }
  u64 sx=pos%w,sy=pos/w;unsigned lo=(sx*dw+w-1)/w,hi=((sx+1)*dw+w-1)/w;
  unsigned yt=(sy*dh+h-1)/h,yb=((sy+1)*dh+h-1)/h;
  for(unsigned y=yt;y<yb;y++)for(unsigned x=lo;x<hi;x++)p->pixels[(top+y)*48+left+x]=(u32)a<<24|(u32)r<<16|(u32)g<<8|blue;
 }
 if(run||input.consumed+22!=size)return 0;for(unsigned j=0;j<8;j++)if(byte(&input)!=(j==7?1:0))return 0;return 1;
}
/* Strict scalar validation and code-point wrapping: never divide a UTF-8
 * sequence between thumbnail rows or feed malformed names to the rasterizer. */
static int preview_text(char rows[3][64],const u8*b,size_t bytes){
 unsigned row=0,col=0;for(size_t at=0;at<bytes;){
  unsigned c=b[at],n=c<128?1:c>=0xc2&&c<=0xdf?2:c>=0xe0&&c<=0xef?3:c>=0xf0&&c<=0xf4?4:0;
  if(!n)return 0;if(n>bytes-at)break;u32 scalar=c&((1u<<(8-n-1))-1);
  if(n==1)scalar=c;else for(unsigned j=1;j<n;j++){if((b[at+j]&0xc0)!=0x80)return 0;scalar=scalar<<6|(b[at+j]&63);}
  if((n==2&&scalar<0x80)||(n==3&&scalar<0x800)||(n==4&&scalar<0x10000)||scalar>0x10ffff||(scalar>=0xd800&&scalar<=0xdfff))return 0;
  if((scalar<32&&scalar!='\n'&&scalar!='\r'&&scalar!='\t')||scalar==127)return 0;
  if(scalar=='\r'){at+=n;continue;}
  if(row<3){
   if(scalar=='\n'){rows[row++][col]=0;col=0;at+=n;continue;}
   if(col+n>=sizeof rows[0]){rows[row++][col]=0;col=0;}
   if(row<3){if(scalar=='\t')rows[row][col++]=' ';else{memcpy(rows[row]+col,b+at,n);col+=n;}rows[row][col]=0;}
  }at+=n;
 }return rows[0][0]||rows[1][0]||rows[2][0];
}
void drag_preview_read(DragPreview*p,const char*path){
 memset(p,0,sizeof *p);Dirent entry;if(!path||sc(S_STAT,path,&entry,0,0))return;
 if(entry.dir){Dirent items[3];long n=sc(S_LIST,path,items,3,0);if(n<=0)return;for(int j=0;j<n&&j<3;j++){char name[3][64]={{0}};if(preview_text(name,(const u8*)items[j].name,strlen(items[j].name)))strset(p->rows[j],name[0],sizeof p->rows[j]);}p->mode=2;return;}
 int fd=sc(S_OPEN,path,0,0,0);if(fd<0)return;u8 b[2048];long bytes=sc(S_READ,fd,b,sizeof b,0);
 if(bytes>0){
  if(bmp(p,fd,b,bytes,entry.size)||qoi(p,fd,b,bytes,entry.size)){p->mode=1;goto done;}
  /* A failed image decode never leaves a partial thumbnail publishable. */
  memset(p->pixels,0,sizeof p->pixels);if(preview_text(p->rows,b,bytes))p->mode=3;

 }
done:sc(S_CLOSE,fd,0,0,0);
}
void drag_preview_draw(const DragPreview*p,int x,int y,int fallback){
 if(!p||!p->mode){icon(x,y,48,fallback);return;}
 int ox=x1,oy=y1,ex=x2,ey=y2;clip(MAX(x,ox),MAX(y,oy),MAX(0,MIN(x+48,ex)-MAX(x,ox)),MAX(0,MIN(y+48,ey)-MAX(y,oy)));
 if(p->mode==1){
  for(int yy=y1;yy<y2;yy++)for(int xx=x1;xx<x2;xx++){u32 c=p->pixels[(yy-y)*48+xx-x];unsigned a=c>>24;if(a)canvas[yy*W+xx]=a==255?(c&0xffffff):mix(canvas[yy*W+xx],c&0xffffff,a);}
 }else{
  if(p->mode==2)icon(x,y,48,6);
  roundr(x+5,y+(p->mode==2?12:2),38,p->mode==2?34:44,3,0xfafafa,245);
  for(unsigned j=0;j<3;j++)text(x+8,y+(p->mode==2?14:5)+j*11,p->rows[j],F_MICRO,0x34383e);
 }
 clip(ox,oy,ex-ox,ey-oy);
}
