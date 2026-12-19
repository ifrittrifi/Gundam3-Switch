#!/usr/bin/env python3
"""Patch the generated ppc_context.h: indirect calls go through g3_call_indirect(), which refuses targets outside the
function table (the table slot would be arbitrary guest memory: a null/garbage call is an instruction abort on the Switch)
and reports them via g3_bad_target() (runtime/guest.cpp). Idempotent. Usage: patch_ppc_context.py <dir with ppc_context.h>"""
import sys, pathlib
p = pathlib.Path(sys.argv[1]) / "ppc_context.h"
s = p.read_text()
if "g3_call_indirect" in s:
    sys.exit(0)
old = "#define PPC_CALL_INDIRECT_FUNC(x) (PPC_LOOKUP_FUNC(base, x))(ctx, base)"
assert old in s, "macro not found"
s = s.replace(old, "#define PPC_CALL_INDIRECT_FUNC(x) g3_call_indirect(ctx, base, (uint32_t)(x))")
old2 = "#define PPC_FUNC_PROLOGUE() __builtin_assume(((size_t)base & 0x1F) == 0)"
assert old2 in s, "prologue macro not found"
s = s.replace(old2, "#define PPC_FUNC_PROLOGUE() __builtin_assume(((size_t)base & 0x1F) == 0); g3_fn_enter(__func__)")
s = s.replace("typedef void PPCFunc(", 'extern "C" void g3_fn_enter(const char* name);\ntypedef void PPCFunc(', 1)
s += '''
// --- gundam3-switch patch ---
extern "C" void g3_bad_target(PPCContext& ctx, uint32_t target);
extern "C" void g3_ring_push(uint32_t target, uint32_t lr);
static inline void g3_call_indirect(PPCContext& ctx, uint8_t* base, uint32_t t) {
    g3_ring_push(t, (uint32_t)ctx.lr);
    PPCFunc* f = nullptr;
    if (t >= PPC_CODE_BASE && t < 0x82690000u && !(t & 3)) f = PPC_LOOKUP_FUNC(base, t);
    if (f) f(ctx, base); else g3_bad_target(ctx, t);
}
'''
p.write_text(s)
