#pragma once

#include "storage.hpp"
#include <bitset>
#include <string>
#include <string_view>
#include <vector>
#include <utility>
#include <deque>
#include <optional>

namespace openpicalc { struct Result; }

namespace openpicalc::ui {

// Plain arithmetic and function calls understood by the worksheet typesetter.
inline bool uses_math_characters(std::string_view text) {
    return text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.+-*/^()=,")==text.npos;
}

// The draft and newest result share a scale. Earlier history stays one step smaller.
inline constexpr int active_math_size=42;
inline constexpr int history_math_size=36;

// Advances in a 32 px math row, rounded up for small scripts. Keep digits
// tabular and reserve the same space for an entered or recalled product.
constexpr int math_advance(char ch,int height) {
    if (ch<' ' || ch>'~') return (6*height+4)/8; // fallback UI font
    int units=19;
    switch (ch) {
        case '.': case ',': case ':': case ';': case '!': case ' ': units=10; break;
        case '(': case ')': case '[': case ']':
        case 'i': case 'l': case 't': units=13; break;
        case 'r': case 's': case 'c': case 'e': case '/': units=16; break;
        case '+': case '-': case '=': units=21; break;
        case 'm': case 'w': case 'M': case 'W': units=24; break;
    }
    return (units*height+31)/32;
}

// Submission and layout must agree on whether a sign belongs to a number.
size_t math_token_end(std::string_view text,size_t start);

// Resolve style from the original expression, even when display order changes.
// The same cursor handles long answers without a per-character style array.
class MathLetters {
public:
    explicit MathLetters(std::string_view source) : text(source) {}
    bool italic_at(size_t offset);
private:
    std::string_view text;
    size_t begin=0,end=0;
    bool variable=false;
};

struct FractionSpan { int begin,bar,end; };
std::vector<FractionSpan> fraction_spans(std::string_view text,const std::vector<int>& bars);
std::string_view function_before(std::string_view text,int open);
int log_separator(std::string_view text,int open,int close);

struct Layout;
struct Calculation {
    using Text=std::basic_string<char,std::char_traits<char>,StorageAllocator<char>>;
    Text input, answer;
    bool approximate=false; // Presentation metadata, not part of either editable expression.
    std::vector<int> fraction_bars;
    Calculation(std::string_view expression,std::string_view result,const std::vector<int>& bars={})
        : input(expression), answer(result), fraction_bars(bars) {}
};
struct HistorySelection {
    size_t index;
    bool answer;
    int anchor, focus; // Half-open display order, including invisible template positions.
    bool literal=false; // Order in which the range was selected.
    bool view_literal=false; // Current layout may differ after rotation.
    int begin() const { return anchor<focus ? anchor : focus; }
    int end() const { return anchor<focus ? focus : anchor; }
};

struct DraftSelection {
    int anchor, focus; // Half-open character offsets; the caret tracks focus.
    int begin() const { return anchor<focus ? anchor : focus; }
    int end() const { return anchor<focus ? focus : anchor; }
};

struct Editor {
    static constexpr int limit = 128;
    static constexpr size_t history_limit = 100;
    static constexpr char unsaved_notice[] = "Done, not saved";
    static_assert(sizeof(unsaved_notice)-1<=15, "Keep the recovery message in inline string storage");
    std::deque<Calculation,StorageAllocator<Calculation>> history;
    std::optional<HistorySelection> selection;
    std::optional<DraftSelection> draft_selection;
    bool select_draft(int anchor,int focus,const Layout& layout);
    void select_history(size_t index, bool answer,bool literal=false);
    enum class Edge { start, end };
    // A whole item has no active edge until the user starts shrinking it.
    std::optional<Edge> history_edge() const;
    // Move one endpoint by a visible symbol (-1 or +1), keeping at least one selected.
    void move_history_edge(Edge edge,int step);
    // Null for plain selections where every offset is visible.
    const std::bitset<limit>* history_highlights();
    int history_position(int source) const;
    bool history_selected(int source) const;
    int history_focus_source() const;
    bool latest_large = false;
    std::string input;
    std::vector<int> fraction_bars; // Slash offsets inserted by the Frac key.
    int cursor = 0;
    Layout draft_layout(int width=0) const;
    std::string result;
    bool error = false;
    void press(const std::string& key);
    void recall(size_t index, bool answer);
    bool can_approximate() const { return !busy() && !input.empty() && !selection; }
    // The caller owns only the prepared string. All worksheet state stays
    // on the foreground, including the original draft needed for recovery.
    std::optional<std::string> begin_submission(bool approximate);
    void finish_submission(openpicalc::Result value);
    bool busy() const { return submission && submission->active; }
    const Calculation* staged() const { return submission ? &submission->item : nullptr; }
    std::string_view submission_message() const;
    bool recall_failed();
    bool can_undo() const { return !undo_steps.empty(); }
    bool can_redo() const { return !redo_steps.empty(); }
    void reset_draft(); // A successful submission ends the current undo history.

private:
    // Display only. Each bit indexes a '*' copied from history in the ASCII draft.
    std::bitset<limit> recalled_dots;
    struct SavedDraft {
        std::bitset<limit> recalled_dots;
        std::string input;
        std::vector<int> fraction_bars;
        int cursor;
        bool latest_large, resume_answer;
        std::optional<DraftSelection> range;
        // Only a deletion owns a row. Redo needs just the index until it deletes again.
        size_t row=history_limit;
        std::optional<Calculation> removed;
    };
    static constexpr size_t undo_limit = 8;
    std::vector<SavedDraft> undo_steps, redo_steps;
    struct Submission {
        explicit Submission(Calculation&& expression) noexcept : item(std::move(expression)) {}
        Calculation item;
        bool active=true;
        bool initial_draft_retained=true;
        std::string original, failure;
        std::vector<int> bars;
        std::bitset<limit> dots;
        int cursor=0;
        std::vector<SavedDraft> undo, redo;
    };
    std::optional<Submission> submission;
    void restore_submission(bool undoable);
    SavedDraft snapshot() const;
    void remember_edit();
    void remove_row(size_t index,SavedDraft& undo);
    void restore_edit(bool redo);
    void invalidate_last_answer() noexcept;
    std::optional<std::bitset<limit>> history_marks;
    // Only the active selection needs a mapping for log(value,base).
    // Nested calls are stored innermost first, in original source offsets.
    struct LogSpan {
        int open, comma, close;
        int base_size() const { return close-comma-1; }
        bool project(int& first,int& end,bool literal) const;
    };
    std::vector<LogSpan> history_logs;
    int history_source(int position) const;
    void adjust_history_selection(bool left,std::optional<Edge> edge={});
    bool history_key(const std::string& key);
    void insert_selection(const HistorySelection& selected);
    void insert_text(const std::string& text,int back,const std::vector<int>& bars,size_t history_prefix=0);
};

// Layout and hit-testing use the same half-open pixel bounds.
struct Bounds {
    int x,y,w,h;
    bool contains(int px,int py) const { return px>=x && px<x+w && py>=y && py<y+h; }
};

struct Mark {
    enum Kind : unsigned char { letter, dot, times, line, slot };
    Kind kind:7;
    bool italic:1; // Shares the type byte to keep the per-mark storage unchanged.
    char character;
    unsigned char run=0; // Zero identifies structural characters outside editable runs.
    unsigned char hook_left=0; // Rising stroke of a radical: distance to the hook's left edge.
    int x, y, w, h, font_px, source;
    Bounds hook_bounds() const {
        // The rising stroke runs from the bottom of the hook to its top.
        if (!hook_left) return {};
        return {x-hook_left,y+h,hook_left+w+1,1-h};
    }
    Bounds highlight_bounds() const {
        if (hook_left) return hook_bounds();
        return kind==line ? Bounds{x,y-1,w,3} : Bounds{x,y,w,h};
    }
    bool highlightable() const {
        return kind==letter || kind==dot || kind==times || (kind==line && (h==0 || hook_left));
    }
    Mark(Kind k,int x,int y,int w,int h,int font,char c,int offset=-1)
        : kind(k),italic(false),character(c),x(x),y(y),w(w),h(h),font_px(font),source(offset) {}
};

struct Stop { int offset, x, y, height; bool tappable; };
// A template field has its own axis. Offsets refer to the original Giac text.
struct Field {
    int begin, end, before, after, next;
    int x, axis, width, above, below;
    const char* missing;
};
// Coordinates relative to the first math axis. Source ranges are half-open.
struct MathRow {
    int x, top, width, bottom, begin, end;
};
struct Layout {
    std::vector<MathRow,StorageAllocator<MathRow>> rows; // Empty for an ordinary single-line formula.
    bool literal=false; // Template too wide to render in mathematical form.
    int plain_size=0; // Long text is drawn directly from the source, one visible row at a time.
    const MathRow* row_at(int y) const;
    std::vector<Mark,StorageAllocator<Mark>> marks;
    std::vector<Stop,StorageAllocator<Stop>> stops;
    std::vector<Field,StorageAllocator<Field>> fields;
    int width = 0, above = 0, below = 0;
    bool same_run(int begin,int end) const;
    Stop caret(int offset) const;
    const Field* field_at(int offset) const;
    int move(int offset, const std::string& key) const;
    int hit(int x, int y) const;
};

// Convert the history typesetter's fractions into editable Frac fields.
// Keep the source and existing Frac fields if extra delimiters would not fit.
// Returns false if a partial selection cuts through a division.
bool restore_fractions(std::string& text,std::vector<int>& bars,int room);
// Reject a selection that would borrow a numerator's delimiters to close its parent.
bool include_hidden_delimiters(std::string_view text,const std::vector<int>& bars,
                               int& begin,int& end);

// Coordinates are relative to the left edge and the expression's math axis.
Layout layout(std::string_view text, bool result = false, int font_px = active_math_size,
              const std::vector<int>* fraction_bars = nullptr,bool stack_linear = false,
              int max_width=0);
}
