// Practice on the bottom screen: the move to do now, its inputs lighting up, and the buttons around it.
#pragma once
void practice_screen_fighter(int id);                  // whenever the fighter is known
bool practice_screen_step(void);                       // once per refresh in the fight; true: draw again
void practice_screen_draw(void);                       // paints g_moves_px
enum { PT_NONE, PT_REDRAW, PT_LIST, PT_MENU };
int practice_screen_tap(int x, int y);
void practice_screen_show(void);                       // the program does the move once
