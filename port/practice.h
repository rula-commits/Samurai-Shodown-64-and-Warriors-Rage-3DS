// Practice: one move at a time against an opponent who only stands there. Both games; no picture of its own here
// (port/practice_screen.cpp draws it).
#pragma once
#include <stdint.h>
struct recomp_context_tag;
extern "C" int g_practice_on;                   // 0 = the ordinary game
enum { PR_START, PR_JOIN, PR_SELECT, PR_FIGHT };
struct PracticeState { int phase; bool dummy_turn; };    // dummy_turn: the player's controls are choosing the opponent
extern PracticeState g_practice;
extern bool g_practice_rage;                    // keep player 1's rage gauge full (the move on show needs it)
void practice_input(bool p[2][10]);             // once per refresh, on what goes to the arcade's controls: up down left right A B C D start coin
bool practice_rush(void);                       // nothing to see yet: run as fast as possible
extern void (*g_practice_show)(bool me[10]);    // the program shows a move: it holds the controls (nullptr: the player does)
void practice_read(int* stick, int* buttons);   // once per refresh: player 1's stick as on a number pad, turned so that 6 is forward
int practice_move(void);                        // the game's own number of what player 1 is doing, -1: free to move
int practice_distance(void);                    // between the two
int practice_facing(void);
int list_for_player1(void);                     // the number of player 1's fighter in the move list (in a fight only)
extern int g_practice_hits;                     // blows that hurt somebody                      // +1: forward is right, -1: forward is left
