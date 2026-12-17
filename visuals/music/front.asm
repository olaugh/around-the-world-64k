; Standalone size and playback test, PMODE/W, mode 13h, SB16 220h / IRQ7 / HDMA5.
; Hardware DMA position drives both the video clock and buffered mix refills.
bits 32
extern scene_init_,scene_render_,_r_fb,_pal_rgb,music_init_,music_frame_
global _cstart_,_fltused_,__8087
%define FRAMES 8
%define WORDS 1764
%define PERIOD (WORDS*FRAMES)
%macro send 1
    mov ah,%1
    call dsp
%endmacro
segment _TEXT public align=1 class=CODE use32
..start:
_cstart_:
    mov al,[es:80h]
    mov [testmode],al
    push ds
    pop es
    cld
    fninit
    fldcw [cw]
    call scene_init_
    call music_init_
    ; Allocate twice the ring size, place it inside one 64K DMA window.
    mov ax,0100h
    mov bx,PERIOD/4
    int 31h
    jc failed
    movzx eax,ax
    shl eax,4
    mov edx,eax
    add dx,PERIOD*2-1
    jnc .ok
    add eax,65535
    xor ax,ax
.ok:
    mov [base],eax
    mov ecx,FRAMES
.fill:
    push ecx
    call generate
    pop ecx
    loop .fill

    mov dx,226h
    mov al,1
    out dx,al
    mov dx,22eh
    times 12 in al,dx
    mov dx,226h
    xor al,al
    out dx,al
    mov dx,22eh
    mov ecx,65536
.ready:
    in al,dx
    test al,80h
    jnz .read
    loop .ready
    jmp failed
.read:
    mov dx,22ah
    in al,dx
    cmp al,0aah
    jne failed
    in al,21h
    mov [picmask],al
    or al,80h
    out 21h,al
    mov al,5
    out 0d4h,al
    xor al,al
    out 0d8h,al
    mov al,59h
    out 0d6h,al
    mov eax,[base]
    shr eax,1
    out 0c4h,al
    mov al,ah
    out 0c4h,al
    mov al,[base+2]
    out 08bh,al
    mov ax,PERIOD-1
    out 0c6h,al
    mov al,ah
    out 0c6h,al
    mov al,1
    out 0d4h,al
    mov eax,13h
    int 10h
    send 41h
    send 56h
    send 22h
    send 0b6h
    send 30h
    send ((PERIOD-1)&255)
    send ((PERIOD-1)>>8)
    mov eax,[46ch]
    mov [lasttick],eax
frame:
    in al,60h
    cmp al,1
    je done
    mov eax,[46ch]
    sub eax,[lasttick]
    cmp eax,7
    jae stalled
    mov dx,22fh
    in al,dx
    ; Verify two complete descending DMA counts. A low-byte rollover
    ; before the FIRST high byte can fool a high-byte-only comparison.
    ; Retry across reload or if the reads differ by >= 128 words (~3 ms).
.count:
    out 0d8h,al
    in al,0c6h
    mov bl,al
    in al,0c6h
    mov bh,al
    in al,0c6h
    mov cl,al
    in al,0c6h
    mov ch,al
    mov ax,bx
    sub ax,cx
    cmp ax,128
    jae frame
    movzx ebx,bx
    mov eax,PERIOD-1
    sub eax,ebx
    jb frame
    xor edx,edx
    mov ecx,WORDS
    div ecx
    sub eax,[writeidx]
    and eax,FRAMES-1
    jz frame
    ; One block can finish immediately after a poll. Each further
    ; block needs 40 ms. A BIOS tick spans under two blocks. Reject
    ; impossible advances (a backward read looks like seven blocks).
    mov edx,[46ch]
    mov ecx,edx
    sub ecx,[lasttick]
    lea ecx,[ecx*2+2]
    cmp eax,ecx
    ja frame
    mov [lasttick],edx
    add [index],eax
    cmp eax,2
    jb .fill
    add [skipped],eax
    dec dword [skipped]
.fill:
    push eax
    call generate
    pop eax
    dec eax
    jnz .fill
    cmp dword [index],6041
    jae done
    cmp byte [testmode],0
    je .draw
    cmp byte [testmode],7
    jae .draw
    cmp dword [index],160
    jae done
.draw:
    fild dword [index]
    fdiv dword [fps]
    sub esp,8
    fstp qword [esp]
    call scene_render_
    mov dx,3c8h
    xor al,al
    out dx,al
    inc edx
    mov esi,_pal_rgb
    mov ecx,768
.pal:
    lodsb
    shr al,2
    out dx,al
    loop .pal
    mov esi,_r_fb
    mov edi,0a0000h
    mov ecx,16000
    rep movsd
    jmp frame
stalled:
    mov byte [error],1
done:
    send 0d5h
    send 0d9h
    mov al,5
    out 0d4h,al
    mov dx,22fh
    in al,dx
    mov al,[picmask]
    out 21h,al
    mov eax,3
    int 10h
    cmp byte [error],0
    jne failed
    cmp byte [testmode],0
    je .end
    mov ah,40h
    mov ebx,1
    mov ecx,12
    mov edx,report
    int 21h
.end:
    mov eax,4c00h
    int 21h
failed:
    mov edx,msg
    mov ah,9
    int 21h
    mov eax,4c01h
    int 21h
generate:
    imul eax,[writeidx],WORDS*2
    add eax,[base]
    call music_frame_
    inc dword [writeidx]
    and dword [writeidx],FRAMES-1
    ret
dsp:
    mov dx,22ch
    mov ecx,65536
.wait:
    in al,dx
    test al,80h
    jz .send
    loop .wait
    mov byte [error],1
.send:
    mov al,ah
    out dx,al
    ret
segment _DATA public align=4 class=DATA use32
_fltused_:
__8087:
cw dw 027fh
fps dd 25.0
msg db 'Audio initialization or DMA clock failure',13,10,'$'
report db 'ATW1'
index dd 0
skipped dd 0
base dd 0
lasttick dd 0
writeidx dd 0
testmode db 0
picmask db 0
error db 0
segment CONST public align=4 class=DATA use32
segment CONST2 public align=4 class=DATA use32
segment _BSS public align=4 class=BSS use32
segment STACK stack align=16 class=STACK use32
    resb 65536
group DGROUP _DATA CONST CONST2 _BSS STACK
