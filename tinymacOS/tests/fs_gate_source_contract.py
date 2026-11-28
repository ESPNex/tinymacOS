#!/usr/bin/env python3
"""Integration guardrails, not runtime/preemption acceptance by themselves."""
from pathlib import Path
import hashlib
root=Path(__file__).resolve().parents[1]
read=lambda p:(root/p).read_text()
cpu=read('arch/cpu.c');pit=cpu[cpu.index('    if (f->vec == 32) {'):cpu.index('    if (f->vec == 255)')]
# Captured before this extension, never refreshed from the changed source.
assert hashlib.sha256(pit.encode()).hexdigest()=='f8d2b8f9c863ea86d62749bd83951d5a2891e32ff79ddd932a6ec7a6e0dcde8d'
wait=cpu[cpu.index('    if (f->vec == 129'):cpu.index('    if (f->vec == 64)')]
assert 'task[cur].at = -1' not in wait and 'schedule(f)' in wait
install=read('fs/install.c');cfg=install[install.index('int bootconfig_disk('):install.index('/* Offline edits share')]
assert cfg.index('rec_lock(&fs_gate')<cfg.index('sata_io(d,at,1,&want,1)')<cfg.index('rec_unlock(&fs_gate')
assert 'cfg_lock' not in cfg and 'spin_lock(' not in cfg
syscall=read('kernel/syscall.c');wrap=syscall[syscall.index('Frame *syscall_do(Frame *f)'):]
assert wrap.index('uaccess_enter')<wrap.index('origin->fs_allowed=1')<wrap.index('syscall_inner(f)')
assert wrap.index('(void)irq_save()')<wrap.index('uaccess_leave')<wrap.index('origin->fs_continuation,0')<wrap.index('p->dying||origin->state==3')
gate=read('kernel/fs_gate.c');assert 'if(pc()->spin_depth)panic' in gate
assert '__ATOMIC_ACQUIRE' in gate and '__ATOMIC_RELEASE' in gate and 'sti; int $129; cli' in gate
assert gate.index('fs_continuation,1')<gate.index('fs_refs,1')<gate.index('irq_restore(async?')
print('PASS FS integration contract: original PIT/input block unchanged, kernel wait stack claim preserved, FS-only config serialization without IRQ-off lock, uaccess/unwind pin ordering and guarded IRQ enable; not a runtime/input latency claim')
