/* SPDX-License-Identifier: MIT */
#pragma once
#include "base.h"
/* Runtime USB stack is single-executor, including BOT, hub work and HCD
 * completions. Filesystem callers own fs_gate and wait with their refs pinned.
 * The raw canonical class ABI remains private to the executor after handoff. */
void usb_executor_prepare(int worker_slot);
void usb_executor_step(void);
void usb_executor_check_owner(void);
int usb_storage_io(int,u64,unsigned,void*,int);
int usb_storage_flush(int);
int usb_storage_eject(int);
int usb_storage_count(void);
u64 usb_storage_size(int);
unsigned usb_storage_bytes(int),usb_storage_generation(void);
const char*usb_storage_model(int);
int usb_storage_ejectable(int);
/* Only observed hook-delimited IRQ-off spans, not every instruction/IRQ source. */
void usb_executor_irq_enter(unsigned,u32);
void usb_executor_irq_leave(unsigned,u32);
