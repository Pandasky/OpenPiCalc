// Host experiment only. Do not link its allocator or history mutation into firmware.
#include "../core/session.hpp"
#include "../ui/editor.hpp"
#include "../ui/input.hpp"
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
enum class Fail { none, next, evaluating, printing, saving, restoring, after };
int successes_left=0;
Fail failure=Fail::none;
}

void* operator new(std::size_t size) {
    if (failure==Fail::next || (failure==Fail::after && successes_left--==0) ||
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

#ifdef OPENPICALC_OOM_TEST
namespace openpicalc::ui {
void* allocate_storage(std::size_t bytes) {
    if (failure==Fail::restoring) {
        failure=Fail::none;
        throw std::bad_alloc();
    }
    // Draft layout also uses this allocator, before Giac records the pair.
    if (failure==Fail::saving && inputs->size()==1 && outputs->size()==1) {
        failure=Fail::next; // Reporting the failed save must not need another allocation.
        throw std::bad_alloc();
    }
    return ::operator new(bytes);
}
void free_storage(void* ptr) noexcept { ::operator delete(ptr); }
}
#endif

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

#ifdef OPENPICALC_OOM_TEST
void fail_layout(const openpicalc::ui::Editor& editor) {
    failure=Fail::next;
    try { openpicalc::ui::compose(editor,720,592); }
    catch (const std::bad_alloc&) {
        require(failure==Fail::none,"unexpected layout allocation failure");
        return;
    }
    require(false,"layout allocation failure was not reached");
}

void check_selection_failure() {
    using namespace openpicalc::ui;
    Editor ed;
    ed.history.emplace_back("(9)/(5)","9/5",std::vector<int>{3});
    for (auto key:{"7","+","Up","Up"}) ed.press(key);
    const std::string key="Shift+Right";
    failure=Fail::next;
    try { ed.press(key); }
    catch (const std::bad_alloc&) {}
    require(std::exchange(failure,Fail::none)==Fail::none && ed.selection &&
            ed.selection->anchor==0 && ed.selection->focus==7 && ed.input=="7+" &&
            ed.cursor==2 && ed.history.size()==1,"failed selection changed focus or draft");
    ed.press(key); // Rebuild the map after the failure.
    failure=Fail::next;
    ed.press(key); // No fresh allocation to reach the last digit.
    require(std::exchange(failure,Fail::none)==Fail::next && ed.selection &&
            ed.selection->begin()==5 && ed.selection->end()==6,"selection map not reused");
    ed.press("Enter");
    require(!ed.error && ed.input=="7+5" && ed.cursor==3 && ed.history.size()==1,
            "retry inserted the wrong fraction field");
    std::puts("PASS history selection allocation failure, retry and reuse");
}

// Interrupt each allocation in the confirmation, with the same deferred Enter
// routing as the device. A retry must never submit the old draft.
void check_recall_failure() {
    using namespace openpicalc::ui;
    enum class Way { touch, keyboard, tap };
    enum class Pick { digit, fraction, sum };
    std::string sum="1/2";
    for (int i=1;i<17;++i) sum+="+1/2";
    int denied=0;
    for (auto way:{Way::touch,Way::keyboard,Way::tap}) {
        const bool physical=way==Way::keyboard;
        const Workspace view=physical ? Workspace{1280,720,true} : Workspace{720,1280,false};
        for (auto pick:{Pick::digit,Pick::fraction,Pick::sum}) for (int n=0;;++n) {
            const bool whole=pick!=Pick::digit;
            Editor ed;
            Keyboard keys;
            Toolbar bar;
            InputRouter route{ed,keys,bar,true};
            if (pick==Pick::sum) {
                ed.history.emplace_back(sum,"17/2");
                ed.press("Up"); ed.press("Up");
            } else if (whole) {
                ed.history.emplace_back("1/3+1/6","1/2");
                ed.press("Up");
            } else {
                ed.history.emplace_back("sqrt(9)+1","4");
                for (auto k:{"7","+","2","Left","Up","Up"}) ed.press(k);
                ed.move_history_edge(Editor::Edge::end,-1);
                ed.move_history_edge(Editor::Edge::end,-1);
                ed.move_history_edge(Editor::Edge::start,1);
                require(ed.selection && ed.selection->begin()==5 && ed.selection->end()==6,"digit setup");
            }
            const auto before=*ed.selection;
            auto sheet=compose(ed,view.width,view.paper_height());
            auto confirm=[&] {
                if (physical) return route.dispatch("Enter",true);
                if (way==Way::touch) {
                    auto b=view.key(5,4,keys.columns());
                    return route.touch_down(view,b.x+b.w/2,b.y+b.h/2).update;
                }
                for (const auto& row:sheet.lines)
                    if (row.selected(ed)) return route.tap(sheet,row.x+1,row.axis);
                return InputUpdate::none;
            };
            successes_left=n;
            failure=Fail::after;
            try {
                auto action=confirm();
                failure=Fail::none;
                require(n>0 && action==InputUpdate::relayout && !ed.error,"uninterrupted confirmation");
                break;
            } catch (const std::bad_alloc&) {
                require(failure==Fail::none,"unexpected failure during selection confirmation");
            }
            ++denied;
            require(ed.selection && ed.selection->index==before.index && ed.selection->answer==before.answer &&
                    ed.selection->anchor==before.anchor && ed.selection->focus==before.focus &&
                    ed.input==(whole ? "" : "7+2") && ed.cursor==(whole ? 0 : 2) &&
                    ed.history.size()==1 && !ed.error && ed.can_undo()==!whole && !ed.can_redo(),
                    "failed insertion lost the selected range or changed the original draft");
            require(route.dispatch("Enter",physical,true)==InputUpdate::relayout && ed.selection,
                    "a hidden selection must survive the recovery input");
            sheet=vertical_sheet(ed,view.width,view.paper_height());
            require(confirm()==InputUpdate::relayout && !ed.error && !ed.selection && ed.history.size()==1 &&
                    ed.input==(pick==Pick::sum ? sum : whole ? "(1)/(2)" : "7+92") &&
                    ed.cursor==(whole ? int(ed.input.size()) : 3) &&
                    ed.fraction_bars==(pick==Pick::fraction ? std::vector<int>{3} : std::vector<int>{}),
                    "retry did not insert the intended range exactly once");
            ed.press("Undo");
            require(ed.input==(whole ? "" : "7+2") && ed.cursor==(whole ? 0 : 2) &&
                    ed.fraction_bars.empty() && ed.can_redo() && ed.history.size()==1,
                    "undo did not restore the draft before the failed insertion");
        }
    }
    std::printf("PASS %d allocation failures during history recall, redraw, retry and Undo\n",denied);
}

void check_delete_undo_failure() {
    using namespace openpicalc::ui;
    auto denied=[](Editor& editor,Fail stage) {
        failure=stage;
        try { editor.press("Undo"); }
        catch (const std::bad_alloc&) {
            require(failure==Fail::none,"unexpected Undo allocation failure");
            return true;
        }
        require(std::exchange(failure,Fail::none)==stage,"Undo swallowed allocation failure");
        return false;
    };

    Editor pending;
    pending.history.emplace_back("7","7");
    for (auto key:{"Frac","1","Next","2","Up"}) pending.press(key);
    failure=Fail::next;
    try { pending.press("Del"); }
    catch (const std::bad_alloc&) {}
    require(std::exchange(failure,Fail::none)==Fail::none && pending.selection &&
            pending.history.size()==1 && pending.input=="(1)/(2)","failed Del lost its target");
    Keyboard keys;
    Toolbar bar;
    InputRouter router{pending,keys,bar};
    for (bool physical:{false,true}) {
        fail_layout(pending);
        require(router.dispatch("Del",physical,true)==InputUpdate::relayout &&
                pending.selection && pending.selection->index==0 && pending.selection->answer &&
                pending.history.size()==1 && pending.history.front().answer=="7" &&
                pending.input=="(1)/(2)" && pending.cursor==6 && !pending.can_redo(),
                "hidden Del must request a redraw without deleting history or the draft");
    }
    require(!compose(pending,720,592).lines.empty(),"redraw before retrying Del");
    require(router.dispatch("Del",false)==InputUpdate::relayout,"visible Del retry");
    require(pending.history.empty() && pending.input=="(1)/(2)","retry deleted the denominator");
    pending.press("Undo");
    require(pending.history.size()==1 && pending.history.front().answer=="7","retry is undoable");

    Editor latest;
    const std::string answer="1"+std::string(80,'0');
    latest.history.emplace_back("10^80",answer);
    latest.result=answer;
    latest.latest_large=true;
    latest.select_history(0,true);
    latest.press("Del");
    std::string{}.swap(latest.result); // Discard the capacity retained by clear().
    for (auto stage:{"Undo result allocation","Undo redo stack allocation"}) {
        require(denied(latest,Fail::next) && latest.history.empty() && latest.result.empty() &&
                !latest.latest_large && latest.can_undo() && !latest.can_redo(),stage);
        latest.result.reserve(answer.size()); // Next attempt reaches the redo stack.
    }
    latest.press("Undo");
    require(latest.history.size()==1 && latest.result==answer && latest.latest_large &&
            !latest.can_undo() && latest.can_redo(),"retry restoring the newest answer");

    // Erasing near the front need not free a slot at the back. Find a real deque growth.
    for (std::size_t n=3;n<=Editor::history_limit;++n) {
        Editor draft;
        draft.history.emplace_back("17","17");
        draft.history.emplace_back("(1)/(3)","0.333333333333",std::vector<int>{3});
        draft.history.back().approximate=true;
        for (std::size_t i=2;i<n;++i) draft.history.emplace_back(std::to_string(i),"0");
        for (auto key:{"Frac","1","Next","2"}) draft.press(key);
        const auto original=draft.history;
        draft.select_history(1,true);
        draft.press("Del");
        const auto deleted=draft.history;
        if (!denied(draft,Fail::restoring)) continue;
        auto matches=[&](const auto& rows) {
            return draft.input=="(1)/(2)" && draft.cursor==6 && draft.fraction_bars==std::vector<int>{3} &&
                   std::equal(rows.begin(),rows.end(),draft.history.begin(),draft.history.end(),
                       [](const Calculation& a,const Calculation& b) {
                           return a.input==b.input && a.answer==b.answer &&
                                  a.approximate==b.approximate && a.fraction_bars==b.fraction_bars;
                       });
        };
        require(matches(deleted) && draft.can_undo() && !draft.can_redo(),"failed Undo changed draft or rows");
        draft.press("Undo");
        require(matches(original) && draft.can_redo(),"retry after deque growth failure");
        draft.press("Redo");
        require(matches(deleted) && !draft.can_redo(),"Redo after retry must delete exactly one row");
        draft.press("Undo");
        draft.press("Undo");
        require(draft.input=="(1)/()" && draft.cursor==5,"draft undo survived failed row restore");
        std::puts("PASS history delete, failed Undo, retry and Redo");
        return;
    }
    require(false,"Undo never reached a worksheet allocation");
}

void check_save_failure(const giac::context* ctx,const char* seed,const std::string& exact,
                        const char* approximate=nullptr) {
    using namespace openpicalc::ui;
    const std::string answer=approximate ? approximate : exact;
    // A long answer allocates on copy. Inline answers reach deque growth first.
    const bool copy=answer.size()>Calculation::Text{}.capacity();
    Editor draft;
    for (auto key:{"16+1","Enter"}) draft.press(key);
    std::size_t rows=1;
    for (;rows<=Editor::history_limit;++rows) {
        require(openpicalc::Session::current().evaluate(seed).ok,"seed assignment");
        giac::history_in(ctx).clear();
        giac::history_out(ctx).clear();
        for (auto key:{"v:=v+","1","Left"}) draft.press(key);
        // Fill the sheet before rejecting a copy. For inline answers wait for deque growth.
        const bool inject=!copy || rows==Editor::history_limit;
        if (inject) failure=Fail::saving;
        draft.press(approximate ? "Approx" : "Enter");
        if (inject) {
            const auto state=std::exchange(failure,Fail::none);
            if (state==Fail::next) break;
            require(state==Fail::saving,"save failure notice attempted another allocation");
        }
        require(!draft.error && draft.history.size()==rows+1,"fill worksheet before save failure");
    }
    require(rows<=Editor::history_limit,"worksheet allocation failure was not reached");
    require(draft.error && draft.result=="Done, not saved" &&
            draft.input=="v:=v+1" && draft.cursor==5 && draft.can_undo(),
            "save failure must distinguish completed evaluation and keep the draft");
    Keyboard keys;
    Toolbar bar;
    InputRouter router{draft,keys,bar};
    for (bool physical:{false,true}) {
        fail_layout(draft);
        require(router.dispatch("Enter",physical,true)==InputUpdate::relayout &&
                draft.error && draft.result==Editor::unsaved_notice && draft.input=="v:=v+1" &&
                draft.cursor==5 && draft.can_undo() && draft.history.size()==rows &&
                inputs->size()==1 && outputs->size()==1,
                "hidden Enter must request a redraw without repeating an assignment");
    }
    for (auto key:{"Up","Del","Undo","Redo","Undo"}) draft.press(key);
    require(draft.error && draft.result==Editor::unsaved_notice && draft.input=="v:=v+1" &&
            draft.cursor==5,"restoring a history row must retain the failed-save warning");
    require(draft.history.size()==rows && draft.history.front().input=="16+1" &&
            draft.history.front().answer=="17" &&
            std::all_of(draft.history.begin()+1,draft.history.end(),[&](const Calculation& row) {
                return row.input=="v:=v+1" && row.answer==answer.c_str() &&
                       row.approximate==(approximate!=nullptr);
            }),"save failure changed previous worksheet rows");
    for (int width:{720,1280}) {
        auto view=compose(draft,width,width==720 ? 592 : 664);
        require(!view.lines.empty() && view.lines.front().kind==RowKind::message,
                "visible save failure after reflow");
    }
    require(inputs->size()==1 && outputs->size()==1,"one Giac pair after save failure and reflow");
    check_value("ans()",answer.c_str());
    draft.press("Undo");
    require(draft.input=="v:=v+" && draft.cursor==5,"undo after save failure");
    draft.press("Undo");
    require(draft.input.empty() && draft.cursor==0 && draft.result.empty() && !draft.latest_large,
            "undo must not resume the previous answer after a failed save");
    draft.press("Redo");
    draft.press("Redo");
    require(draft.input=="v:=v+1" && draft.cursor==5,"redo after save failure");
    for (auto key:{"Clear","v","Enter"})
        require(router.dispatch(key,true)==InputUpdate::relayout,"visible submission after redraw");
    require(!draft.error && draft.input.empty() && draft.result==exact &&
            draft.history.size()==std::min(rows+1,Editor::history_limit) &&
            draft.history.front().input==(rows==Editor::history_limit ? "v:=v+1" : "16+1") &&
            draft.history.back().input=="v",
            "assignment ran once and next worksheet submission succeeded");
    std::printf("PASS %s failure after %s, retained draft, rows and one assignment\n",
                copy ? "answer copy" : "history append",approximate ? "Approx" : "Enter");
}
#endif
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
#ifdef OPENPICALC_OOM_TEST
        check_selection_failure();
        check_recall_failure();
        check_delete_undo_failure();
        check_save_failure(ctx,"v:=10^80","1"+std::string(79,'0')+"1");
        check_save_failure(ctx,"v:=0","1");
        check_save_failure(ctx,"v:=1/2","3/2","1.5");
#endif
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
