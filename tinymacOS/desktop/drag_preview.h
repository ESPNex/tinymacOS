/* SPDX-License-Identifier: MIT */
#pragma once
#include "gfx.h"
typedef struct {int mode;u32 pixels[48*48];char rows[3][64];} DragPreview;
/* Read once on drag readiness. draw() performs NO file I/O. Unsupported or
 * unavailable content has mode 0 and retains the original type icon. */
void drag_preview_read(DragPreview*,const char*);
void drag_preview_draw(const DragPreview*,int,int,int);
