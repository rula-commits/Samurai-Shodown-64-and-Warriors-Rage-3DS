// Practice: a fighter's moves one by one, and the check of what the player presses against the one on show.
// Built from the same move list the bottom screen has (build/gen/moves_gfx.h).
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
struct Lit { uint64_t w[2]; };                         // one bit for each arrow, button and word of a part, in order
struct DrillPart { const char* in; };                  // what comes first, then its follow-ups
struct Drill { int entry; const char *section, *name, *note; std::vector<DrillPart> parts; bool rage, turn, combo; };
                                                        // turn: comes up by itself (the others are inside a longer one)
extern std::vector<Drill> g_drills;
struct PastInput { uint8_t stick, buttons; };           // stick 0: none
extern int g_drill;                                     // the one on show
extern int g_drill_done;                                // refreshes left of "Correct!"
bool drills_choose(int id);                             // a fighter of the list
void drills_go(int n);                                  // n: which one
void drills_step(int by);                               // to the next or the previous that comes up by itself
int drills_place(int* of);                              // "3 of 41"
int drills_of_entry(int entry);                         // -1: that one has no command to practise
// once per refresh: stick as on a number pad (5 = middle), already turned so that 6 is forward; buttons A-D = bits 0-3.
// True when the screen has to be drawn again
bool drills_input(int stick, int buttons);
std::vector<PastInput> drills_example(int way, int gap);   // the inputs of the move on show, one for each refresh; way: which "or"; gap: between two presses
void drills_progress(int* part, Lit* lit);              // how far the best try is
extern std::vector<PastInput> g_past;                   // the last inputs, oldest first
