/*
 * ut_charge.c -- Essence-Only Charging (Gameplay, #120): Ultimate Techniques charged by essence alone.
 *
 * Holding attack charges an Ultimate Technique. While Ryu is in a charging action (kind 0xB9: the
 * player block's +4, 0x4968B0 for the first player), sub_00023520 counts its frames in 0x5895E4 and
 * raises the charge level, 0x5895E2, each time the count reaches one of two marks (0x5895E6 and 0x5895E8,
 * about 100 and 220 frames, set by sub_00029140); the release then picks the plain attack, the
 * Ultimate Technique or the stronger one by that level (script opcode 0x83 in sub_00016300). Essence
 * absorbed while charging (sub_001E2EB0) raises the level at once and sets the count just past the mark
 * that level would have taken (0x65 or 0xDD). The Hurricane Packs brought the charge by time; before
 * them only essence charged.
 *
 * With the option on, the count's steps of a few frames are taken back each frame, so it never reaches a mark
 * by itself; essence's jumps are left alone, and so is everything else about the charge.
 *
 * Fast UT Charge (a cheat, src/cheats.c 11): a charge held a quarter of a second has its count put on the first
 * mark, one held half a second on the second, as essence does it; sub_00023520 then raises the level itself, with its
 * sound and glow, as far as the weapon allows (it asks sub_00155430). Essence-Only Charging gives way to it.
 */
#define RECOMP_GENERATED_CODE
#include "recomp_funcs.h"

int ngb_pc_setting(int which);   /* src/ingame_menu.c: 33 Essence-Only Charging */
int ngb_cheat(int which);        /* src/cheats.c: 11 Fast UT Charge */
extern uint64_t SDL_GetTicks64(void);

/* Fast UT Charge: while Ryu is in the charging action (0xB9, his player block's +4), the count onto the next
 * mark at 250 and 500 ms held. 1 while it charges. */
static int fast_charge(void)
{
    static uint64_t since;
    uint8_t p = MEM8(0x4B4E50 + 0x27F0);           /* Ryu's player block */
    if (!ngb_cheat(11) || p >= 0x20 || MEM8(0x4968B4 + p * 0xDD0u) != 0xB9) {
        since = 0;
        return 0;
    }
    uint64_t now = SDL_GetTicks64();
    if (!since)
        since = now;
    uint16_t t = MEM16(0x5895E4), first = MEM16(0x5895E6), second = MEM16(0x5895E8);
    if (now - since >= 500 && t > first && t < second)
        MEM16(0x5895E4) = second;
    else if (now - since >= 250 && t < first)
        MEM16(0x5895E4) = first;
    return 1;
}

/* Once a frame (src/cheats.c) */
void ngb_ut_charge_frame(void)
{
    static uint16_t last;
    int fast = fast_charge();
    uint16_t t = MEM16(0x5895E4);
    /* a step of a frame or a few, not essence's jump nor a new charge's 0 */
    if (ngb_pc_setting(33) && !fast && t > last && t - last < 8)
        MEM16(0x5895E4) = t = last;
    last = t;
}
