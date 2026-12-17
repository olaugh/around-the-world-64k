; loader.asm - entry of the packed intro: get memory, unpack the program into it, run it.
; PMODE/W, flat model.  The program was linked at address 0 with its stack at STACKTOP.
bits 32
%include "payload.inc"          ; IMAGE, TOTAL, MEMORY, STACKTOP
extern unpack_
global _cstart_, _payload
segment _TEXT public align=1 class=CODE use32
..start:
_cstart_:
    push es                     ; the PSP selector, for the program
    push ds
    pop es
    cld
    mov ax,0501h                ; DPMI: allocate MEMORY bytes
    mov ebx,MEMORY
    mov ecx,ebx
    shr ebx,16
    int 31h
    jc .fail
    shl ebx,16
    mov bx,cx
    mov edi,ebx
    mov ecx,MEMORY/4
    xor eax,eax
    rep stosd                   ; its BSS expects zeros
    push ebx
    mov eax,ebx
    mov edx,IMAGE
    mov ebx,TOTAL
    call unpack_
    pop ebx
    pop es
    lea esp,[ebx+STACKTOP]
    jmp ebx
.fail:
    mov eax,4c01h
    int 21h
_payload:                       ; in the code object: one object means no padded page in the file
    incbin "payload.lz"
segment _DATA public align=4 class=DATA use32
segment _BSS public align=4 class=BSS use32
segment STACK stack align=16 class=STACK use32
    resb 4096
group DGROUP _DATA _BSS STACK
