#include "session.hpp"
#include <stdexcept>

#ifdef OPENPICALC_RAW_GIAC
// Only the reference executables use the C ABI alone (including the legacy DLL).
extern "C" const char* caseval(const char*);
#else
// Match the pinned Giac objects. No Giac headers escape this translation unit.
#define HAVE_CONFIG_H
#define IN_GIAC
#define GIAC_GENERIC_CONSTANTS
#include "gen.h"
#include "usual.h"
#include "prog.h"

namespace {
using giac::caseval;

// This limits Giac objects, independent of the number of visible worksheet rows.
// Discard after caseval so e.g. ans(-32) can still read the previous 32nd result.
constexpr std::size_t history_limit=32;
void trim_history(giac::vecteur& items) {
    if (items.size()<=history_limit) return;
    auto keep=items.end()-history_limit;
    // imvector::erase only clears moved elements. Release any references that
    // would survive a bulk prefix removal in unused capacity.
    for (auto it=items.begin(); it!=keep; ++it) *it=giac::gen(0);
    items.erase(items.begin(),keep);
}

// Inspect the original tree too: evaluating a call, division or assignment may
// have removed the very operation that makes regrouping inappropriate.
bool polynomial(const giac::gen& value,const giac::context& ctx,unsigned depth=0) {
    using namespace giac;
    if (depth>48) return false; // Bound the extra traversal on embedded stacks.
    if (value.type==_INT_ || value.type==_ZINT) return value.subtype==0;
    if (value.type==_IDNT) {
        const auto name=value._IDNTptr->id_name;
        return name && ctx.tabptr && ctx.tabptr->find(name)==ctx.tabptr->end();
    }
    if (value.type!=_SYMB) return false;
    const auto& leaf=value._SYMBptr->feuille;
    if (value.is_symb_of_sommet(at_neg)) return polynomial(leaf,ctx,depth+1);
    if (leaf.type!=_VECT) return false;
    const auto& args=*leaf._VECTptr;
    if (value.is_symb_of_sommet(at_pow)) {
        return args.size()==2 && args[1].type==_INT_ && args[1].subtype==0 &&
               args[1].val>0 && polynomial(args[0],ctx,depth+1);
    }
    if (!value.is_symb_of_sommet(at_plus) && !value.is_symb_of_sommet(at_prod)) return false;
    for (const auto& arg:args)
        if (!polynomial(arg,ctx,depth+1)) return false;
    return !args.empty();
}
}
#endif

namespace openpicalc {
Session& Session::current() {
    static Session session;
    return session;
}

#ifndef OPENPICALC_RAW_GIAC
Session::Angle Session::angle() const {
    const auto* ctx=reinterpret_cast<const giac::context*>(caseval("caseval contextptr"));
    const int mode=giac::angle_mode(ctx);
    return mode==0 ? Angle::radians : mode==1 ? Angle::degrees : Angle::gradians;
}
void Session::set_angle(Angle unit) {
    const auto* ctx=reinterpret_cast<const giac::context*>(caseval("caseval contextptr"));
    giac::angle_mode(unit==Angle::radians ? 0 : unit==Angle::degrees ? 1 : 2,ctx);
}
#endif

Result Session::evaluate(const std::string& expression) {
    if (expression.empty() || expression.find('\0') != std::string::npos)
        return {false, "invalid input"};
    // This reserved caseval request returns a binary context pointer.
    if (expression == "caseval contextptr")
        return {false, "reserved Giac request"};
#ifndef OPENPICALC_RAW_GIAC
    // gen.cc exposes this non-evaluating context query. Special commands can
    // return without adding history, so never infer the input from stale entries.
    const auto* ctx=reinterpret_cast<const giac::context*>(caseval("caseval contextptr"));
    const auto before=giac::history_out(ctx).size();
#endif
    const char* raw = caseval(expression.c_str());
#ifndef OPENPICALC_RAW_GIAC
    // Snapshot the change before eviction. At steady state both sizes stay at 32.
    auto& inputs=giac::history_in(ctx);
    auto& outputs=giac::history_out(ctx);
    const bool appended=outputs.size()==before+1 && inputs.size()==outputs.size();
    trim_history(inputs);
    trim_history(outputs);
#endif
    if (!raw)
        return {false, "no result"};
    std::string text(raw);
#ifndef OPENPICALC_RAW_GIAC
    if (appended &&
        outputs.back().type==giac::_SYMB && polynomial(inputs.back(),*ctx) &&
        polynomial(outputs.back(),*ctx)) {
        // Operate on the evaluated value, never evaluate the user's input twice.
        // Keep the original history entry and let ans() see the displayed value.
        try {
            const auto grouped=(*giac::at_regrouper)(outputs.back(),ctx);
            if (polynomial(grouped,*ctx) && !giac::is_undef(grouped)) {
                auto formatted=grouped.print(ctx);
                outputs.back()=grouped;
                text.swap(formatted);
            }
        } catch (const std::runtime_error&) {
            // Giac rejected the optional rewrite. Keep the valid original result.
        }
    }
#endif
    // Out-of-window history lookups return a diagnostic string, not an answer.
    return {text != "undef" && text.rfind("GIAC_ERROR:",0)!=0, text};
}
}
