/* Actual AHCI command builder/timeout and native NVMe adapter locking.
 * Register, clock, IRQ and scheduler doubles: not physical-HBA certification. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/k.h"
static unsigned depth,entries;static u32 enabled=0x200;
static void lock(RecSpin*s,u32*f){assert(s==&fs_gate);*f=enabled;depth++;entries++;}
static void unlock(RecSpin*s,u32 f){assert(s==&fs_gate&&depth);depth--;enabled=f;}
#define rec_lock lock
#define rec_unlock unlock
#include "../drivers/ahci.c"
RecSpin fs_gate;
static u64 clock_ms;static unsigned polls,latency=4,hold,fail_port=99;
static volatile u32 registers[64+32*3];
u64 tmc_lx_os_clock_ms(void){return clock_ms++;}
void fs_storage_poll(void){
 polls++;assert(enabled==0x200); /* no IRQ-off spinlock around the wait */
 if(hold)return;
 for(unsigned d=0;d<ports_used;d++)if(ds[d].p[14]&1){
  if(d==fail_port||polls%latency)continue;
  if(table[d].fis[2]==0xec){u16*id=(void*)dma_buffer[d];memset(id,0,512);id[100]=4096;}
  else if(table[d].fis[2]==0x25)memset(dma_buffer[d],0x41+d,512);
  ds[d].p[4]=0;ds[d].p[8]=0;ds[d].p[14]=0;
 }
}
u32 pci_find(u32 c){assert(c==0x010601);return 1;}
void*pci_mmio(u32 d,int bar){assert(d==1&&bar==5);return (void*)registers;}
void device_add(const char*a,const char*b,void*c){(void)a;(void)b;(void)c;}
int main(void){
 registers[3]=7;for(unsigned j=0;j<3;j++){registers[64+j*32+10]=3;registers[64+j*32+9]=0x101;}
 fail_port=0;ahci_init();assert(nd==2&&ports_used==3&&disk_port[0]==1&&disk_port[1]==2&&ds[0].dead);
 assert(ahci_size(0)==4096&&ahci_size(1)==4096&&ahci_size(-1)==0);
 puts("PASS AHCI failed IDENTIFY consumes its own DMA slot; subsequent physical disks map through distinct retained ports");
 u8 b[512];assert(!ahci_io(0,1,1,b,0)&&b[0]==0x42&&!depth);assert(!ahci_io(1,1,1,b,0)&&b[0]==0x43);
 memset(b,0xab,sizeof b);assert(!ahci_io(0,0,1,b,1)&&dma_buffer[1][0]==0xab);assert(!ahci_flush(0));
 for(unsigned k=0;k<500;k++){assert(!ahci_io(k%2,1,1,b,0));assert(b[0]==0x42+k%2);}
 unsigned before=entries;assert(ahci_io(0,4096,1,b,0)<0&&ahci_io(2,0,1,b,0)<0&&ahci_io(0,0,1,NULL,0)<0&&entries==before);
 puts("PASS AHCI production read/write/flush, delayed completions, 500 cross-port commands, range rejection; IRQ state preserved by task gate");
 hold=1;u64 start=clock_ms;memset(b,0x7e,sizeof b);assert(ahci_io(0,1,1,b,0)<0&&ds[1].dead&&clock_ms-start>=30000&&clock_ms-start<30020&&b[0]==0x7e);
 hold=0;/* Late DMA after timeout cannot corrupt the other port's bounce. */
 memset(dma_buffer[1],0xef,sizeof dma_buffer[1]);assert(!ahci_io(1,1,1,b,0)&&b[0]==0x43);
 start=clock_ms;assert(ahci_io(0,1,1,b,0)<0&&clock_ms-start<5);
 ds[2].p[8]=0x88;start=clock_ms;assert(ahci_flush(1)<0&&ds[2].dead&&clock_ms-start>=1000&&clock_ms-start<1020&&!depth);
 printf("PASS AHCI 30s command and 1s BUSY deadlines, unchanged destination on timeout, dead-port no-reuse, late-DMA isolation; model polls=%u\n",polls);
}
