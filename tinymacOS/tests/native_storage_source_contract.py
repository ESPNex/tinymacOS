#!/usr/bin/env python3
"""Static wiring checks only. Runtime latency/driver faults need separate gates."""
from pathlib import Path
import hashlib,subprocess,sys,runpy
root=Path(__file__).resolve().parents[1]
r=lambda name:(root/name).read_text()
subprocess.run([sys.executable,str(root/'tests/fs_gate_source_contract.py')],check=True)
nvme=r('drivers/nvme.c');ahci=r('drivers/ahci.c');block=r('storage/blockdev.c')
assert 'spin_lock(' not in nvme and 'spin_lock(' not in ahci
assert 'fs_storage_poll()' in nvme and 'fs_storage_poll()' in ahci
assert 'tmc_lx_os_clock_ms()-start>=timeout' in ahci
assert 'waitclr(p + 14, 1,30000)' in ahci and 'waitclr(p+8,0x88,1000)' in ahci
assert 'dma_buffer[ND][MAXS * 512]' in ahci and 'unsigned d=ports_used++' in ahci
assert 'disk_port[nd++]=d' in ahci
for body in (block[block.index('int sata_io('):block.index('int sata_flush(')],block[block.index('int sata_flush('):block.index('u32 sata_logical_bytes(')]):
    assert 'rec_lock(&fs_gate' in body and 'rec_unlock(&fs_gate' in body and 'spin_lock(' not in body
usb=root/'compat/linux/usbcore_storage.c'
assert hashlib.sha256(usb.read_bytes()).hexdigest()=='14253d6e845f53d9794a07dc82e982fa318252ea5fd6d80ba703da83fc62cb71'
assert 'spin_lock(&disk_lock' not in block and 'tmc_usb_stack_storage_' not in block
assert all(name in block for name in ('usb_storage_io','usb_storage_flush','usb_storage_eject'))
executor=r('storage/usb_executor.c');worker=r('drivers/linux_usbcore.c');sched=r('kernel/sched.c')
assert 'fs_storage_poll();' in executor and 'request.data' in executor and 'count>256' in executor
assert 't->fs_allowed&&t->fs_refs&&fs_gate.owner==cur+1&&!pc()->spin_depth' in executor
assert executor.index('publish_snapshot();if(request.result)')<executor.index('__atomic_store_n(&request.state,DONE')
assert 'usb_executor_step();' in worker and 'usb_executor_check_owner();tmc_usb_physical_poll();' in worker
assert sched.index('usb_executor_prepare(usb_thread)')<sched.index('smp_start();')
# Immutable original input/PIT block is checked by fs_gate_source_contract above.
assert '#define USB_SLOTS 64' in executor
print('PASS native/USB storage static contract: task-gated AHCI/NVMe/USB, no external disk Spin, sole worker handoff before SMP, bounce and lifetime guard, DONE after metadata, unchanged canonical BOT and PIT/input; not runtime proof')
# Captured from the pre-executor parent, never refreshed from edited handlers.
extract=runpy.run_path(str(root/'tools/usb8-extension-contract.py'))['function']
for symbol,digest in {
 'tmc_usbcore_os_keys':'f430b78503277ce74a1b6ce5929c6a8267ea05036bc8e90932aa2a5ae193693a',
 'tmc_usbcore_os_absolute':'1e59cc3482821eafad0ae7117cec4b597b26aa972dbad5751be68dd3842f6492',
 'tmc_usbcore_os_pointer':'8747a01e718ad9028a600a70ceb42700288fd572f29fc37bc221a3f12a778d10',
 'tmc_usbcore_os_input_registered':'2c58941d03bd20e6012b4052c95faf66c945b3ab1bb5944b0e4aef8dc8eac0fb',
 'tmc_usb_canonical_start':'8f74b50e3f4b71457ff2c73bcfa2ad933e565d6b59ec4906a2b2f5659a68df9e',
}.items():assert hashlib.sha256(extract(worker,symbol).encode()).hexdigest()==digest,symbol
print('PASS USB executor input preservation: pre-edit input callbacks/registration and canonical bootstrap function hashes unchanged, in addition to immutable M0/vendor/PIT pins')
# No new raw runtime side door; init pollers and the unchanged unused LED
# shim are enumerated, rather than hiding them behind a blanket exemption.
for directory in ('drivers','kernel','storage'):
 for path in (root/directory).glob('*.c'):
  text=path.read_text();name=path.relative_to(root).as_posix()
  if 'tmc_usb_stack_storage_' in text:assert name=='storage/usb_executor.c',name
  if 'tmc_usb_stack_poll' in text:assert name in ('drivers/linux_usbcore.c','storage/blockdev.c'),name
  if 'tmc_usb_stack_leds' in text:assert name in ('drivers/linux_usbcore.c','drivers/xhci.c'),name
  if 'kbd_setleds(' in text:assert name=='drivers/xhci.c' and text.count('kbd_setleds(')==1,name
print('PASS USB raw entrypoint inventory: no new block/core/LED side door; boot pollers and unchanged unused LED shim explicitly enumerated')
