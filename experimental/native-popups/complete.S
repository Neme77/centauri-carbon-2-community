/* Classic .03 Home handles event 0x23 for print_stats.state == "complete".
 * Only its existing camera-enabled stop call is redirected. Other stops,
 * e.g. cancel, low space or camera update, keep the vendor behavior.
 * The original builder uses fixed id 4, socket_send_msg supplies the delimiter. */
.syntax unified
.arm
.text
.balign 4
.global completed_print
.type completed_print, %function
completed_print:
    push {r4, lr}
    ldr ip, =0x000b36ec  /* aicamera_firmware_upgrade_is_in_progress */
    blx ip
    cmp r0, #0
    bne vendor
    ldr r0, =0x0133c65c  /* same client slot as makeJsonDelayCamera */
    ldr r0, [r0]
    adr r1, request
    adr r2, end_request
    sub r2, r2, r1
    ldr ip, =0x000c1484  /* socket_send_msg */
    blx ip
    mov r0, #0
    pop {r4, pc}
vendor:
    pop {r4, lr}
    ldr ip, =0x000b5df4  /* original stop with its camera upgrade checks */
    bx ip
.size completed_print, .-completed_print
.ltorg
request:
    .ascii "{\"id\":4,\"method\":\"time_lapse\",\"params\":{\"status\":\"stop\",\"completed\":true}}"
end_request:
    .byte 0
.balign 4
