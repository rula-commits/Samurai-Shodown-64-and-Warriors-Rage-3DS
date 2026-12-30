// The bottom screen in a fight: player 1's moves, with arrows and button pictures (data: build/gen/moves_gfx.h).
#pragma once
#include <stdint.h>
constexpr int MOVES_W = 320, MOVES_H = 240;
extern uint16_t g_moves_px[MOVES_W * MOVES_H];     // RGB565, column by column from the bottom, as the 3DS screen has it
bool moves_choose(int id);                         // which fighter; false: no list for that one
void moves_scroll(int dots);                       // + down
bool moves_tap(int x, int y);                      // opens or closes what is under the stylus; false: nothing there
void moves_section(int step);                      // to the next (+1) or previous (-1) heading
void moves_draw(const char* status);               // paints g_moves_px
void moves_status(const char* status);             // only the words at the bottom left
extern const char* g_moves_key[4];                 // the 3DS button for each arcade button A-D
// the same brushes, for the menu
void ui_clear(void);
void ui_box(int x0, int y0, int x1, int y1, uint32_t rgb);
int ui_text(int font, int x, int y, const char* s, uint32_t rgb);      // font 0 big, 1 small; returns where it ends
int ui_text_w(int font, const char* s);
void ui_icon(int n, int x, int y);                 // 0-8 stick directions, 9-12 arcade buttons A-D
void ui_rule(int y);
constexpr int MENU_BTN_X = 262, MENU_BTN_Y = 227;  // the MENU button of the list, down to the corner
