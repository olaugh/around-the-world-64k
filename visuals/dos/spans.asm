; 32-bit Watcom -6r. EAX, EDX, EBX, ECX then stack, callee pops.
; All raster destinations refer to r_fb / r_zb. Use one pixel index EDI
; for both planes and rebase the dither pointer once per span.
bits 32
segment _BSS public align=4 class=BSS use32
group DGROUP _BSS
segment _TEXT public align=16 class=CODE use32
extern _r_fb:wrt DGROUP
extern _hit_out:wrt DGROUP
extern _r_zb:wrt DGROUP
extern _r_lum:wrt DGROUP
extern _eqv:wrt DGROUP
extern _sqrt_q:wrt DGROUP
extern _circ64:wrt DGROUP
extern _recip_tab:wrt DGROUP
extern _hmap:wrt DGROUP
global aa_mix_, span_tex_, span_sprite_, cone_span_

; Mix on the brighter ramp. AL foreground, DL background, EBX coverage.
; Reduce the weighted sum to a single multiply. Keep EBX for depth test.
aa_mix_:
    pushad
    movzx eax,al
    movzx edx,dl
    movzx ecx,byte [_r_lum+edx]
    cmp [_r_lum+eax],cl
    jae .bright
    movzx ecx,byte [_r_lum+eax]
    mov eax,edx
    neg ebx
    add ebx,256
    lea edx,[eax-64]            ; a lamp behind (entries 64..111): down its own
    cmp edx,48                  ; ramp of eight toward black
    jae .bright
    mov edx,eax
    and eax,0F8h
    and edx,7
    imul edx,ebx
    shr edx,8
    add eax,edx
    mov [esp+28],eax
    popad
    ret
.bright:
    mov edx,eax
    and eax,240
    and edx,15
    shr ecx,3
    shl edx,4
    movzx ecx,byte [_eqv+eax*2+ecx]
    add edx,8
    sub edx,ecx
    imul edx,ebx
    shl ecx,8
    add edx,ecx
    shr edx,12
    or eax,edx
    mov [esp+28],eax
    popad
    ret

; Stack arguments after PUSHAD.
%define arg(i) [esp+36+4*(i)]
%define pix [edi+_r_fb]
%define dep [edi*2+_r_zb]

%macro texture 1
    pushad
    sub eax,_r_fb
    mov edi,eax
    sub ebx,eax
    mov ebp,ebx
    add ecx,eax
    mov [esp+28],ecx
    mov esi,arg(0)
    mov ebx,arg(2)
    mov ecx,arg(4)
%if %1 == 0
    ; Move the integer bytes to the top to merge them with SHLD.
    shl ebx,8
    shl ecx,8
    shl dword arg(3),8
    shl dword arg(5),8
%endif
.loop:
    mov edx,esi
    shr edx,16
    cmp dx,dep
    jbe .next
%if %1
    mov eax,ecx
    or eax,ebx
    cmp eax,64<<16
    jae .next
    mov eax,ecx
    shr eax,16
    shl eax,6
    mov [esp+24],edx
    mov edx,ebx
    shr edx,16
    or eax,edx
    add eax,arg(7)
    movzx eax,byte [eax]
    test eax,eax
    jz .next
    mov edx,[esp+24]
%else
    mov eax,ecx
    shr eax,24
    shld eax,ebx,8
    add eax,arg(7)
    movzx eax,byte [eax]
%endif
    mov dep,dx
    movzx edx,byte [ebp+edi]
%if %1
    add eax,edx
    mov edx,[_hit_out]
    test edx,edx
    jz .normal
    shl eax,16
    or eax,edi
    mov [edx],eax
    shr eax,16
    add edx,4
    mov [_hit_out],edx
.normal:
    xor edx,edx
%endif
    add eax,arg(6)
    mov al,[eax+edx]
    mov pix,al
.next:
    add esi,arg(1)
    add ebx,arg(3)
    add ecx,arg(5)
    inc edi
    cmp edi,[esp+28]
    jb .loop
    popad
    ret 32
%endmacro
span_tex_:
    texture 0
span_sprite_:
    texture 1

; One textured line of a polygon: the perspective step every `chunk` pixels
; and the pixels between, with no call and nothing passed on the stack.
; The fields of trow (rast.c), in dwords: 0 wz, 4 uz, 8 vz, 12 gw, 16 gu,
; 20 gv, 24 z, 28 dz, 32 at, 36 n, 40 chunk, 44 lut, 48 tex,
; 56 run, 60 u1, 64 v1, 68 du, 72 dv, 80 dz with its halves swapped, 84 count.
;
; In the pixel loop depth is kept with its halves swapped, whole part in SI,
; so the test is one compare with the depth buffer; the carry out of the
; fraction comes round through ADC.  EBX, ECX are u, v with their whole
; byte on top, EBP the texture, EDI the pixel.  Four pixels to a pass.
extern _trow:wrt DGROUP
extern _dith_tab:wrt DGROUP
global tex_row_
%define T(o) [_trow+o]
%macro TEXPIX 1
    cmp si,[edi*2+_r_zb+2*%1]
    jbe %%hidden
    mov eax,ecx
    shr eax,24
    shld eax,ebx,8
    movzx eax,byte [ebp+eax]
    mov [edi*2+_r_zb+2*%1],si
    movzx edx,byte [edi+_dith_tab+%1]
    add eax,T(44)
    mov al,[eax+edx]
    mov [edi+_r_fb+%1],al
%%hidden:
    add esi,T(80)
    adc esi,0
    add ebx,T(68)
    add ecx,T(72)
%endmacro
tex_row_:
    pushad
    mov edi,T(32)
    mov esi,T(24)
    rol esi,16
    mov eax,T(28)
    rol eax,16
    mov T(80),eax
    mov ebp,T(48)
    fld1
    fdiv dword T(0)             ; w
    fld dword T(4)
    fmul st0,st1
    fistp dword T(60)           ; u
    fmul dword T(8)
    fistp dword T(64)           ; v
    mov ebx,T(60)
    mov ecx,T(64)
.chunk:
    mov eax,T(36)
    cmp eax,T(40)
    jle .run
    mov eax,T(40)
.run:
    mov T(56),eax
    sub T(36),eax
    fild dword T(56)            ; r
    fld dword T(12)
    fmul st0,st1
    fadd dword T(0)
    fst dword T(0)              ; 1/z at the end of the run
    fld1
    fdivrp st1,st0              ; w r
    fld dword T(16)
    fmul st0,st2
    fadd dword T(4)
    fst dword T(4)
    fmul st0,st1
    fistp dword T(60)           ; u there
    fxch st1                    ; r w
    fmul dword T(20)
    fadd dword T(8)
    fst dword T(8)
    fmulp st1,st0
    fistp dword T(64)           ; v there
    mov eax,T(60)
    sub eax,ebx
    mov edx,T(64)
    sub edx,ecx
    cmp dword T(56),16
    jne .divide
    sar eax,4
    sar edx,4
    jmp .steps
.divide:
    push edx
    cdq
    idiv dword T(56)
    xchg eax,[esp]
    cdq
    idiv dword T(56)
    mov edx,eax
    pop eax
.steps:
    shl eax,8
    shl edx,8
    mov T(68),eax
    mov T(72),edx
    shl ebx,8
    shl ecx,8
    mov eax,T(56)
    shr eax,2
    jz .odd
    mov T(84),eax
.four:
    TEXPIX 0
    TEXPIX 1
    TEXPIX 2
    TEXPIX 3
    add edi,4
    dec dword T(84)
    jnz .four
.odd:
    mov eax,T(56)
    and eax,3
    jz .ran
    mov T(84),eax
.one:
    TEXPIX 0
    inc edi
    dec dword T(84)
    jnz .one
.ran:
    mov ebx,T(60)
    mov ecx,T(64)
    cmp dword T(36),0
    jg .chunk
    popad
    ret

; AL colour, EBX coverage, DX surface depth.  A partly covered pixel is
; put aside while deferring (see r_edges in rast.c), mixed at once otherwise.
extern _frags:wrt DGROUP
extern _nfrag:wrt DGROUP
extern _deferring:wrt DGROUP
%macro paint 1
    cmp ebx,250
    jae %%opaque
    cmp dword [_deferring],0
    je %%now
    push ecx
    mov ecx,[_nfrag]
    cmp ecx,49152
    jae %%full
    inc dword [_nfrag]
    lea ecx,[ecx+ecx*2]
    mov [_frags+ecx*2],di
    mov [_frags+ecx*2+2],dx
    mov [_frags+ecx*2+4],al
    mov [_frags+ecx*2+5],bl
    pop ecx
    jmp %1
%%full:
    pop ecx
%%now:
    push edx
    mov dl,pix
    call aa_mix_
    pop edx
    mov pix,al
    cmp ebx,128
    jb %1
    jmp %%z
%%opaque:
    mov pix,al
%%z:
    mov dep,dx
%endmacro

; One call per thin scanline. Keep both caps and the tapered body in
; lockstep with the original 24.8 axis and 16.16 depth increments.
; ThinK offsets beyond lut: 44 dither,48 taper,52 z0,56 zs,60 s0,64 w0
extern _thin:wrt DGROUP
global thin_row_
thin_row_:
    pushad
    mov ebp,_thin
    mov edi,arg(0)
    add [esp+16],edi          ; first body pixel
    add [esp+24],edi          ; end
    add [esp+20],edi          ; first right cap pixel
    add edi,eax
    mov esi,[ebp]
    imul esi,eax
    add esi,[ebp+60]
    imul eax,[ebp+4]
    add eax,[ebp+64]
    mov ecx,eax
    mov eax,esi
    sar eax,4
    imul eax,[ebp+56]
    sar eax,4
    add eax,[ebp+52]
    shl eax,8
    mov [esp+28],eax          ; z
    cmp edi,[esp+20]
    jl .cap
    jmp .bodySetup
.cap:
    mov dx,[esp+30]
    cmp dx,dep
    jbe .capNext
    mov eax,esi
    mov ebx,[ebp+12]
    test eax,eax
    js .neg
    mov ebx,[ebp+16]
    sub eax,[ebp+8]
    jae .neg
    xor eax,eax
.neg:
    sar eax,6
    imul eax,eax
    mov edx,ecx
    sar edx,6
    imul edx,edx
    add eax,edx
    cmp eax,4095
    ja .capNext
    movzx eax,byte [_sqrt_q+eax]
    imul eax,ebx
    sar eax,12
    test ecx,ecx
    jns .right
    neg eax
.right:
    add eax,[ebp+24]
    cmp eax,[ebp+28]
    jae .capNext
    mov ebx,[ebp+32]
    movzx ebx,byte [ebx+eax]
    test ebx,ebx
    jz .capNext
    add eax,[ebp+36]
    movzx eax,byte [eax]
    mov edx,[ebp+44]
    movzx edx,byte [edx+edi]
    add eax,[ebp+40]
    mov al,[eax+edx]
    mov dx,[esp+30]
    paint .capNext
.capNext:
    mov edx,[ebp+20]
    add [esp+28],edx
    add esi,[ebp]
    add ecx,[ebp+4]
    inc edi
    cmp edi,[esp+20]
    jl .cap
    cmp edi,[esp+24]
    jge .done
.bodySetup:
    mov edx,[esp+16]
    sub edx,edi
    ; Save coordinates for the right cap if present.
    mov eax,[esp+16]
    cmp eax,[esp+24]
    jge .noCap
    mov eax,edx
    imul eax,[ebp+4]
    add eax,ecx
    mov [esp+20],eax
    mov eax,edx
    imul eax,[ebp]
    add eax,esi
    mov arg(0),eax
.noCap:
    ; Scale at midpoint.
    shr edx,1
    imul edx,[ebp]
    add edx,esi
    jns .pos
    xor edx,edx
.pos:
    cmp edx,[ebp+8]
    jle .clamped
    mov edx,[ebp+8]
.clamped:
    sar edx,4
    imul edx,[ebp+48]
    sar edx,8
    add edx,[ebp+12]
    imul ecx,edx
    sar ecx,2
    mov esi,[ebp+24]
    shl esi,16
    lea esi,[esi+ecx+32768]
    mov ecx,[ebp+4]
    imul ecx,edx
    sar ecx,2
.loop:
    mov dx,[esp+30]
    cmp dx,dep
    jbe .next
    mov eax,esi
    shr eax,16
    cmp eax,[ebp+28]
    jae .next
    mov ebx,[ebp+32]
    movzx ebx,byte [ebx+eax]
    test ebx,ebx
    jz .next
    add eax,[ebp+36]
    movzx eax,byte [eax]
    mov edx,[ebp+44]
    movzx edx,byte [edx+edi]
    add eax,[ebp+40]
    mov al,[eax+edx]
    mov dx,[esp+30]
    paint .next
.next:
    mov edx,[ebp+20]
    add [esp+28],edx
    add esi,ecx
    inc edi
    cmp edi,[esp+16]
    jl .loop
    mov edx,[esp+24]
    cmp edi,edx
    jge .done
    mov ecx,[esp+20]
    mov [esp+20],edx
    mov esi,arg(0)
    jmp .cap
.done:
    popad
    ret 4

; ConeK layout: s0 s1 h0 dh ezRa ezRd cphi kz band ds dw dz lut prof.
; Slots in pushad hold temporaries. Popad restores only values required
; by the Watcom calling convention (the four input registers may change).
cone_span_:
    pushad
    mov ebp,eax
    sub edx,_r_fb
    sub ecx,edx
    mov [esp+28],ecx          ; dither
    add arg(1),edx
    mov edi,arg(0)
    add edi,edx
    ; solid if (unsigned)(x-(first+3)) < solidLength.
    lea eax,[edi+3]
    mov arg(0),eax
    mov eax,arg(1)
    sub eax,edi
    sub eax,6
    cmp dword arg(6),0
    je .hasMiddle
    xor eax,eax
.hasMiddle:
    mov arg(6),eax
    mov eax,arg(5)
    sar eax,4
    mov ecx,[ebp+16]
    imul ecx,eax
    sar ecx,12
    mov [esp+24],ecx          ; ezR
    cmp eax,4095
    jle .small
    mov eax,4095
.small:
    mov eax,[_recip_tab+eax*4]
    sar eax,8
    mov esi,arg(3)
    imul esi,eax
    add esi,36*65536+32768
    imul eax,[ebp+40]
    mov [esp+20],eax          ; dv
    mov eax,[ebp+4]
    sub eax,[ebp]
    add eax,896
    mov [esp+16],eax          ; len
    mov ecx,arg(2)
    mov eax,[ebp]
    sub eax,448
    mov arg(2),eax
    sub ecx,eax               ; s - s0 + 448
.loop:
    movzx eax,word [esp+36+4*4+2]
    add eax,[ebp+28]
    movzx ebx,word dep
    cmp eax,ebx
    jbe .next
    mov eax,esi
    sar eax,16
    cmp eax,71                ; guard entries replicate both endpoints
    jbe .max
    sar eax,31
    not eax
    and eax,71
.max:
    movzx ebx,byte [_circ64+eax]
    mov edx,ebx
    imul edx,[esp+24]
    sar edx,8
    neg edx
    add edx,ecx
    cmp edx,[esp+16]
    ja .next
    imul ebx,[ebp+28]
    sar ebx,8
    movzx edx,word [esp+36+4*4+2]
    add edx,ebx
    movzx ebx,word dep        ; compare before narrowing extrapolated z
    cmp edx,ebx
    jbe .next
    movzx eax,byte [ebp+52+eax]
    mov ebx,edi
    sub ebx,arg(0)
    cmp ebx,arg(6)
    jae .edge
    cmp dword [ebp+32],0
    je .solid
    mov ebx,arg(3)
    sar ebx,1
    add ebx,ecx
    add ebx,arg(2)
    sar ebx,4
    imul ebx,[ebp+32]
    test ebx,7<<16
    jnz .solid
    lea eax,[eax*2+eax]
    shr eax,2
.solid:
    mov dep,dx
    mov ebx,[esp+28]
    movzx ebx,byte [ebx+edi]
    add eax,[ebp+48]
    mov al,[eax+ebx]
    mov pix,al
    jmp .next
.edge:
    mov ebx,arg(3)
    test ebx,ebx
    js .negative
    neg ebx
.negative:
    add ebx,arg(5)
    imul ebx,[ebp+24]
    sar ebx,8
    add ebx,128
    jle .next
    push edx
    mov edx,[esp+32]
    movzx edx,byte [edx+edi]
    add eax,[ebp+48]
    mov al,[eax+edx]
    pop edx
    paint .next
.next:
    add esi,[esp+20]
    add ecx,[ebp+36]
    mov eax,[ebp+40]
    add arg(3),eax
    mov eax,[ebp+44]
    add arg(4),eax
    inc edi
    cmp edi,arg(1)
    jb .loop
    popad
    ret 28

; Struct return in ESI. Store final coordinates directly. In particular
; r_to_cam rounds the subtraction through float before the dot products.
extern _r_cam:wrt DGROUP
global v3_, vadd_, vsub_, vscale_, vmad_, m3mul_, m3tmul_, r_to_cam_, r_dir_to_cam_
v3_:
%assign i 0
%rep 3
    mov eax,[esp+4+i]
    mov [esi+i],eax
%assign i i+4
%endrep
    mov eax,esi
    ret 12

%macro vec 3
%1:
%assign i 0
%rep 3
    fld dword [esp+4+i]
%ifidni %2,scale
    fmul dword [esp+16]
%elifidni %2,mad
    fld dword [esp+16+i]
    fmul dword [esp+28]
    faddp
%else
    %2 dword [esp+16+i]
%endif
    fstp dword [esi+i]
%assign i i+4
%endrep
    mov eax,esi
    ret %3
%endmacro
vec vadd_, fadd, 24
vec vsub_, fsub, 24
vec vscale_, scale, 16
vec vmad_, mad, 28
%macro mul 2
%assign i 0
%rep 3
    fld dword [esp+4]
    fmul dword [eax+i*%1]
    fld dword [esp+8]
    fmul dword [eax+i*%1+%2]
    faddp
    fld dword [esp+12]
    fmul dword [eax+i*%1+2*%2]
    faddp
    fstp dword [esi+i*4]
%assign i i+1
%endrep
    mov eax,esi
    ret 12
%endmacro
m3mul_:
    mul 4,12
r_to_cam_:
%assign i 0
%rep 3
    fld dword [esp+4+i]
    fsub dword [_r_cam+i]
    fstp dword [esp+4+i]
%assign i i+4
%endrep
r_dir_to_cam_:
    mov eax,_r_cam+12
m3tmul_:
    mul 12,4

; ellipse_row(start, edge_end, solid_end, end, a,b,ta,tb).
; A single call covers both clamped edges and the unclamped interior.
; Advance the coverage coordinates in one step across the opaque span.
extern _ell:wrt DGROUP
global ellipse_row_
ellipse_row_:
    pushad
    mov edi,eax
    mov ebp,_ell
    mov esi,arg(2)
    mov ecx,arg(3)
    jmp .check
.edge:
    mov eax,[ebp+16]
    add eax,[ebp+20]
    movzx edx,word dep
    cmp eax,edx
    jbe .advance
    mov eax,arg(0)
    mov ebx,arg(1)
    imul eax,eax
    imul ebx,ebx
    add eax,ebx
    sar eax,12
    mov ebx,65536
    sub ebx,eax
    imul ebx,[ebp+24]
    sar ebx,16
    add ebx,128
    jle .advance
    cmp ebx,256
    jle .noClamp
    mov ebx,256
.noClamp:
    imul ebx,[ebp+28]
    shr ebx,8
    mov eax,ecx
    sar eax,16
    cmp eax,63
    jbe .vok
    sar eax,31
    not eax
    and eax,63
.vok:
    shl eax,6
    mov edx,esi
    sar edx,16
    cmp edx,63
    jbe .uok
    sar edx,31
    not edx
    and edx,63
.uok:
    add eax,edx
    movzx edx,byte [_hmap+eax]
    imul edx,[ebp+20]
    sar edx,8
    add edx,[ebp+16]
    cmp dx,dep
    jbe .advance
    add eax,[ebp+32]
    movzx eax,byte [eax]
    add eax,[ebp+36]
    push edx
    mov edx,[ebp+40]
    movzx edx,byte [edx+edi]
    mov al,[eax+edx]
    pop edx
    paint .advance
.advance:
    mov eax,[ebp]
    add arg(0),eax
    mov eax,[ebp+4]
    add arg(1),eax
    add esi,[ebp+8]
    add ecx,[ebp+12]
    inc edi
.check:
    cmp edi,[esp+20]
    jl .edge
    cmp edi,[esp+24]
    jge .done
    mov eax,[esp+16]
    sub eax,edi
    mov ebx,[esp+24]
    mov [esp+20],ebx
    mov ebx,eax
    imul ebx,[ebp]
    add arg(0),ebx
    imul eax,[ebp+4]
    add arg(1),eax
    cmp edi,[esp+16]
    jge .check
    mov ebx,[ebp+40]
.solid:
    mov ax,[ebp+44]
    cmp ax,dep
    jbe .next
    mov eax,ecx
    sar eax,16
    shl eax,6
    mov edx,esi
    sar edx,16
    add eax,edx
    movzx edx,byte [_hmap+eax]
    imul edx,[ebp+20]
    sar edx,8
    add edx,[ebp+16]
    cmp dx,dep
    jbe .next
    mov dep,dx
    add eax,[ebp+32]
    movzx eax,byte [eax]
    movzx edx,byte [ebx+edi]
    add eax,[ebp+36]
    mov al,[eax+edx]
    mov pix,al
.next:
    add esi,[ebp+8]
    add ecx,[ebp+12]
    inc edi
    cmp edi,[esp+16]
    jl .solid
    jmp .check
.done:
    popad
    ret 16

%ifdef ADAPT
; Walk backwards so source/destination may alias. Unroll 8 columns.
global stretch_line_
stretch_line_:
    pushad
    mov edi,eax
    mov ecx,320
.loop:
%assign col 1
%rep 8
    movzx esi,word [ebx+ecx*2-col*2]
    mov al,[edx+esi]
    mov [edi+ecx-col],al
%assign col col+1
%endrep
    sub ecx,8
    jnz .loop
    popad
    ret
%endif
