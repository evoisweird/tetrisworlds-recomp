#ifndef TW_ICONS_H
#define TW_ICONS_H

/* What the pictures and texts name: the numbers in tools/make_icons.py. */
enum { ICONS_XBOX, ICONS_PLAYSTATION, ICONS_KEYBOARD, ICONS_STYLES };

/* Before the window opens: the pictures tools/make_icons.py wrote. */
void icons_init(const char *path);
/* Every frame, on the game's thread. pad: the style for a controller. */
void icons_frame(int pad);

#endif
