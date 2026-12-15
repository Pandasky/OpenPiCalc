// Host experiment only. Do not link its allocator or history mutation into firmware.
#include "../core/session.hpp"
#include "../ui/editor.hpp"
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

// Count requested bytes still live through ordinary C++ new, not total process RAM.
// No tracking map, I/O or allocation inside the hooks. This test is single-threaded.
namespace {
struct alignas(std::max_align_t) Header { std::size_t bytes; };
std::size_t live=0;
}

void* operator new(std::size_t size) {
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

// Only for the disposable context owned by this test process.
void retain(giac::vecteur& history,std::size_t keep) {
    if (history.size()>keep) history.erase(history.begin(),history.end()-keep);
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
    require(argc==2,"mode: core, editor, release or bounded");
    const std::string mode=argv[1];
    require(mode=="core" || mode=="editor" || mode=="release" || mode=="bounded","unknown mode");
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
    // Both definitions will be older than the retained window.
    check_value("v:=7","7");
    require(session.evaluate("q(t):=v*t+1").ok,"define function");
    check_value("q(3)","22");
    require(giac::history_out(ctx).front().print(ctx)=="7","first answer before trimming");
    std::optional<Editor> editor;
    if (mode!="core") editor.emplace();
    const auto initial=in.size();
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
            require(editor->history.size()==std::min(std::size_t(i),Editor::history_limit),"UI rows");
        } else {
            check_value(test.first.c_str(),test.second.c_str());
        }
        if (mode=="bounded") {
            retain(in,Editor::history_limit);
            retain(out,Editor::history_limit);
        }
        auto count=mode=="bounded" ? std::min(initial+i,Editor::history_limit) : initial+i;
        require(in.size()==count && out.size()==count,"paired histories");
        if (i==100) at100=live;
        if (i==1 || i==32 || i==64 || i%100==0) report(i,"run");
    }
    // Sample at the same point in the 10-question cycle, allowing one extra UI block.
    if (mode=="bounded") require(live<=at100+4096,"unexpected growth after warm-up");
    if (editor) {
        // The oldest visible row can be copied even after the CAS drops prior entries.
        editor->recall(0,false);
        require(editor->input=="diff(x*sin(x),x)","recall oldest UI input");
        editor->press("Undo");
        editor->recall(editor->history.size()-1,true);
        require(editor->input=="5*x","recall most recent UI answer");
        editor->press("Undo");
        editor->history.clear();
        editor->reset_draft();
        report(1000,"clear_ui");
    }
    // Giac imvector::erase moves and clears the tail. With a long prefix
    // some discarded gen objects can remain referenced in unused capacity.
    if (mode=="release") {
        std::fill(in.begin(),in.end()-Editor::history_limit,giac::gen(0));
        std::fill(out.begin(),out.end()-Editor::history_limit,giac::gen(0));
        report(1000,"zero_prefix");
    }
    retain(in,Editor::history_limit);
    retain(out,Editor::history_limit);
    report(1000,"retain_32");
    // erase keeps vector capacity. Rebuild both to measure that separately.
    giac::vecteur(in).swap(in);
    giac::vecteur(out).swap(out);
    report(1000,"compact_32");
    check_value("ans()","5*x");
    check_value("ans(-3)","sin(x)+x*cos(x)");
    // After trimming, absolute indices now start at the oldest retained item.
    check_value("ans(0)","sin(x)+x*cos(x)");
    check_value("quest(0)","diff(x*sin(x),x)");
    check_value("v","7");
    check_value("q(4)","29");
    // A full clear deliberately discards ans(). Does it affect other bindings?
    in.clear();
    out.clear();
    require(!session.evaluate("ans()").ok,"full clear must invalidate ans()");
    check_value("v","7");
    check_value("q(5)","36");
    check_value("1/3+1/6","1/2");
    std::fprintf(stderr,"PASS %s: 1000 results, retention, full clear, variables and function\n",argv[1]);
}
