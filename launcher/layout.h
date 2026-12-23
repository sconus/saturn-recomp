/* Where things are in the launcher's room (480x270 dots). Must match
 * tools/art/draw_art.py, which draws the room around these places;
 * launcher_unit checks the two agree. See plans/13-gui.md. */
#ifndef LAYOUT_H
#define LAYOUT_H

#define ROOM_W 480
#define ROOM_H 270

/* the TV's picture, and the whole TV (clicking it opens a disc) */
#define TV_X 188
#define TV_Y 29
#define TV_W 94
#define TV_H 67
#define TV_BOX_X 176
#define TV_BOX_Y 14
#define TV_BOX_W 138
#define TV_BOX_H 98

/* the shelf: two rows of 16 cases, eight each side of the post. The
 * cubbies in the art are not evenly spaced, so the places are listed. */
#define CASE_W 22
#define CASE_H 35
#define SHELF_ROW0_Y 173
#define SHELF_ROW1_Y 220
/* the cover's window in case.png */
#define COVER_X 5
#define COVER_Y 1
#define COVER_W 16
#define COVER_H 33

/* lights: the console's power light, the pads' start buttons (the glow
 * sprite is drawn 2 dots up and left of these) */
#define CONSOLE_LED_X 226
#define CONSOLE_LED_Y 144
#define PAD1_LED_X 175
#define PAD1_LED_Y 152
#define PAD2_LED_X 304
#define PAD2_LED_Y 152

/* the page number, under the cabinet's bottom board */
#define PAGE_X 240
#define PAGE_Y 263

static inline int shelf_x(int col)
{
    static const short x[16] = { 19, 46, 74, 102, 129, 157, 185, 213, 246, 274, 302, 330, 358, 386, 414, 442 };
    return x[col & 15];
}
static inline int shelf_y(int row) { return row ? SHELF_ROW1_Y : SHELF_ROW0_Y; }

#endif
