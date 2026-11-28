# Native USB execution boundary

The common block ABI no longer holds an IRQ-off `disk_lock` across synchronous USB BOT commands. `storage/usb_executor.c` owns the native side of the canonical class ABI.

## Ownership

- Before scheduler handoff, boot is single-threaded and may call the raw stack directly. `storage_init` finishes its discovery polling here.
- `usb_executor_prepare(usb_thread)` publishes metadata, then an immutable worker token, before `smp_start` and the first user frame.
- Thereafter the CPU0 USB worker performs stack polling, class I/O/flush/eject and LEDs. The core OS poll hook checks the worker identity. Existing recursive physical/core progress, BH/work dispatch, endpoint cancellation and deferred disconnect references are unchanged.
- Runtime block callers own the task-recursive `fs_gate`, with `fs_allowed`, `fs_refs` and no Spin held. They enqueue and wait through `fs_storage_poll`, retaining their continuation/VM until completion. Unauthorized kernel callers fail rather than silently running the raw class concurrently. New kernel filesystem clients must explicitly establish a sleep-capable, lifetime-pinned context; boot fallback is not available after handoff.
- The historical `kbd_setleds` raw shim has no production caller; it is not an alternative runtime entry point. It and HID/input handlers are unchanged. New clients must use the existing queued input LED policy, not call this shim.

## Mailbox and memory ordering

`fs_gate` admits exactly one submitter. The mailbox follows `EMPTY -> QUEUED -> RUNNING -> DONE -> EMPTY`, with acquire/release publication. The sole worker performs the raw operation only with IF set and native Spin depth zero. Result and updated metadata are published before DONE. The caller acknowledges DONE only after copying a successful read. A dying filesystem continuation must drain the operation; abandoning the mailbox on cancellation would permit use-after-free/reuse.

No caller/user virtual address is passed to the worker in proc[0]'s CR3. The static kernel bounce is 128 KiB, exactly the common ABI maximum of 256 x 512-byte sectors. Writes copy before queue publication; failed reads never copy partially transferred data back. There is no automatic write replay. A caller timeout is intentionally not layered over the worker: it would not prove that DMA, URBs or callbacks had stopped. Transport completion/cancellation is the class/HCD responsibility.

Metadata is copied only by the worker after handoff. Readers hold a small snapshot Spin, never a transfer lock. Model strings are published once and remain immutable for each tombstone slot. The adapter has capacity for 64 slots; the current unchanged canonical class reserves only 8 monotonic slots. This does not expand class capacity or promise unlimited hotplug cycles.

## Locks and progress

Common block I/O, flush and eject all use `fs_gate`, including source-pin checks. Registry and metadata Spins cover short bookkeeping copies only. The worker does not acquire `fs_gate`; otherwise its client would deadlock while waiting for it. Core and HCD locks still protect their local critical sections. Their existing IRQ/BH separation and recursive progress must not be removed to make a test pass.

`usb_executor_irq_*` diagnostics cover hook-delimited outer IRQ-off intervals in two domains (core and physical compatibility hooks). Nested IF-clear hooks do not restart an outer interval. These counters are observations, not a global IRQ watermark or a hardware latency guarantee; native Spin sections, other interrupt sources, host scheduling and QEMU's own lock/drain stalls are not separately attributed.

## Verification

- `bash tests/test-usb-executor.sh`: actual adapter with explicit CPU/IRQ/raw-class/FS doubles; concurrent clients and metadata readers, bounce, error isolation, boundary refusal, disconnect snapshots and dying continuation drain.
- `bash tests/test-usb8-storage.sh`: unchanged production BOT/SCSI class with wire model, including reset ordering, sense, 4Kn RMW, short/STALL/timeout and no write replay.
- `bash tests/test-usb8-bulk.sh`: original HCD bulk implementations with nonidentity-DMA models, callbacks/cancellation/teardown and unchanged interrupt state.
- `bash tests/test-fs-gate.sh`: actual gate plus terminate/reap unwind with platform doubles.
- `python3 tests/usb8_storage_guest.py ISO xhci|ehci`: real virtual USB storage, FAT write/flush/remount, unplug/reattach, rendered input and independent host readback; diagnostic submitted/completed counts.
- `python3 tests/usb_executor_fault_guest.py ISO KERNEL_DEBUG FIXTURE_DIR xhci|ehci`: one six-second read delay in an external loopback NBD server behind QEMU usb-storage. Exercises actual BOT deadline/reset/cancellation, input during the initial wait, failure publication, zero backend writes and drained continuation. QEMU can hold its big lock while draining cancellation, so this is not a continuous physical input-latency bound.
- Add `--cancel-unplug` to the fault guest command to send real Ctrl-C while the mailbox is active, remove the actual virtual USB storage device, and require deferred-kill cleanup, matched completion counters and a newer offline generation.
- `python3 tests/fs_gate_guest.py ISO KERNEL_DEBUG LONG_FIXTURE_DIR xhci|ehci`: UP deferred Ctrl-C, second-terminal contention, >128 MiB decoded attach/hash/detach through a USB source.
- `python3 tests/native_storage_source_contract.py` and `python3 tests/test-m0.py`: wiring, baseline BOT hash and independently pinned input callbacks/PIT/vendor protections.

Do not use a QEMU block throttle of one byte/second as a supposedly bounded USB timeout gate: SCSI reset can enter synchronous `bdrv_aio_cancel` while holding the QEMU big lock, with the throttling timer unable to progress. A stuck QMP is not a guest PASS. The external NBD test uses an independent host timer so cancellation can actually drain. Run guest cases sequentially on memory-constrained test hosts.

QEMU and explicit host models do not replace physical xHCI/EHCI controller/media tests, cable-loss/late-DMA electrical faults, Recovery/installed/4Kn boot or hardware IRQ-off stress.
