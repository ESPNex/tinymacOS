/* Actual terminate/reap paths plus shared runnable/session policy. */
#include <assert.h>
#include <stdio.h>
#include "../kernel/k.h"
static PerCpu local;
static PerCpu*hostpc(void){return &local;}
#undef pc
#define pc() hostpc()
#include "../kernel/sched.c"
volatile u64 fs_gate_kill_deferrals;
static int drops;
void vm_drop(u64*p){assert(p==(u64*)0x1000);drops++;}
void kfree(void*p){assert(!p);}
int main(void){
 local.cur_slot=1;task[1].pi=0;task[1].at=0;
 proc[2].pid=42;proc[2].app=FINDER;proc[2].root=(u64*)0x1000;
 task[2].state=1;task[2].pi=2;task[2].at=-1;task[2].fs_refs=1;
 terminate(2);assert(fs_gate_kill_deferrals==1);assert(proc[2].dying&&task[2].state==3&&task_live(2));
 assert(fs_unwind_runnable(3,1)&&fs_unwind_session(2,0,0,1));reap();assert(!drops&&proc[2].pid==42&&task[2].state==3);
 task[2].fs_refs=0;task[2].fs_continuation=1;reap();assert(!drops);task[2].fs_continuation=0;task[2].at=1;reap();assert(!drops);task[2].at=-1;reap();assert(drops==1&&!proc[2].pid&&!task[2].state);
 /* Dead sibling thread without whole-process termination is also retained. */
 proc[3].pid=43;task[3].pi=3;task[3].at=-1;task[3].state=3;task[3].fs_refs=2;reap();assert(task[3].state==3&&proc[3].pid==43);
 task[3].fs_refs=0;reap();assert(!task[3].state&&proc[3].pid==43&&drops==1);
 assert(!fs_unwind_runnable(3,0)&&!fs_unwind_runnable(2,1)&&!fs_unwind_runnable(0,1));
 assert(!fs_unwind_session(2,0,0,0)&&fs_unwind_session(2,1,0,0)&&fs_unwind_session(0,0,0,0));
 puts("PASS actual terminate/reap: killed holder/waiter references retain process VM and sibling stacks; CPU claims retained; cleanup after final reference; dying kernel continuation runnable during session lock, never sleeping/dead task or user return");
}
