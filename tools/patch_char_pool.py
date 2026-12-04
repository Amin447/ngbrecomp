#!/usr/bin/env python3
# Run after regenerating src/recomp/gen (not in git). sub_00167650 sets up the memory pools once;
# char_pool_extra (src/my_mods.c) grows character pool 0 (0xDB9A04) and shrinks the general pool.
import os, pathlib
NL = chr(10)
g = pathlib.Path(os.path.expanduser("~/ngbrecomp")) / "src/recomp/gen/recomp_0011.c"
s = g.read_text()
DECL = "uint32_t mymod_char_pool_extra(void); void mymod_pool_relocate(void);   /* src/my_mods.c */" + NL
i = s.index("void sub_00167650(void)" + NL + "{")
j = s.index(NL + "}" + NL, i)
body = s[i:j]
if "mymod_char_pool_extra" not in body:
    body = body.replace("    eax = eax + 0x226000;" + NL, "    eax = eax + 0x226000 + mymod_char_pool_extra();" + NL, 1)
    body = body.replace("    eax = eax + 0x173E000;" + NL, "    eax = eax + 0x173E000 - mymod_char_pool_extra();" + NL, 1)
RET = "    MEM32(0xDB9AB4) = eax;" + NL + "    esp += 4; return; /* ret */" + NL
if "mymod_pool_relocate" not in body:   # char_memory: the pools moved above 64 MB
    assert body.count(RET) == 1
    body = body.replace(RET, "    MEM32(0xDB9AB4) = eax;" + NL + "    mymod_pool_relocate();   /* src/my_mods.c: char_memory */" + NL +
                        "    esp += 4; return; /* ret */" + NL)
s = s[:i] + body + s[j:]
s = s.replace("uint32_t mymod_char_pool_extra(void);   /* src/my_mods.c */" + NL, "")
if DECL not in s:
    s = s.replace('#include "recomp_funcs.h"' + NL, '#include "recomp_funcs.h"' + NL + DECL, 1)
s = s.replace("    eax = eax + 0x173E000;" + NL, "    eax = eax + 0x173E000 - mymod_char_pool_extra();" + NL)   # pool reset at 0x0016A9C8 too
# sub_001677B0 (the general pool's tail for modes 1/2) is laid out from the general pool's start with its full
# size (0x173D000 + 0x1000): with the pool moved up by char_pool_extra that ran past the block's end into the
# next allocation (the hang of 2026-11-06 and 2026-12-03). Shrunk by the same amount.
k = s.index("void sub_001677B0(void)" + NL + "{")
m = s.index(NL + "}" + NL, k)
fb = s[k:m]
if "mymod_char_pool_extra" not in fb:
    assert fb.count("    edx = 0x173D000;" + NL) == 1
    fb = fb.replace("    edx = 0x173D000;" + NL, "    edx = 0x173D000 - mymod_char_pool_extra();   /* src/my_mods.c */" + NL)
    s = s[:k] + fb + s[m:]
# char_memory: the general pool's size grows by mymod_general_extra() in all three layouts
s = s.replace("0x173E000 - mymod_char_pool_extra();", "0x173E000 - mymod_char_pool_extra() + mymod_general_extra();")
s = s.replace("0x173D000 - mymod_char_pool_extra();", "0x173D000 - mymod_char_pool_extra() + mymod_general_extra();")
DECL3 = "uint32_t mymod_general_extra(void);   /* src/my_mods.c: char_memory */" + NL
if DECL3 not in s:
    s = s.replace('#include "recomp_funcs.h"' + NL, '#include "recomp_funcs.h"' + NL + DECL3, 1)
g.write_text(s); print("ok", body.count("mymod_char_pool_extra"))

# char_memory: sub_0030E530 allocates the block all the pools live in (size at 0xD21758, from 0x44BA0C); it is
# made bigger before the allocation, and mymod_pool_relocate (above) hands the extra to the character pools.
g2 = pathlib.Path(os.path.expanduser("~/ngbrecomp")) / "src/recomp/gen/recomp_0028.c"
s2 = g2.read_text()
DECL2 = "uint32_t mymod_char_block_extra(void);   /* src/my_mods.c: char_memory */" + NL
k = s2.index("void sub_0030E530(void)" + NL + "{")
m = s2.index(NL + "}" + NL, k)
fb = s2[k:m]
if "mymod_char_block_extra" not in fb:
    A = "    edi = 0xD21754;" + NL
    assert fb.count(A) == 1
    fb = fb.replace(A, A + "    MEM32(0xD21758) += mymod_char_block_extra();   /* src/my_mods.c: char_memory */" + NL)
    s2 = s2[:k] + fb + s2[m:]
if DECL2 not in s2:
    s2 = s2.replace('#include "recomp_funcs.h"' + NL, '#include "recomp_funcs.h"' + NL + DECL2, 1)
g2.write_text(s2); print("ok block", s2.count("mymod_char_block_extra"))
