// The options menu on the bottom screen. The game stands still while it is open.
#pragma once
#include <stdint.h>
enum { ACT_LIGHT, ACT_MEDIUM, ACT_KICK, ACT_STEP, ACT_STRONG, ACT_STARTER, ACT_COUNT };
struct Settings { uint8_t key[ACT_COUNT]; bool speed, japanese; };      // key: which of k_pad
extern Settings g_set;
struct PadKey { const char* name; uint32_t mask; };                     // mask: libctru's KEY_ values
extern const PadKey k_pad[];                                            // 8 of them: Y X B A L R ZL ZR
constexpr int PAD_KEYS = 8;
void settings_default(void);
void settings_apply(void);                                              // button names for the move list
bool settings_load(const char* file);
bool settings_save(const char* file);
enum { MENU_STAY, MENU_CLOSE, MENU_QUIT, MENU_COIN, MENU_SWITCH };
extern bool g_can_switch;                                               // both games are on the card
// the game picker shown at the start: 0 or 1 when one is picked, -1 while choosing
int pick_step(uint32_t down, int x, int y, bool* changed);
void pick_start(int game);
void pick_draw(void);
struct MenuGame { int (*get)(int option); void (*set)(int option, int value); };   // the arcade's own options (hw.h GOPT_)
void menu_open(const MenuGame& game);
// one look at the buttons: down = newly pressed (KEY_ values), touch at x, y (x < 0: none, only when it begins)
int menu_step(uint32_t down, int x, int y, bool* changed);
void menu_draw(void);                                                   // paints g_moves_px
