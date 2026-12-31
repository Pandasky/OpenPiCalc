#include "editor.hpp"
#include "plain_text.hpp"
#include "catalog.hpp"
#include "../core/session.hpp"
#include "../core/expression_tokens.hpp"
#include <algorithm>
#include <cctype>
#include <new>
#include <type_traits>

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

// A typed sqrt before Frac uses the numerator's '(' as its own opening
// delimiter. There is a visible caret position between the root and Frac.
int shared_radical_end(const std::string& text,int pos,const std::vector<int>& bars) {
    if (pos<4 || text[pos-1]!='t' || text[pos]!='(' || bars.empty() ||
        function_before(text,pos)!="sqrt") return -1;
    for (const auto& span:fraction_spans(text,bars))
        if (span.begin==pos) return span.end;
    return -1;
}

// Only the field immediately left of the caret may be erased or re-entered.
bool backspace_template(std::string& text,int& cursor,const std::vector<int>& bars) {
    int edge=cursor-1;
    if (shared_radical_end(text,cursor,bars)>=0) { cursor-=4; return true; }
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
    // Use the same token boundaries as submission. A coefficient like 1e2
    // ends before sqrt, but x1e2sqrt is one identifier.
    const auto prefix=text.substr(0,open);
    size_t start=0;
    for (size_t end=0;end<prefix.size();) {
        start=end;
        end=math_token_end(prefix,start);
    }
    const auto name=prefix.substr(start);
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

struct TokenBoundary {
    size_t end;
    bool ambiguous_call=false;
};

// Match the integer prefixes in Giac's lexer without converting the value.
// A following name starts a fresh token, just as it does after a decimal.
static TokenBoundary prefixed_integer(std::string_view text,size_t start) {
    if (start+2>=text.size() || text[start]!='0') return {start};
    std::string_view digits;
    switch (text[start+1]) {
        case 'b': digits="01"; break;
        case 'o': digits="01234567"; break;
        case 'x': digits="0123456789abcdefABCDEF"; break;
        default: return {start};
    }
    size_t end=start+2;
    while (end<text.size() && digits.find(text[end])!=digits.npos) ++end;
    if (end==start+2) return {start};
    // Several catalog names start with hexadecimal digits (cos, exp, diff).
    // For 0x2acos(0), both 0x2 * acos(0) and 0x2a * cos(0) are valid.
    // Preserve the complete token until the user supplies a multiplication sign.
    if (text[start+1]=='x' && end<text.size() && name_start(text[end])) {
        size_t last=end+1;
        while (last<text.size() && (name_start(text[last]) || tokens::digit(text,last))) ++last;
        if (last<text.size() && text[last]!='(') return {last};
        size_t boundary=last;
        for (size_t i=start+3;i<=end;++i) {
            if (!function_named(text.substr(i,last-i))) continue;
            if (boundary!=last) return {last,last<text.size()};
            boundary=i;
        }
        return {boundary};
    }
    return {end};
}

static TokenBoundary scan_token(std::string_view text,size_t start) {
    if (start>=text.size()) return {text.size()};
    if (tokens::digit(text,start)) {
        auto integer=prefixed_integer(text,start);
        if (integer.end!=start) return integer;
        return {tokens::decimal(text,start).end};
    }
    if (text[start]=='"' || text[start]=='`') return {tokens::quoted_end(text,start)};
    size_t i=start+1;
    if (name_start(text[start]))
        while (i<text.size() && (name_start(text[i]) || tokens::digit(text,i))) ++i;
    return {i};
}

size_t math_token_end(std::string_view text,size_t start) {
    return scan_token(text,start).end;
}

bool MathLetters::italic_at(size_t offset) {
    if (offset>=text.size() || !std::isalpha(static_cast<unsigned char>(text[offset]))) return false;
    // In a two-argument log the base is drawn before its earlier argument.
    if (offset<begin) begin=end=0;
    if (offset>=end) {
        do {
            begin=end;
            end=math_token_end(text,begin);
            // Keep a pending radix prefix upright before the first digit arrives.
            if (begin+2==text.size() && text[begin]=='0' &&
                std::string_view("xbo").find(text[begin+1])!=text.npos) end=text.size();
        } while (offset>=end);
        const auto word=text.substr(begin,end-begin);
        variable=name_start(text[begin]) && (end==text.size() || text[end]!='(') &&
            !function_named(word) && word!="pi" && word!="true" && word!="false" &&
            word!="undef" && word!="infinity";
    }
    return variable;
}

// A template action supplies the exact function name. Include a visible
// multiplication sign in that same edit only if the boundary would be lost.
static bool needs_product_sign(const std::string& input,size_t at,const std::string& call) {
    if (at<3 || input.rfind("0x",at-3)==input.npos) return false;
    const auto candidate=input.substr(0,at)+call;
    for (size_t start=0;start<at;) {
        const auto token=scan_token(candidate,start);
        if (token.ambiguous_call && token.end>at) return true;
        start=token.end;
    }
    return false;
}

// Expand numeric coefficients only on submission. Preserve names (x2y),
// scientific notation and offsets of structured fractions in the saved copy.
static bool expand_coefficients(const std::string& input,Calculation& item) {
    size_t i=0;
    while (i<input.size()) {
        const size_t start=i;
        const auto token=scan_token(input,start);
        if (token.ambiguous_call) return false;
        i=token.end;
        if (input[start]<'0' || input[start]>'9' || i==input.size() || !name_start(input[i])) continue;
        // Leave malformed binary literals such as 0b2 to Giac as before.
        if (i==start+1 && input[start]=='0' && input[i]=='b' && i+1<input.size() &&
            std::isxdigit(static_cast<unsigned char>(input[i+1]))) continue;
        int pos=int(i+item.input.size()-input.size());
        item.input.insert(pos,1,'*');
        for (int& bar:item.fraction_bars) if (bar>=pos) ++bar;
    }
    return true;
}

// Giac accepts ** as a power. Normalize only the display copy, after building
// the request, so malformed inputs like **** cannot become a valid ^^.
static void display_powers(Calculation& item) {
    if (item.input.find("**")==item.input.npos || !uses_math_characters(item.input)) return;
    for (auto at=item.input.find("**");at!=item.input.npos;at=item.input.find("**",at+1)) {
        item.input.replace(at,2,1,'^');
        for (int& bar:item.fraction_bars) if (bar>int(at)) --bar;
    }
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
    auto draft=layout(input,false,active_math_size,&fraction_bars,false,width);
    for (auto& mark:draft.marks) {
        if (mark.kind==Mark::dot && !recalled_dots[mark.source]) mark.kind=Mark::times;
    }
    return draft;
}

Editor::SavedDraft Editor::snapshot() const {
    return {recalled_dots,input,fraction_bars,cursor,latest_large,
            latest_large && !error && !result.empty() && !history.empty(),
            draft_selection,history_limit,std::nullopt};
}

void Editor::remember_edit() {
    auto previous=snapshot();
    if (undo_steps.size()==undo_limit) {
        // A later Clear can also leave an empty snapshot at the front.
        if (busy()) submission->initial_draft_retained=false;
        undo_steps.erase(undo_steps.begin());
    }
    undo_steps.push_back(std::move(previous));
    redo_steps.clear();
}

// Transfer the row rather than duplicating its potentially large answer.
void Editor::remove_row(size_t index,SavedDraft& undo) {
    static_assert(std::is_nothrow_move_constructible_v<Calculation> &&
                  std::is_nothrow_move_assignable_v<Calculation>);
    undo.row=index;
    undo.removed.emplace(std::move(history[index]));
    history.erase(history.begin()+index);
    if (index==history.size()) {
        latest_large=false;
        if (!error) result.clear();
    }
}

void Editor::restore_edit(bool redo) {
    auto& from=redo ? redo_steps : undo_steps;
    auto& to=redo ? undo_steps : redo_steps;
    if (from.empty()) return;
    auto& previous=from.back();
    // Complete allocations before moving a saved row so a failed Undo can be retried.
    if (previous.resume_answer) {
        const auto& last=previous.removed && previous.row==history.size()
                         ? *previous.removed : history.back();
        result.reserve(last.answer.size());
    }
    to.push_back(snapshot());
    if (previous.removed) {
        try {
            history.emplace_back("","");
        } catch (...) {
            to.pop_back();
            throw;
        }
        auto pos=history.begin()+previous.row;
        std::move_backward(pos,history.end()-1,history.end());
        *pos=std::move(*previous.removed);
        to.back().row=previous.row;
    } else if (previous.row!=history_limit) {
        remove_row(previous.row,to.back());
    }
    // Restoring a history row leaves the draft untouched. In particular, don't
    // hide a warning that an assignment completed but its row was not saved.
    if (previous.row==history_limit || !error) {
        if (previous.resume_answer) result=history.back().answer;
        else result.clear();
        error=false;
    }
    recalled_dots=previous.recalled_dots;
    input=std::move(previous.input);
    fraction_bars=std::move(previous.fraction_bars);
    cursor=previous.cursor;
    draft_selection=previous.range;
    latest_large=previous.latest_large;
    from.pop_back();
}

// After a failed save no snapshot may resume a stale answer.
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
    draft_selection.reset();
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
    int first=draft_selection ? draft_selection->begin() : cursor;
    int last=draft_selection ? draft_selection->end() : cursor;
    const int delta=int(text.size())-(last-first);
    const int end=first==last ? shared_radical_end(input,first,fraction_bars) : -1;
    const int size=int(input.size())+delta+(end>=0 ? 2 : 0);
    if (size>limit) { result="Input limit: 128 characters"; error=true; return; }
    if (text.empty() && first==last) return;
    // Replace as a single edit. Reserve before changing the selection or undo history.
    if (size_t(size)>input.capacity()) input.reserve(size);
    fraction_bars.reserve(fraction_bars.size()+bars.size());
    remember_edit();
    if (end>=0) {
        // Inserting before the fraction now needs a separate pair of radical
        // delimiters. Reserve and undo the whole change as one edit.
        for (int pos:{end,first}) {
            for (int i=int(input.size());i>pos;--i) recalled_dots[i]=recalled_dots[i-1];
            recalled_dots.reset(pos);
            input.insert(pos,1,pos==first ? '(' : ')');
            for (int& bar:fraction_bars) if (bar>=pos) ++bar;
        }
        ++first;
        ++last;
    }
    const int old_size=int(input.size());
    input.replace(first,last-first,text);
    const auto before=recalled_dots;
    for (int i=last;i<old_size;++i) recalled_dots[i+delta]=before[i];
    for (int i=size;i<old_size;++i) recalled_dots.reset(i);
    for (size_t i=0;i<text.size();++i)
        recalled_dots[first+i]=i<history_prefix && text[i]=='*';
    // select_draft never includes a structural fraction bar.
    for (int& bar:fraction_bars) if (bar>=last) bar+=delta;
    for (int bar:bars) fraction_bars.push_back(first+bar);
    draft_selection.reset();
    cursor=first+int(text.size())-back;
    latest_large=false;
    result.clear();
    error=false;
}

bool Editor::select_draft(int anchor,int focus,const Layout& layout) {
    if (selection) return false;
    DraftSelection range{anchor,focus};
    if (range.begin()<0 || range.end()>int(input.size())) return false;
    if (anchor==focus) {
        if (!draft_selection) return false;
        draft_selection.reset();
    } else {
        if (!layout.same_run(range.begin(),range.end())) return false;
        draft_selection=range;
    }
    cursor=focus;
    return true;
}

void Editor::select_history(size_t index,bool answer,bool literal) {
    if (busy() || index>=history.size()) return;
    draft_selection.reset();
    const auto& item=history[index];
    const auto& text=answer ? item.answer : item.input;
    history_marks.reset();
    history_logs.clear();
    selection=HistorySelection{index,answer,0,int(text.size()),literal,literal};
}

// Visually the base comes before the parenthesized value. Keep a slot for
// the invisible comma immediately before the closing parenthesis, so offsets
// outside each log (including its length) are unchanged.
int Editor::history_position(int source) const {
    if (!selection || selection->literal) return source;
    for (const auto& log:history_logs) {
        if (source<log.open || source>=log.close) continue;
        if (source>log.comma) source-=log.comma+1-log.open;
        else source+=log.base_size();
    }
    return source;
}

int Editor::history_source(int position) const {
    if (!selection || selection->literal) return position;
    for (auto it=history_logs.rbegin();it!=history_logs.rend();++it) {
        if (position<it->open || position>=it->close) continue;
        if (position<it->open+it->base_size()) position+=it->comma+1-it->open;
        else position-=it->base_size();
    }
    return position;
}

bool Editor::history_selected(int source) const {
    if (!selection || source<0) return false;
    const int position=history_position(source);
    return position>=selection->begin() && position<selection->end();
}

int Editor::history_focus_source() const {
    if (!selection || selection->index>=history.size()) return -1;
    const auto& answer=history[selection->index].answer;
    const bool start=selection->focus<selection->anchor;
    int pos=start ? selection->begin() : selection->end()-1;
    while (pos>=selection->begin() && pos<selection->end()) {
        const int source=history_source(pos);
        if (selection->answer && answer.size()>limit) {
            if (!plain_text::hidden(answer,source)) return source;
        } else if (!history_marks || (*history_marks)[source]) return source;
        pos+=start ? 1 : -1;
    }
    return -1;
}

// Map a visual selection back to one complete call or one of its fields.
// A base and the visible parentheses together do not form a Giac argument.
bool Editor::LogSpan::project(int& first,int& end,bool literal) const {
    const int name=open-3; // log
    if (end<=name || first>close || (first<=name && end>close)) return true;
    if (literal) return (first>open && end<=comma) || (first>comma && end<=close);
    const int paren=open+base_size();
    if (first>=open && end<=paren) {
        first+=comma+1-open;
        end+=comma+1-open;
    } else if (first>paren && end<=close-1) {
        first-=base_size();
        end-=base_size();
    } else if (first==paren && end==close+1) {
        first=open+1;
        end=comma;
    } else return false;
    return true;
}

std::optional<Editor::Edge> Editor::history_edge() const {
    if (!selection || busy() || selection->index>=history.size()) return {};
    const auto& range=*selection;
    const auto& item=history[range.index];
    const int length=int((range.answer ? item.answer : item.input).size());
    if (range.begin()<0 || range.begin()>=range.end() || range.end()>length) return {};
    // Dragging over all visible symbols may omit hidden template delimiters.
    int first=0, end=length;
    if (history_marks) {
        while (first<range.begin() && !(*history_marks)[history_source(first)]) ++first;
        while (end>range.end() && !(*history_marks)[history_source(end-1)]) --end;
    }
    if (first==range.begin() && end==range.end()) return {};
    return range.focus<range.anchor ? Edge::start : Edge::end;
}

void Editor::move_history_edge(Edge edge,int step) {
    if ((step!=-1 && step!=1) || (edge!=Edge::start && edge!=Edge::end)) return;
    adjust_history_selection(step<0,edge);
}

void Editor::adjust_history_selection(bool left,std::optional<Edge> edge) {
    if (!selection || busy() || selection->index>=history.size()) return;
    auto& range=*selection;
    const auto& item=history[range.index];
    const int length=int((range.answer ? item.answer : item.input).size());
    if (range.begin()<0 || range.begin()>=range.end() || range.end()>length) return;
    if ((edge==Edge::start && left && range.begin()==0) ||
        (edge==Edge::end && !left && range.end()==length)) return;
    const auto* visible=history_highlights();
    const bool plain=range.answer && length>limit;
    auto seek=[&](int pos,int step) {
        while (pos>=0 && pos<length) {
            if (plain ? !plain_text::hidden(item.answer,pos) : !visible || (*visible)[history_source(pos)]) break;
            pos+=step;
        }
        return pos;
    };

    // Work with inclusive visible endpoints. Even a one-digit selection
    // retains its direction, so the opposite arrow can expand it again.
    int first=seek(range.begin(),1), last=seek(range.end()-1,-1);
    if (first>last) return;
    const int start=seek(0,1), finish=seek(length-1,-1);
    const bool whole=first==start && last==finish;
    // Shift+arrows move the active endpoint. Direct controls choose either endpoint.
    const bool move_end=edge ? *edge==Edge::end : (whole ? left : range.anchor<range.focus);
    const int step=left ? -1 : 1;
    if (move_end) last=seek(last+step,step);
    else first=seek(first+step,step);
    if (first<0 || first>last || last>=length) return;
    if (first==start && last==finish) {
        first=0;
        last=length-1;
        range.literal=range.view_literal;
    }
    const int end=plain ? plain_text::next(item.answer,last) : last+1;
    range.anchor=move_end ? first : end;
    range.focus=move_end ? end : first;
}

void Editor::recall(size_t index,bool answer) {
    if (index>=history.size()) return;
    select_history(index,answer);
    press("Enter");
}

// Only an e/E that was part of a number in the source needs both sides.
// A selection can still take digits alone, or shorten a multi-digit exponent.
static bool cuts_exponent(std::string_view source,size_t begin,size_t end) {
    if (source.substr(begin,end-begin).find_first_of("eE")==source.npos) return false;
    for (size_t i=0;i<end;) {
        if (!tokens::digit(source,i)) {
            i=math_token_end(source,i);
            continue;
        }
        // An e inside a hexadecimal integer is a digit, never an exponent.
        if (const auto next=prefixed_integer(source,i).end; next!=i) {
            i=next;
            continue;
        }
        const auto number=tokens::decimal(source,i);
        const auto e=number.exponent;
        if (e>=begin && e<end) {
            const auto from=std::max(i,begin), to=std::min(number.end,end);
            constexpr auto digits="0123456789";
            if (source.substr(from,e-from).find_first_of(digits)==source.npos ||
                source.substr(e+1,to-e-1).find_first_of(digits)==source.npos) return true;
        }
        i=number.end;
    }
    return false;
}

void Editor::insert_selection(const HistorySelection& selected) {
    const auto& item=history[selected.index];
    std::string_view source=selected.answer ? item.answer : item.input;
    int begin=selected.begin(), end=selected.end();
    for (auto it=history_logs.rbegin();it!=history_logs.rend();++it) {
        if (!it->project(begin,end,selected.literal)) {
            result="Select a complete expression";
            error=true;
            return;
        }
    }
    if ((begin!=0 || end!=int(source.size())) && source.size()<=limit &&
        (source.find('(')!=std::string_view::npos || source.find("sqrt")!=std::string_view::npos)) {
        const std::vector<int> no_bars;
        if (!include_hidden_delimiters(source,selected.answer ? no_bars : item.fraction_bars,begin,end)) {
            result="Select a complete expression";
            error=true;
            return;
        }
    }
    // Reject a long selection before copying it out of worksheet storage.
    if (end-begin>limit) { result="Input limit: 128 characters"; error=true; return; }
    std::string copy(source.substr(begin,end-begin));
    if ((begin!=0 || end!=int(source.size())) &&
        (!single_math_argument(copy) || cuts_exponent(source,begin,end) ||
         (selected.answer && source.size()>limit && plain_text::root(source,end-4)))) {
        result="Select a complete expression";
        error=true;
        return;
    }
    std::vector<int> bars;
    if (!selected.answer) {
        for (int bar:item.fraction_bars)
            if (bar>=begin && bar<end) bars.push_back(bar-begin);
    }
    bool as_operand=!input.empty() &&
                    !(empty_function_argument(input,cursor) && single_math_argument(copy));
    if (copy.find('/')!=std::string::npos) {
        int room=limit-int(input.size());
        if (shared_radical_end(input,cursor,fraction_bars)>=0) room-=2;
        // Preserve normal grouping. Only reuse an empty field's own parentheses
        // if a second pair would prevent the source itself from fitting.
        if (as_operand && int(copy.size())+2>room && cursor>0 &&
            input[cursor-1]=='(' && input[cursor]==')' && single_math_argument(copy))
            as_operand=false;
        if (!restore_fractions(copy,bars,room-(as_operand ? 2 : 0))) {
            result="Select a complete expression";
            error=true;
            return;
        }
    }
    if (as_operand) {
        auto wrapped=operand(copy);
        if (wrapped!=copy) for (int& bar:bars) ++bar;
        copy=std::move(wrapped);
    }
    insert_text(copy,0,bars,copy.size());
}
static const char* focus_missing_field(Editor& editor) {
    // Slots are drawn in entry order, including every nested field of
    // the base before the value of log(value,base).
    const auto draft=editor.draft_layout();
    for (const auto& mark:draft.marks) {
        if (mark.kind!=Mark::slot) continue;
        const int pos=mark.source;
        const auto* field=draft.field_at(pos);
        if (field && field->begin==field->end) {
            editor.cursor=pos;
            return field->missing;
        }
        if (pos>0 && pos<int(editor.input.size()) && editor.input[pos-1]=='(' && editor.input[pos]==')') {
            editor.cursor=pos;
            return "Fill the empty slot";
        }
    }
    return nullptr;
}

// Both pointer confirmation and keyboard navigation use the same history focus.
bool Editor::history_key(const std::string& key) {
    if (key=="Escape") {
        selection.reset();
        draft_selection.reset();
        return true;
    }
    if (key=="Up" || key=="Down") {
        if (busy() || (key=="Up" && !selection && recall_failed())) return true;
        int pos=selection ? int(selection->index)*2+selection->answer : int(history.size())*2;
        pos+=key=="Up" ? -1 : 1;
        if (pos>=int(history.size())*2) selection.reset();
        else if (pos>=0) select_history(pos/2,pos%2!=0);
        return true;
    }
    if (key=="SwitchEdge") {
        if (history_edge()) std::swap(selection->anchor,selection->focus);
        return true;
    }
    if (key=="Shift+Left" || key=="Shift+Right") {
        if (selection) {
            adjust_history_selection(key=="Shift+Left");
        } else if (!input.empty()) {
            const int anchor=draft_selection ? draft_selection->anchor : cursor;
            select_draft(anchor,cursor+(key=="Shift+Left" ? -1 : 1),draft_layout());
        }
        return true;
    }
    if (!selection) return false;
    const auto selected=*selection;
    if (key=="Del") {
        remember_edit(); // Keep the selection if allocation fails before the deletion.
        remove_row(selected.index,undo_steps.back());
        selection.reset();
        return true;
    }
    // If insertion throws, retrying Enter must still target this selection,
    // even when a valid draft could otherwise be submitted.
    const bool confirm=key=="Enter";
    if (confirm) insert_selection(selected);
    selection.reset();
    return confirm;
}

std::optional<std::string> Editor::begin_submission(bool approximate) {
    if (busy() || input.empty() || selection) return std::nullopt;
    try {
        draft_selection.reset(); // Submit the entire expression.
        if (const char* missing=focus_missing_field(*this)) {
            result=missing;
            error=true;
            return std::nullopt;
        }
        Calculation item{input,{},fraction_bars};
        if (!expand_coefficients(input,item)) {
            result="Insert a multiplication sign";
            error=true;
            return std::nullopt;
        }
        if (item.input.size()>limit) {
            result="Input limit: 128 characters";
            error=true;
            return std::nullopt;
        }
        item.approximate=approximate;
        auto expression=evaluation_text(item.input,item.fraction_bars);
        display_powers(item);
        // Prepare first. From here on no allocation is needed to park the
        // original draft or restore it on a failed evaluation.
        auto& saved=submission.emplace(std::move(item));
        saved.original.swap(input);
        saved.bars.swap(fraction_bars);
        saved.dots=recalled_dots;
        saved.cursor=cursor;
        saved.undo.swap(undo_steps);
        saved.redo.swap(redo_steps);
        reset_draft();
        return expression;
    } catch (const std::bad_alloc&) {
        result=Result::no_memory().text;
        error=true;
        return std::nullopt;
    }
}

std::string_view Editor::submission_message() const {
    if (!submission) return {};
    return busy() ? std::string_view("Calculating...") : std::string_view(submission->failure);
}

void Editor::restore_submission(bool undoable) {
    auto& saved=*submission;
    if (undoable) remember_edit();
    else {
        undo_steps.swap(saved.undo);
        redo_steps.swap(saved.redo);
    }
    selection.reset();
    draft_selection.reset();
    input.swap(saved.original);
    fraction_bars.swap(saved.bars);
    recalled_dots=saved.dots;
    cursor=saved.cursor;
    result.swap(saved.failure);
    latest_large=false;
    error=true;
    submission.reset();
    if (result==unsaved_notice) invalidate_last_answer();
}

bool Editor::recall_failed() {
    if (!submission || busy()) return false;
    restore_submission(true);
    return true;
}

void Editor::finish_submission(Result value) {
    if (!busy()) return; // A second completion must never append another row.
    auto& saved=*submission;
    const bool edited=!input.empty() || can_undo() || can_redo() || error;
    if (value.ok) {
        try {
            saved.item.answer=value.text;
            history.push_back(std::move(saved.item));
        } catch (const std::bad_alloc&) {
            // Never replay a successful assignment to recover its display.
            value={false,unsaved_notice};
        }
    }
    if (value.ok) {
        const bool can_resume=saved.initial_draft_retained;
        submission.reset();
        if (history.size()>history_limit) history.pop_front();
        if (!can_resume) return; // The initial empty draft is no longer reachable.
        if (!error && input.empty() && !can_undo()) {
            latest_large=true;
            result=std::move(value.text);
        } else if (can_undo() && undo_steps.front().input.empty()) {
            // Undoing the first edit of the next draft should expose the
            // newly computed answer just like typing after completion.
            undo_steps.front().latest_large=true;
            undo_steps.front().resume_answer=true;
        }
        return;
    }
    saved.active=false;
    saved.failure=std::move(value.text);
    if (!edited) restore_submission(false);
    else {
        // Historical undo positions from the submitted expression do not
        // belong to the draft the user has already started.
        saved.undo.clear();
        saved.redo.clear();
    }
}

void Editor::press(const std::string& key) {
    const bool approximate=key=="Approx";
    if (approximate && !can_approximate()) return;
    if (history_key(key)) return;
    if (key=="Undo" || key=="Redo") {
        restore_edit(key=="Redo");
        return;
    }
    if (key == "Enter" || approximate) {
        auto expression=begin_submission(approximate);
        if (!expression) return;
        try {
            finish_submission(Session::current().evaluate(*expression,
                approximate ? Session::Evaluation::approximate : Session::Evaluation::standard,
                Session::Syntax::calculator));
        } catch (const std::bad_alloc&) {
            finish_submission(Result::no_memory());
        }
        return;
    }
    if (key == "Left" || key == "Right" || key == "Next") {
        if (draft_selection) {
            cursor=key=="Left" ? draft_selection->begin() : draft_selection->end();
            draft_selection.reset();
            if (key!="Next") return;
        }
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
        draft_selection.reset();
        fraction_bars.clear();
        recalled_dots.reset();
        input.clear();
        cursor=0;
    }
    else if (key == "Del") {
        if (draft_selection) { insert_text("",0,{}); return; }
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
        if (!draft_selection && key==")" && input[cursor]==')') { ++cursor; return; }
        if (!draft_selection && (key==")" || key==",") && input[cursor]==',') {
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
        else if (binary_template(key) || (key=="(" && binary_template(function_before(input,
                     draft_selection ? draft_selection->begin() : cursor)))) {
            insert=key=="(" ? "(,)" : key+"(,)"; back=2;
        }
        else if (key == "(") { insert = "()"; back = 1; }
        else if (key == "Frac") { insert = "()/()"; back = 4; }
        else if (key == "Power") { insert = "^()"; back = 1; }
        else if (function_named(key)) {
            insert += "()";
            back = 1;
        }
        if (function_named(key) && needs_product_sign(input,
                draft_selection ? draft_selection->begin() : cursor,insert))
            insert.insert(0,1,'*');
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
