#include "session.hpp"
#include <new>
#include <stdexcept>
#include <utility>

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
extern "C" int openpicalc_take_bf_failure(void);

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

Result Session::evaluate(const std::string& expression,Evaluation mode) {
#ifdef OPENPICALC_RAW_GIAC
    if (mode!=Evaluation::standard) return {false,"raw reference only"};
#else
    const giac::context* ctx=nullptr;
    std::size_t input_count=0, output_count=0;
    auto discard_new_history=[&] {
        if (!ctx) return;
        auto& inputs=giac::history_in(ctx);
        auto& outputs=giac::history_out(ctx);
        if (inputs.size()>input_count) inputs.resize(input_count);
        if (outputs.size()>output_count) outputs.resize(output_count);
    };
#endif
    try {
        if (expression.empty() || expression.find('\0') != std::string::npos)
            return {false, "invalid input"};
        // This reserved caseval request returns a binary context pointer.
        if (expression == "caseval contextptr")
            return {false, "reserved Giac request"};
#ifndef OPENPICALC_RAW_GIAC
        // gen.cc exposes this non-evaluating context query. Special commands can
        // return without adding history, so never infer the input from stale entries.
        openpicalc_take_bf_failure();
        ctx=reinterpret_cast<const giac::context*>(caseval("caseval contextptr"));
        input_count=giac::history_in(ctx).size();
        output_count=giac::history_out(ctx).size();
#endif
        const char* raw = caseval(expression.c_str());
#ifndef OPENPICALC_RAW_GIAC
        // Snapshot the change before eviction. At steady state both sizes stay at 32.
        auto& inputs=giac::history_in(ctx);
        auto& outputs=giac::history_out(ctx);
        if (openpicalc_take_bf_failure()) throw std::bad_alloc();
        const bool appended=outputs.size()==output_count+1 && inputs.size()==outputs.size();
#endif
        std::string text(raw ? raw : "no result");
#ifndef OPENPICALC_RAW_GIAC
        if (raw && appended &&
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
        if (mode==Evaluation::approximate) {
            // Use the computed value, so assignments run once and quest() keeps
            // the original input. Never toggle the context's global numeric mode.
            if (!raw || text=="undef" || text.rfind("GIAC_ERROR:",0)==0) {
                discard_new_history();
                return {false,std::move(text)};
            }
            if (!appended) {
                discard_new_history();
                return {false,"No value to approximate"};
            }
            try {
                const auto value=outputs.back();
                auto number=value.evalf(1,ctx);
                if (giac::is_undef(number) || (number.type==giac::_STRNG && number.subtype==-1)) {
                    discard_new_history();
                    return {false,"Approximation failed"};
                }
                auto formatted=number.print(ctx);
                outputs.back()=number;
                text.swap(formatted);
            } catch (const std::runtime_error&) {
                discard_new_history();
                return {false,"Approximation failed"};
            }
        }
        // Finish all allocating work before evicting the oldest successful pair.
        if (openpicalc_take_bf_failure()) throw std::bad_alloc();
        trim_history(inputs);
        trim_history(outputs);
#endif
        const bool ok=raw && text != "undef" && text.rfind("GIAC_ERROR:",0)!=0;
        return {ok, std::move(text)};
    } catch (const std::bad_alloc&) {
#ifndef OPENPICALC_RAW_GIAC
        // caseval appends input before evaluation and output before printing.
        // Only discard additions. Do not replay commands or reset the context.
        discard_new_history();
#endif
        return Result::no_memory();
    }
}
}
