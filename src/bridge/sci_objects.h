// SPDX-License-Identifier: GPL-3.0-or-later
// Looking into the objects of Sierra's scripts. For the two captures of that engine only: after ScummVM's own headers.
#pragma once
#include <vector>
namespace Sci {
struct RdsSciObjects {
    static EngineState &state() { return *g_sci->getEngineState(); }
    static SegManager &seg() { return *state()._segMan; }
    static reg_t global(int n) { return state().variables[VAR_GLOBAL][n]; }
    static bool has(reg_t o, int sel) { reg_t *f; ObjVarRef r; reg_t fun; return sel >= 0 && seg().isObject(o) && lookupSelector(&seg(), o, sel, &r, &fun) == kSelectorVariable; }
    static reg_t prop(reg_t o, const char *name) { const int sel = g_sci->getKernel()->findSelector(name); return has(o, sel) ? readSelector(&seg(), o, sel) : NULL_REG; }
    static int num(reg_t o, const char *name) { return prop(o, name).toSint16(); }
    template <class F> static void each(reg_t collection, F f) {
        if (!seg().isObject(collection)) return; const reg_t l = prop(collection, "elements"); if (!l.getSegment()) return;
        List *list = seg().lookupList(l); if (!list) return;
        int n = 0; for (reg_t at = list->first; !at.isNull() && n < 300; ++n) { Node *q = seg().lookupNode(at, false); if (!q) return; const reg_t next = q->succ; f(q->value); at = next; }
    }
    static std::vector<reg_t> elements(reg_t o) { std::vector<reg_t> v; each(o, [&](reg_t e) { v.push_back(e); }); return v; }
};
} // namespace Sci
