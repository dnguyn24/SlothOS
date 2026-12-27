#include "aarch64.h"
.section .text                    // 1. put the table in the code segment
.globl exception_vector_table     // 2. make the exception vector table visible to C code
.balign 0x800                     // 3. align the table to a 2 KiB boundary, as hardware requires
exception_vector_table:           // 4. label that defines the actual table and its memory location
// Current EL, using SP_EL0 (unused in our OS)
    .balign 0x80                  // ensure 128-byte alignment for next entry
    b .                           // 0x000: synchronous
    .balign 0x80                  // ensure 128-byte alignment for next entry
    b .                           // 0x080: IRQ
    .balign 0x80                  // ensure 128-byte alignment for next entry
    b .                           // 0x100: FIQ
    .balign 0x80                  // ensure 128-byte alignment for next entry
    b .  
    
    //SP_ELx
    .balign 0x80                  
    b sync_entry                         
    .balign 0x80                  
    b irq_entry                          
    .balign 0x80                  
    b .                           
    .balign 0x80
    b .    

    //lower EL aarch64
    .balign 0x80                  
    b el0_sync_entry                          
    .balign 0x80                  
    b irq_entry                           
    .balign 0x80                  
    b .                           
    .balign 0x80
    b .    

    //lower EL aarch32
    .balign 0x80                  
    b .                        
    .balign 0x80                  
    b . 
    .balign 0x80                  
    b .                           
    .balign 0x80
    b . 


sync_entry:
    sub sp, sp, #S_FRAME_SIZE
    stp fp, lr, [sp]
    bl save_context
    mov x0, sp
    bl handle_exception
    b .

irq_entry:
    sub sp, sp, #S_FRAME_SIZE
    stp fp, lr, [sp]
    bl save_context
    mov x0, sp
    bl handle_interrupt
    b .


el0_sync_entry:
    sub sp, sp, #S_FRAME_SIZE
    stp fp, lr, [sp]
    bl save_context
    mov x0, sp
    bl handle_el0_sync
    b .