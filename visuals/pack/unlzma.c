/* unlzma.c - the unpacker of the packed intro (pack/README.md).

   The whole program is stored as one LZMA stream (lc = lp = pb = 0): its
   flat image linked at address 0, then a list of the places that hold an
   absolute address.  unpack() expands it into memory at dst, turns the
   call targets back into relative ones, adds dst at every listed place,
   and clears the list.  C89, no library. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

extern const u8 payload[];

enum { IS_MATCH = 0, IS_REP = 12, IS_G0 = 24, IS_G1 = 36, IS_G2 = 48, IS_LONG = 60, SLOT = 72, SPEC = 328, ALIGN = 456,
       LEN = 472, REPLEN = 746, LIT = 1020, NPROBS = 1020 + 768 };
static u16 probs[NPROBS];
static const u8 *src;
static u32 range, code;

static void norm(void)
{
    if (range < (1u << 24)) { range <<= 8; code = (code << 8) | *src++; }
}
static int bit(u16 *p)
{
    u32 bound;
    norm();
    bound = (range >> 11) * *p;
    if (code < bound) { range = bound; *p += (2048 - *p) >> 5; return 0; }
    range -= bound; code -= bound; *p -= *p >> 5;
    return 1;
}
/* n bits through a tree of probabilities; rev: least significant first */
static u32 tree(u16 *p, int n, int rev)
{
    u32 m = 1, r = 0;
    int i;
    for (i = 0; i < n; i++) { int b = bit(p + m); m = m * 2 + b; r |= b << i; }
    return rev ? r : m - (1u << n);
}
static u32 length(u16 *p)
{
    if (!bit(p)) return tree(p + 2, 3, 0);
    if (!bit(p + 1)) return 8 + tree(p + 10, 3, 0);
    return 16 + tree(p + 18, 8, 0);
}

void unpack(u8 *dst, u32 image, u32 total)
{
    u32 pos = 0, rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0, len, i, state = 0;
    for (i = 0; i < NPROBS; i++) probs[i] = 1024;
    src = payload + 1; range = 0xffffffffu; code = 0;
    for (i = 0; i < 4; i++) code = (code << 8) | *src++;
    while (pos < total) {
        if (!bit(probs + IS_MATCH + state)) {
            u32 sym = 1;
            if (state >= 7) {
                u32 mb = dst[pos - rep0 - 1];
                do {
                    u32 mbit = (mb >> 7) & 1, b;
                    mb <<= 1;
                    b = bit(probs + LIT + ((1 + mbit) << 8) + sym);
                    sym = sym * 2 + b;
                    if (mbit != b) break;
                } while (sym < 0x100);
            }
            while (sym < 0x100) sym = sym * 2 + bit(probs + LIT + sym);
            dst[pos++] = (u8)sym;
            state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
            continue;
        }
        if (bit(probs + IS_REP + state)) {
            if (!bit(probs + IS_G0 + state)) {
                if (!bit(probs + IS_LONG + state)) {
                    state = state < 7 ? 9 : 11;
                    dst[pos] = dst[pos - rep0 - 1]; pos++;
                    continue;
                }
            } else {
                u32 d;
                if (!bit(probs + IS_G1 + state)) d = rep1;
                else {
                    if (!bit(probs + IS_G2 + state)) d = rep2;
                    else { d = rep3; rep3 = rep2; }
                    rep2 = rep1;
                }
                rep1 = rep0; rep0 = d;
            }
            len = length(probs + REPLEN);
            state = state < 7 ? 8 : 11;
        } else {
            u32 slot;
            rep3 = rep2; rep2 = rep1; rep1 = rep0;
            len = length(probs + LEN);
            state = state < 7 ? 7 : 10;
            slot = tree(probs + SLOT + 64 * (len < 4 ? len : 3), 6, 0);
            if (slot < 4) rep0 = slot;
            else {
                int nd = (int)(slot >> 1) - 1;
                rep0 = (2 | (slot & 1)) << nd;
                if (slot < 14) rep0 += tree(probs + SPEC + rep0 - slot - 1, nd, 1);
                else {
                    u32 r = 0;
                    for (nd -= 4; nd; nd--) {
                        u32 t;
                        norm();
                        range >>= 1; code -= range;
                        t = 0 - (code >> 31);
                        code += range & t;
                        r = (r << 1) + (t + 1);
                    }
                    rep0 += r << 4;
                    rep0 += tree(probs + ALIGN, 4, 1);
                }
            }
        }
        for (len += 2; len && pos < total; len--) { dst[pos] = dst[pos - rep0 - 1]; pos++; }
    }
    /* calls were stored with absolute targets */
    for (i = 0; i + 5 <= image; ) {
        if (dst[i] == 0xE8) {
            int v = *(int *)(dst + i + 1);
            if (v >= -(int)i && v < (int)image) *(int *)(dst + i + 1) = v >= 0 ? v - (int)i : v + (int)image;
            i += 5;
        } else i++;
    }
    /* the places holding an absolute address: gaps as 7-bit groups, a zero ends the list */
    pos = image; i = (u32)-1;
    for (;;) {
        u32 d = 0, b;
        do { b = dst[pos]; dst[pos++] = 0; d = (d << 7) | (b & 127); } while (b & 128);
        if (!d) break;
        i += d;
        *(u32 *)(dst + i) += (u32)dst;
    }
    while (pos < total) dst[pos++] = 0;
}
