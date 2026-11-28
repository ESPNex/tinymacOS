/* SPDX-License-Identifier: MIT */
#pragma once
/* Shared scheduler decisions for filesystem continuations; not a user ABI.
 * References include both gate holders and ticket waiters. */
static inline unsigned fs_unwind_refs(unsigned refs,unsigned continuation){return refs||continuation;}
static inline int fs_unwind_retained(int cpu_claim,unsigned refs){return cpu_claim>=0||refs!=0;}
static inline int fs_unwind_runnable(int state,unsigned refs){return state==1||(state==3&&refs!=0);}
static inline int fs_unwind_session(int pi,int desktop,int session,unsigned refs){return !pi||desktop||session||refs!=0;}
