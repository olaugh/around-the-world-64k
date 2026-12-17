; rt.asm - the handful of C library routines the visuals call, so that the
; intro links with no C library at all.  NASM, OMF output for wlink.
; Open Watcom register convention: arguments in eax, edx, ebx; every other
; register preserved; doubles for the compiler's own helpers on the 8087
; stack (first argument in st0).  Linked ahead of the C library these also
; replace its versions in the benchmark build, which is how they are tested.
; Code only: keep data out of this file (a control word kept in _DATA here
; read back wrong in the C library link).
        bits 32
        global  __CHP, floor_, memset_, memcpy_, memcmp_
        global  IF@DPOW, IF@DEXP, IF@DATAN2, IF@DACOS, IF@DSIN, IF@DCOS, IF@DSQRT

segment _TEXT public align=1 class=CODE use32

; floor(double on the stack), result in st0
floor_: fld     qword [esp+4]
        push    dword 077Fh             ; round down
        call    round
        ret     8

; st0 rounded toward zero: what the compiler calls before every (int) cast,
; tens of thousands of times a frame, so it is kept short.  No register and
; no flag changes.
__CHP:  push    dword 0F7Fh             ; chop
        call    round
        ret

; frndint under the control word on the stack, the caller's own restored after
round:  push    eax                     ; room for the caller's control word
        fnstcw  [esp]
        fldcw   [esp+8]
        frndint
        fldcw   [esp]
        lea     esp, [esp+4]
        ret     4

IF@DSIN:
        fsin
        ret
IF@DCOS:
        fcos
        ret
IF@DSQRT:
        fsqrt
        ret

; exp(st0)
IF@DEXP:
        fldl2e
        fmulp   st1, st0
        jmp     short exp2

; pow(st0, st1); zero for a base that is not positive
IF@DPOW:
        push    eax
        ftst
        fnstsw  ax
        sahf
        pop     eax
        jbe     short powz
        fyl2x
exp2:   fld     st0                     ; 2^st0
        frndint
        fsub    st1, st0
        fxch
        f2xm1
        fld1
        faddp   st1, st0
        fscale
powz:   fstp    st1
        ret

; acos(st0) = atan2(sqrt(1 - x*x), x)
IF@DACOS:
        fld     st0
        fmul    st0, st0
        fld1
        fsubrp  st1, st0
        fsqrt
; atan2(st0, st1)
IF@DATAN2:
        fxch
        fpatan
        ret

; both move four bytes at a time: the frame and depth buffers go through here
memset_:
        push    edi
        push    ecx
        push    eax
        mov     edi, eax
        movzx   eax, dl
        imul    eax, eax, 01010101h
        mov     ecx, ebx
        shr     ecx, 2
        rep stosd
        mov     ecx, ebx
        and     ecx, 3
        rep stosb
        pop     eax
        pop     ecx
        pop     edi
        ret

memcpy_:
        push    esi
        push    edi
        push    ecx
        mov     edi, eax
        mov     esi, edx
        mov     ecx, ebx
        shr     ecx, 2
        rep movsd
        mov     ecx, ebx
        and     ecx, 3
        rep movsb
        pop     ecx
        pop     edi
        pop     esi
        ret

; zero when equal, one when not (callers only test for equality)
memcmp_:
        push    esi
        push    edi
        push    ecx
        mov     esi, eax
        mov     edi, edx
        mov     ecx, ebx
        xor     eax, eax
        repe cmpsb
        setne   al
        pop     ecx
        pop     edi
        pop     esi
        ret
