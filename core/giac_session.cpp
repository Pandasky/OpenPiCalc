#include "session.hpp"
#include <new>
#include <stdexcept>
#include <utility>

#ifdef OPENPICALC_RAW_GIAC
// Only the reference executables use the C ABI alone (including the legacy DLL).
extern "C" const char* caseval(const char*);
#else
#include "expression_tokens.hpp"
// Match the pinned Giac objects. No Giac headers escape this translation unit.
#define HAVE_CONFIG_H
#define IN_GIAC
#define GIAC_GENERIC_CONSTANTS
#include "gen.h"
#include "usual.h"
#include "prog.h"
#include "ti89.h"
#include "unary.h"
#include "input_lexer.h"
#include "static_extern.h"
#include <cctype>
extern "C" int openpicalc_take_bf_failure(void);

namespace {
using giac::caseval;

// Giac evaluates each argument once, including nested calls and assignments.
// Native log is ln, and the three-argument form of logb is a discrete logarithm.
giac::gen calculator_log(const giac::gen& arg,const giac::context* ctx) {
    using namespace giac;
    const bool pair=arg.type==_VECT && arg.subtype==_SEQ__VECT;
    if (pair && arg._VECTptr->size()!=2)
        return gensizeerr("log expects a value and optional base");
    const auto& value=pair ? arg._VECTptr->front() : arg;
    const gen base=pair ? arg._VECTptr->back() : gen(10);
    // Check real scalar domains without treating a small positive decimal as zero.
    if (is_exactly_zero(base) || is_one(base) || is_strictly_positive(-base,ctx))
        return gensizeerr("log base must be positive and not 1");
    if (is_exactly_zero(value) || is_strictly_positive(-value,ctx))
        return gensizeerr("log value must be positive");
    gen answer=pair ? _logb(arg,ctx) : giac::log10(value,ctx);
    // Only ask Giac to reduce ratios of logs for small exact inputs. Keep the
    // shorter original form if simplification cannot prove a rational answer.
    auto small=[](const gen& x) {
        return x.type==_INT_ || (x.type==_FRAC && x._FRACptr->num.type==_INT_ &&
                                 x._FRACptr->den.type==_INT_);
    };
    if (answer.type==_SYMB && small(value) && small(base)) {
        const auto reduced=(*at_simplify)(answer,ctx);
        if (small(reduced)) return reduced;
    }
    return answer;
}

// Translate numeric literals and log calls only in the evaluation copy.
// Keep the original spelling in the editable worksheet and all cursor offsets.
std::string calculator_expression(const std::string& input) {
    std::string out;
    auto name_char=[](unsigned char c){ return std::isalnum(c) || c=='_' || c>=128; };
    size_t copied=0;
    for (size_t i=0;i<input.size();) {
        if (input[i]=='"' || input[i]=='`') {
            i=openpicalc::tokens::quoted_end(input,i);
        } else if (input[i]=='/' && i+1<input.size() && (input[i+1]=='/' || input[i+1]=='*')) {
            // A second operator can turn the rest of a worksheet entry into a
            // Giac comment. Reject it before evaluation, including assignments.
            throw std::runtime_error(input[i+1]=='/' ? "Check //" : "Check /*");
        } else if (input[i]=='.' && i+1<input.size() && input[i+1]=='.') {
            i+=2;
        } else if (openpicalc::tokens::digit(input,i) ||
                   (input[i]=='.' && openpicalc::tokens::digit(input,i+1))) {
            const auto number=openpicalc::tokens::decimal(input,i);
            if (number.integer() && input[i]=='0' && number.end>i+1) {
                // Giac can read a leading zero as octal. Keep one digit for
                // zero itself. No machine integer conversion or loss of precision.
                out.append(input,copied,i-copied);
                copied=i+1;
                while (copied+1<number.end && input[copied]=='0') ++copied;
            }
            i=number.end;
        } else if (name_char(input[i])) {
            size_t start=i++;
            while (i<input.size() && name_char(input[i])) ++i;
            if (i-start!=3 || input.compare(start,3,"log")!=0) continue;
            size_t open=input.find_first_not_of(" \t\r\n",i);
            if (open==input.npos || input[open]!='(') continue;
            // Token 1 registers an ordinary unary operator in this pinned Giac.
            // Use a separate lexer name so quest() prints log and native log still means ln.
            static const giac::unary_function_eval op(0,calculator_log,"log");
            static const giac::unary_function_ptr fn(&op);
            static const bool registered=giac::lexer_functions_register(fn,"opclog",1);
            if (!registered) throw std::runtime_error("log registration failed");
            out.append(input,copied,start-copied);
            out+="opclog";
            copied=i;
        } else ++i;
    }
    if (copied) out.append(input,copied,input.npos);
    return out;
}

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

Result Session::evaluate(const std::string& expression,Evaluation mode,Syntax syntax) {
#ifdef OPENPICALC_RAW_GIAC
    if (mode!=Evaluation::standard || syntax!=Syntax::giac) return {false,"raw reference only"};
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
        std::string translated;
        if (syntax==Syntax::calculator) {
            try { translated=calculator_expression(expression); }
            catch (const std::runtime_error& e) { return {false,e.what()}; }
        }
        const char* raw=caseval(translated.empty() ? expression.c_str() : translated.c_str());
        // Snapshot the change before eviction. At steady state both sizes stay at 32.
        auto& inputs=giac::history_in(ctx);
        auto& outputs=giac::history_out(ctx);
        if (openpicalc_take_bf_failure()) throw std::bad_alloc();
        const bool appended=outputs.size()==output_count+1 && inputs.size()==outputs.size();
#else
        const char* raw=caseval(expression.c_str());
#endif
        std::string text(raw ? raw : "no result");
        auto valid_result=[&] { return raw && text!="undef" && text.rfind("GIAC_ERROR:",0)!=0; };
#ifndef OPENPICALC_RAW_GIAC
        // The parser may recover a partial tree such as undef(9) when two
        // calls lack an operator. Do not publish it as a successful answer.
        if (syntax==Syntax::calculator && appended && valid_result() && giac::first_error_line(ctx)) {
            discard_new_history();
            return {false,"Syntax error"};
        }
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
        if (mode==Evaluation::approximate && valid_result()) {
            // Use the computed value, so assignments run once and quest() keeps
            // the original input. Never toggle the context's global numeric mode.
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
        if (openpicalc_take_bf_failure()) throw std::bad_alloc();
#endif
        const bool ok=valid_result();
#ifndef OPENPICALC_RAW_GIAC
        // A failed submission must not replace ans()/quest() or evict a valid pair.
        if (ok) {
            trim_history(inputs);
            trim_history(outputs);
        } else {
            discard_new_history();
        }
#endif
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
