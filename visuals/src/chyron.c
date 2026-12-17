/* chyron.c - the credits in the lower left corner, as a music channel shows
   them over the first and last seconds of a video: artist, title, album and
   label, in a shadowed bold Kabel.

   The lettering is drawn for this screen by tools/mkfont.py and kept as two
   bits of coverage a pixel.  The words are set once into a small page; a
   frame then lays the page over the picture.  White needs three palette
   entries of its own: 13 to 15, the top of the black material's ramp,
   which nothing in the film ever reaches. */
#include "rast.h"
#include "pal.h"
#include "chyron.h"
#include "font_data.h"

static const char credits[] =
    "Daft Punk\n\"Around the World\"\nHomework\nVirgin Records";

#define PITCH  10                       /* rows from one line to the next */
#define PAGE_W 120
#define PAGE_H (4 * PITCH + 2)
#define LEFT   20                       /* where the page sits on the screen */
#define TOP    (SH - 12 - PAGE_H)
#define WHITE  13                       /* first of the three palette entries */

static u8 page[PAGE_H][PAGE_W];         /* coverage 0..3 */

void chyron_init(void)
{
    const char *c;
    int x = 1, y = 0;
    for (c = credits; *c; c++) {
        long bit = 0;
        int i, r, k;
        if (*c == '\n') { x = 1; y += PITCH; continue; }
        for (i = 0; font_chars[i] != *c; i++) {
            if (!font_chars[i]) break;
            bit += 2L * FONT_ROWS * font_wide[i];
        }
        if (!font_chars[i]) continue;
        for (r = 0; r < FONT_ROWS; r++)
            for (k = 0; k < font_wide[i]; k++, bit += 2)
                if (x + k < PAGE_W && y + r < PAGE_H)
                    page[y + r][x + k] |= (font_bits[bit >> 3] >> (bit & 7)) & 3;
        x += font_wide[i];
    }
}

/* frame: film frames at 25 a second */
void chyron_draw(double frame)
{
    /* on for six seconds from the second second, and again at the end */
    static const short shown[2][2] = { {50, 200}, {5740, 5890} };
    static const u8 grey[3] = { 105, 185, 255 };
    float f = 0;
    int i, x, y;
    for (i = 0; i < 2; i++) {
        float in = (float)(frame - shown[i][0]) / 6.0f, out = (float)(shown[i][1] - frame) / 6.0f;
        float g = in < out ? in : out;
        if (g > f) f = g;
    }
    /* the three entries are always this module's: black while nothing shows */
    if (f < 0) f = 0;
    if (f > 1) f = 1;
    for (i = 0; i < 9; i++) pal_rgb[WHITE * 3 + i] = (u8)(grey[i / 3] * f);
    if (f <= 0) return;
    for (y = 0; y < PAGE_H; y++) {
        u8 *p = r_fb + (TOP + y) * SW + LEFT;
        for (x = 0; x < PAGE_W; x++) {
            int v = page[y][x];
            if (v) p[x] = (u8)(WHITE - 1 + v);
            else if (x && y && page[y - 1][x - 1] > 1 && f > 0.5f)
                p[x] = (u8)((p[x] & 0xf0) | ((p[x] & 15) >> 2));     /* a hard shadow, down and right */
        }
    }
}
