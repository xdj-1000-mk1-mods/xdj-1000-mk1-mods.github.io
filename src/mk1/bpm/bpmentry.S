/* bpmentry.S -- BPM cell hook. Header at the module base: magic, the entry.
 * Chains to what the display-flush slot held before (set by the installer). */
        .section .entry,"ax"
        .global _bpm_head
        .align 2
_bpm_head:
        .long   0x324D5042              /* "BPM2" */
        .long   _bpm_flush

        .section .text.bpm_entries,"ax"
        .global _bpm_flush, _bpm_fprev
        .align 2
_bpm_flush:
        sts.l   pr,@-r15
        mov.l   r4,@-r15
        mov.l   r5,@-r15
        mov.l   r6,@-r15
        mov.l   r7,@-r15
        mov.l   .Lflush,r0
        jsr     @r0
        nop
        mov.l   @r15+,r7
        mov.l   @r15+,r6
        mov.l   @r15+,r5
        mov.l   @r15+,r4
        lds.l   @r15+,pr
        mov.l   .Lfprev,r0
        mov.l   @r0,r0
        jmp     @r0
        nop
        .align 2
.Lflush: .long  _bpm_on_flush
.Lfprev: .long  _bpm_fprev

        .section .data
        .align 2
_bpm_fprev: .long 0
