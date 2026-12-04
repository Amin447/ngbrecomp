#!/usr/bin/env python3
# Run by tools/pipeline.sh after regenerating src/recomp/gen (it is not in git): Auto Block in the hit
# on the player.
"""Auto Block (src/intercept.c): in sub_00018A60 (the hit on the player) and sub_00019999 (a second entry into
its body), the reaction the game picks for Ryu goes through ngb_auto_block_guard(); when that says so, the
reaction is the game's own "guarded" one (0xFFFD: action 0x47, no new move), so an attack his reaction rules
give no guard for -- a knockdown, a grab, a guard breaker -- is guarded too and not turned back into a hit
(loc_00019D09). The other damage route, sub_001E1970, is skipped while it is on.
Grabs that catch Ryu mid-attack skip all that: the grabber links itself to him (its player block +0x6B0/+0x6B1,
+0x6B8 = the held object's index) and sub_000299D0 then forces the held one's move (+0x6B6, sub_0002B6E0).
There ngb_auto_block_grab() lets go of Ryu instead (recomp_0001.c, loc_00029AE5)."""
import os
import pathlib

repo = pathlib.Path(__file__).resolve().parent.parent
g = repo / "src/recomp/gen/recomp_0000.c"
s = g.read_text()
MARK = "patch_auto_block.py"
SET = "    MEM8(esp + 0x17) = LO8(eax);\n"


def body_of(s, name):
    i = s.index("void %s(void)\n{" % name)
    return i, s.index("\n}\n", i)


def after_label(body, label, insert):
    k = body.index("\n%s: ;\n" % label)
    k = body.index(SET, k) + len(SET)
    return body[:k] + insert + body[k:]


SITE_A = ("    if (ngb_auto_block_guard(LO8(eax))) {   /* " + MARK + ": Auto Block, the game's guarded reaction */\n"
          "        ecx = 0xFFFF;\n"
          "        MEM8(esp + 0x17) = 0x47;\n"
          "        goto loc_00018E04;\n"
          "    }\n")
SITE_B = ("    if (ngb_auto_block_guard(LO8(eax))) {   /* " + MARK + ": Auto Block, the game's guarded reaction */\n"
          "        edx = 0xFFFF;\n"
          "        goto loc_00019CE6;\n"
          "    }\n")
DMG_OLD = "    PUSH32(esp, 0x000199F5u); RECOMP_ABI_CALL(0x001E1970u, sub_001E1970); /* call 0x001E1970 */\n"
DMG_NEW = ("    if (ngb_auto_block_on())   /* " + MARK + ": Auto Block, no damage */\n"
           "        eax = 0;\n"
           "    else {\n"
           "    PUSH32(esp, 0x000199F5u); RECOMP_ABI_CALL(0x001E1970u, sub_001E1970); /* call 0x001E1970 */\n"
           "    }\n")

GRAB_OLD = "loc_00029AE5: ;\n"
GRAB_NEW = ("loc_00029AE5: ;\n"
            "    if (ngb_auto_block_grab(ebp, eax))   /* " + MARK + ": Auto Block, a grab on Ryu let go */\n"
            "        goto loc_00029B0E;\n")
g1 = repo / "src/recomp/gen/recomp_0001.c"
s1 = g1.read_text()
if MARK not in s1:
    assert s1.count(GRAB_OLD) == 1
    s1 = s1.replace(GRAB_OLD, GRAB_NEW)
    s1 = s1.replace('#include "recomp_funcs.h"\n', '#include "recomp_funcs.h"\n'
                    "int ngb_auto_block_grab(uint32_t victim, uint32_t holder);   /* src/intercept.c: Auto Block */\n", 1)
    assert "int ngb_auto_block_grab" in s1
    g1.write_text(s1)
print("grab site", s1.count(MARK))

if MARK not in s:
    for name in ("sub_00018A60", "sub_00019999"):
        i, j = body_of(s, name)
        body = s[i:j]
        if "\nloc_00018DEF: ;\n" in body:
            body = after_label(body, "loc_00018DEF", SITE_A)
        assert body.count("\nloc_00019C56: ;\n") == 1, name
        body = after_label(body, "loc_00019C56", SITE_B)
        if DMG_OLD in body:
            assert body.count(DMG_OLD) == 1, name
            body = body.replace(DMG_OLD, DMG_NEW)
        s = s[:i] + body + s[j:]
    s = s.replace('#include "recomp_funcs.h"\n',
                  '#include "recomp_funcs.h"\n'
                  "int ngb_auto_block_guard(uint8_t action);   /* src/intercept.c: Auto Block */\n"
                  "int ngb_auto_block_on(void);\n", 1)
    assert "int ngb_auto_block_guard" in s
    assert s.count(MARK) >= 3, s.count(MARK)
    g.write_text(s)
print("ok", s.count(MARK), "sites")
