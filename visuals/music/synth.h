/* One 25 Hz picture frame, interleaved signed 16-bit stereo. */
#define ATW_RATE 22050
#define ATW_BLOCK (ATW_RATE/25)
void music_init(void);
void music_frame(short *dst);
unsigned music_ram(void);
