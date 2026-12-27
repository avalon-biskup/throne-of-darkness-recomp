/* Recomp Achievements (third_party/rl-achievements): the game's quest scripts say when a quest is done, under the quest's own name. The list is
   achievements.json; without RecompLauncher every rl_ach_ call does nothing. To try it: RL_ACH_TEST=achievements.json */
#include "runtime.h"
#include "rl_achievements.h"
#define W(x) void f_##x(CPU *restrict c, u8 *restrict m); void f_##x##_orig(CPU *restrict c, u8 *restrict m); void f_##x(CPU *restrict c, u8 *restrict m)
#ifndef TOD_VERSION
#define TOD_VERSION "0.0.0"
#endif
static int on;
void quests_init(void) { rl_ach_set_info("throne-of-darkness", TOD_VERSION); rl_ach_init("", 0, 0); on = 1; if (getenv("RC_CTL")) rl_ach_casual("debug"); }
void quests_frame(void) { if (on) rl_ach_frame(); }
void quests_loaded(void) { if (on) rl_ach_save_loaded(); }
void quests_end(void) { if (on) rl_ach_shutdown(); on = 0; }
/* A script's step has the running sequence as its argument; +20 of that is the quest, if it is one: +10 started, +14 done, +1c its name. */
W(00612230) { u32 s = L32(m, c->esp + 4), q = s ? L32(m, s + 0x20) : 0, was = q ? L32(m, q + 0x14) : 0; f_00612230_orig(c, m); if (!q || was) return;
    char name[64]; u32 p = L32(m, q + 0x1c); int n = 0; for (; p && n < 63; n++) { u32 ch = L16(m, p + 2*(u32)n); if (ch < 33 || ch > 126) break; name[n] = (char)ch; } name[n] = 0; fprintf(stderr, "quest done: %s\n", name); if (on && n) rl_ach_event(name); }
/* Tests: RC_QUESTTEST counts every quest as done when it starts. */
W(0060e560) { u32 s = L32(m, c->esp + 4); f_0060e560_orig(c, m); if (getenv("RC_QUESTTEST")) { CPU keep = *c; c->esp -= 8; W32(m, c->esp + 4, s); W32(m, c->esp, 0); f_00612230(c, m); *c = keep; } }
W(00616bb0) { fprintf(stderr, "the Dark Warlord is dead\n"); if (on) rl_ach_event("DarkWarlord"); f_00616bb0_orig(c, m); }
