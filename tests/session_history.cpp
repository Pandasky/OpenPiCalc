// Host experiment only. Do not link its allocator or history mutation into firmware.
#include "../core/session.hpp"
#include "../ui/editor.hpp"
#include "../ports/tab5/main/memory_checks.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <new>
#include <optional>
#include <utility>
#include <vector>

#define HAVE_CONFIG_H
#define IN_GIAC
#define GIAC_GENERIC_CONSTANTS
#include "gen.h"
#ifdef OPENPICALC_OOM_TEST
extern "C" int reject_bf_allocation;
#endif

// Count requested bytes still live through ordinary C++ new, not total process RAM.
// No tracking map, I/O or allocation inside the hooks. This test is single-threaded.
namespace {
struct alignas(std::max_align_t) Header { std::size_t bytes; };
std::size_t live=0;
// Deny one real C++ allocation at a selected stage of the host-only test.
const giac::vecteur *inputs=nullptr, *outputs=nullptr;
enum class Fail { none, next, evaluating, printing };
Fail failure=Fail::none;
}

void* operator new(std::size_t size) {
    if (failure==Fail::next ||
        (failure==Fail::evaluating && inputs->size()==33 && outputs->size()==32) ||
        (failure==Fail::printing && inputs->size()==33 && outputs->size()==33)) {
        failure=Fail::none;
        throw std::bad_alloc();
    }
    if (size>std::size_t(-1)-sizeof(Header)) throw std::bad_alloc();
    void* storage=std::malloc(sizeof(Header)+size);
    if (!storage) throw std::bad_alloc();
    Header* header=::new(storage) Header{size};
    live+=size;
    return header+1;
}
void operator delete(void* ptr) noexcept {
    if (!ptr) return;
    Header* h=static_cast<Header*>(ptr)-1;
    live-=h->bytes;
    std::free(h);
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete(void* p,std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void* p,std::size_t) noexcept { ::operator delete(p); }

namespace {
void require(bool ok,const char* msg) {
    if (!ok) {
        std::fprintf(stderr,"FAIL %s\n",msg);
        std::exit(1);
    }
}

void check_value(const char* expression,const char* expected) {
    auto value=openpicalc::Session::current().evaluate(expression);
    if (!value.ok || value.text!=expected)
        std::fprintf(stderr,"%s -> %s (expected %s)\n",expression,value.text.c_str(),expected);
    require(value.ok && value.text==expected,"session state");
}
}

int main(int argc,char** argv) {
    using openpicalc::ui::Editor;
    using openpicalc::Session;
    require(argc==2,"mode: core, editor or oom");
    const std::string mode=argv[1];
    require(mode=="core" || mode=="editor" || mode=="oom","unknown mode");
    std::ifstream input("tests/session_cases.tsv");
    std::vector<std::pair<std::string,std::string>> cases;
    std::string expr,expected;
    while (std::getline(input,expr,'\t') && std::getline(input,expected)) {
        if (!expected.empty() && expected.back()=='\r') expected.pop_back();
        cases.emplace_back(expr,expected);
    }
    require(cases.size()==10,"expected 10 shared cases");

    auto ctx=reinterpret_cast<const giac::context*>(giac::caseval("caseval contextptr"));
    auto& in=giac::history_in(ctx);
    auto& out=giac::history_out(ctx);
    auto& session=Session::current();
    if (mode=="oom") {
        Editor draft;
        int frames=0;
        auto issue=openpicalc::diagnostics::check_memory_recovery(draft,[&]{
            auto view=openpicalc::ui::compose(draft,720,592);
            require(!view.lines.empty(),"recovery worksheet");
            if (!frames) require(view.lines[0].kind==openpicalc::ui::RowKind::message,
                                 "visible error row");
            ++frames;
        });
        require(!issue,issue ? issue : "scanner");
        require(frames==2,"render error and answer");
        std::puts("PASS scanner allocations 1-4, retained fraction, cursor, undo, ans and retry 1/2");
        // Test imvector's transition from inline to dynamic storage.
        giac::vecteur small;
        small.push_back(giac::gen(7));
        failure=Fail::next;
        try { small.reserve(64); require(false,"missing allocation failure"); }
        catch (const std::bad_alloc&) {}
        require(small.size()==1 && small.front()==giac::gen(7),"imvector recovery");
        small.reserve(64);
        require(small.front()==giac::gen(7),"imvector retry");
        std::puts("PASS imvector after failed growth");
        check_value("v:=7","7");
        require(session.evaluate("q(t):=v*t+1").ok,"define function");
        for (int n=1;n<=40;++n) {
            auto text=std::to_string(n);
            check_value(text.c_str(),text.c_str());
        }
        inputs=&in;
        outputs=&out;
        const std::string expr="factor(x^2-1)",number="10^80";
        for (auto stage:{Fail::evaluating,Fail::printing}) {
            failure=stage;
            auto failed=session.evaluate(stage==Fail::evaluating ? expr : number);
            require(failure==Fail::none,"requested failure point was not reached");
            require(!failed.ok && failed.text=="out of memory","memory error result");
            require(in.size()==32 && out.size()==32 && in.front()==giac::gen(9) &&
                    out.front()==giac::gen(9) && in.back()==giac::gen(40) &&
                    out.back()==giac::gen(40),"preserve both ends of full histories");
        }
#ifdef OPENPICALC_OOM_TEST
        reject_bf_allocation=1;
        auto bad_number=session.evaluate(number);
        require(!reject_bf_allocation && !bad_number.ok && bad_number.text=="out of memory",
                "libbf allocation failure");
        require(in.size()==32 && out.size()==32 && out.back()==giac::gen(40),
                "libbf failure did not enter history");
        std::puts("PASS libbf rejected allocation and preserved ans");
#endif
        {
            openpicalc::diagnostics::ScannerFailure refused(0);
            const auto failure=session.evaluate("1/3",Session::Evaluation::approximate);
            require(!failure.ok && failure.text=="out of memory" &&
                    in.size()==32 && out.size()==32 && out.back()==giac::gen(40),
                    "approx scan failure preserves full history");
        }
        check_value("ans()","40");
        auto approximate=session.evaluate("1/3+1/6",Session::Evaluation::approximate);
        require(approximate.ok && approximate.text=="0.5" && in.size()==32 && out.size()==32 &&
                in.back().print(ctx)=="1/3+1/6" && out.back().print(ctx)=="0.5" &&
                in.front()==giac::gen(11) && out.front()==giac::gen(11),
                "approx replaces only the newest output in a full history");
        std::puts("PASS one approximate submission in full history and recovery");
        check_value("1/3 + 1/6","1/2");
        check_value("q(4)","29");
        auto power=session.evaluate(number);
        require(power.ok && power.text=="1"+std::string(80,'0'),"libbf retry");
        check_value("factor(x^2-1)","(x-1)*(x+1)");
        std::puts("PASS evaluation and formatting failures at full 32-pair history, ans, variable and function");
        draft.press("123456789012345678901234567890");
        const auto original=draft.input;
        const auto cursor=draft.cursor;
        failure=Fail::next;
        draft.press("Enter");
        require(failure==Fail::none && draft.error && draft.result=="out of memory" &&
                draft.input==original && draft.cursor==cursor && draft.history.size()==2,
                "editor allocation failure");
        draft.press("Clear");
        draft.press("1/3+1/6");
        draft.press("Enter");
        require(!draft.error && draft.result=="1/2","editor recovered");
        std::puts("PASS draft preparation failure and next calculation");
        const auto start=live;
        for (int i=0;i<256;++i) {
            openpicalc::diagnostics::ScannerFailure fail(i%4);
            auto refused=session.evaluate(expr);
            require(!refused.ok && refused.text=="out of memory","repeated recovery");
        }
        require(live<=start+512,"unbounded C++ allocations in scanner recovery");
        check_value("ans()","1/2");
        std::puts("PASS 256 repeated scanner failures followed by ans()");
        return 0;
    }
    // Both definitions will be older than the retained window.
    check_value("v:=7","7");
    require(session.evaluate("q(t):=v*t+1").ok,"define function");
    check_value("q(3)","22");
    require(giac::history_out(ctx).front().print(ctx)=="7","first answer before trimming");
    std::optional<Editor> editor;
    if (mode!="core") editor.emplace();
    const std::size_t initial=in.size();
    require(initial==3,"warm-up history");
    const auto baseline=live;
    auto report=[&](int n,const char* stage) {
        std::printf("%s,%d,%s,%zu,%zu,%zu,%zu,%zu,%lld\n",mode.c_str(),n,stage,
                    editor?editor->history.size():std::size_t(0),in.size(),out.size(),
                    in.capacity(),out.capacity(),(long long)live-(long long)baseline);
    };
    std::puts("mode,n,stage,ui,in,out,in_capacity,out_capacity,live_delta");
#ifdef IMMEDIATE_VECTOR
    std::fprintf(stderr,"imvector %d, sizeof(gen)=%zu\n",IMMEDIATE_VECTOR,sizeof(giac::gen));
#endif
    report(0,"start");
    std::size_t at100=0;
    for (int i=1;i<=1000;++i) {
        const auto& test=cases[(i-1)%cases.size()];
        if (editor) {
            editor->press(test.first);
            editor->press("Enter");
            require(!editor->error && editor->result==test.second,"editor result");
            require(editor->history.size()==std::size_t(std::min(i,100)),"UI rows");
        } else {
            check_value(test.first.c_str(),test.second.c_str());
        }
        const auto count=std::min<std::size_t>(initial+i,32);
        require(in.size()==count && out.size()==count,"paired histories");
        if (i==100) at100=live;
        if (i==1 || i==29 || i==30 || i==32 || i==64 || i==101 || i%100==0) report(i,"run");
        if (i>=100 && i%100==0)
            require(live<=at100+4096,"unexpected growth after warm-up");
    }
    require(in.front().print(ctx)=="diff(x*sin(x),x)" &&
            out.front().print(ctx)=="sin(x)+x*cos(x)","oldest retained pair is #969");
    if (editor) {
        editor->recall(0,false);
        require(editor->input=="1+1","oldest visible input is #901");
        editor->press("Undo");
        editor->recall(0,true);
        require(editor->input=="2","oldest visible answer is #901");
        editor->press("Undo");
        editor->recall(editor->history.size()-1,true);
        require(editor->input=="5*x","recall most recent UI answer");
        editor->press("Undo");
        editor->history.clear();
        editor->reset_draft();
        report(1000,"clear_ui");
    }
    // Probe both ends directly. Calling ans/quest here would shift the full window.
    for (auto evaluation:{Session::Evaluation::standard,Session::Evaluation::approximate}) {
        for (auto bad:{"0/0","1+*2","ans(-33)"}) {
            require(!session.evaluate(bad,evaluation).ok,"invalid expression was accepted");
            require(in.size()==32 && out.size()==32 &&
                    in.front().print(ctx)=="diff(x*sin(x),x)" &&
                    out.front().print(ctx)=="sin(x)+x*cos(x)" &&
                    in.back().print(ctx)=="2*x+3*x" && out.back().print(ctx)=="5*x",
                    "failed evaluation changed full history");
        }
    }
    // Each new evaluation advances the window, including history queries.
    check_value("ans()","5*x");
    check_value("ans(-3)","sin(x)+x*cos(x)");
    check_value("ans(0)","2");           // #971
    check_value("quest(0)","2*x*3");     // #972
    check_value("ans(-32)","2*x");       // #973
    require(!session.evaluate("ans(-33)").ok,"reject evicted answer");
    require(!session.evaluate("1+*2").ok,"reject malformed expression");
    check_value("v","7");
    check_value("q(4)","29");
    require(in.size()==32 && out.size()==32,"limits after error recovery");
    // A full clear deliberately discards ans(). Does it affect other bindings?
    in.clear();
    out.clear();
    require(!session.evaluate("ans()").ok,"full clear must invalidate ans()");
    check_value("v","7");
    check_value("q(5)","36");
    check_value("1/3+1/6","1/2");
    // The two processes check different queries so neither sees the other's entry.
    in.clear();
    out.clear();
    if (editor) {
        for (auto key:{"16+1","Enter","0/0","Enter"}) editor->press(key);
        require(editor->error && editor->input=="0/0" && editor->cursor==3 &&
                editor->history.size()==1 && editor->history.back().answer=="17",
                "error must keep the editable draft and previous worksheet row");
        check_value("quest()","16+1");
        for (auto key:{"Del","2","Enter"}) editor->press(key);
        require(!editor->error && editor->input.empty() && editor->result=="0" &&
                editor->history.size()==2 && editor->history.back().input=="0/2",
                "corrected draft must append exactly one successful row");
    } else {
        check_value("16+1","17");
        require(!session.evaluate("1+*2").ok,"reject malformed expression after reset");
        check_value("ans()","17");
        check_value("1/3+1/6","1/2");
    }
    std::fprintf(stderr,"PASS %s: 1000 results, retention, full clear, failure recovery, variables and function\n",argv[1]);
}
