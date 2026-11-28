/* Actual executor + explicit raw-class/IRQ/CPU doubles. Real BOT and HCD
 * integration is exercised separately in usb8_storage_host/retail guests. */
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../kernel/k.h"
static _Thread_local PerCpu cpu;
static _Thread_local u32 enabled=0x200;
static pthread_mutex_t meta=PTHREAD_MUTEX_INITIALIZER,files=PTHREAD_MUTEX_INITIALIZER;
static PerCpu*hostpc(void){return &cpu;}
static u32 save(void){u32 f=enabled;enabled=0;return f;}
static void restore(u32 f){enabled=f&0x200;}
static void lock(Spin*s,u32*f){(void)s;*f=save();assert(!pthread_mutex_lock(&meta));cpu.spin_depth++;}
static void unlock(Spin*s,u32 f){(void)s;assert(cpu.spin_depth);cpu.spin_depth--;assert(!pthread_mutex_unlock(&meta));restore(f);}
#undef pc
#define pc() hostpc()
#define irq_save save
#define irq_restore restore
#define spin_lock lock
#define spin_unlock unlock
#include "../storage/usb_executor.c"
Task task[NTASK];RecSpin fs_gate;
static unsigned running,stop,mode,raw_calls,slow_polls,observations;
static u64 geometry[2]={4096,8192};static unsigned media_gen=1;
static void*caller_address;
void retail_stop(void){abort();}
u64 tmc_lx_os_clock_ns(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (u64)t.tv_sec*1000000000+t.tv_nsec;}
void fs_storage_poll(void){assert(enabled==0x200&&!cpu.spin_depth&&task[cur].fs_refs&&fs_gate.owner==cur+1);sched_yield();}
static void raw_owner(void){assert(!__atomic_load_n(&running,__ATOMIC_ACQUIRE)||cur==1);assert(!cpu.spin_depth);}
int tmc_usb_stack_storage_count(void){raw_owner();return 2;}
u64 tmc_usb_stack_storage_size(int d){raw_owner();return d>=0&&d<2?geometry[d]:0;}
unsigned tmc_usb_stack_storage_bytes(int d){raw_owner();return d>=0&&d<2&&geometry[d]?4096:0;}
unsigned tmc_usb_stack_storage_generation(void){raw_owner();return media_gen;}
const char*tmc_usb_stack_storage_model(int d){raw_owner();return d==0?"Immutable USB model A":"Immutable USB model B";}
int tmc_usb_stack_storage_ejectable(int d){raw_owner();return d>=0&&d<2&&geometry[d];}
int tmc_usb_stack_storage_io(int d,u64 l,unsigned n,void*p,int w){
 raw_owner();assert(d>=0&&d<2&&l<geometry[d]&&n<=256);raw_calls++;
 if(running){assert(enabled==0x200&&cur==1&&fs_gate.owner!=2&&p==request.data&&p!=caller_address);assert(request.state==RUNNING);}
 if(w)for(unsigned j=0;j<n*512;j++)assert(((u8*)p)[j]==0x61+d);
 if(mode==2){for(unsigned j=0;j<2000;j++){slow_polls++;assert(request.state==RUNNING&&usb_executor_active);sched_yield();}geometry[d]=0;media_gen++;}
 if(!w)memset(p,0x31+d,n*512);
 return mode?-1:0;
}
int tmc_usb_stack_storage_flush(int d){raw_owner();assert(enabled==0x200&&d<2);raw_calls++;return mode?-1:0;}
int tmc_usb_stack_storage_eject(int d){raw_owner();assert(enabled==0x200&&d<2);raw_calls++;if(mode)return -1;geometry[d]=0;media_gen++;return 0;}
static void enter(int slot){cpu.cur_slot=slot;enabled=0x200;pthread_mutex_lock(&files);task[slot].fs_allowed=1;task[slot].fs_refs=1;fs_gate.owner=slot+1;}
static void leave(void){assert(request.state==EMPTY);task[cur].fs_refs=0;fs_gate.owner=0;pthread_mutex_unlock(&files);}
static void*worker(void*x){(void)x;cpu.cur_slot=1;enabled=0x200;while(!__atomic_load_n(&stop,__ATOMIC_ACQUIRE)){usb_executor_step();sched_yield();}return 0;}
static void*observer(void*x){(void)x;cpu.cur_slot=20;for(int i=0;i<10000;i++){assert(usb_storage_count()==2);(void)usb_storage_size(i&1);(void)usb_storage_bytes(i&1);(void)usb_storage_ejectable(i&1);(void)usb_storage_generation();assert(!strcmp(usb_storage_model(0),"Immutable USB model A"));observations++;}return 0;}
static void*client(void*x){int slot=(int)(u64)x;u8 data[4096];
 for(int j=0;j<120;j++){
  enter(slot);int d=j&1;mode=(j%17)==0;caller_address=data;memset(data,0x61+d,sizeof data);unsigned before=raw_calls;
  int w=j&2,r=usb_storage_io(d,j%256,8,data,!!w);assert(r==(mode?-1:0)&&raw_calls==before+1);
  if(!w)for(unsigned k=0;k<sizeof data;k++)assert(data[k]==(mode?0x61+d:0x31+d));
  mode=0;assert(!usb_storage_flush(d));leave();
 }return 0;
}
int main(void){
 cpu.cur_slot=0;u8 small[512]={0};enabled=0;assert(!usb_storage_io(0,0,1,small,0));assert(!enabled);enabled=0x200;
 usb_executor_prepare(1);__atomic_store_n(&running,1,__ATOMIC_RELEASE);
 assert(usb_storage_io(0,0,1,small,0)<0); /* runtime caller cannot bypass FS lifetime guard */
 pthread_t w,watch,clients[6];assert(!pthread_create(&w,0,worker,0));assert(!pthread_create(&watch,0,observer,0));
 for(unsigned j=0;j<6;j++)assert(!pthread_create(clients+j,0,client,(void*)(u64)(j+3)));
 for(unsigned j=0;j<6;j++)pthread_join(clients[j],0);pthread_join(watch,0);assert(observations==10000);
 enter(3);
 static u8 large[128*1024];caller_address=large;memset(large,0x62,sizeof large);mode=0;
 unsigned calls=raw_calls;assert(usb_storage_io(1,0,257,large,1)<0&&raw_calls==calls);
 assert(!usb_storage_io(1,0,256,large,1)&&raw_calls==calls+1);
 memset(large,0x77,sizeof large);assert(!usb_storage_io(1,0,256,large,0));for(unsigned j=0;j<sizeof large;j++)assert(large[j]==0x32);
 leave();
 enter(3);task[3].state=3;mode=2;caller_address=small;memset(small,0x77,sizeof small);unsigned oldgen=usb_storage_generation();
 assert(usb_storage_io(0,0,1,small,0)<0&&slow_polls==2000);for(unsigned j=0;j<sizeof small;j++)assert(small[j]==0x77);
 assert(task[3].state==3&&task[3].fs_refs==1);task[3].state=1;
 assert(!usb_storage_size(0)&&usb_storage_generation()>oldgen&&!usb_storage_ejectable(0));assert(!strcmp(usb_storage_model(0),"Immutable USB model A"));
 mode=1;assert(usb_storage_eject(1)<0&&usb_storage_size(1));mode=0;assert(!usb_storage_eject(1)&&!usb_storage_size(1));leave();
 __atomic_store_n(&stop,1,__ATOMIC_RELEASE);pthread_join(w,0);
 assert(usb_executor_submitted==usb_executor_completed&&!usb_executor_active&&request.state==EMPTY&&!usb_executor_irqoff_rejected);
 printf("PASS actual USB executor: 6 concurrent FS clients/720 transfers + flush, metadata observer 10000 cycles, sole raw owner and IRQ-on execution, CR3-independent bounce, partial-error read isolation, 128KiB bounce/bounds, dying FS continuation drain, delayed disconnect lifetime/generation, failed/successful eject, boot handoff, unauthorized runtime refusal; submitted=%llu errors=%llu\n",(unsigned long long)usb_executor_submitted,(unsigned long long)usb_executor_errors);
}
