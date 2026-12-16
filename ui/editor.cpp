#include "editor.hpp"
#include "catalog.hpp"
#include "../core/session.hpp"
#include <algorithm>
#include <cctype>
#include <new>

namespace openpicalc::ui {
namespace {
bool binary_template(std::string_view name) {
    auto fn=function_named(name);
    return fn && fn->binary;
}

std::string operand(std::string_view value) {
    if (value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.")==std::string::npos)
        return std::string(value);
    return "(" + std::string(value) + ")";
}

int matching_paren(std::string_view text,int pos) {
    const char first=text[pos];
    const int step=first=='(' ? 1 : -1;
    int depth=1;
    for (int i=pos+step;i>=0 && i<int(text.size());i+=step) {
        if (text[i]==first) ++depth;
        else if ((text[i]=='(' || text[i]==')') && --depth==0) return i;
    }
    return -1;
}

// Find the call owning this separator, skipping commas inside nested expressions.
int argument_separator(const std::string& text,int comma) {
    for (int i=comma-1;i>=0;--i) {
        if (text[i]=='(') {
            auto name=function_before(text,i);
            return (binary_template(name) || name=="log") ? i : -1;
        }
        if (text[i]==',') return -1;
        if (text[i]==')') {
            i=matching_paren(text,i);
            if (i<0) return -1;
        }
    }
    return -1;
}

bool empty_function_argument(const std::string& text,int cursor) {
    if (cursor<=0 || cursor>=int(text.size())) return false;
    if (text[cursor]!=')' && text[cursor]!=',') return false;
    if (text[cursor-1]=='(') return !function_before(text,cursor-1).empty();
    return text[cursor-1]==',' && argument_separator(text,cursor-1)>=0;
}

bool single_math_argument(const std::string& text) {
    if (!uses_math_characters(text)) return false;
    for (int i=0;i<int(text.size());++i) {
        if (text[i]=='(') {
            i=matching_paren(text,i);
            if (i<0) return false;
        } else if (text[i]==',' || text[i]==')') return false;
    }
    return true;
}

// Only the field immediately left of the caret may be erased or re-entered.
bool backspace_template(std::string& text,int& cursor,const std::vector<int>& bars) {
    int edge=cursor-1;
    if (text[edge]==',') {
        int open=argument_separator(text,edge);
        if (open<0) return false;
        if (function_before(text,open)=="log") {
            if (edge>open+1 && text[cursor]==')')
                return false; // Empty base only: remove the comma, returning to log(value).
            if (text[cursor]!=')') { cursor=open; return true; }
        }
        if (text.compare(open,3,"(,)")!=0) { cursor=edge; return true; }
        edge=open;
    }
    if (text[edge]!='(' && text[edge]!=')') return false;
    int other=matching_paren(text,edge);
    if (other<0) return false;
    int open=std::min(edge,other), close=std::max(edge,other);
    int start=open, end=close, previous=open;
    bool empty=false;
    bool fraction_field=false;
    for (const auto& span:fraction_spans(text,bars)) {
        if (open!=span.begin && open!=span.bar+1) continue;
        start=span.begin;
        end=span.end-1;
        previous=open==span.begin ? start : span.bar-1;
        empty=end-start==4; // ()/()
        fraction_field=true;
        break;
    }
    if (!fraction_field) {
        if (open>0 && text[open-1]=='^') {
            start=previous=open-1;
            empty=close==open+1;
        } else if (auto name=function_before(text,open); !name.empty()) {
            start=previous=open-int(name.size());
            empty=close==open+1 || ((binary_template(name) || name=="log") && text.compare(open,3,"(,)")==0);
            if (name=="log" && !empty) {
                const int comma=log_separator(text,open,close);
                if (comma>=0) {
                    // The base appears to the left of the value, opposite to source order.
                    cursor=edge==close ? comma : close;
                    return true;
                }
            }
        } else if (close==open+1) {
            empty=true;
        } else return false;
    }
    if (edge==close) cursor=close; // re-enter the field from the right
    else if (empty) {
        text.erase(start,end-start+1);
        cursor=start;
    } else cursor=previous;
    return true;
}
}
std::string_view function_before(std::string_view text,int open) {
    int i=open;
    while (i>0 && (std::isalnum(static_cast<unsigned char>(text[i-1])) || text[i-1]=='_')) --i;
    // A numeric coefficient can precede a template before Enter expands it.
    while (i<open && std::isdigit(static_cast<unsigned char>(text[i]))) ++i;
    auto name=text.substr(i,open-i);
    return function_named(name) ? name : std::string_view{};
}

int log_separator(std::string_view text,int open,int close) {
    if (function_before(text,open)!="log") return -1;
    int comma=-1;
    for (int i=open+1;i<close;++i) {
        if (text[i]=='(') {
            i=matching_paren(text,i);
            if (i<0 || i>=close) return -1;
        } else if (text[i]==',') {
            if (comma>=0) return -1;
            comma=i;
        }
    }
    return comma;
}

std::vector<FractionSpan> fraction_spans(std::string_view text,const std::vector<int>& bars) {
    std::vector<FractionSpan> spans;
    for (int bar:bars) {
        if (bar<1 || bar+1>=int(text.size()) || text.compare(bar-1,3,")/(")!=0) continue;
        int begin=matching_paren(text,bar-1), close=matching_paren(text,bar+1);
        if (begin>=0 && close>=0) spans.push_back({begin,bar,close+1});
    }
    return spans;
}

static bool name_start(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c=='_';
}

size_t math_token_end(std::string_view text,size_t start) {
    auto digit=[&](size_t i) { return i<text.size() && text[i]>='0' && text[i]<='9'; };
    if (start>=text.size()) return text.size();
    size_t i=start;
    if (name_start(text[i])) {
        do { ++i; } while (i<text.size() && (name_start(text[i]) || digit(i)));
        return i;
    }
    if (!digit(i)) return i+1;
    while (digit(i)) ++i;
    if (i<text.size() && text[i]=='.') {
        ++i;
        while (digit(i)) ++i;
    }
    if (i<text.size() && (text[i]=='e' || text[i]=='E')) {
        size_t exponent=i+1;
        if (exponent<text.size() && (text[exponent]=='+' || text[exponent]=='-')) ++exponent;
        if (digit(exponent)) {
            i=exponent;
            while (digit(i)) ++i;
        }
    }
    return i;
}

// Expand numeric coefficients only on submission. Preserve names (x2y),
// scientific notation and offsets of structured fractions in the saved copy.
static Calculation submitted_expression(const std::string& input,const std::vector<int>& bars) {
    Calculation item{input,{},bars};
    size_t i=0;
    while (i<input.size()) {
        const size_t start=i;
        i=math_token_end(input,start);
        if (input[start]<'0' || input[start]>'9' || i==input.size() || !name_start(input[i])) continue;
        if (i==start+1 && input[start]=='0' && (input[i]=='x' || input[i]=='b') &&
            i+1<input.size() && std::isxdigit(static_cast<unsigned char>(input[i+1]))) continue;
        int pos=int(i+item.input.size()-input.size());
        item.input.insert(pos,1,'*');
        for (int& bar:item.fraction_bars) if (bar>=pos) ++bar;
    }
    return item;
}

static std::string evaluation_text(std::string_view input,const std::vector<int>& bars) {
    if (bars.empty()) return std::string(input);
    std::vector<int> opens(input.size()+1), closes(input.size()+1);
    for (auto f:fraction_spans(input,bars)) { ++opens[f.begin]; ++closes[f.end]; }
    std::string text;
    for (size_t i=0;i<=input.size();++i) {
        text.append(closes[i],')'); text.append(opens[i],'(');
        if (i<input.size()) text+=input[i];
    }
    return text;
}

Layout Editor::draft_layout(int width) const {
    auto draft=layout(input,false,32,&fraction_bars,false,width);
    for (auto& mark:draft.marks) {
        if (mark.kind==Mark::dot && !recalled_dots[mark.source]) mark.kind=Mark::times;
    }
    return draft;
}

Editor::SavedDraft Editor::snapshot() const {
    return {recalled_dots,input,fraction_bars,cursor,latest_large,
            latest_large && !error && !result.empty() && !history.empty()};
}

void Editor::remember_edit() {
    auto previous=snapshot();
    if (undo_steps.size()==undo_limit) undo_steps.erase(undo_steps.begin());
    undo_steps.push_back(std::move(previous));
    redo_steps.clear();
}

// Undo and redo must not resume an older answer after deletion or a failed save.
void Editor::invalidate_last_answer() noexcept {
    latest_large=false;
    for (auto* stack:{&undo_steps,&redo_steps}) {
        for (auto& step:*stack) {
            step.resume_answer=false;
            step.latest_large=false;
        }
    }
}

void Editor::reset_draft() {
    selection.reset();
    undo_steps.clear();
    redo_steps.clear();
    recalled_dots.reset();
    input.clear();
    fraction_bars.clear();
    cursor=0;
    latest_large=false;
    result.clear();
    error=false;
}

void Editor::insert_text(const std::string& text,int back,const std::vector<int>& bars,
                         size_t history_prefix) {
    const auto size=input.size()+text.size();
    if (size>limit) { result="Input limit: 128 characters"; error=true; return; }
    if (text.empty()) return;
    // Complete potentially allocating operations before moving any existing slash offsets.
    if (size>input.capacity()) input.reserve(size);
    fraction_bars.reserve(fraction_bars.size()+bars.size());
    remember_edit();
    input.insert(cursor,text);
    // Move the suffix backwards so overlapping offsets keep their original style.
    for (int i=int(size)-1;i>=cursor+int(text.size());--i)
        recalled_dots[i]=recalled_dots[i-int(text.size())];
    for (size_t i=0;i<text.size();++i)
        recalled_dots[cursor+i]=i<history_prefix && text[i]=='*';
    for (int& bar:fraction_bars) if (bar>=cursor) bar+=int(text.size());
    for (int bar:bars) fraction_bars.push_back(cursor+bar);
    cursor+=int(text.size())-back;
    latest_large=false;
    result.clear();
    error=false;
}

void Editor::select_history(size_t index,bool answer) {
    if (index>=history.size()) return;
    const auto& item=history[index];
    const auto& text=answer ? item.answer : item.input;
    selection=HistorySelection{index,answer,0,int(text.size())};
}

void Editor::recall(size_t index,bool answer) {
    if (index>=history.size()) return;
    select_history(index,answer);
    press("Enter");
}

void Editor::insert_selection(const HistorySelection& selected) {
    const auto& item=history[selected.index];
    std::string_view source=selected.answer ? item.answer : item.input;
    int begin=selected.begin(), end=selected.end();
    if ((begin!=0 || end!=int(source.size())) && source.size()<=limit &&
        source.find('(')!=std::string::npos) {
        const std::vector<int> no_bars;
        include_hidden_delimiters(source,selected.answer ? no_bars : item.fraction_bars,begin,end);
    }
    // Reject a long selection before copying it out of worksheet storage.
    if (end-begin>limit) { result="Input limit: 128 characters"; error=true; return; }
    std::string copy(source.substr(begin,end-begin));
    if ((begin!=0 || end!=int(source.size())) && !single_math_argument(copy)) {
        result="Select a complete expression";
        error=true;
        return;
    }
    std::vector<int> bars;
    if (!selected.answer) {
        for (int bar:item.fraction_bars)
            if (bar>=begin && bar<end) bars.push_back(bar-begin);
    }
    if (!restore_fractions(copy,bars)) {
        result="Select a complete expression";
        error=true;
        return;
    }
    if (!input.empty() && !(empty_function_argument(input,cursor) && single_math_argument(copy))) {
        auto wrapped=operand(copy);
        if (wrapped!=copy) for (int& bar:bars) ++bar;
        copy=std::move(wrapped);
    }
    insert_text(copy,0,bars,copy.size());
}
static const char* focus_missing_field(Editor& editor) {
    auto blank=editor.input.find("()");
    int first=blank==std::string::npos ? int(editor.input.size())+1 : int(blank+1);
    const char* message=blank==std::string::npos ? nullptr : "Fill the empty slot";
    for (const auto& field:editor.draft_layout().fields) {
        if (field.begin==field.end && field.begin<=first) {
            // In log(value,base) the base precedes the value on screen. If both are
            // empty, keep the preceding field selected despite its larger text offset.
            if (field.before>field.begin && field.before==first) continue;
            first=field.begin;
            message=field.missing;
        }
    }
    if (message) editor.cursor=first;
    return message;
}

// Both pointer confirmation and keyboard navigation use the same history focus.
bool Editor::history_key(const std::string& key) {
    if (key=="Escape") {
        selection.reset();
        return true;
    }
    if (key=="Up" || key=="Down") {
        int pos=selection ? int(selection->index)*2+selection->answer : int(history.size())*2;
        pos+=key=="Up" ? -1 : 1;
        if (pos>=int(history.size())*2) selection.reset();
        else if (pos>=0) select_history(pos/2,pos%2!=0);
        return true;
    }
    if (key=="Shift+Left" || key=="Shift+Right") {
        if (selection) {
            auto& range=*selection;
            const auto& item=history[range.index];
            int length=int((range.answer ? item.answer : item.input).size());
            if (key=="Shift+Right" && range.anchor==0 && range.focus==length)
                std::swap(range.anchor,range.focus);
            int next=range.focus+(key=="Shift+Left" ? -1 : 1);
            if (next>=0 && next<=length && next!=range.anchor) range.focus=next;
        }
        return true;
    }
    if (!selection) return false;
    const auto selected=*selection;
    selection.reset();
    if (key=="Enter") {
        insert_selection(selected);
        return true;
    }
    if (key!="Del") return false;
    if (selected.index+1==history.size()) {
        invalidate_last_answer();
        if (!error) result.clear();
    }
    history.erase(history.begin()+selected.index);
    return true;
}

void Editor::press(const std::string& key) {
    const bool approximate=key=="Approx";
    if (approximate && !can_approximate()) return;
    if (history_key(key)) return;
    if (key=="Undo" || key=="Redo") {
        auto& from=key=="Undo" ? undo_steps : redo_steps;
        auto& to=key=="Undo" ? redo_steps : undo_steps;
        if (from.empty()) return;
        to.push_back(snapshot());
        auto& previous=from.back();
        if (previous.resume_answer) result=history.back().answer;
        else result.clear();
        recalled_dots=previous.recalled_dots;
        input=std::move(previous.input);
        fraction_bars=std::move(previous.fraction_bars);
        cursor=previous.cursor;
        latest_large=previous.latest_large;
        error=false;
        from.pop_back();
        return;
    }
    if (key == "Enter" || approximate) {
        try {
            if (input.empty()) return;
            if (const char* missing=focus_missing_field(*this)) {
                result=missing;
                error=true;
                return;
            }
            auto item=submitted_expression(input,fraction_bars);
            if (item.input.size()>limit) {
                result="Input limit: 128 characters";
                error=true;
                return;
            }
            item.approximate=approximate;
            auto value=Session::current().evaluate(evaluation_text(item.input,item.fraction_bars),
                approximate ? Session::Evaluation::approximate : Session::Evaluation::standard,
                Session::Syntax::calculator);
            if (value.ok) {
                try {
                    item.answer=value.text;
                    history.push_back(std::move(item));
                } catch (const std::bad_alloc&) {
                    // Giac may have changed variables and history. Never replay the submission.
                    invalidate_last_answer();
                    result=unsaved_notice;
                    error=true;
                    return;
                }
                if (history.size() > history_limit) history.pop_front();
                reset_draft();
                latest_large = true;
            }
            result=std::move(value.text);
            error=!value.ok;
        } catch (const std::bad_alloc&) {
            result=Result::no_memory().text;
            error=true;
        }
        return;
    }
    if (key == "Left" || key == "Right" || key == "Next") {
        // Skipping the empty subscript makes the default visible and undoable.
        if (key!="Left" && cursor>0 && input[cursor-1]==',' && input[cursor]==')') {
            const int open=argument_separator(input,cursor-1);
            if (open>=0 && function_before(input,open)=="log") {
                const auto size=input.size();
                insert_text("10",0,{});
                if (input.size()!=size) cursor=open+1;
                return;
            }
        }
        cursor = draft_layout().move(cursor,key);
        return;
    }
    if (key == "Clear") {
        if (!input.empty()) remember_edit();
        fraction_bars.clear();
        recalled_dots.reset();
        input.clear();
        cursor=0;
    }
    else if (key == "Del") {
        if (!cursor) return;
        // At a field boundary Del may only move the caret.
        auto edited=input;
        int next_cursor=cursor;
        if (!backspace_template(edited,next_cursor,fraction_bars)) edited.erase(--next_cursor,1);
        int removed=int(input.size()-edited.size());
        if (removed) {
            remember_edit();
            input.swap(edited);
            for (int i=next_cursor;i<int(input.size());++i)
                recalled_dots[i]=recalled_dots[i+removed];
            for (size_t i=input.size();i<edited.size();++i) recalled_dots.reset(i);
            auto erased=[&](int bar){return bar>=next_cursor && bar<next_cursor+removed;};
            fraction_bars.erase(std::remove_if(fraction_bars.begin(),fraction_bars.end(),erased),fraction_bars.end());
            for (int& bar:fraction_bars) if (bar>=next_cursor) bar-=removed;
        }
        cursor=next_cursor;
    } else {
        if (key==")" && input[cursor]==')') { ++cursor; return; }
        if ((key==")" || key==",") && input[cursor]==',') {
            int open=argument_separator(input,cursor);
            if (open>=0 && key==",") { ++cursor; return; }
            // The visible closing parenthesis follows the value, before the source comma.
            if (open>=0 && function_before(input,open)=="log") {
                int close=matching_paren(input,open);
                if (close>=0) { cursor=close+1; return; }
            }
        }
        std::string insert = key;
        int back = 0;
        if (key=="logBase") { insert="log(,)"; back=1; }
        else if (binary_template(key) || (key=="(" && binary_template(function_before(input,cursor)))) {
            insert=key=="(" ? "(,)" : key+"(,)"; back=2;
        }
        else if (key == "(") { insert = "()"; back = 1; }
        else if (key == "Frac") { insert = "()/()"; back = 4; }
        else if (key == "Power") { insert = "^()"; back = 1; }
        else if (function_named(key)) {
            insert += "()";
            back = 1;
        }
        size_t history_prefix=0;
        if (input.empty() && latest_large && !error && !result.empty() &&
            (key=="+" || key=="*" || key=="/" || key=="^" || key=="Power")) {
            if (history.back().answer.size()>=limit) {
                result="Input limit: 128 characters"; error=true; return;
            }
            const auto prefix=operand(history.back().answer);
            history_prefix=prefix.size();
            insert=prefix+insert;
        }
        if (key=="Frac") insert_text(insert,back,{2});
        else insert_text(insert,back,{},history_prefix);
        return;
    }
    if (key != "Clear") latest_large = false;
    result.clear();
    error = false;
}
}
