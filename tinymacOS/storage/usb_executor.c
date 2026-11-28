/* SPDX-License-Identifier: MIT
 * Single-owner canonical USB executor. Never hold an IRQ-off Spin over BOT,
 * core dispatch or a physical HCD wait. Boot is single-threaded; prepare()
 * publishes the ownership handoff before APs/user tasks may run.
 */
#include "../kernel/k.h"
#include "usb_executor.h"
#define USB_SLOTS 64 /* adapter capacity; canonical slots are monotonic tombstones */
#define USB_REQUEST_BYTES (256u*512u)
extern int tmc_usb_stack_storage_count(void),tmc_usb_stack_storage_io(int,u64,unsigned,void*,int);
extern int tmc_usb_stack_storage_flush(int),tmc_usb_stack_storage_eject(int),tmc_usb_stack_storage_ejectable(int);
extern u64 tmc_usb_stack_storage_size(int);
extern unsigned tmc_usb_stack_storage_bytes(int),tmc_usb_stack_storage_generation(void);
extern const char*tmc_usb_stack_storage_model(int);
extern u64 tmc_lx_os_clock_ns(void);
extern void fs_storage_poll(void);
static unsigned worker_token;
static Spin snapshot_lock;
typedef struct {u64 sectors;unsigned bytes;int ejectable,model_ready;char model[41];} UsbSnapshot;
static UsbSnapshot snapshot[USB_SLOTS];
static unsigned snapshot_count,snapshot_generation=1;
enum {EMPTY,QUEUED,RUNNING,DONE};
enum {IO,FLUSH,EJECT};
/* fs_gate admits one submitter. No user VA crosses into proc[0]'s CR3.
 * Static kernel bounce remains owned until the caller observes DONE and copies
 * successful reads back; kill/session close cannot reap its FS continuation. */
static struct {unsigned state;int operation,disk,write,result;u64 lba;unsigned count;u8 data[USB_REQUEST_BYTES];} request;
volatile u64 usb_executor_submitted,usb_executor_completed,usb_executor_waits,usb_executor_errors,usb_executor_irqoff_rejected;
volatile u64 usb_executor_active,usb_executor_last_ns,usb_executor_max_ns;
volatile u64 usb_executor_irq_spans[2],usb_executor_irq_max_ns[2];
static u64 irq_started[2][8];
static void maximum(volatile u64*p,u64 n){u64 old=__atomic_load_n(p,__ATOMIC_RELAXED);while(old<n&&!__atomic_compare_exchange_n(p,&old,n,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED));}
void usb_executor_irq_enter(unsigned domain,u32 flags){
 if(domain<2&&(flags&0x200))irq_started[domain][cpu_id_now()]=tmc_lx_os_clock_ns();
}
void usb_executor_irq_leave(unsigned domain,u32 flags){
 if(domain<2&&(flags&0x200)){u64 elapsed=tmc_lx_os_clock_ns()-irq_started[domain][cpu_id_now()];__atomic_add_fetch(&usb_executor_irq_spans[domain],1,__ATOMIC_RELAXED);maximum(&usb_executor_irq_max_ns[domain],elapsed);}
}
static void publish_snapshot(void){
 unsigned n=tmc_usb_stack_storage_count();if(n>USB_SLOTS)panic("USB slot bound",n,0);
 for(unsigned i=0;i<n;i++){
  /* All raw class state is read by the sole executor, never under Spin. */
  u64 size=tmc_usb_stack_storage_size(i);unsigned bytes=tmc_usb_stack_storage_bytes(i);int ejectable=tmc_usb_stack_storage_ejectable(i);
  char model[41]={0};strset(model,tmc_usb_stack_storage_model(i),sizeof model);
  u32 f;spin_lock(&snapshot_lock,&f);snapshot[i].sectors=size;snapshot[i].bytes=bytes;snapshot[i].ejectable=ejectable;
  /* Physical slots are tombstones, never reused. Publish model once, then
   * return a stable immutable string even after disconnect. */
  if(size&&!snapshot[i].model_ready){memcpy(snapshot[i].model,model,sizeof model);__atomic_store_n(&snapshot[i].model_ready,1,__ATOMIC_RELEASE);}
  spin_unlock(&snapshot_lock,f);
 }
 unsigned generation=tmc_usb_stack_storage_generation();u32 f;spin_lock(&snapshot_lock,&f);snapshot_count=n;snapshot_generation=generation;spin_unlock(&snapshot_lock,f);
}
void usb_executor_check_owner(void){
 unsigned owner=__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE);
 if(owner&&owner!=(unsigned)cur+1)panic("USB runtime owner",cur,owner-1);
}
void usb_executor_prepare(int slot){
 if(slot<=0||slot>=NTASK||worker_token||request.state!=EMPTY)panic("USB handoff",slot,0);
 publish_snapshot();__atomic_store_n(&worker_token,slot+1,__ATOMIC_RELEASE);
}
static int raw_operation(int op,int disk,u64 lba,unsigned count,void*data,int write){
 return op==IO?tmc_usb_stack_storage_io(disk,lba,count,data,write):op==FLUSH?tmc_usb_stack_storage_flush(disk):tmc_usb_stack_storage_eject(disk);
}
void usb_executor_step(void){
 if(__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE)!=(unsigned)cur+1)panic("USB executor owner",cur,0);
 publish_snapshot();
 if(__atomic_load_n(&request.state,__ATOMIC_ACQUIRE)!=QUEUED)return;
 u32 flags=irq_save();irq_restore(flags);
 if(!(flags&0x200)||pc()->spin_depth){
  __atomic_add_fetch(&usb_executor_irqoff_rejected,1,__ATOMIC_RELAXED);request.result=-1;
 }else{
  __atomic_store_n(&request.state,RUNNING,__ATOMIC_RELEASE);__atomic_store_n(&usb_executor_active,1,__ATOMIC_RELEASE);
  u64 start=tmc_lx_os_clock_ns();
  request.result=raw_operation(request.operation,request.disk,request.lba,request.count,request.data,request.write);
  u64 elapsed=tmc_lx_os_clock_ns()-start;usb_executor_last_ns=elapsed;maximum(&usb_executor_max_ns,elapsed);
  __atomic_store_n(&usb_executor_active,0,__ATOMIC_RELEASE);
 }
 /* Publish offline/generation/eject state before acknowledging completion. */
 publish_snapshot();if(request.result)__atomic_add_fetch(&usb_executor_errors,1,__ATOMIC_RELAXED);
 __atomic_add_fetch(&usb_executor_completed,1,__ATOMIC_RELAXED);__atomic_store_n(&request.state,DONE,__ATOMIC_RELEASE);
}
static int submit(int op,int disk,u64 lba,unsigned count,void*data,int write){
 if(disk<0||disk>=USB_SLOTS||(op==IO&&(!data||!count||count>256||(write!=0&&write!=1))))return -1;
 unsigned owner=__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE);
 if(!owner)return raw_operation(op,disk,lba,count,data,write); /* pre-scheduler boot only */
 u32 flags=irq_save();Task*t=task+cur;
 int allowed=(flags&0x200)&&t->fs_allowed&&t->fs_refs&&fs_gate.owner==cur+1&&!pc()->spin_depth&&owner!=(unsigned)cur+1;
 irq_restore(flags);if(!allowed||__atomic_load_n(&request.state,__ATOMIC_ACQUIRE)!=EMPTY)return -1;
 request.operation=op;request.disk=disk;request.lba=lba;request.count=count;request.write=write;request.result=-1;
 if(op==IO&&write)memcpy(request.data,data,count*512u);
 __atomic_add_fetch(&usb_executor_submitted,1,__ATOMIC_RELAXED);__atomic_store_n(&request.state,QUEUED,__ATOMIC_RELEASE);
 while(__atomic_load_n(&request.state,__ATOMIC_ACQUIRE)!=DONE){__atomic_add_fetch(&usb_executor_waits,1,__ATOMIC_RELAXED);fs_storage_poll();}
 int result=request.result;
 /* A failed read never publishes partial data from a failed transport. */
 if(!result&&op==IO&&!write)memcpy(data,request.data,count*512u);
 __atomic_store_n(&request.state,EMPTY,__ATOMIC_RELEASE);return result;
}
int usb_storage_io(int d,u64 l,unsigned n,void*p,int w){return submit(IO,d,l,n,p,w);}
int usb_storage_flush(int d){return submit(FLUSH,d,0,0,NULL,0);}
int usb_storage_eject(int d){return submit(EJECT,d,0,0,NULL,0);}
int usb_storage_count(void){if(!__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE))return tmc_usb_stack_storage_count();u32 f;spin_lock(&snapshot_lock,&f);int n=snapshot_count;spin_unlock(&snapshot_lock,f);return n;}
u64 usb_storage_size(int d){if(d<0||d>=USB_SLOTS)return 0;if(!__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE))return tmc_usb_stack_storage_size(d);u32 f;spin_lock(&snapshot_lock,&f);u64 n=snapshot[d].sectors;spin_unlock(&snapshot_lock,f);return n;}
unsigned usb_storage_bytes(int d){if(d<0||d>=USB_SLOTS)return 0;if(!__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE))return tmc_usb_stack_storage_bytes(d);u32 f;spin_lock(&snapshot_lock,&f);unsigned n=snapshot[d].bytes;spin_unlock(&snapshot_lock,f);return n;}
unsigned usb_storage_generation(void){if(!__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE))return tmc_usb_stack_storage_generation();u32 f;spin_lock(&snapshot_lock,&f);unsigned n=snapshot_generation;spin_unlock(&snapshot_lock,f);return n;}
int usb_storage_ejectable(int d){if(d<0||d>=USB_SLOTS)return 0;if(!__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE))return tmc_usb_stack_storage_ejectable(d);u32 f;spin_lock(&snapshot_lock,&f);int n=snapshot[d].ejectable;spin_unlock(&snapshot_lock,f);return n;}
const char*usb_storage_model(int d){if(d<0||d>=USB_SLOTS)return "";if(!__atomic_load_n(&worker_token,__ATOMIC_ACQUIRE))return tmc_usb_stack_storage_model(d);return __atomic_load_n(&snapshot[d].model_ready,__ATOMIC_ACQUIRE)?snapshot[d].model:"";}
