/* SPDX-License-Identifier: MIT
 * Task-owned recursive filesystem gate. IRQ-off spinlocks remain IRQ-off.
 * Ticket ownership and per-task unwind references survive CPU migration,
 * timer preemption and source-owned stack switches. No input/HID changes.
 */
#include "k.h"
static u32 next_ticket,serving_ticket;
volatile u64 fs_gate_grants,fs_gate_waits,fs_gate_switches,fs_gate_kill_deferrals;
static void gate_wait(int async){
#ifdef FS_GATE_HOST
 extern void fs_gate_host_wait(int);fs_gate_host_wait(async);
#else
 if(async){
  /* Kernel-only wait gate; dispatch keeps the outgoing stack's CPU claim.
   * Restored task resumes here, possibly on a different CPU, IRQs off. */
  asm volatile("sti; int $129; cli"::"D"(1ull):"memory","cc");
 }else{tlb_shoot_poll();asm volatile("pause");}
#endif
}
void fs_gate_lock(u32*flags){
 *flags=irq_save();Task*t=task+cur;int token=cur+1;
 if(t->fs_allowed)__atomic_store_n(&t->fs_continuation,1,__ATOMIC_RELEASE);
 __atomic_add_fetch(&t->fs_refs,1,__ATOMIC_ACQ_REL);
 if(__atomic_load_n(&fs_gate.owner,__ATOMIC_ACQUIRE)==token){
  fs_gate.depth++;irq_restore(*flags);return;
 }
 /* Call graph order: FS -> cfg/registry/disk/controller/heap. Inverting it
  * would strand a preempted owner on UP; do not silently enable IRQs beneath
  * a CPU-owned lock to hide that programming error. */
 if(pc()->spin_depth)panic("filesystem lock order",0,0);
 int async=t->fs_allowed;u32 ticket=__atomic_fetch_add(&next_ticket,1,__ATOMIC_RELAXED);
 while(__atomic_load_n(&serving_ticket,__ATOMIC_ACQUIRE)!=ticket){
  __atomic_add_fetch(&fs_gate_waits,1,__ATOMIC_RELAXED);gate_wait(async);
 }
 fs_gate.depth=1;fs_gate.v=1;__atomic_store_n(&fs_gate.owner,token,__ATOMIC_RELEASE);
 __atomic_add_fetch(&fs_gate_grants,1,__ATOMIC_RELAXED);
 /* Syscall context alone authorizes IRQ-on execution. Boot/legacy callers
  * keep their original IRQ state. Tiny nested Spin locks still mask IRQs. */
 irq_restore(async?0x200:*flags);
}
void fs_gate_unlock(u32 flags){
 (void)irq_save();Task*t=task+cur;
 if(__atomic_load_n(&fs_gate.owner,__ATOMIC_ACQUIRE)!=cur+1||fs_gate.depth<=0||!t->fs_refs)panic("filesystem ownership",0,0);
 if(!--fs_gate.depth){
  fs_gate.v=0;__atomic_store_n(&fs_gate.owner,0,__ATOMIC_RELEASE);
  __atomic_add_fetch(&serving_ticket,1,__ATOMIC_RELEASE);
 }
 __atomic_sub_fetch(&t->fs_refs,1,__ATOMIC_ACQ_REL);irq_restore(flags);
}

/* Native physical-I/O waits: caller owns fs_gate and hence the DMA queue and
 * buffers, but may sleep without releasing them. Tiny IRQ-off locks/boot never
 * yield. Bounded 2ms busy-poll period avoids a sleep for an immediate CQ entry. */
volatile u64 fs_storage_yields;
void fs_storage_poll(void){
 extern u64 tmc_lx_os_clock_ms(void);static u64 last[NTASK];
 tlb_shoot_poll();u32 flags=irq_save();Task*t=task+cur;
 if((flags&0x200)&&t->fs_allowed&&t->fs_refs&&!pc()->spin_depth&&fs_gate.owner==cur+1){
  u64 now=tmc_lx_os_clock_ms();if(now-last[cur]>=2){last[cur]=now;__atomic_add_fetch(&fs_storage_yields,1,__ATOMIC_RELAXED);gate_wait(1);}
 }
 irq_restore(flags);asm volatile("pause");
}
