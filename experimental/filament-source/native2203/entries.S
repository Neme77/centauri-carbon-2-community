/* Only for the 2109aa39 Community executable. Preserve the vendor ABI,
 * including the ARM hard-float argument registers at method boundaries. */
.syntax unified
.arm
.fpu vfpv3-d16
.text
.macro begin name
    .balign 4
    .global feed_entry_\name
    .hidden feed_entry_\name
    .type feed_entry_\name, %function
feed_entry_\name:
    push {r0-r3,r12,lr}
    vpush {d0-d7}
.endm
.macro restore
    vpop {d0-d7}
    pop {r0-r3,r12,lr}
.endm
.macro resume name, target
    ldr pc, 1f
1:  .word \target
    .size feed_entry_\name, .-feed_entry_\name
.endm
.macro observe3 name, action, target
    begin \name
    bl \action
    restore
    push {r4,fp,lr}
    add fp,sp,#8
    resume \name,\target
.endm
.macro change4 name, target
    begin \name
    bl feed_change
    restore
    push {r4,r5,fp,lr}
    add fp,sp,#12
    resume \name,\target
.endm

observe3 canvas,feed_canvas,0x5e8d28
observe3 reset,feed_end,0x4be11c
observe3 finish,feed_end,0x4a8f88
observe3 pause,feed_pause,0x4a7350
change4 used,0x605290
change4 switch,0x5f8024
change4 load,0x5f57bc
change4 unload,0x5f69c0
begin table
    bl feed_change
    restore
    push {r4,r5,r6,fp,lr}
    add fp,sp,#16
    resume table,0x5fb6b4

/* Result of the actual read, before the stock failure grace counter. */
begin sample
    mov r1,r0
    ldr r0,[fp,#-0x40]
    bl feed_sample
    restore
    mov r3,r0
    eor r3,r3,#1
    resume sample,0x5e9220

/* The two calls return normally here. Their exception exits stay untouched. */
begin open
    ldr r0,[fp,#-0x230]
    bl feed_open
    restore
    sub r3,fp,#0x22c
    mov r0,r3
    resume open,0x4c53dc
begin start
    sub r0,fp,#0x2500
    ldr r0,[r0,#-0x20]
    bl feed_start
    restore
    sub r3,fp,#0x2000
    sub r3,r3,#0x14
    resume start,0x4c5ed0

/* Original true branch of the three stock predicates. Both outcomes
 * rejoin at cmp r3,#0. No replacement cleanup and no early stack return. */
begin residual
    mov r0,fp
    bl feed_residual
    str r0,[sp,#76]
    restore
    resume residual,0x5f9284
.section .note.GNU-stack,"",%progbits
