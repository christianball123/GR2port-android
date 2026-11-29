// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

.text
.p2align 2
.global Gr2SwitchFiberStack
.hidden Gr2SwitchFiberStack
.type Gr2SwitchFiberStack, %function
Gr2SwitchFiberStack:
    stp x19, x20, [sp, #-176]!
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]
    stp d8, d9, [sp, #96]
    stp d10, d11, [sp, #112]
    stp d12, d13, [sp, #128]
    stp d14, d15, [sp, #144]
    mrs x2, fpcr
    mrs x3, fpsr
    stp x2, x3, [sp, #160]
    mov x2, sp
    str x2, [x0]
    mov sp, x1
    ldp x2, x3, [sp, #160]
    msr fpcr, x2
    msr fpsr, x3
    ldp d14, d15, [sp, #144]
    ldp d12, d13, [sp, #128]
    ldp d10, d11, [sp, #112]
    ldp d8, d9, [sp, #96]
    ldp x29, x30, [sp, #80]
    ldp x27, x28, [sp, #64]
    ldp x25, x26, [sp, #48]
    ldp x23, x24, [sp, #32]
    ldp x21, x22, [sp, #16]
    ldp x19, x20, [sp], #176
    ret
.size Gr2SwitchFiberStack, .-Gr2SwitchFiberStack

.p2align 2
.global Gr2StartFiberStack
.hidden Gr2StartFiberStack
.type Gr2StartFiberStack, %function
Gr2StartFiberStack:
    mov x0, x20
    blr x19
    brk #0
.size Gr2StartFiberStack, .-Gr2StartFiberStack

.section .note.GNU-stack,"",%progbits
