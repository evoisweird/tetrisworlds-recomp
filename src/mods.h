#ifndef TW_MODS_H
#define TW_MODS_H
#include <stdint.h>

/* Read mods.ini and pick the folder the game reads: mods/disc when it has been
 * built (tools/make_mods.py), else the original. Call before the runtime starts. */
const char *mods_init(const char *game_dir);

/* Script functions the Settings screen and Quit borrow; see mods.c. */
void mods_show_setting(void);      /* for 0x00065000 UpdateLanguageSelection */
void mods_setting_changed(void);   /* for 0x000666E0 ChangeLocale */

void mods_frame(int loading);      /* each pass of the game's main loop */
int  mods_fast_loading(void);
void mods_draw_round(void);        /* for 0x0006B430 */
void mods_draw_movie(void);        /* for 0x0006AC90 */
void mods_draw_scene(void);        /* for 0x000C7C00 */
void mods_projection(void);        /* for 0x001201E0 */
#endif
