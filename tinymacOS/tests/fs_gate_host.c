/* Actual gate implementation with thread-local IRQ/CPU and sleep doubles. */
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include "../kernel/k.h"
static _Thread_local PerCpu local;
static _Thread_local u32 irq;
static PerCpu*hostpc(void){return &local;}
static u32 host_save(void){u32 f=irq;irq=0;return f;}
static void host_restore(u32 f){if(f&0x200)irq=0x200;}
#undef pc
#define pc() hostpc()
#define irq_save host_save
#define irq_restore host_restore
#define FS_GATE_HOST
#include "../kernel/fs_gate.c"
Task task[NTASK];RecSpin fs_gate;
static long total;static _Thread_local u64 model_ms;
u64 tmc_lx_os_clock_ms(void){model_ms+=2;return model_ms;}
void tlb_shoot_poll(void){}
void retail_stop(void){abort();}
void fs_gate_host_wait(int async){assert(task[cur].fs_refs);if(async){irq=0x200;sched_yield();irq=0;}else sched_yield();}
static void*worker(void*x){
 int slot=(int)(u64)x;local.cur_slot=slot;local.cpu=slot%2;task[slot].fs_allowed=1;
 for(int i=0;i<3000;i++){
  u32 outer,inner;irq=0;fs_gate_lock(&outer);assert(!outer&&irq==0x200&&fs_gate.owner==slot+1&&task[slot].fs_refs==1);
  long before=total;local.cpu=(local.cpu+1)%8; /* owner must not depend on CPU */
  fs_gate_lock(&inner);assert(inner==0x200&&fs_gate.depth==2&&task[slot].fs_refs==2);total=before+1;
  if(!(i%17))sched_yield();fs_gate_unlock(inner);assert(irq==0x200&&fs_gate.depth==1&&task[slot].fs_refs==1);
  fs_gate_unlock(outer);assert(!irq&&!task[slot].fs_refs&&task[slot].fs_continuation);
  task[slot].fs_continuation=0; /* emulates final IRQ-off syscall boundary */
 }return NULL;
}
int main(void){
 local.cur_slot=0;u32 f;irq=0;fs_gate_lock(&f);assert(!irq&&!f);fs_gate_unlock(f);assert(!irq&&!task[0].fs_refs);
 irq=0x200;fs_gate_lock(&f);assert(f==0x200&&irq==0x200);fs_gate_unlock(f);assert(irq==0x200);
 task[0].fs_allowed=1;irq=0;fs_gate_lock(&f);u64 yields=fs_storage_yields;
 fs_storage_poll();assert(fs_storage_yields==yields+1&&fs_gate.owner==1&&task[0].fs_refs==1&&irq==0x200);
 local.spin_depth=1;fs_storage_poll();assert(fs_storage_yields==yields+1);local.spin_depth=0;
 irq=0;fs_storage_poll();assert(!irq&&fs_storage_yields==yields+1);irq=0x200;
 task[0].fs_allowed=0;fs_storage_poll();assert(fs_storage_yields==yields+1);task[0].fs_allowed=1;
 fs_gate_unlock(f);task[0].fs_allowed=0;task[0].fs_continuation=0;
 puts("PASS actual native wait-yield policy retains gate/ref/IRQ state; no yielding beneath Spin, IF-clear or non-authorized boot context");
 next_ticket=serving_ticket=0xfffffffcu;
 pthread_t threads[8];for(int j=0;j<8;j++)assert(!pthread_create(threads+j,NULL,worker,(void*)(u64)(j+1)));
 for(int j=0;j<8;j++)assert(!pthread_join(threads[j],NULL));assert(total==24000&&!fs_gate.owner&&!fs_gate.depth&&!fs_gate.v&&next_ticket==serving_ticket&&next_ticket<0xfffffffcu&&fs_gate_waits);
 for(int j=0;j<NTASK;j++)assert(!task[j].fs_refs);
 printf("PASS actual task-owned FS gate: 8 threads/24000 grants, 48000 acquisitions including recursion, CPU migration, exclusion, IRQ restore, boot state, ticket wrap, waiter refs and cleanup; host waits=%llu, platform IRQ/sleep doubles\n",(unsigned long long)fs_gate_waits);
}
