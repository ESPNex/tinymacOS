/* Real content-preview code and gfx with an isolated file-syscall double.
 * Not an input implementation or a final guest graphics gate. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../desktop/gfx.c"
const u8 settings_svg_masks[24576]={0};
static const u8*file;static size_t size,position;static int directory,unavailable,broken_read,broken_seek;
static unsigned calls,opens,closes;
static long fake_call(long operation,u64 a,u64 b,u64 c,u64 d){
 (void)d;calls++;
 switch(operation){
 case S_STAT:if(unavailable)return -1;memset((void*)b,0,sizeof(Dirent));((Dirent*)b)->dir=directory;((Dirent*)b)->size=size;return 0;
 case S_LIST:{assert(directory&&c==3);Dirent*entries=(void*)b;memset(entries,0,c*sizeof *entries);strcpy(entries[0].name,"Progetto");strcpy(entries[1].name,"café.txt");return 2;}
 case S_OPEN:assert(!directory);opens++;position=0;return 7;
 case S_READ:{assert(a==7);if(broken_read)return -1;size_t n=MIN((u64)(size-position),c);memcpy((void*)b,file+position,n);position+=n;return n;}
 case S_SEEK:assert(a==7);if(broken_seek||b>size)return -1;position=b;return b;
 case S_CLOSE:assert(a==7);closes++;return 0;
 default:abort();
 }
}
#undef sc
#define sc(n,a,b,c,d) fake_call(n,(u64)(a),(u64)(b),(u64)(c),(u64)(d))
#include "../desktop/drag_preview.c"
static void little(u8*p,u32 n){for(unsigned j=0;j<4;j++)p[j]=n>>(8*j);}
static void big(u8*p,u32 n){for(unsigned j=0;j<4;j++)p[j]=n>>(24-8*j);}
static void use(const void*p,size_t n){file=p;size=n;position=0;directory=unavailable=broken_read=broken_seek=0;opens=closes=0;}
static void font_load(void){
 FILE*f=fopen("assets/type.tfn","rb");assert(f);size_t n=fread(fontdata,1,sizeof fontdata,f);fclose(f);assert(n>16&&!memcmp(fontdata,"TFN2",4));ng=*(u32*)(fontdata+8);symbols=(u32*)(fontdata+12);const u8*p=(const u8*)(symbols+ng);
 for(int j=0;j<NFONTS;j++){memcpy(&font[j].h,p,4);p+=4;font[j].g=(const void*)p;p+=ng*sizeof(Glyph);}bits=p;assert(bits<fontdata+n);
}
static void draw_checks(const DragPreview*p){
 W=96;H=80;
 const int positions[][2]={{20,20},{-15,-15},{80,70},{-60,20},{40,-60}};
 for(unsigned j=0;j<COUNT(positions);j++){
  resetclip();rect(0,0,W,H,0x123456);clip(5,7,81,61);unsigned before=calls;drag_preview_draw(p,positions[j][0],positions[j][1],7);assert(calls==before);
  assert(x1==5&&y1==7&&x2==86&&y2==68);
  for(int y=0;y<H;y++)for(int x=0;x<W;x++)if(x<5||x>=86||y<7||y>=68)assert(canvas[y*W+x]==0x123456);
 }
}
int main(void){
 font_load();DragPreview preview;
 u8 b[62]={0};b[0]='B';b[1]='M';little(b+2,sizeof b);little(b+10,54);little(b+14,40);little(b+18,2);little(b+22,1);b[26]=1;b[28]=24;b[56]=255;b[58]=255;
 use(b,sizeof b);drag_preview_read(&preview,"/image.bmp");assert(preview.mode==1&&opens==1&&closes==1);
 assert(preview.pixels[12*48]==0xffff0000&&preview.pixels[12*48+24]==0xff00ff00&&preview.pixels[0]==0);draw_checks(&preview);
 little(b+22,0xffffffffu);use(b,sizeof b);drag_preview_read(&preview,"/top.bmp");assert(preview.mode==1);draw_checks(&preview);
 little(b+10,53);use(b,sizeof b);drag_preview_read(&preview,"/bad.bmp");assert(preview.mode==0&&closes==1);little(b+10,54);
 use(b,sizeof b);broken_seek=1;drag_preview_read(&preview,"/bad-io.bmp");assert(preview.mode==0&&closes==1);
 u8 q[31]={0};memcpy(q,"qoif",4);big(q+4,2);big(q+8,1);q[12]=4;q[14]=255;q[15]=255;q[18]=128;q[19]=254;q[21]=255;q[30]=1;
 use(q,sizeof q);drag_preview_read(&preview,"/image.qoi");assert(preview.mode==1&&preview.pixels[12*48]==0x80ff0000&&preview.pixels[12*48+24]==0x8000ff00);draw_checks(&preview);
 q[30]=0;use(q,sizeof q);drag_preview_read(&preview,"/bad.qoi");assert(preview.mode==0);for(unsigned j=0;j<48*48;j++)assert(!preview.pixels[j]);q[30]=1;
 q[14]=0xfd;use(q,sizeof q);drag_preview_read(&preview,"/bad-run.qoi");assert(preview.mode==0);
 const char*text="Prima riga\nSeconda\tvoce\nTerza";use(text,strlen(text));drag_preview_read(&preview,"/note.txt");assert(preview.mode==3&&!strcmp(preview.rows[0],"Prima riga")&&!strcmp(preview.rows[1],"Seconda voce"));draw_checks(&preview);
 char wrapped[75];memset(wrapped,'x',62);memcpy(wrapped+62,"éfine",7);use(wrapped,68);drag_preview_read(&preview,"/utf8.txt");assert(preview.mode==3&&strlen(preview.rows[0])==62&&!strcmp(preview.rows[1],"éfine"));
 const char*invalid="invalid \xed\xa0\x80";use(invalid,strlen(invalid));drag_preview_read(&preview,"/bad-utf8.txt");assert(preview.mode==0);
 use(NULL,0);directory=1;drag_preview_read(&preview,"/folder");assert(preview.mode==2&&!opens&&!closes&&!strcmp(preview.rows[1],"café.txt"));draw_checks(&preview);
 use(NULL,0);unavailable=1;drag_preview_read(&preview,"/missing");assert(preview.mode==0&&!opens&&!closes);draw_checks(&preview);
 use("abc",3);broken_read=1;drag_preview_read(&preview,"/unreadable");assert(preview.mode==0&&opens==closes);
 puts("PASS content thumbnails: real BMP/QOI/text/folder code, malformed image/UTF-8 and I/O fallback, close balance, no draw I/O, clipping and restoration; not final guest acceptance");
}
