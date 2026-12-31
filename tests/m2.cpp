#include "../ui/editor.hpp"
#include "../core/session.hpp"
#include "../ui/caret_blink.hpp"
#include "../ui/input.hpp"
#include "../ui/keyboard.hpp"
#include "../ui/worksheet.hpp"
#include "../ports/tab5/main/display_pages.hpp"
#include "../ports/tab5/main/math_raster.hpp"
#include "../ports/tab5/main/response_probe.hpp"
#include "../ports/tab5/main/editor_checks.hpp"
#include "../ports/tab5/main/memory_workload.hpp"
#include <algorithm>
#include <cstdlib>
#include <initializer_list>
#include <iostream>

using namespace openpicalc::ui;
void check(bool ok,const char* name) {
    if (!ok) { std::cerr<<"FAIL "<<name<<'\n'; std::exit(1); }
    std::cout<<"PASS "<<name<<'\n';
}
void type(Editor& editor,const std::string& text) {
    for (char c:text) editor.press(std::string(1,c));
}
void tap_digit_end(Editor& ed,char ch) {
    auto view=ed.draft_layout();
    for (const auto& m:view.marks) if (m.character==ch) {
        ed.cursor=view.hit(m.x+m.w-2,m.y+m.h/2);
        return;
    }
    std::exit(2);
}
const SheetLine& row(const Worksheet& sheet,RowKind kind,size_t index=0) {
    for (const auto& line:sheet.lines)
        if (line.kind==kind && line.index==index) return line;
    std::cerr<<"Missing worksheet row\n";
    std::exit(2);
}
void history_checks() {
    Editor editor;
    type(editor,"3/6"); editor.press("Enter");
    const auto fresh=compose(editor,1280,300);
    const auto& expr=row(fresh,RowKind::expression);
    const auto& answer=row(fresh,RowKind::answer);
    check(editor.input.empty() && editor.latest_large && editor.history.size()==1,"Enter commits one immutable pair and opens a draft");
    check(expr.x==24 && expr.axis==answer.axis && answer.x+answer.math.width==1256,"short fractions share one axis at opposite margins");
    check(answer.math.marks.back().font_px==active_math_size && expr.math.marks.back().font_px==active_math_size,"newest answer stays large");
    editor.press("Enter"); editor.press("Right");
    check(editor.latest_large && editor.history.size()==1,"empty Enter and navigation preserve display size");
    type(editor,"factor(x^2-1)");
    const auto small=compose(editor,1280,300);
    check(editor.input=="factor(x^2-1)" && row(small,RowKind::answer).math.marks.back().font_px==history_math_size,
          "first new input shrinks previous pair");
    auto superscript=layout("x^2",false,history_math_size);
    check(superscript.marks.back().font_px==28,"compact exponent stays legible");
    editor.press("Clear");
    const auto& restored=row(small,RowKind::expression);
    small.tap(editor,restored.x+2,restored.axis);
    editor.press("Enter");
    check(editor.input=="(3)/(6)" && editor.history.front().answer=="1/2","tap original restores editable copy");
    tap_digit_end(editor,'6'); editor.press("Del"); editor.press("8"); editor.press("Enter");
    check(editor.result=="3/8" && editor.history.front().input=="3/6","recalculation preserves original pair");
    editor.press("*"); editor.press("8"); editor.press("Enter");
    check(editor.result=="3","multiply continues from exact previous answer");
    editor.press("-"); editor.press("3"); editor.press("Enter");
    check(editor.result=="-3","leading minus begins a negative number");
    editor.recall(0,true); type(editor,"^2"); editor.press("Enter");
    check(editor.result=="1/4","copied fraction retains precedence when squared");
    editor.press("Frac"); editor.press("Enter");
    check(editor.error && editor.input=="()/()" && editor.history.size()==5,"incomplete submission retains draft and history");
    editor.press("Clear");
    for (int i=0;i<103;++i) { type(editor,std::to_string(i)); editor.press("Enter"); }
    check(editor.history.size()==100 && editor.history.front().input=="3" && editor.history.back().answer=="102",
          "visible history retains the latest 100 successful pairs");
    auto oldest=compose(editor,1280,300,100000);
    check(row(oldest,RowKind::expression).top==0 && oldest.scroll<100000,"vertical scroll reaches oldest expression and clamps");
    const auto& recall=row(oldest,RowKind::answer);
    oldest.tap(editor,recall.x-12,recall.axis);
    editor.press("Enter");
    check(editor.input=="3","padded historical answer touch target");
    editor.press("Clear");
    editor.press("ans(-33)");
    editor.press("Enter");
    check(editor.error && editor.input=="ans(-33)" && editor.history.size()==100 &&
          editor.history.front().input=="3","expired reference preserves draft and all visible rows");
    editor.press("Clear");
    type(editor,"2*x*3");
    editor.press("Enter");
    check(!editor.error && editor.result=="6*x" && editor.history.front().input=="4",
          "regroup still works after a full CAS window and an out-of-range request");
    Editor wide;
    wide.history.push_back({"10^200",std::string("1")+std::string(200,'0')});
    auto large=compose(wide,1280,300);
    const auto& full=row(large,RowKind::answer);
    int visible=0;
    for (const auto& part:full.math.rows) {
        check(part.begin==visible && part.end>part.begin && part.x+part.width==1232,
              "large answer rows are contiguous and aligned at the right");
        visible=part.end;
    }
    check(visible==201 && full.math.rows.size()==4 && full.math.marks.empty(),
          "all 201 digits are laid out without a glyph allocation per character");
    const auto& tail=full.math.rows.back();
    check(large.tap(wide,1250,full.axis+tail.top+6) && full.selected(wide),
          "select the last row of a large answer");
    full.select_range(wide,full.x+tail.x,full.axis+tail.top+6,
                      full.x+tail.x+math_advance('0',full.math.plain_size)+2,full.axis+tail.top+6);
    wide.press("Enter");
    check(wide.input=="00","copy part of the final row of a large integer");
    wide.press("Clear");
    wide.press("7"); wide.recall(0,true);
    check(wide.error && wide.input=="7" && wide.cursor==1,"oversize recall preserves draft and cursor");

    Editor big;
    for (int n=130;n<230;++n) {
        big.press("10^"+std::to_string(n));
        big.press("Enter");
    }
    check(big.history.size()==100 && big.history.front().answer.size()==131 &&
          big.history.back().answer.size()==230,"100 multi-line answers retain every digit");
    const auto scroll=vertical_sheet(big,1280,300);
    check(scroll.lines.size()==201 && row(scroll,RowKind::answer,0).math.rows.back().end==131 &&
          row(scroll,RowKind::answer,99).math.rows.back().end==230,
          "100 long answers scroll with complete oldest and newest rows");
    big.press("+");
    check(big.error && big.input.empty() && big.history.size()==100,"oversize continuation preserves rows");
    big.recall(0,false);
    big.press("Enter");
    check(!big.error && big.result.size()==131 && big.history.front().input=="10^131",
          "recall an evicted power and re-evaluate after a rejected continuation");
}
void backspace_checks() {
    Editor ed;
    ed.press("3"); ed.press("Power"); ed.press("Del");
    check(ed.input=="3" && ed.cursor==1,"delete a new exponent and keep the base");
    ed.press("Power"); ed.press("2"); ed.press("Del");
    check(ed.input=="3^()" && ed.cursor==3,"delete exponent digit and keep empty field");
    ed.press("Del");
    check(ed.input=="3" && ed.cursor==1,"delete empty exponent on the next independent press");
    ed.press("Clear"); ed.press("Frac"); ed.press("9"); ed.press("Next"); ed.press("4");
    ed.press("Del");
    check(ed.input=="(9)/()" && ed.cursor==5,"first delete leaves caret in empty denominator");
    ed.press("5"); ed.press("Enter");
    check(ed.result=="9/5","replacement denominator evaluates correctly");
    ed.recall(0,false); ed.press("Left"); ed.press("Del"); ed.press("Del");
    check(ed.input=="(9)/()" && ed.cursor==2,"second delete moves to numerator end with the fraction intact");
    ed.press("Del");
    check(ed.input=="()/()" && ed.cursor==1,"last numerator digit leaves the empty fraction intact");
    ed.press("Del");
    check(ed.input.empty() && ed.cursor==0,"delete empty fraction from numerator");
    ed.press("sqrt"); ed.press("Frac"); ed.press("Next"); ed.press("Del");
    check(ed.input=="sqrt()" && ed.cursor==5,"delete empty fraction from denominator inside radical");
    ed.press("3"); ed.press("Power"); ed.press("Del");
    check(ed.input=="sqrt(3)" && ed.cursor==6,"nested exponent removal preserves outer radical");
    ed.press("Clear"); ed.press("Frac"); ed.press("Next"); ed.press("4");
    tap_digit_end(ed,'4'); ed.press("Left"); ed.press("Del"); ed.press("Del");
    check(ed.input=="()/(4)","empty numerator deletion preserves a filled denominator");
    ed.press("Clear"); ed.press("Frac"); ed.press("Del");
    check(ed.input.empty() && ed.cursor==0,"immediately cancel an accidental fraction");
    type(ed,"2*"); ed.press("Frac"); ed.press("Del");
    check(ed.input=="2*" && ed.cursor==2,"cancel a fraction after a product without consuming the left operand");
    ed.press("Frac"); ed.press("9");
    auto fraction=ed.draft_layout();
    for (const auto& mark:fraction.marks) if (mark.kind==Mark::slot)
        ed.cursor=fraction.hit(mark.x+mark.w/2,mark.y+mark.h/2);
    ed.press("Del");
    check(ed.input=="2*(9)/()" && ed.cursor==4,"empty denominator after a product returns to the preceding numerator");
}
std::string letters(const Layout& math) {
    std::string visible;
    for (const auto& m:math.marks) if (m.kind==Mark::letter) visible+=m.character;
    return visible;
}

void operator_display_checks() {
    Editor ed;
    type(ed,"2*x");
    const auto input=ed.draft_layout();
    check(input.marks.at(1).kind==Mark::times && input.marks.at(1).source==1,
          "explicit multiplication uses a cross in the draft");
    ed.press("Enter");
    const auto sheet=compose(ed,1280,300);
    check(row(sheet,RowKind::expression).math.marks.at(1).kind==Mark::dot &&
          row(sheet,RowKind::answer).math.marks.at(1).kind==Mark::dot && ed.result=="2*x",
          "history keeps centered dots and Giac keeps ASCII multiplication");
    ed.press("+");
    auto continued=ed.draft_layout();
    check(ed.input=="(2*x)+" && continued.marks.size()==6 && continued.marks.at(2).kind==Mark::dot,
          "continuing a product adds no operator slot");

    Editor nested;
    nested.press("Frac"); type(nested,"2-");
    const auto fraction=nested.draft_layout();
    int slots=0;
    for (const auto& mark:fraction.marks) if (mark.kind==Mark::slot) ++slots;
    check(slots==1 && fraction.fields.size()==2,"only the empty denominator has a template slot");
    Editor edge;
    edge.press(std::string(64,'1')); edge.press("*");
    const int edge_width=65*math_advance('1',active_math_size);
    const auto exact=edge.draft_layout(edge_width);
    check(exact.rows.empty() && exact.marks.size()==65 && exact.width==edge_width &&
          exact.caret(edge.cursor).x==edge_width,
          "operator at right edge does not wrap an empty slot");
    edge.press("2");
    check(edge.draft_layout(edge_width).rows.size()==2,"real operand triggers wrapping");
}

void product_cursor_checks(const Editor& recalled) {
    const auto sheet=compose(recalled,1280,300);
    const auto& draft=row(sheet,RowKind::draft);
    const auto& sign=draft.math.marks.at(1);
    const int center=draft.x+sign.x+sign.w/2;
    Keyboard keys;
    Editor left=recalled, right=recalled;
    check(sheet.tap(left,center-sign.w/4,draft.axis) && left.cursor==1 &&
          sheet.tap(right,center+sign.w/4,draft.axis) && right.cursor==2,
          "tap either half of multiplication sign to place caret before or after it");
    Editor arrows=recalled;
    arrows.press("Left");
    check(arrows.cursor==right.cursor,"one Left from product end reaches position after sign");
    arrows.press("Left");
    check(arrows.cursor==left.cursor,"second Left reaches position before sign");
    arrows.press("Right");
    check(arrows.cursor==right.cursor,"Right crosses sign in a single step");

    keys.activate(4,2,left); // 3
    check(left.input=="23*x" && left.cursor==2,"insert 3 before sign to extend coefficient");
    left.press("Enter");
    check(left.result=="23*x","Giac evaluates insertion before sign as 23*x");

    keys.activate(4,2,right);
    check(right.input=="2*3x" && right.cursor==3,"insert 3 after sign before x");
    right.press("Enter");
    check(right.result=="6*x" && right.history.back().input=="2*3*x" &&
          right.history.front().answer=="2*x","Giac evaluates insertion after sign as 6*x and preserves source");

    arrows.press("Del");
    check(arrows.input=="2x" && arrows.cursor==1,"Del after sign removes only multiplication");
    arrows.press("Undo");
    check(arrows.input=="2*x" && arrows.cursor==2,"Undo restores sign and caret after it");
    arrows.press("Left"); arrows.press("Del");
    check(arrows.input=="*x" && arrows.cursor==0,"Del before sign removes only coefficient");
    arrows.press("Undo");
    check(arrows.input=="2*x" && arrows.cursor==1,"Undo restores coefficient and caret before sign");
}

void product_recall_checks() {
    Editor ed;
    type(ed,"diff(x^2,x)");
    ed.press("Enter");
    check(ed.result=="2*x","source derivative produces a product answer");
    auto sheet=compose(ed,1280,300);
    const auto& answer=row(sheet,RowKind::answer);
    sheet.tap(ed,answer.x+2,answer.axis);
    ed.press("Enter");
    check(ed.input=="2*x" && ed.draft_layout().marks.at(1).kind==Mark::dot && ed.cursor==3,
          "tap product answer into a blank draft without extra parentheses");
    product_cursor_checks(ed);
    Editor mixed=ed;
    type(mixed,"*3");
    Editor simplified=mixed;
    simplified.press("Enter");
    simplified.press("simplify"); simplified.press("(");
    simplified.recall(simplified.history.size()-1,false);
    simplified.press("Enter");
    check(simplified.result=="6*x","explicit simplify of recalled mixed product returns 6*x");
    mixed.cursor=2;
    mixed.press("Del"); mixed.press("*");
    auto replaced=mixed.draft_layout();
    check(replaced.marks.at(1).kind==Mark::times && replaced.marks.at(3).kind==Mark::times,
          "retyping a recalled dot gives a cross");
    mixed.press("Undo"); mixed.press("Undo");
    mixed.press("Clear"); mixed.press("Undo");
    auto restored=mixed.draft_layout();
    check(mixed.cursor==2 && restored.marks.at(1).kind==Mark::dot && restored.marks.at(3).kind==Mark::times,
          "Undo restores both product styles and the caret");
    mixed.cursor=0;
    mixed.press("Frac");
    auto shifted=mixed.draft_layout();
    check(std::any_of(shifted.marks.begin(),shifted.marks.end(),[](const Mark& m) {
        return m.source==6 && m.kind==Mark::dot;
    }),"template insertion shifts recalled dot");
    mixed.press("Del");
    auto unshifted=mixed.draft_layout();
    check(mixed.input=="2*x*3" && unshifted.marks.at(1).kind==Mark::dot &&
          unshifted.marks.at(3).kind==Mark::times,"template removal preserves mixed multiplication");
    mixed.press("Clear"); type(mixed,"2*x");
    check(mixed.draft_layout().marks.at(1).kind==Mark::times,"Clear removes dot styling");
    mixed.press("Enter"); mixed.press("*");
    auto next=mixed.draft_layout();
    check(mixed.input=="(2*x)*" && next.marks.at(2).kind==Mark::dot && next.marks.at(5).kind==Mark::times,
          "automatic answer continuation distinguishes dot from new multiplication");
    Editor power=ed;
    power.press("Power"); power.press("2"); power.press("Enter");
    check(power.result=="2*x^2","power applies to x at the end of the copied product");
    Editor whole;
    type(whole,"diff(x^2,x)"); whole.press("Enter");
    whole.press("Power"); whole.press("2"); whole.press("Enter");
    check(whole.result=="(2*x)^2","power without recall applies to the entire previous product");
    ed.press("Del"); ed.press("4"); ed.press("Enter");
    check(ed.result=="8" && ed.history.front().answer=="2*x","edit the recalled copy without changing history");
    type(ed,"1/"); ed.recall(0,true);
    check(ed.input=="1/(2*x)","insert a product as one divisor");
    ed.press("Enter"); check(ed.result=="1/(2*x)","Giac keeps the entire recalled divisor");
    ed.press("Clear"); type(ed,"subst(1/"); ed.recall(0,true);
    type(ed,",x,3)"); ed.press("Enter");
    check(ed.result=="1/6","evaluate using the entire recalled divisor");
}

void argument_recall_checks() {
    Editor ed;
    type(ed,"diff(x^2,x)"); ed.press("Enter");
    ed.press("diff"); ed.recall(0,true);
    check(ed.input=="diff(2*x,)" && ed.cursor==8 && ed.result.empty() && ed.history.size()==1,
          "history product fills an empty function argument with the caret after x");
    ed.press("Undo");
    check(ed.input=="diff(,)" && ed.cursor==5,"undo restores the empty derivative argument");
    ed.recall(0,true); ed.press("Next"); ed.press("x"); ed.press("Enter");
    check(ed.result=="2","Giac differentiates the recalled product");
    ed.press("diff"); ed.recall(0,true); ed.press("Power"); ed.press("2");
    ed.press("Next"); ed.press("Next"); ed.press("x"); ed.press("Enter");
    check(ed.history.back().input=="diff(2*x^(2),x)" && (ed.result=="2*2*x" || ed.result=="4*x"),
          "a power typed after recalled 2*x attaches to x inside the argument");

    Editor nested;
    type(nested,"9/12"); nested.press("Enter");
    nested.press("factor"); nested.press("sqrt"); nested.recall(0,true);
    check(nested.input=="factor(sqrt((3)/(4)))" && nested.fraction_bars.size()==1 &&
          nested.input[nested.fraction_bars.front()]=='/',"nested argument uses the restored fraction bar");
    tap_digit_end(nested,'4'); nested.press("Del"); nested.press("3"); nested.press("Enter");
    check(nested.result=="1","correct denominator inside recalled radical and evaluate");

    Editor original;
    type(original,"diff(x^2,x)"); original.press("Enter");
    original.press("factor"); original.recall(0,false);
    check(original.input=="factor(diff(x^2,x))","inner function comma still belongs to one recalled argument");
    original.press("Enter"); check(original.result=="2*x","evaluate the nested function from history");
    original.press("factor"); original.press("1"); original.press("/"); original.recall(0,true);
    check(original.input=="factor(1/(2*x))","keep grouping when appending a divisor inside a nonempty argument");
    Editor sequence;
    sequence.history.push_back({"1,2","1,2",{}});
    sequence.press("factor"); sequence.recall(0,false);
    check(sequence.input=="factor((1,2))","top-level comma cannot introduce a second argument");

    Editor variable;
    type(variable,"x^2"); variable.press("Enter");
    variable.press("diff"); variable.press("Next"); variable.recall(0,true);
    check(variable.input=="diff(,x^2)" && variable.cursor==9,"second derivative slot accepts a complete expression for editing");
    variable.press("Undo"); variable.press("x"); variable.press("Enter");
    check(variable.error && variable.cursor==5,"other empty derivative field still receives focus");
}

void history_hit_checks() {
    Editor ed;
    type(ed,"2*x"); ed.press("Enter"); type(ed,"1/");
    auto sheet=compose(ed,1280,300);
    const auto& answer=row(sheet,RowKind::answer);
    const auto& original=row(sheet,RowKind::expression);
    check(original.axis==answer.axis && sheet.row_at(40,answer.axis)==&original &&
          sheet.row_at(1200,original.axis)==&answer,"same-row hits distinguish original and answer");
    check(!sheet.tap(ed,640,answer.axis) && ed.input=="1/" && ed.cursor==2,
          "empty space between same-row items preserves the draft");
    check(sheet.tap(ed,answer.x-12,answer.axis) && answer.selected(ed) && ed.input=="1/",
          "first tap selects the visible history row");
    check(sheet.tap(ed,answer.x-12,answer.axis) && ed.input=="1/(2*x)",
          "tap just left of the visible answer inserts the whole divisor");
    ed.press("Undo");
    check(ed.input=="1/" && ed.cursor==2 && ed.history.size()==1,
          "undo a recalled product without changing its history");
    auto retained=vertical_sheet(ed,1280,300);
    const auto& first=row(retained,RowKind::expression);
    check(retained.tap(ed,first.x+first.math.width+10,first.axis) && first.selected(ed),
          "first tap selects the visible history row");
    check(retained.tap(ed,first.x+first.math.width+10,first.axis) && ed.input=="1/(2*x)",
          "tap the padded right edge of an original in the retained sheet");

    Editor wide;
    wide.history.push_back({"1",std::string(85,'4'),{}});
    auto wrapped=compose(wide,1280,300);
    const auto& wide_answer=row(wrapped,RowKind::answer);
    check(wide_answer.math.rows.size()==2,"compact answer needs two rows in landscape");
    const auto& tail=wide_answer.math.rows.back();
    const int y=wide_answer.axis+tail.top+5;
    check(!wrapped.tap(wide,30,y) && wide.input.empty(),
          "empty space before the short final row ignores taps");
    check(wrapped.tap(wide,1255,y) && wide_answer.selected(wide) && wide.input.empty(),
          "tap on the continuation selects the whole answer");
    check(wrapped.tap(wide,1255,y) && wide.input==std::string(85,'4'),
          "confirm on a continuation to recall the full answer");
}

void draft_undo_checks() {
    Editor ed;
    Keyboard keys;
    auto undo=[&] { keys.apply("Undo",ed); };
    check(std::string(Keyboard::tab_label(3))=="Undo","Undo is on the permanent keyboard strip");
    check(!keys.apply("Undo",ed),"unavailable Undo ignores a tap");
    for (auto key:{"Frac","1","2","Next","3","4","5"}) ed.press(key);
    int caret=ed.cursor;
    auto bars=ed.fraction_bars;
    keys.activate(3,4,ed); undo();
    check(ed.input=="(12)/(345)" && ed.cursor==caret && ed.fraction_bars==bars &&
          ed.draft_layout().caret(ed.cursor).y>0,"Clear and Undo restore fraction, denominator and caret");
    Editor submit_restored=ed;
    submit_restored.press("Enter");
    check(submit_restored.result=="4/115" && !submit_restored.can_undo(),
          "submit restored fraction as an exact result and end its draft");
    ed.press("Left"); ed.press("Del"); undo();
    check(ed.input=="(12)/(345)" && ed.cursor==caret-1,"undo mid-field deletion restores its insertion point");
    ed.press("Next"); keys.select("ABC"); keys.select("123 + -"); undo();
    check(ed.input=="(12)/(34)" && ed.cursor==caret-1,"field navigation and tab changes consume no undo steps");
    ed.press("Enter"); undo();
    check(ed.history.size()==1 && ed.result=="6/17" && ed.input.empty(),"successful Enter starts a new undo history");

    ed.press("Power"); undo();
    check(ed.input.empty() && ed.latest_large && ed.result=="6/17","undo to the just-computed answer");
    ed.press("*"); ed.press("1"); ed.press("Enter");
    check(ed.result=="6/17","operator continuation after undo still uses the exact previous answer");

    Editor nested;
    for(auto key:{"sqrt","Frac","Next","Del"}) nested.press(key);
    nested.press("Undo");
    check(nested.input=="sqrt(()/())" && nested.fraction_bars.size()==1 &&
          nested.draft_layout().caret(nested.cursor).y>0,"undo removal restores inner fraction in its denominator");
    nested.press("Enter"); nested.press("Undo");
    check(nested.input=="sqrt()" && nested.cursor==5,"failed Enter and navigation do not consume an edit");

    Editor linear;
    type(linear,"9/5"); linear.press("Clear"); linear.press("Clear"); linear.press("Undo");
    check(linear.input=="9/5" && linear.fraction_bars.empty() && letters(linear.draft_layout())=="9/5",
          "undo preserves a linear slash and ignores empty Clear");

    Editor insertion;
    type(insertion,"9/5"); insertion.press("Enter");
    for (auto key:{"Frac","1","Next"}) insertion.press(key);
    const auto old_bars=insertion.fraction_bars;
    const int old_cursor=insertion.cursor;
    insertion.recall(0,true);
    check(insertion.fraction_bars.size()==2,"recall inside a denominator inserts a nested fraction");
    insertion.press("Undo");
    check(insertion.input=="(1)/()" && insertion.fraction_bars==old_bars && insertion.cursor==old_cursor,
          "undo nested recall restores original bar and empty denominator focus");

    Editor finite;
    type(finite,"1234567890");
    for(int i=0;i<9;++i) finite.press("Undo");
    check(finite.input=="12" && finite.cursor==2,"only the last eight draft edits can be undone");
    finite.press("7"); finite.press("Undo");
    check(finite.input=="12","new edits after undo start from the restored draft");

    Editor full;
    full.press(std::string(Editor::limit,'1')); full.press("2"); full.press("Undo");
    check(full.input.empty() && !full.error,"rejected oversized input does not displace an undo step");

    Editor moves;
    for(auto key:{"Frac","9","Next","Del","Undo"}) moves.press(key);
    check(moves.input=="()/()" && moves.cursor==1,"Del moving to the numerator consumes no undo step");
    Editor delimiters;
    type(delimiters,"diff(x,"); delimiters.press("Undo");
    check(delimiters.input=="diff(,)" && delimiters.cursor==5,"overtype of a template comma consumes no undo step");
}

void division_checks() {
    Editor ed;
    type(ed,"9/5");
    auto draft=ed.draft_layout();
    check(letters(draft)=="9/5" && draft.caret(3).y==0,"typed slash is visible on the baseline");
    ed.press("Del");
    check(letters(ed.draft_layout())=="9/" && ed.draft_layout().marks.size()==2,"incomplete linear division has no placeholder");
    ed.press("Del");
    check(ed.input=="9" && ed.cursor==1,"second delete removes the slash");
    ed.press("Clear"); type(ed,"9/12"); ed.press("Enter");
    auto sheet=compose(ed,1280,300);
    auto& input=row(sheet,RowKind::expression).math;
    auto& answer=row(sheet,RowKind::answer).math;
    check(ed.result=="3/4" && input.caret(0).y<0 && input.caret(2).y>0 &&
          answer.caret(0).y<0 && answer.caret(2).y>0,"Enter stacks original 9/12 and exact result 3/4");
    ed.recall(0,false);
    check(ed.input=="(9)/(12)" && ed.draft_layout().caret(ed.cursor).y==0,"recalled fraction has editable fields and baseline caret");
    type(ed,"+1"); ed.press("Enter");
    check(ed.result=="7/4","continue outside recalled original fraction");
    ed.recall(0,true);
    auto recalled=ed.draft_layout();
    check(letters(recalled)=="34" && ed.fraction_bars.size()==1 &&
          recalled.caret(ed.cursor).y==0 && recalled.caret(ed.cursor).x==recalled.width,
          "recalled answer shows just the stacked digits with caret at its right edge");
    Editor continued=ed;
    type(continued,"+1"); continued.press("Enter");
    check(continued.result=="7/4","add to standalone recalled fraction");
    for (const char* key:{"^","Power"}) {
        Editor squared=ed;
        squared.press(key); squared.press("2"); squared.press("Enter");
        check(squared.result=="9/16","power applies to the whole recalled fraction");
    }
    Editor divisor;
    divisor.history=ed.history;
    type(divisor,"2/"); divisor.recall(0,true); divisor.press("Enter");
    check(divisor.result=="8/3","inserting a recalled fraction as divisor preserves precedence");
    tap_digit_end(ed,'4'); ed.press("Del"); ed.press("5"); ed.press("Enter");
    check(ed.result=="3/5","edit denominator of recalled exact answer");
    ed.press("Clear"); type(ed,"(9)/(5)");
    check(letters(ed.draft_layout())=="(9)/(5)","manually grouped operands preserve the typed slash");
    ed.press("Del");
    check(ed.input=="(9)/(5","raw parentheses retain character deletion");
    ed.press("Clear"); ed.press("Frac"); ed.press("9"); ed.press("Next"); ed.press("5");
    check(letters(ed.draft_layout())=="95" && ed.draft_layout().caret(ed.cursor).y>0,
          "Frac is stacked immediately");
    ed.press("Enter"); type(ed,"1/2+"); ed.recall(ed.history.size()-1,false);
    check(letters(ed.draft_layout())=="1/2+(95)","inline and recalled stacked fractions coexist");
    ed.cursor=0; ed.press("2"); ed.press("Del");
    check(letters(ed.draft_layout())=="1/2+(95)","edits before a template preserve its fraction bar");
    ed.press("Clear"); type(ed,"9/5+1"); ed.press("Enter");
    check(ed.result=="14/5","linear slash retains division precedence");
    for (const char* source:{"1/2+3/4","8/4/2","sqrt(9/16)","1/(2/3)","1e-3/4","1+2=6/2"}) {
        Editor saved;
        type(saved,source); saved.press("Enter");
        check(!saved.error,"original expression evaluates before recall");
        auto expected=saved.result;
        saved.recall(0,false);
        check(!saved.fraction_bars.empty(),"compound history restores editable fraction fields");
        saved.press("Enter");
        check(!saved.error && saved.result==expected,"restoring fractions preserves the exact value");
    }
}

void power_recall_checks() {
    // Check the mathematical scope independently of the caret's entry position.
    struct Case { const char* expression; const char* expected; };
    const Case cases[]={
        {"2^3^2","512"}, {"(2^3)^2","64"}, {"-2^2","-4"}, {"(-2)^2","4"},
        {"2^-2","1/4"}, {"2^-2^2","1/16"}, {"2^3/4","2"}, {"2^(1/2)+1","sqrt(2)+1"},
        {"3/2^2","3/4"}, {"(3/2)^2","9/4"}, {"(1/2)^-2","4"},
        {"(1/3+1/6)^2","1/4"}, {"(2^3)/(4^2)","1/2"},
        {"(2*z)*(3*z)","6*z^2"}, {"z^2/3","z^2/3"}
    };
    for (const auto& sample:cases) {
        Editor ed;
        type(ed,sample.expression);
        ed.press("Enter");
        const std::string label=std::string("power recall ")+sample.expression;
        check(!ed.error && ed.result==sample.expected && ed.history.size()==1,
              (label+" initial result").c_str());
        for (bool answer:{false,true}) {
            Editor copy=ed;
            const auto path=label+(answer ? " answer" : " original");
            copy.press("Up");
            if (!answer) copy.press("Up");
            check(copy.selection && copy.selection->index==0 && copy.selection->answer==answer &&
                  copy.input.empty(),(path+" selects the requested side").c_str());
            copy.press("Enter");
            // The original and answer have equal values but can have different structures.
            const std::string_view source=answer ? sample.expected : sample.expression;
            check(!copy.error && !copy.selection && !copy.input.empty() &&
                  copy.result.empty() && copy.history.size()==1 &&
                  copy.fraction_bars.size()==size_t(std::count(source.begin(),source.end(),'/')) &&
                  std::count(copy.input.begin(),copy.input.end(),'^')==std::count(source.begin(),source.end(),'^'),
                  (path+" inserts the selected structure without submitting").c_str());
            const auto draft=copy.input;
            const auto bars=copy.fraction_bars;
            copy.press("Enter");
            check(!copy.error && copy.result==sample.expected && copy.history.size()==2,
                  (path+" preserves the exact result").c_str());
            copy.recall(1,false);
            check(!copy.error && copy.input==draft && copy.fraction_bars==bars &&
                  copy.history.size()==2,(path+" stays stable on repeated recall").c_str());
        }
    }
}

void mixed_operand_checks() {
    Editor linear;
    type(linear,"2/3/4"); linear.press("Enter");
    check(linear.result=="1/6","two linear slashes evaluate left to right");
    linear.recall(0,false); linear.press("Enter");
    check(linear.result=="1/6","recalled chain keeps left association");

    Editor ed;
    type(ed,"2/"); ed.press("Frac"); ed.press("3"); ed.press("Next"); ed.press("4");
    auto draft=ed.draft_layout();
    check(letters(draft)=="2/34" && draft.caret(1).y==0 &&
          draft.caret(4).y<0 && draft.caret(ed.cursor).y>0,"linear divisor is a whole stacked fraction");
    ed.press("Enter");
    check(ed.result=="8/3","divide by a template fraction");
    auto sheet=compose(ed,1280,300);
    const auto& math=row(sheet,RowKind::expression).math;
    check(math.caret(0).y<0 && math.caret(3).y>0 && math.caret(7).y>math.caret(3).y,
          "history displays complete fraction below outer division bar");
    ed.recall(0,false);
    check(ed.fraction_bars.size()==2 && ed.draft_layout().fields.size()==4,"recall restores both nested fraction fields");
    Editor corrected=ed;
    tap_digit_end(corrected,'4'); corrected.press("Del"); corrected.press("5"); corrected.press("Enter");
    check(corrected.result=="10/3","edit inner denominator of recalled division");
    ed.press("Enter");
    check(ed.result=="8/3","history recall of mixed division preserves grouping");

    for (const auto& tail:{std::pair{"*2","16/3"},std::pair{"+1","11/3"},std::pair{"^2","32/9"}}) {
        Editor combined;
        type(combined,"2/"); combined.press("Frac"); combined.press("3");
        combined.press("Next"); combined.press("4"); combined.press("Next");
        type(combined,tail.first); combined.press("Enter");
        check(combined.result==tail.second,"mixed divisor preserves trailing operator precedence");
        combined.recall(0,false); combined.press("Enter");
        check(combined.result==tail.second,"recall with trailing operator preserves precedence");
    }
    Editor powered;
    powered.press("Frac"); powered.press("3"); powered.press("Next"); powered.press("4");
    powered.press("Next"); powered.press("Power"); powered.press("2");
    check(letters(powered.draft_layout())=="342","a powered fraction stays stacked with no visible wrapper");
    powered.press("Enter");
    check(powered.result=="9/16","a power applies to the complete fraction operand");

    Editor nested;
    nested.press("Frac"); nested.press("2"); nested.press("Next"); nested.press("Frac");
    nested.press("3"); nested.press("Next"); nested.press("4"); nested.press("Enter");
    check(nested.result=="8/3","nested Frac denominator is one operand");
}

void function_field_checks() {
    for (const std::string name:{"sqrt","factor","sin","cos","diff","expand"}) {
        for (bool menu:{false,true}) {
            Editor ed;
            type(ed,"2+");
            if (menu) ed.press(name);
            else type(ed,name+"(");
            check(ed.draft_layout().fields.size()==(name=="diff" ? 2u : 1u),
                  "typing and catalogue expose the same argument fields");
            ed.press("Del");
            check(ed.input=="2+" && ed.cursor==2,"remove entire empty function and preserve its left neighbour");
        }
    }
    Editor nested;
    nested.press("Frac"); nested.press("9"); nested.press("Next"); nested.press("sqrt"); nested.press("4");
    nested.press("Del");
    check(nested.input=="(9)/(sqrt())","erase digit while retaining radical and outer fraction");
    nested.press("Del");
    check(nested.input=="(9)/()" && nested.cursor==5,"remove empty radical only");
    nested.press("("); nested.press("Del");
    check(nested.input=="(9)/()" && nested.cursor==5,"remove empty parentheses only");
    nested.press("("); nested.press(")"); nested.press("Del"); nested.press("Del");
    check(nested.input=="(9)/()" && nested.cursor==5,"re-enter empty pair from outside and remove it cleanly");
    nested.press("5"); nested.press("Enter");
    check(nested.result=="9/5","remaining fraction can be completed");

    Keyboard keyboard;
    Editor menu;
    keyboard.select("Functions"); keyboard.activate(0,1,menu);
    check(menu.input=="diff(,)" && menu.cursor==5 && menu.history.empty(),"catalogue diff opens two slots at expression");
    auto view=menu.draft_layout();
    for (const Field& f:view.fields)
        check(view.hit(f.x+f.width/2,f.axis)==f.begin,"tap blank derivative argument");
    menu.press("Next"); menu.press("Del");
    check(menu.input.empty(),"cancel derivative from either blank slot");

    menu.press("diff"); type(menu,"x*"); menu.press("sin"); menu.press("x");
    menu.press("Next"); menu.press("Next"); menu.press("x");
    Editor direct;
    type(direct,"diff(x*sin(x),x)");
    check(menu.input=="diff(x*sin(x),x)" && direct.input==menu.input &&
          menu.history.empty() && direct.result.empty(),"nested template and direct typing produce identical unevaluated derivative");
    for (auto* ed:{&menu,&direct}) {
        ed->press("Enter");
        check(ed->result=="sin(x)+x*cos(x)" || ed->result=="x*cos(x)+sin(x)","Giac evaluates the completed symbolic derivative");
    }
}

void nested_template_checks() {
    // Both input paths have the same source spelling. Only Frac puts
    // the denominator inside the radical.
    for (bool prefix_first:{false,true}) {
        Editor ed;
        if (prefix_first) type(ed,"sqrt");
        for (auto k:{"Frac","9","Next","4"}) ed.press(k);
        if (!prefix_first) {
            for (int i=0;i<4;++i) ed.press("Left");
            type(ed,"sqrt");
        }
        const auto draft=ed.draft_layout();
        check(ed.input=="sqrt(9)/(4)" && ed.fraction_bars==std::vector<int>{7} &&
              draft.caret(6).y<draft.caret(10).y &&
              std::any_of(draft.marks.begin(),draft.marks.end(),[](const Mark& m){return m.hook_left;}),
              "typed sqrt covers both rows of the structured fraction");
        tap_digit_end(ed,'4');
        check(ed.cursor==10,"the denominator under the radical is touch editable");
        ed.press("Next");
        check(ed.cursor==11 && !draft.field_at(ed.cursor) && draft.move(ed.cursor,"Left")==10,
              "Next leaves the shared radical boundary and Left returns to the denominator");
        ed.press("Enter");
        check(ed.result=="3/2" && ed.history.size()==1,"radical of a fraction evaluates exactly");
        ed.press("Up"); ed.press("Up"); ed.press("Enter");
        check(ed.input=="sqrt(9)/(4)" && ed.fraction_bars==std::vector<int>{7} &&
              ed.history.size()==1,"recalling the radical restores its fraction inside the root");
        ed.press("Enter");
        check(ed.result=="3/2" && ed.history.size()==2,"recalculating the radical keeps the same value");
    }
    Editor nested;
    nested.press("logBase"); type(nested,"sqrt");
    for (auto k:{"Frac","4","Next","1","Next","Next"}) nested.press(k);
    check(nested.cursor==4,"Next exits the radical fraction and then the enclosing log base");
    nested.press("8"); nested.press("Enter");
    check(nested.result=="3","a radical fraction can be the base of a logarithm");

    Editor linear;
    type(linear,"sqrt(9)/(4)");
    check(linear.fraction_bars.empty(),"ordinary slash stays outside the radical");
    linear.press("Enter");
    check(linear.result=="3/4","linear division applies after the radical");
    const auto sheet=compose(linear,720,592);
    const auto& expression=row(sheet,RowKind::expression);
    sheet.tap(linear,expression.x+2,expression.axis);
    linear.press("Enter");
    check(linear.input=="(sqrt(9))/(4)","touch recall groups only the radical in the numerator");
    linear.press("Enter");
    check(linear.result=="3/4" && linear.history.size()==2,"linear division keeps its value after recall");

    Editor ed;
    ed.press("logBase"); ed.press("Frac"); ed.press("Approx");
    check(ed.error && ed.result=="Fill the numerator" && ed.cursor==6 && ed.history.empty(),
          "a nested log base prompts for the numerator before the value on Approx");
    ed.press("1"); ed.press("Enter");
    check(ed.error && ed.result=="Fill the denominator" && ed.cursor==10 && ed.history.empty(),
          "the nested denominator is the next missing field");
    ed.press("2"); ed.press("Enter");
    check(ed.error && ed.result=="Fill the value" && ed.cursor==4 && ed.history.empty(),
          "finishing the nested base returns to the value without calculating");
    for (auto k:{"Frac","1","Next","4","Enter"}) ed.press(k);
    check(!ed.error && ed.result=="2" && ed.history.size()==1,
          "a log with two fractions calculates just once after corrections");
    ed.press("logBase"); ed.press("2"); ed.press("Power"); ed.press("Enter");
    check(ed.error && ed.result=="Fill the exponent" && ed.cursor==8,
          "missing exponent in a nested base precedes the empty value");
    ed.press("Clear"); ed.press("logBase"); ed.press("("); ed.press("Enter");
    check(ed.error && ed.result=="Fill the empty slot" && ed.cursor==6,
          "an empty pair of parentheses in the base is also visited first");
}

void missing_field_checks() {
    for (const auto* submit:{"Enter","Approx"}) {
        Editor log;
        Toolbar bar;
        Keyboard keys;
        InputRouter route{log,keys,bar};
        auto key=[&](const char* action) { route.dispatch(action,true); };
        key("logBase"); key(submit);
        check(log.error && log.result=="Fill the base or press Next" && log.input=="log(,)" &&
              log.cursor==5 && log.draft_layout().caret(log.cursor).y>0 && log.history.empty(),
              "empty log focuses the base first without submitting");
        key("Undo");
        check(log.input.empty() && log.can_redo(),"empty log warning adds no undo step");
        key("Redo"); key("2"); key("Enter");
        check(log.error && log.result=="Fill the value" && log.cursor==4 && log.history.empty(),
              "log with a filled base focuses only the missing value");
        key("8"); key("Enter");
        check(!log.error && log.history.size()==1 && log.result=="3",
              "correcting both log fields submits once");
    }
    Editor nested;
    for (const auto* key:{"Frac","logBase","Enter"}) nested.press(key);
    check(nested.cursor==6 && nested.result=="Fill the base or press Next",
          "empty log in a numerator keeps base-first order");
    nested.press("Next"); nested.press("1"); nested.press("Enter");
    check(nested.input=="(log(1,10))/()" && nested.result=="Fill the denominator",
          "skipping the empty base keeps the default and focuses the remaining field");

    Editor ed;
    ed.press("7"); ed.press("Enter"); ed.press("diff"); ed.press("Next"); ed.press("Enter");
    check(ed.error && ed.result=="Fill the expression" && ed.cursor==5 &&
          ed.input=="diff(,)" && ed.history.size()==1,"Enter focuses first required expression without committing");
    type(ed,"x^2"); ed.press("Enter");
    check(ed.error && ed.result=="Fill the variable" && ed.cursor==9 && ed.history.size()==1,
          "missing derivative variable is identified and focused");
    ed.press("x"); ed.press("Enter");
    check(ed.result=="2*x" && ed.history.size()==2,"fill derivative variable at focused cursor and submit");

    ed.press("Frac"); ed.press("Next"); ed.press("Enter");
    check(ed.result=="Fill the numerator" && ed.cursor==1,"focus empty numerator first");
    ed.press("2"); ed.press("Enter");
    check(ed.result=="Fill the denominator" && ed.cursor==5,"focus empty denominator next");
    ed.press("sqrt"); ed.press("Enter");
    check(ed.result=="Fill the radicand" && ed.cursor==10,"identify a missing radicand inside a denominator");
    ed.press("9"); ed.press("Enter");
    check(ed.result=="2/3","repair nested empty slot and evaluate");

    ed.press("sin"); ed.press("3"); ed.press("Power"); ed.press("Next"); ed.press("Enter");
    check(ed.result=="Fill the exponent" && ed.cursor==7,"identify a missing exponent inside a function");
    ed.press("Clear"); ed.press("cos"); ed.press("Next"); ed.press("Enter");
    check(ed.result=="Fill the argument" && ed.cursor==4,"identify empty function argument after leaving it");
    ed.press("Clear"); type(ed,"()+"); ed.press("sqrt"); ed.press("Enter");
    check(ed.result=="Fill the empty slot" && ed.cursor==1,"earlier empty parentheses take priority over later missing argument");
    ed.press("Clear"); type(ed,"1+*2"); ed.press("Enter");
    check(ed.error && ed.result=="undef" && ed.input=="1+*2" && ed.cursor==4 && ed.history.size()==3,
          "unlocated Giac error preserves original draft, cursor and history");
}

void wrapping_checks() {
    check(!openpicalc::diagnostics::check_long_draft(1280,300),"edit the beginning of a wrapped 81-digit answer");
    Editor ed;
    ed.history.push_back({"x^2","1/2",{}});
    auto short_sheet=compose(ed,1280,300);
    const auto& lhs=row(short_sheet,RowKind::expression);
    const auto& rhs=row(short_sheet,RowKind::answer);
    check(lhs.top==rhs.top && lhs.bottom==rhs.bottom && lhs.axis==rhs.axis &&
          lhs.axis-lhs.math.above>=lhs.top && rhs.axis+rhs.math.below<=rhs.bottom,
          "unequal powers and fractions share an axis with sufficient height");
    int fit=2*Worksheet::margin+lhs.math.width+rhs.math.width+2*SheetLine::padding+8;
    auto exact=compose(ed,fit,300);
    check(row(exact,RowKind::expression).axis==row(exact,RowKind::answer).axis,
          "fit on the same row at the available width boundary");
    auto tight=compose(ed,fit-1,300);
    check(row(tight,RowKind::expression).bottom==row(tight,RowKind::answer).top &&
          row(tight,RowKind::answer).x+rhs.math.width==fit-1-Worksheet::margin,
          "move the complete answer below when the pair no longer fits");

    for (auto key:{"Frac","9","Next","5","Next"}) ed.press(key);
    for (int i=0;i<31;++i) type(ed,"+1");
    auto sheet=compose(ed,1280,300);
    const auto& draft=row(sheet,RowKind::draft);
    check(draft.math.rows.size()==2 && draft.math.caret(ed.cursor).y>0 &&
          draft.math.caret(6).y>0 && draft.math.fields.size()==2,
          "fraction stays editable while following terms wrap");
    auto five=draft.math.caret(6);
    check(sheet.tap(ed,draft.x+five.x,draft.axis+five.y) && ed.cursor==6,
          "tap denominator on first line of a wrapped formula");
    ed.press("Del"); ed.press("3"); ed.press("Enter");
    check(ed.result=="34","wrapped denominator edit evaluates 9/3 plus 31 ones");

    Editor number;
    number.press(std::string(90,'7'));
    auto narrow=compose(number,320,180);
    const auto& digits=row(narrow,RowKind::draft);
    auto last=digits.math.caret(number.cursor);
    check(digits.math.rows.size()==9 && digits.axis+last.y+last.height/2<=180,
          "follow the final caret below a screenful of wrapped input");
    number.cursor=0;
    auto first=compose(number,320,180);
    const auto& first_line=row(first,RowKind::draft);
    const auto leading=first_line.math.caret(0);
    check(first_line.axis+leading.y>=leading.height/2 && first.scroll>0,"moving to the start reveals the first line");
    auto retained=vertical_sheet(number,320,180);
    check(first_line.axis==row(retained,RowKind::draft).axis+first.scroll &&
          first.scroll<=retained.scroll_limit,"retained scroll starts at the same wrapped position");
    const auto& second=first_line.math.rows.at(1);
    const int pos=second.begin+1;
    first.tap(number,first_line.x+math_advance('7',active_math_size)-2,first_line.axis+second.top+active_math_size/2);
    check(number.cursor==pos,"tap second line maps to original source offset");
    number.press("3");
    check(number.input.at(pos)=='3' && number.cursor==pos+1,"edit the second line in place");
    number.press("Undo");
    check(number.input==std::string(90,'7') && number.cursor==pos,"undo restores the wrapped caret");

    Editor long_pair;
    long_pair.history.push_back({std::string(85,'8'),std::string(85,'8'),{}});
    auto both=compose(long_pair,1280,300);
    const auto& input=row(both,RowKind::expression);
    const auto& answer=row(both,RowKind::answer);
    check(input.math.rows.size()==2 && answer.math.rows.size()==2 && input.bottom<=answer.top,
          "long input and output use separate sets of lines");
    const int split=input.math.rows.at(1).begin;
    const auto& first_digit=input.math.marks.at(split-2);
    const auto& last_digit=input.math.marks.at(split+1);
    check(first_digit.y!=last_digit.y,"the selected digits straddle the visual break");
    both.tap(long_pair,input.x+first_digit.x,input.axis);
    input.select_range(long_pair,input.x+first_digit.x+5,input.axis,
                       input.x+last_digit.x+5,input.axis+last_digit.y+10);
    long_pair.press("Enter");
    check(long_pair.input=="8888","selection crosses a wrapped line boundary");

    Editor root;
    root.press("sqrt"); root.press(std::string(80,'4'));
    auto root_sheet=compose(root,1280,300);
    const auto& root_view=row(root_sheet,RowKind::draft).math;
    check(root_view.rows.size()>1 && letters(root_view)==std::string(80,'4') &&
          root_view.field_at(root.cursor),"oversized radical retains all digits and its field");
    for (const auto& line:root_view.rows) {
        check(std::any_of(root_view.marks.begin(),root_view.marks.end(),[&](const auto& m) {
            return m.kind==Mark::line && m.h==0 && m.w>14 && m.source==0 &&
                   m.y>=line.top && m.y<line.bottom;
        }),"each row of a wrapped square root has a radical bar");
    }
    root.press("Next");
    check(root.cursor==int(root.input.size()),"exit a wrapped radical");
}

void draft_space_checks() {
    Editor ed;
    for (int count=0;count<=32;++count) {
        if (count==0 || count==2 || count==8 || count==32) {
            const Workspace portrait{720,1280,false};
            const int height=portrait.paper_height();
            const auto sheet=compose(ed,portrait.width,height);
            const auto& draft=row(sheet,RowKind::draft);
            auto caret=draft.math.caret(ed.cursor);
            check(caret.height==active_math_size && draft.axis-draft.top-caret.height/2==26 &&
                  draft.bottom-draft.axis-caret.height/2==26,"keep 26px above and below the draft caret");
            if (count>=2) check((count==2 ? draft.bottom<height : draft.bottom==height) &&
                row(sheet,RowKind::answer,count-2).math.caret(0).height==history_math_size,
                "full history reserves bottom draft space at compact history size");
            if (count==2) {
                const auto tight=compose(ed,1280,300);
                const auto& d=row(tight,RowKind::draft);
                check(d.bottom==300 && row(tight,RowKind::answer,0).top<0 &&
                      d.axis+caret.height/2<=300,"clip the oldest row first on a short display");
            }
        }
        if (count<32) { type(ed,"9/12"); ed.press("Enter"); }
    }
    ed.press("Frac"); ed.press("9"); ed.press("Next"); ed.press("5");
    auto sheet=compose(ed,1280,300);
    const auto& single=row(sheet,RowKind::draft);
    check(single.bottom-single.top==2*active_math_size+20,"one-level fraction grows with the formula size");
    ed.press("Power"); ed.press("2");
    auto nested=compose(ed,1280,300);
    const auto& draft=row(nested,RowKind::draft);
    auto caret=draft.math.caret(ed.cursor);
    check(draft.top<single.top && draft.bottom==300 &&
          draft.axis+caret.y+caret.height/2<=draft.bottom,"nested formula grows upward with caret visible");
    auto retained=vertical_sheet(ed,1280,300);
    const auto& older=row(retained,RowKind::expression,0);
    auto scrolled=compose(ed,1280,300,retained.scroll_limit);
    check(older.top+retained.scroll_limit==0 && row(scrolled,RowKind::expression,0).top==0,
          "oldest history entry remains reachable with the larger draft");
    check(nested.tap(ed,draft.x+caret.x,draft.axis+caret.y) &&
          ed.cursor==caret.offset,"touch editing follows enlarged draft coordinates");
}

void recall_integrity_checks() {
    Editor ed;
    type(ed,"x1e:=5"); ed.press("Enter");
    check(!ed.error && ed.result=="5","bind a name ending in a digit and e");
    for (const auto& term:{std::pair{"x1e-2/3+4","25/3"},std::pair{"x1e+2/3","17/3"}}) {
        type(ed,term.first); ed.press("Enter");
        check(!ed.error && ed.result==term.second,"identifier sign before recall");
        const auto sheet=compose(ed,720,592);
        const auto& expr=row(sheet,RowKind::expression,ed.history.size()-1);
        check(expr.math.caret(0).y==0 && expr.math.caret(4).y<0,
              "an identifier ending in e stays outside the numerator");
        const auto before=ed.history.size();
        sheet.tap(ed,expr.x,expr.axis);
        sheet.tap(ed,expr.x,expr.axis);
        check(ed.history.size()==before && ed.fraction_bars==std::vector<int>{7} &&
              ed.cursor==int(ed.input.size()),"recall groups only the numeric fraction");
        ed.press("Enter");
        check(!ed.error && ed.result==term.second,"identifier sign survives original recall");
    }
    ed.select_history(1,false);
    ed.press("Shift+Left"); ed.press("Shift+Left"); ed.press("Enter");
    check(ed.input=="x1e-(2)/(3)" && ed.history.size()==5,"partial recall preserves subtraction");
    ed.press("Enter");
    check(ed.result=="13/3","recalled subexpression has the same precedence");
    type(ed,"purge(x1e)"); ed.press("Enter");
    check(!ed.error,"remove temporary identifier");
    for (const auto* prefix:{"1e-3","2E+2","2.5e-2","x1e-2","a2E+4","x_1e-3","12.5E+2"}) {
        const std::string text=std::string(prefix)+"/4";
        const bool numeric=text[0]>='0' && text[0]<='9';
        const auto view=layout(text);
        check((view.caret(0).y<0)==numeric,"distinguish exponent sign from binary sign");
    }

    for (bool answer:{false,true}) for (bool left:{false,true}) {
        Editor partial;
        type(partial,"2/3"); partial.press("Enter");
        partial.press("Frac"); partial.press("7"); partial.press("Next");
        partial.press("Up");
        if (!answer) partial.press("Up");
        partial.press(left ? "Shift+Left" : "Shift+Right");
        partial.press("Enter");
        check(partial.error && partial.result=="Select a complete expression" &&
              partial.input=="(7)/()" && partial.cursor==5 &&
              partial.fraction_bars==std::vector<int>{3} && partial.history.size()==1,
              "incomplete selected division cannot corrupt an existing draft");
        partial.press("Undo");
        check(partial.input=="()/()" && !partial.error,"a rejected selection creates no undo step");
        partial.press("Redo"); partial.press("Up"); partial.press("Enter"); partial.press("Enter");
        check(!partial.error && partial.history.size()==2 && partial.result=="21/2",
              "a complete fraction can be inserted after rejection and undo");
    }
}

void endpoint_checks() {
    const Workspace v{720,1280,false}, wide{1280,720,true};
    Editor ed;
    Keyboard keys;
    Toolbar menu;
    InputRouter route{ed,keys,menu,true};
    const auto button=v.select_button();
    auto tap=[&](Bounds b) { return route.touch_down(v,b.x+b.w/2,b.y+b.h/2); };
    auto trim=[&](int i) { return tap(v.selection_key(i)); };
    auto range=[&](int a,int b) { return ed.selection && ed.selection->begin()==a && ed.selection->end()==b; };
    check(button.x+button.w==v.approximate_button().x && v.header_hit(button.x,2).empty() &&
          v.header_hit(button.x-1,2)=="Scratchpad" && !wide.select_button().w &&
          !wide.selection_key(0).w && tap(button).update==InputUpdate::none,
          "Select occupies only the unused portrait header area with a history selection");
    ed.history.emplace_back("sqrt(9)+1","4");
    type(ed,"1/");
    const auto sheet=compose(ed,v.width,v.paper_height());
    const auto& l=row(sheet,RowKind::expression);
    auto select=[&] { return route.tap(sheet,l.x+30,l.axis); };
    check(select()==InputUpdate::repaint && range(0,9) &&
          route.selection_tools(v)==SelectionTools::available && tap(button).wait_release &&
          route.selection_tools(v)==SelectionTools::open &&
          route.selection_tools(wide)==SelectionTools::hidden,"open precision controls without moving the row");
    for (int i=0;i<Workspace::selection_keys;i++) {
        auto b=v.selection_key(i);
        check(b.w==144 && b.h==72 && b.y==v.tabs_top() && b.x==i*144,
              "large endpoint targets share the tab strip");
    }
    trim(0); trim(4);
    check(range(0,9) && !ed.error,"bounds cannot extend beyond the full row");
    trim(3); trim(3); trim(1); trim(1); trim(3);
    check(range(5,6) && ed.input=="1/" && ed.cursor==2,"edges stop at a single digit");
    trim(0); trim(4);
    check(range(0,8),"expand either boundary, skipping hidden radical delimiters");
    trim(2);
    check(range(0,9) && keys.page()==Keyboard::Page::numbers,"All restores both edges without changing keyboard page");
    trim(3); trim(3); trim(1);
    check(tap(button).wait_release && route.selection_tools(v)==SelectionTools::available &&
          range(5,6) && ed.input=="1/","Close keeps the selected subexpression");
    tap(button);
    check(select()==InputUpdate::relayout && ed.input=="1/9" && !ed.selection && ed.history.size()==1,
          "tap selected row to insert the single digit once");
    tap(v.tab(3));
    check(ed.input=="1/" && ed.cursor==2 && ed.history.size()==1,"Undo restores the draft after precision insertion");
    select(); tap(button); trim(3);
    check(route.cancel_selection()==InputUpdate::repaint && route.selection_tools(v)==SelectionTools::hidden &&
          ed.input=="1/","scroll cancels precision selection without editing");
    select(); tap(button);
    check(tap(v.status_button()).update==InputUpdate::read_status &&
          route.selection_tools(v)==SelectionTools::hidden && trim(3).wait_release &&
          !menu.open() && range(0,9),"a panel dismisses without sending an endpoint press through it");
    check(l.select_range(ed,l.x-12,l.axis,l.x+25,l.axis) && range(0,6),
          "a drag from left padding keeps the leading radical");
    check(l.select_range(ed,l.x+24,l.axis,l.x-12,l.axis) && range(0,6),
          "reverse drag into the leading padding also keeps the radical");
    check(l.select_range(ed,l.x+19,l.axis,l.x+31,l.axis) && range(5,6),
          "the enlarged left target never takes a digit");
    ed.move_history_edge(Editor::Edge::end,0);
    ed.move_history_edge(Editor::Edge::start,-2);
    check(range(5,6),"invalid boundary moves have no effect");
    route.cancel_selection();
    ed.move_history_edge(Editor::Edge::end,-1);
    check(!ed.selection,"endpoint input cannot create a new selection");
    ed.history.emplace_back("1","sqrt(9)+1");
    ed.select_history(1,true);
    tap(button); trim(3); trim(3);
    check(range(0,6) && ed.selection->answer && route.dispatch("Enter",false)==InputUpdate::relayout &&
          ed.input=="1/(sqrt(9))" && ed.history.size()==2,"adjust a history answer before inserting into an existing draft");

    openpicalc::DisplayPages ring;
    openpicalc::BusyKeys active{};
    active.selection_strip=true;
    ring.submit(1,100,active);
    check(ring.strip_changing(101,true) && !ring.strip_changing(102,true),
          "the first touch cannot activate an old tab during an endpoint transition");
    ring.submit(2,103,{});
    check(ring.strip_changing(104,false) && !ring.strip_changing(105,false),
          "a retiring endpoint button cannot activate Undo");
}

void radical_selection_checks() {
    for (const auto& display:{Workspace{720,1280,false},Workspace{1280,720,true}}) {
        const auto issue=openpicalc::diagnostics::check_radical_recall(display.width,display.paper_height());
        check(!issue,issue ? issue : "confirming the radical gives 3 and confirming only its digit gives 9");
        auto extract=[&](const std::string& text,bool answer,int start,int end,
                         const std::string& expected,bool reverse=false) {
            Editor ed;
            ed.history.emplace_back(answer ? "x" : text,answer ? text : "4");
            const auto sheet=compose(ed,display.width,display.paper_height());
            const auto& line=row(sheet,answer ? RowKind::answer : RowKind::expression);
            auto point=[&](int pos,bool right) {
                for (const auto& m:line.math.marks) if (m.source==pos) {
                    if (m.kind==Mark::line && m.h==0)
                        return std::make_pair(line.x+m.x+(right ? 12 : 2),line.axis+m.y);
                    if (m.kind==Mark::letter)
                        return std::make_pair(line.x+m.x+(right ? m.w-2 : 1),line.axis+m.y+m.h/2);
                }
                check(false,"missing radical selection endpoint");
                return std::make_pair(0,0);
            };
            auto a=point(start,false), b=point(end,true);
            if (!line.math.rows.empty())
                check(a.second>line.axis,"select a radical after a line break");
            if (reverse) std::swap(a,b);
            check(sheet.tap(ed,a.first,a.second) && line.selected(ed) &&
                  line.select_range(ed,a.first,a.second,b.first,b.second),"drag across a selected history row");
            ed.press("Enter");
            if (expected.empty()) {
                check(ed.error && ed.result=="Select a complete expression" && ed.input.empty() &&
                      !ed.can_undo(),"an incomplete radical never becomes a bare digit");
                return;
            }
            check(!ed.error && ed.input==expected && ed.cursor==int(expected.size()) && ed.history.size()==1,
                  "only the selected root or digits enter the draft");
            ed.press("Undo");
            check(ed.input.empty() && ed.history.size()==1,"undo root insertion without deleting history");
        };
        extract("sqrt(9)+1",false,0,5,"sqrt(9)",true);
        extract("sqrt(2)+1",true,0,5,"sqrt(2)");
        extract("sqrt(81)+1",false,5,6,"81");
        extract("sqrt(81)+1",false,0,5,"");
        extract("sqrt(9)+1",false,0,0,"");
        extract("sqrt(9/4)+1",false,0,7,"sqrt((9)/(4))");
        extract("sqrt(sqrt(81))+1",false,5,11,"sqrt(81)");
        extract("sqrt(sqrt(81))+1",false,0,11,"sqrt(sqrt(81))",true);
        const std::string prefix(57,'2');
        extract(prefix+"+sqrt(9)",false,58,63,"sqrt(9)");
    }

    Editor mixed;
    mixed.history.emplace_back("sqrt(9)+1","4");
    mixed.press("Up"); mixed.press("Up");
    mixed.press("Shift+Left"); mixed.press("Shift+Left"); mixed.press("Enter");
    check(!mixed.error && mixed.input=="sqrt(9)","skip hidden closing delimiter of a complete radical");
    mixed.press("Undo"); mixed.press("Up"); mixed.press("Up");
    for (int i=0;i<4;++i) mixed.press("Shift+Left");
    mixed.press("Enter");
    check(mixed.error && mixed.input.empty() && mixed.result=="Select a complete expression",
          "the radical sign alone cannot insert the first letter of its function name");
}

void fraction_selection_checks() {
    for (bool left:{true,false}) {
        Editor ed;
        for (auto key:{"Frac","9","Next","5","Enter","Up","Up"}) ed.press(key);
        const auto sheet=vertical_sheet(ed,1280,664);
        const auto& line=row(sheet,RowKind::expression);
        const auto shrink=left ? "Shift+Left" : "Shift+Right";
        const auto expand=left ? "Shift+Right" : "Shift+Left";
        auto visible=[&] {
            if (!line.selected(ed)) return false;
            for (const auto& m:line.math.marks) {
                if (m.source<ed.selection->begin() || m.source>=ed.selection->end()) continue;
                if (m.kind==Mark::letter || (m.kind==Mark::line && !m.h)) return true;
            }
            return false;
        };
        for (int i=0;i<8;++i) {
            ed.press(shrink);
            check(visible(),"shrinking a fraction keeps a visible history highlight");
        }
        const int digit=left ? 1 : 5;
        check(ed.selection->begin()==digit && ed.selection->end()==digit+1,
              "only the numerator or denominator remains at the selection limit");
        ed.press(expand);
        check(ed.selection->begin()<=3 && ed.selection->end()>3,
              "the reverse direction immediately brings the fraction bar back");
        ed.press(expand);
        check(ed.selection->begin()==0 && ed.selection->end()==7,
              "expanding restores the whole fraction including its template");
        ed.press(shrink); ed.press(shrink); ed.press("Enter");
        check(!ed.selection && !ed.error && ed.input==(left ? "9" : "5") && ed.cursor==1 &&
              ed.fraction_bars.empty() && ed.history.size()==1,
              "confirming the last digit recalls just that digit without submitting");
        ed.press("Undo");
        check(ed.input.empty() && ed.history.size()==1,"one undo removes only the selected digit");
    }
    // Both directions must still work after expanding back to the whole item.
    for (bool left:{true,false}) {
        Editor ed;
        if (left) {
            for (auto key:{"Frac","Frac","9","Next","5","Next","Next","7","Enter"}) ed.press(key);
        } else {
            for (auto key:{"Frac","7","Next","Frac","9","Next","5","Enter"}) ed.press(key);
        }
        check(!ed.error && ed.result==(left ? "9/35" : "35/9"),"submit a nested fraction");
        ed.press("Up"); ed.press("Up");
        ed.press(left ? "Shift+Right" : "Shift+Left");
        ed.press(left ? "Shift+Left" : "Shift+Right");
        for (int i=0;i<2;++i) ed.press(left ? "Shift+Left" : "Shift+Right");
        ed.press("Enter");
        check(!ed.error && ed.input=="(9)/(5)" && ed.fraction_bars==std::vector<int>{3} &&
              ed.cursor==7 && ed.history.size()==1,"extract the inner fraction in either direction");
        ed.press("Enter");
        check(ed.result=="9/5" && ed.history.size()==2,"inner fraction evaluates only after confirmation");
    }

    Editor wide;
    const std::string numerator="1234567890123456789012345678900000000000";
    wide.history.emplace_back("("+numerator+")/(5)","246913578024691357802469135780000000000",
                              std::vector<int>{int(numerator.size())+2});
    wide.latest_large=true;
    wide.select_history(0,false);
    const auto portrait=vertical_sheet(wide,720,592);
    const auto& narrow=row(portrait,RowKind::expression);
    check(!narrow.math.rows.empty() && narrow.math.marks.front().character=='(' &&
          narrow.select_range(wide,narrow.x,narrow.axis,narrow.x+10,narrow.axis),
          "drag over the source delimiter of a fraction too wide for portrait");
    const auto landscape=vertical_sheet(wide,1280,664);
    const auto& stacked=row(landscape,RowKind::expression);
    check(stacked.selected(wide) && stacked.math.rows.empty() && wide.selection->begin()==1 &&
          wide.selection->end()==2 && stacked.math.caret(1).y<0,
          "landscape still highlights the first numerator digit after rotation");
    wide.press("Enter");
    check(!wide.error && wide.input=="1","confirm only the highlighted digit after rotation");

    Editor long_text;
    long_text.history.emplace_back("10^150","1"+std::string(150,'0'));
    long_text.press("Up");
    for (int i=0;i<160;++i) long_text.press("Shift+Left");
    long_text.press("Enter");
    check(!long_text.error && long_text.input=="1","long plain answers retain character selection");

    Editor answer;
    answer.history.emplace_back("1/2+1/3","(5)/(6)");
    answer.press("Up");
    answer.press("Shift+Right"); answer.press("Shift+Right"); answer.press("Enter");
    check(!answer.error && answer.input=="6","select a single denominator in the answer");
}

void history_selection_checks() {
    Editor ed;
    type(ed,"2x+3");
    check(ed.input=="2x+3","implicit coefficient remains editable before submission");
    ed.press("Enter");
    check(!ed.error && ed.history.back().input=="2*x+3","implicit multiplication saved explicitly");
    auto sheet=compose(ed,1280,300);
    auto& original=row(sheet,RowKind::expression);
    auto& answer=row(sheet,RowKind::answer);
    check(original.math.marks.at(1).kind==Mark::dot,"history uses a centered dot");
    ed.press("Up");
    check(answer.selected(ed),"Up focuses latest answer");
    ed.press("Up");
    check(original.selected(ed),"Up focuses paired expression");
    ed.press("Down");
    check(answer.selected(ed),"Down returns to answer");
    ed.press("Escape");
    check(!ed.selection && !ed.can_undo(),"cancel focus keeps undo empty");
    type(ed,"1/");
    sheet.tap(ed,answer.x,answer.axis);
    sheet.tap(ed,original.x,original.axis);
    check(original.selected(ed) && ed.input=="1/","switch selection without insertion");
    const auto& draft=row(sheet,RowKind::draft);
    sheet.tap(ed,draft.x,draft.axis);
    check(!ed.selection && ed.cursor==2,"tap draft cancels and preserves insertion point");
    sheet.tap(ed,original.x,original.axis);
    const auto& x=original.math.marks.at(2);
    check(original.select_range(ed,original.x+x.x+4,original.axis,original.x+4,original.axis),
          "drag from x back to 2");
    ed.press("Enter");
    check(ed.input=="1/(2*x)" && ed.cursor==7 && ed.history.size()==1 &&
          ed.draft_layout().marks.at(4).kind==Mark::dot,
          "Enter copies selected divisor, keeps grouping and does not submit");
    ed.press("Undo");
    ed.press("Up"); ed.press("Up");
    ed.press("Shift+Left"); ed.press("Shift+Left"); ed.press("Enter");
    check(ed.input=="1/(2*x)" && ed.draft_layout().marks.at(4).kind==Mark::dot,
          "keyboard selection inserts the same range and dot as touch");
    ed.press("Up"); ed.press("Del");
    check(ed.history.empty() && !ed.selection && ed.input=="1/(2*x)","Del removes pair only");
    ed.press("Undo");
    check(ed.history.size()==1 && ed.history.front().input=="2*x+3" && ed.input=="1/(2*x)",
          "the first undo restores only the deleted history pair");
    ed.press("Undo"); ed.press("Undo"); ed.press("Undo");
    check(ed.input.empty() && ed.result=="2*x+3" && ed.latest_large,
          "earlier draft undos resume the restored answer");

    Editor fraction;
    fraction.press("Frac"); type(fraction,"2x"); fraction.press("Next"); type(fraction,"45");
    fraction.press("Enter");
    check(!fraction.error && fraction.history.back().input=="(2*x)/(45)" &&
          fraction.history.back().fraction_bars==std::vector<int>{5},"shift fraction offsets after coefficient");
    auto fractions=compose(fraction,1280,300);
    const auto& frac=row(fractions,RowKind::expression);
    fraction.press("Up"); fraction.press("Up");
    auto left=frac.math.caret(7), right=frac.math.caret(9);
    frac.select_range(fraction,frac.x+left.x,frac.axis+left.y,frac.x+right.x,frac.axis+right.y);
    fraction.press("Enter");
    check(fraction.input=="45" && fraction.fraction_bars.empty(),"select denominator alone");
    Editor power;
    for (auto key:{"x","Power","2","Next","+","3","Enter"}) power.press(key);
    const auto powers=compose(power,1280,300);
    const auto& source=row(powers,RowKind::expression);
    power.press("Up"); power.press("Up");
    auto exponent=source.math.caret(3);
    source.select_range(power,source.x,source.axis,source.x+exponent.x+4,source.axis+exponent.y);
    power.press("Enter");
    check(power.input=="x^(2)" && !power.error,"include hidden closing parenthesis of selected power");

    Editor mixed;
    for (auto key:{"Frac","3","Next","4","Next","+","5","Enter"}) mixed.press(key);
    const auto mixed_sheet=compose(mixed,1280,300);
    const auto& first=row(mixed_sheet,RowKind::expression);
    mixed.press("Up"); mixed.press("Up");
    auto num=first.math.caret(1), den=first.math.caret(5);
    first.select_range(mixed,first.x+num.x,first.axis+num.y,first.x+den.x+10,first.axis+den.y);
    mixed.press("Enter");
    check(mixed.input=="(3)/(4)" && mixed.fraction_bars==std::vector<int>{3},
          "selected fraction includes both hidden delimiters and editable bar");
    mixed.press("Enter");
    check(mixed.result=="3/4","selected fraction still evaluates exactly");
    mixed.press("Up"); mixed.press("Up"); mixed.press("Up"); mixed.press("Del");
    check(mixed.history.size()==1 && mixed.history.front().answer=="3/4" && mixed.result=="3/4",
          "deleting older history preserves latest answer");

    Editor names;
    type(names,"x2y+1e-3"); names.press("Enter");
    check(!names.error && names.history.back().input=="x2y+1e-3","preserve names and scientific notation");
    Editor implicit;
    type(implicit,"diff(2x,x)"); implicit.press("Enter");
    check(implicit.result=="2","Giac evaluates implicit multiplication inside derivative");
    implicit.press("2"); implicit.press("sqrt"); implicit.press("9"); implicit.press("Next");
    check(implicit.cursor==int(implicit.input.size()),"numeric coefficient preserves template navigation");
    implicit.press("Enter");
    check(implicit.result=="6","coefficient before a square root");
    Editor boundary;
    type(boundary,std::string(127,'1')+"x"); boundary.press("Enter");
    check(boundary.error && boundary.input.size()==128 && boundary.history.empty(),
          "coefficient expansion over the limit preserves the original draft");
}

void polynomial_checks() {
    auto& session=openpicalc::Session::current();
    auto evaluates=[&](const char* expr,const char* expected) {
        const auto result=session.evaluate(expr);
        if (!result.ok || result.text!=expected)
            std::cerr<<expr<<" expected "<<expected<<" got "<<result.text<<'\n';
        check(result.ok && result.text==expected,expr);
    };
    evaluates("2*x*3","6*x");
    evaluates("ans()","6*x");
    evaluates("2*x*3-6*x","0");
    evaluates("3*y+2*y","5*y");
    evaluates("(-2)*x*3","-6*x");
    evaluates("2*xy*3","6*xy");
    evaluates("2*x*3+4/2","2*x*3+2");
    evaluates("2*x*3+sqrt(4)","2*x*3+2");
    evaluates("2*x*3+diff(x^2,x)","2*x*3+2*x");
    evaluates("2*x*3+factor(x^2-1)","2*x*3+(x-1)*(x+1)");
    evaluates("x^2/x+2*x*3","x^2/x+2*x*3");
    evaluates("(2*x)*(3*x)","6*x^2");
    evaluates("x^2*x^(-1)","x^2/x");
    evaluates("sqrt(x)*sqrt(x)","sqrt(x)*sqrt(x)");
    evaluates("0.1*x+0.2*x","0.1*x+0.2*x");
    evaluates("3*x/2+x/2","3*x/2+x/2");
    evaluates("a:=2*x*3","2*x*3");
    evaluates("a+a","2*x*3+2*x*3");
    evaluates("purge(a)","2*x*3");
    evaluates("a+a","2*a");
    evaluates("b:=0","0");
    evaluates("b:=b+1","1");
    evaluates("b","1");
    evaluates("purge(b)","1");
    Editor ed;
    type(ed,"2x+3x"); ed.press("Enter");
    check(ed.result=="5*x" && ed.history.back().input=="2*x+3*x",
          "implicit coefficients group without changing the saved input");
    const auto error=openpicalc::diagnostics::check_polynomials();
    check(!error,error ? error : "shared polynomial and bypass cases");
}

void input_routing_checks() {
    using Update=InputUpdate;
    using Panel=Toolbar::Panel;
    const Workspace touch{720,1280,false}, wide{1280,720,true};
    Editor ed;
    Keyboard keys;
    Toolbar bar;
    InputRouter router{ed,keys,bar};
    auto down=[&](Bounds box,bool unavailable=false) {
        return router.touch_down(touch,box.x+box.w/2,box.y+box.h/2,unavailable);
    };
    const auto enter=touch.key(5,4,keys.columns());
    const auto approx=touch.approximate_button();
    const auto empty=down(approx);
    check(empty.wait_release && empty.update==Update::none &&
          router.dispatch("Approx",true)==Update::none,"empty Approx consumes the header touch only");

    check(router.dispatch("Catalog",true)==Update::repaint &&
          router.dispatch("f",true)==Update::repaint && router.dispatch("7",true)==Update::repaint &&
          bar.panel==Panel::catalog && ed.input.empty(),"catalog keeps focus and swallows digits");
    check(router.dispatch("Enter",true)==Update::relayout && !bar.open() && !ed.error &&
          ed.input=="factor()" && ed.cursor==7 && ed.history.empty(),"catalog Enter stops at the argument");
    router.dispatch("Undo",true);
    check(down(touch.key(2,0,keys.columns())).update==Update::relayout && ed.input=="7",
          "touch edit follows physical template undo");
    check(router.dispatch("Menu",true)==Update::repaint && down(approx).update==Update::repaint &&
          router.dispatch("Approx",true)==Update::repaint && bar.panel==Panel::math &&
          ed.input=="7" && ed.history.empty(),"an open menu blocks Approx from either source");
    const auto dismissal=down(enter);
    check(dismissal.wait_release && dismissal.update==Update::repaint && !bar.open() &&
          ed.input=="7" && ed.history.empty(),"dismissing a menu over Enter never submits the draft");
    check(down(approx,true).update==Update::none && router.dispatch("Approx",true,true)==Update::none,
          "unavailable layout disables Approx even with a valid draft");
    const auto hidden_enter=down(enter,true);
    check(hidden_enter.wait_release && hidden_enter.update==Update::relayout &&
          ed.input=="7" && ed.history.empty(),"hidden Enter only requests a redraw and consumes the contact");
    for (bool physical:{false,true}) {
        for (auto key:{"Clear","Undo","Redo","1","Enter","Left","Up","Menu","Catalog","logBase"})
            check(router.dispatch(key,physical,true)==Update::relayout && !bar.open() &&
                  ed.input=="7" && ed.cursor==1 && !ed.error && ed.history.empty() &&
                  ed.can_undo() && !ed.can_redo(),"redraw retry preserves draft, focus and undo state");
    }
    const auto retry=down(touch.paper(),true);
    check(retry.wait_release && retry.update==Update::relayout && ed.input=="7" && ed.history.empty(),
          "retrying layout consumes the tap without submitting");

    auto& session=openpicalc::Session::current();
    const auto original=session.angle();
    for (const auto& view:{touch,wide}) {
        const auto unit=view.angle_button(), info=view.status_button();
        check(unit.x==view.width-182 && unit.x+unit.w==info.x && info.x==view.width-82 &&
              info.x+info.w==view.width && unit.y==0 && info.y==0 &&
              unit.h==view.bar() && info.h==view.bar(),"angle and status fill adjacent header targets");
        for (int y:{0,view.bar()-1})
            check(view.header_hit(unit.x-1,y).empty() && view.header_hit(unit.x,y)=="Angle" &&
                  view.header_hit(info.x-1,y)=="Angle" && view.header_hit(info.x,y)=="Status" &&
                  view.header_hit(view.width-1,y)=="Status" && view.header_hit(view.width,y).empty(),
                  "angle and status meet without overlap or dead pixels");
        check(view.header_hit(info.x,-1).empty() && view.header_hit(info.x,view.bar()).empty(),
              "status ends at the worksheet");
        auto open_status=[&] { return router.touch_down(view,info.x,0).update; };
        router.dispatch("Catalog",view.physical);
        router.dispatch("Down",view.physical);
        const int focus=bar.focus;
        check(open_status()==Update::repaint && bar.panel==Panel::catalog && bar.focus==focus,
              "a header tap cannot replace the catalog or request a voltage reading");
        router.dispatch("Escape",view.physical);
        check(open_status()==Update::read_status && bar.panel==Panel::status &&
              router.touch_down(view,view.width-1,view.bar()-1).update==Update::repaint &&
              !bar.open() && session.angle()==original && ed.input=="7" && ed.cursor==1 &&
              ed.history.empty(),"opening and closing status preserves angle and draft");
    }
    const auto status=router.touch_down(wide,wide.width-40,wide.bar()/2);
    check(status.wait_release && status.update==Update::read_status && bar.panel==Panel::status &&
          router.dispatch("Down",true)==Update::repaint && router.dispatch("Up",true)==Update::repaint,
          "only entry into Status requests a voltage reading");
    check(router.dispatch("Enter",true)==Update::repaint && !bar.open() && session.angle()!=original &&
          router.touch_down(wide,wide.width-140,wide.bar()/2).update==Update::repaint &&
          session.angle()==original && ed.input=="7" && ed.history.empty(),
          "Status Enter toggles the session angle and the landscape header restores it");

    router.dispatch("Clear",true);
    type(ed,"2*3");
    check(down(enter).update==Update::relayout && ed.result=="6" && !ed.can_undo(),
          "touch Enter commits the history fixture");
    const auto sheet=compose(ed,touch.width,touch.paper_height());
    const auto& expr=row(sheet,RowKind::expression);
    auto tap_expression=[&] { return router.tap(sheet,expr.x+2,expr.axis); };
    router.dispatch("Menu",true);
    check(tap_expression()==Update::none && !ed.selection && bar.open(),
          "the worksheet ignores a stale release behind an open menu");
    router.dispatch("Escape",true);
    const auto start=router.touch_down(touch,expr.x+2,expr.axis+touch.bar());
    check(!start.wait_release && start.update==Update::none && !ed.selection &&
          tap_expression()==Update::repaint && expr.selected(ed) && ed.input.empty(),
          "a worksheet press waits for release and selection preserves row geometry");
    for (const auto& view:{touch,wide}) {
        const auto info=view.status_button();
        auto tap_info=[&] { return router.touch_down(view,info.x+info.w/2,info.y+info.h/2); };
        const auto opened=tap_info();
        check(opened.wait_release && opened.update==Update::read_status && bar.panel==Panel::status &&
              bar.focus==0 && expr.selected(ed),"tap the info icon without losing the selected expression");
        const auto closed=tap_info();
        check(closed.wait_release && closed.update==Update::repaint && !bar.open() &&
              session.angle()==original && expr.selected(ed) && ed.result=="6" && ed.history.size()==1,
              "tap the same icon to close without changing the angle or worksheet");
    }
    check(router.cancel_selection()==Update::repaint && !ed.selection &&
          router.cancel_selection()==Update::none,"drag cancels the history highlight only once");
    check(tap_expression()==Update::repaint && down(touch.tab(3)).update==Update::none &&
          expr.selected(ed) && router.dispatch("Undo",true)==Update::relayout && !ed.selection,
          "empty Undo preserves selection on the soft keyboard and clears it on A164");
    check(tap_expression()==Update::repaint && tap_expression()==Update::relayout &&
          !ed.selection && ed.input=="2*3" && ed.cursor==3 && ed.history.size()==1,
          "a second tap on the same expression only inserts it");
    check(down(enter).update==Update::relayout && ed.input.empty() && ed.history.size()==2 &&
          ed.result=="6","touch Enter evaluates after tap confirmation");

    for (bool physical:{false,true}) {
        const auto before=ed.history.size();
        type(ed,"1*");
        router.dispatch("Up",true);
        check(down(approx).update==Update::none && router.dispatch("Approx",true)==Update::none &&
              ed.selection && ed.selection->answer && ed.selection->index==before-1 &&
              ed.input=="1*" && ed.cursor==2 && ed.history.size()==before,
              "Approx leaves the selected answer and existing draft intact");
        auto confirm=[&] { return physical ? router.dispatch("Enter",true) : down(enter).update; };
        check(confirm()==Update::relayout && !ed.selection && ed.input=="1*6" &&
              ed.cursor==3 && ed.history.size()==before,
              physical ? "A164 Enter inserts once" : "soft Enter inserts once");
        check(confirm()==Update::relayout && ed.input.empty() && ed.history.size()==before+1 &&
              ed.result=="6" && ed.history.back().input=="1*6",
              physical ? "next A164 Enter evaluates" : "next soft Enter evaluates");
    }
}

struct A164Queue {
    uint8_t addr=0x6c, version=1, mode=1;
    int writes=0;
    std::vector<uint8_t> events;
    bool read(uint8_t reg,uint8_t& value) {
        switch (reg) {
        case 0xff: value=addr; break;
        case 0xfe: value=version; break;
        case 0x10: value=mode; break;
        case 2: value=uint8_t(events.size()); break;
        case 0x20:
            if (events.empty()) return false;
            value=events.front();
            events.erase(events.begin());
            break;
        default: return false;
        }
        return true;
    }
    bool normal() { ++writes; mode=0; return true; }
};

void keyboard_handoff_checks(bool reverse) {
    const Workspace portrait{720,1280,false}, wide{1280,720,true};
    Editor ed;
    Keyboard keys;
    Toolbar bar;
    InputRouter route{ed,keys,bar};
    A164Queue bus;
    openpicalc::tab5::A164 dock;
    int64_t now=0;
    openpicalc::DisplayPages pages;
    openpicalc::KeyboardQueue queue;
    auto poll=[&](int64_t elapsed) {
        auto depth=[&](uint8_t count){ queue.observe(count,ed.busy(),pages,0); };
        dock.poll_packets(now+=elapsed,bus,depth,[&](const std::string& action) {
            if (!queue.blocks(bar,action)) route.dispatch(action,dock.attached);
        });
        if (!dock.attached) queue={};
    };
    auto send=[&](std::initializer_list<uint8_t> events) {
        bus.events.insert(bus.events.end(),events);
        poll(10000);
    };
    auto tap=[&](Bounds b) {
        return route.touch_down(portrait,b.x+b.w/2,b.y+b.h/2).update;
    };
    auto selected=[&](Workspace view) {
        const auto sheet=compose(ed,view.width,view.paper_height());
        const auto& line=row(sheet,RowKind::draft);
        return ed.input=="12+34" && !ed.selection && ed.draft_selection &&
               ed.draft_selection->anchor==5 && ed.draft_selection->focus==3 && ed.cursor==3 &&
               line.math.same_run(3,5) && line.top>=0 && line.bottom<=view.paper_height();
    };

    // Check the cancellation paths separately from the complete handoff below.
    {
        Editor draft;
        Keyboard keyboard;
        Toolbar menu;
        InputRouter input{draft,keyboard,menu};
        type(draft,"12+34");
        auto cancels=[&](Workspace view,bool on_row,int delta) {
            const auto page=compose(draft,view.width,view.paper_height());
            const auto& line=row(page,RowKind::draft);
            const int y=on_row ? line.axis : view.paper_height()/2;
            return draft.select_draft(5,3,line.math) &&
                   input.drag_paper(view,page,view.width/2,y,delta)==InputUpdate::repaint &&
                   !draft.draft_selection && draft.input=="12+34" && draft.cursor==3;
        };
        check(cancels(wide,false,1) && cancels(wide,false,-1),
              "the first actual scroll in either direction cancels the draft selection");
        check(cancels(wide,true,0),"dragging on the draft row still cancels selection");
        check(cancels(portrait,false,0),
              "the docked grip rule does not change portrait dragging");
    }

    bus.addr=0x6d;
    poll(0); poll(80000);
    send({0x81,0x01,0x82,0x02,0x8c,0x0c}); // 12+
    send({0x83,0x03,0x84,0x04}); // 34
    send({0xb1,0xca,0x4a,0xca,0x4a,0x31}); // Aa + Left twice
    check(dock.attached && selected(wide),"keyboard handoff starts with 34 selected from the right");
    {
        const auto sheet=compose(ed,wide.width,wide.paper_height());
        const int x=wide.width/2, y=wide.height/2-wide.bar();
        check(!sheet.row_at(x,y) && route.drag_paper(wide,sheet,x,y,0)==InputUpdate::none &&
              selected(wide),"drifting over empty paper keeps the docked draft selection");
        check(route.drag_paper(wide,sheet,x,y,0)==InputUpdate::none && selected(wide),
              "a second motion at a scroll limit leaves both selection ends intact");
    }
    bus.addr=0;
    poll(250000);
    check(dock.disconnect_pending() && dock.attached && selected(wide) &&
          openpicalc::guard_worksheet_press(wide,ed,bar,100,wide.bar()),
          "first failed poll marks an uncertain dock without changing the draft");
    bus.addr=0x6d;
    poll(80000);
    check(!dock.disconnect_pending() && dock.attached && selected(wide),
          "a successful retry restores normal landscape input");
    bus.addr=0;
    poll(250000); poll(80000);
    check(dock.disconnect_pending() && dock.attached,"guard both missed polls before unplug");
    poll(80000);
    check(!dock.attached && !dock.disconnect_pending() && selected(portrait),
          "portrait selection keeps its anchor and active end");
    check(tap(portrait.key(2,2,keys.columns()))==InputUpdate::relayout && ed.input=="12+9" &&
          ed.cursor==4 && !ed.draft_selection,"after unplugging, touch 9 replaces only 34");
    check(tap(portrait.tab(3))==InputUpdate::relayout && selected(portrait) && ed.can_redo(),
          "touch Undo restores the selection and keeps a redo step");
    bus.addr=0x6d;
    poll(200000); poll(80000);
    check(dock.attached && selected(wide) && ed.can_redo(),"reattaching keeps the touch undo state");
    send({0xc0,0xa6,0x26,0x40}); // Ctrl+Y
    check(ed.input=="12+9" && ed.cursor==4 && !ed.draft_selection && !ed.can_redo(),
          "Ctrl+Y replays a touch replacement after docking");
    send({0xc0,0xc2,0x42,0x40}); // Ctrl+Z
    check(selected(wide),"Ctrl+Z restores the selected digits after the handoff");
    send({0x88,0x08,0xc0,0xa6,0x26,0x40}); // 8, Ctrl+Y
    check(!ed.can_redo() && ed.input=="12+8" && ed.cursor==4 && ed.history.empty(),
          "replacement after undo discards the old redo branch without submitting");
    send({0xbd,0x3d});
    check(ed.history.size()==1 && ed.history.back().input=="12+8" && ed.result=="20",
          "the completed handoff submits one calculation");

    // Keep a mixed worksheet, including two independent entries with the
    // same answer. Check the actual expressions and fraction metadata too.
    type(ed,"sqrt");
    for (auto key:{"Frac","9","Next","4","Enter","Up","Up","Enter","Enter"}) ed.press(key);
    type(ed,"12+34+56");
    ed.press("Enter");
    check(ed.history.size()==4 && ed.history[1].answer=="3/2" && ed.history[2].answer=="3/2" &&
          ed.history[3].answer=="102","recalculated fractions and a sum stay on the worksheet");

    // Ctrl+* inserts a structured fraction. Tab into its denominator, then
    // choose logBase using Ctrl+K, L, Down three times and Enter.
    send({0xc0,0x98,0x18,0x40,0x81,0x01,0xa0,0x20});
    check(ed.input=="(1)/()" && ed.fraction_bars==std::vector<int>{3} && ed.cursor==5,
          "the fraction template shortcut and Tab put the caret in the denominator");
    send({0xc0,0xb9,0x39,0x40,0xba,0x3a});
    send({0xcb,0x4b,0xcb,0x4b,0xcb,0x4b});
    check(bar.panel==Toolbar::Panel::catalog && bar.command("Enter")=="logBase" &&
          ed.input=="(1)/()" && ed.cursor==5,"catalog navigation leaves the open fraction untouched");
    send({0xbd,0x3d});
    check(!bar.open() && ed.input=="(1)/(log(,))" && ed.cursor==10 && ed.history.size()==4,
          "the logBase shortcut opens the base without submitting the fraction");
    send({0x82,0x02,0xa0,0x20}); // 2, Tab
    check(ed.input=="(1)/(log(,2))" && ed.cursor==9 && ed.history.size()==4,
          "Tab moves from the base into the empty argument in the denominator");
    send({0x88,0x08}); // 8
    check(ed.input=="(1)/(log(8,2))" && ed.cursor==10 && ed.history.size()==4,
          "the argument stays inside the denominator until submission");
    send({0xbd,0x3d});
    check(ed.history.size()==5 && ed.input.empty() && ed.result=="1/3",
          "a nested keyboard fraction evaluates exactly on the final Enter");

    // Continue with a sixth calculation, then select its tail in either direction.
    send({0x82,0x02,0x96,0x16,0x81,0x01,0x85,0x05}); // 2 ^ 1 5
    send({0x8a,0x0a,0x8a,0x0a,0xbd,0x3d}); // 0 0 Enter
    check(ed.history.size()==6 && ed.history[4].answer=="1/3" && ed.result.size()==452 &&
          ed.result.substr(448)=="9376","keyboard power follows the nested fraction in one session");
    const auto page=compose(ed,wide.width,wide.paper_height());
    const auto original=ed.history;
    auto intact=[&] {
        return ed.history.size()==original.size() &&
            std::equal(original.begin(),original.end(),ed.history.begin(),[](const auto& a,const auto& b) {
                return a.input==b.input && a.answer==b.answer && a.fraction_bars==b.fraction_bars &&
                       a.approximate==b.approximate;
            });
    };
    const auto& answer=row(page,RowKind::answer,5);
    check(answer.math.plain_size>0 && !answer.math.rows.empty() && answer.math.rows.back().begin<=448 &&
          answer.math.rows.back().end==452,"the final landscape row contains all four target digits");
    const auto& tail=answer.math.rows.back();
    const int step=math_advance('0',answer.math.plain_size);
    const int x=answer.x+tail.x+tail.width-step/2, y=answer.axis+(tail.top+tail.bottom)/2;
    const int start=reverse ? x : x-3*step, end=reverse ? x-3*step : x;
    check(route.tap(page,start,y)==InputUpdate::repaint && answer.select_range(ed,start,y,end,y) &&
          ed.selection && ed.selection->anchor==(reverse ? 452 : 448) &&
          ed.selection->focus==(reverse ? 448 : 452) && intact(),
          "drag selects only 9376 without changing any of the six entries");

    int offset=0;
    auto visible_tail=[&](Workspace view) {
        const auto paper=vertical_sheet(ed,view.width,view.paper_height());
        const int height=view.paper_height();
        offset=paper.reveal_selection(ed,height,offset);
        const auto& line=row(paper,RowKind::answer,5);
        if (line.math.rows.empty()) return false;
        const auto& last=line.math.rows.back();
        return intact() && line.selected(ed) && ed.history_focus_source()==(reverse ? 448 : 451) &&
               ed.selection->begin()==448 && ed.selection->end()==452 &&
               last.begin<=448 && last.end==452 && line.axis+last.top+offset>=0 &&
               line.axis+last.bottom+offset<=height;
    };
    auto detach=[&] {
        bus.addr=0;
        poll(250000);
        check(dock.disconnect_pending() && openpicalc::guard_worksheet_press(wide,ed,bar,x,y+wide.bar()) &&
              !openpicalc::guard_worksheet_press(wide,ed,bar,x,wide.bar()-1),
              "a pending unplug protects the selected history digits but leaves the header active");
        poll(80000); poll(80000);
    };
    auto attach=[&] { bus.addr=0x6d; poll(200000); poll(80000); };
    detach();
    check(!dock.attached && visible_tail(portrait),"selected tail survives unplug in portrait");
    attach();
    check(dock.attached && visible_tail(wide),"reattaching preserves the range and its direction");
    detach();
    check(!dock.attached && visible_tail(portrait),"a second rotation keeps the selected tail visible");
    check(tap(portrait.key(5,4,keys.columns()))==InputUpdate::relayout && !ed.selection &&
          ed.input=="9376" && ed.cursor==4 && intact(),
          "touch Enter recalls the four digits without another calculation");
    check(tap(portrait.tab(3))==InputUpdate::relayout && ed.input.empty() && ed.can_redo() &&
          intact(),"touch Undo removes only the recalled digits");
    attach();
    send({0xc0,0xa6,0x26,0x40}); // Ctrl+Y
    check(dock.attached && ed.input=="9376" && ed.cursor==4 && intact(),
          "keyboard Redo restores 9376 with all six expressions and answers intact");

    pages.replace_worksheet(wide.paper());
    send({0xbb,0x3b,0xbd,0x3d}); // Up, Enter
    send({0xbb,0x3b,0xc0,0xbd,0x3d,0x40}); // Up, Ctrl+Enter
    send({0xbb,0x3b,0x8d,0x0d}); // Up, Del
    check(ed.input=="9376" && intact() && !ed.selection,
          "queued confirmations and delete after missed arrows leave 9376 untouched");
    send({0x8d,0x0d});
    check(ed.input=="937","a standalone delete in a later poll still edits the draft");
    pages={};
    send({0xbb,0x3b,0x8d,0x0d});
    check(ed.input=="937" && ed.history.size()==5 && ed.history.back().answer=="1/3",
          "Up and Del on a visible history item delete the pair and keep the draft");
}

void keyboard_dock_checks() {
    const Workspace touch{720,1280,false}, wide{1280,720,true};
    Toolbar bar;
    auto tap=[&](int x,int y) { return bar.route(bar.hit(touch,x,y)); };
    check(tap(95,22).empty() && tap(95,84).empty() && tap(95,90)=="Undo" && !bar.open(),
          "Scratchpad > Edit > Undo returns one editor action");
    check(tap(590,32)=="Angle" && tap(689,32).empty() && bar.panel==Toolbar::Panel::status &&
          tap(689,195).empty() && bar.open() && tap(36,994).empty() && !bar.open(),
          "status rows and dismissal never dispatch underlying keys");
    bar.route(bar.hit(wide,34,25)); bar.route("Down"); bar.route("Enter");
    check(bar.route("Enter")=="diff" && !bar.open(),"wide math menu selects Calculus by arrow and Enter");
    Editor portrait;
    Keyboard soft;
    InputRouter finger{portrait,soft,bar};
    auto press=[&](Bounds b) { finger.touch_down(touch,b.x+b.w/2,b.y+b.h/2); };
    press(touch.key(0,0,soft.columns())); // Menu > Algebra > Factor
    press(bar.row_bounds(touch,0));
    press(bar.row_bounds(touch,0));
    check(!bar.open() && portrait.input=="factor()" && portrait.cursor==7 && portrait.history.empty(),
          "touch Algebra inserts a template, without solving");
    auto key=[&](int r,int c) { press(touch.key(r,c,soft.columns())); };
    key(1,0); key(0,3); key(4,1); key(0,4); key(4,3); key(4,0); // x Power 2 Next - 1
    check(portrait.input=="factor(x^(2)-1)" && portrait.history.empty(),"touch factor draft before Enter");
    key(5,4);
    check(portrait.history.size()==1 && portrait.result=="(x-1)*(x+1)","touch Enter evaluates factor once");
    for (auto tab:{"123 + -","ABC","Functions"}) {
        soft.select(tab);
        bool ok=true;
        for (int r=0;r<Keyboard::rows;++r) for (int c=0;c<soft.columns();++c) {
            auto b=touch.key(r,c,soft.columns());
            ok&=soft.hit(touch,b.x,b.y)==soft.label(r,c) &&
                soft.hit(touch,b.x+b.w-1,b.y+b.h-1)==soft.label(r,c) &&
                soft.hit(wide,b.x,b.y).empty();
        }
        check(ok,"portrait key corners and landscape keyboard exclusion");
    }
    A164Queue bus;
    openpicalc::tab5::A164 device;
    Editor ed;
    InputRouter router{ed,soft,bar};
    auto tick=[&](int64_t us) {
        auto update=InputUpdate::none;
        device.poll(us,bus,[&](const std::string& action){ update=router.dispatch(action,device.attached); });
        return update;
    };
    tick(0); bus.addr=0x6d; bus.version=0xff; tick(200000);
    bus.version=1; bus.mode=7; tick(400000);
    bus.mode=1; tick(600000); tick(679999);
    check(!device.attached && !bus.writes,"wrong identity, invalid mode or a single hit leaves touch available");
    bus.events={0xc0,0xb9,0x40,0x39,0xb5,0x35,0xbd,0x3d}; // Ctrl+K, release Ctrl first, F, Enter
    tick(680000);
    check(device.attached && bus.writes==1 && bus.events.size()==8,
          "confirm and read back Normal before draining first physical key");
    tick(690000);
    check(!bar.open() && ed.input=="factor()" && ed.cursor==7 && ed.history.empty(),
          "A164 Ctrl+K F Enter only inserts the factor template");
    bus.events={0xc3,0x43,0x96,0x82,0xa0,0x8b,0x81,0x9a,0xbd,0x3d};
    tick(700000);
    check(ed.input=="factor(x^(2)-1)" && ed.history.empty() && bus.events.size()==2,
          "queue drains at most eight events per poll and ignores release");
    tick(710000);
    check(ed.history.size()==1 && portrait.history.size()==1 &&
          ed.history.back().input==portrait.history.back().input &&
          ed.result==portrait.result && ed.result=="(x-1)*(x+1)",
          "A164 Enter evaluates the same expression as touch");
    bus.events={0x89,0xb0,0x98,0x30,0x85,0x8d,0xad,0xff};
    tick(720000);
    check(ed.input=="9" && ed.fraction_bars.empty(),"Sym+* enters slash and two deletes leave 9");
    bus.events={0xc0,0xc2,0x40,0xc0,0xa6,0x40};
    tick(730000);
    check(ed.input=="9" && ed.cursor==1 && !ed.can_redo(),"physical undo/redo retains the single digit");
    for (int i=1;i<100;++i) ed.history.push_back({"1234","1234"});
    ed.select_history(0,true);
    for (auto geometry:{wide,touch}) {
        auto sheet=vertical_sheet(ed,geometry.width,geometry.paper_height());
        auto offset=sheet.reveal_selection(ed,geometry.paper_height(),0);
        const auto& answer=row(sheet,RowKind::answer,0);
        check(answer.selected(ed) && answer.top+offset>=0 && answer.bottom+offset<=geometry.paper_height(),
              "reflow keeps the oldest selected answer visible");
        ed.select_history(99,false);
        auto next=sheet.reveal_selection(ed,geometry.paper_height(),offset);
        check(row(sheet,RowKind::expression,99).bottom+next<=geometry.paper_height(),
              "navigation scrolls the newest selected input into view");
        ed.select_history(0,true);
    }

    // Scratchpad, keyboard only. Type 1/3+1/6, approximate once, then recall the original.
    ed=Editor{};
    bus.events={0x81,0xb0,0x98,0x30,0x83,0x8c,0x81,0xb0,0x98,0x30,0x86};
    tick(740000); tick(750000);
    check(ed.input=="1/3+1/6" && ed.cursor==7 && ed.fraction_bars.empty(),
          "A164 ordinary division stays inline before submission");
    bus.events={0xc0,0xbd,0x3d,0x40}; // Ctrl+Enter, release both
    tick(760000);
    check(ed.history.size()==1 && ed.history.back().approximate && ed.result=="0.5",
          "A164 Ctrl+Enter approximates once");
    bus.events={0xbb,0x3b,0xbb,0x3b}; // Up to answer, Up to original
    tick(770000);
    check(ed.selection && !ed.selection->answer && ed.selection->index==0 && ed.input.empty(),
          "A164 arrows select the original instead of the decimal answer");
    bus.events={0xbd,0xbd,0x3d}; // Repeated down before release
    tick(780000);
    check(!ed.selection && ed.input=="(1)/(3)+(1)/(6)" && ed.fraction_bars.size()==2 &&
          ed.cursor==int(ed.input.size()) && ed.history.size()==1,
          "A164 Enter recalls both fractions without a new result");
    bus.events={0xbd,0x3d};
    tick(790000);
    check(ed.history.size()==2 && !ed.history.back().approximate && ed.result=="1/2",
          "A164 next Enter evaluates the original exactly");

    router.defer_submission=true;
    bus.events={0xbb,0x3b,0xbd,0x3d,0xbd,0x3d};
    check(tick(800000)==InputUpdate::submit_exact && ed.input=="(1)/(2)" && ed.history.size()==2,
          "two complete Enter taps in one poll recall and request evaluation");
    auto request=ed.begin_submission(false);
    check(request.has_value(),"start pending evaluation from the keyboard");
    bus.events={0x87,0x87,0xc0,0xbd}; // Repeated digits, then Ctrl+Enter while busy.
    check(tick(810000)==InputUpdate::none && ed.input=="77" && ed.busy(),
          "busy Ctrl+Enter preserves repeated digits");
    ed.finish_submission(openpicalc::Session::current().evaluate(*request));
    tick(820000); // An empty poll is not a release.
    bus.events={0x40,0xbd};
    check(tick(830000)==InputUpdate::none && ed.input=="77" && ed.history.size()==3,
          "holding Enter across completion and Ctrl release cannot submit a draft");
    bus.events={0xc1,0x3d,0x41,0xc0,0xbd}; // Enter up under Alt, then Ctrl+Enter.
    check(tick(840000)==InputUpdate::submit_approx,
          "release under Alt rearms the next physical Ctrl+Enter");
    bus.addr=0;
    tick(930000); // One bad identity check preserves the held key.
    bus.addr=0x6d;
    bus.events={0x40,0xbd};
    check(tick(1010000)==InputUpdate::none && device.attached,
          "a transient dock read failure is not a key release");
    bus.addr=0;
    tick(1260000); tick(1340000); tick(1420000);
    check(!device.attached,"confirmed unplug while Enter is held");
    bus.addr=0x6d;
    tick(1620000); tick(1700000);
    bus.events={0xbd,0x3d};
    check(tick(1710000)==InputUpdate::submit_exact && device.attached,
          "reconnecting the dock accepts the first Enter after a lost release");
}

void approximation_checks() {
    using openpicalc::Session;
    auto& cas=Session::current();
    const auto approx=Session::Evaluation::approximate;
    Editor ed;
    ed.press("Approx");
    check(ed.history.empty() && ed.input.empty(),"approx ignores empty draft");
    for (auto key:{"Enter","Approx","Enter"}) {
        type(ed,"1/3+1/6");
        ed.press(key);
        const bool approximate=std::string_view(key)=="Approx";
        check(!ed.error && ed.input.empty() && ed.result==(approximate ? "0.5" : "1/2") &&
              ed.history.back().approximate==approximate && ed.history.back().input=="1/3+1/6",
              "exact and approximate submissions keep the same editable expression");
        check(cas.evaluate("ans()").text==ed.result,"last answer matches the requested evaluation");
    }
    check(ed.history.size()==3,"one row per submission");
    ed.press("2");
    ed.select_history(1,false);
    ed.press("Approx");
    check(ed.input=="2" && ed.cursor==1 && ed.selection && ed.history.size()==3,
          "approx cannot submit an existing draft during history selection");
    ed.press("Escape"); ed.press("Clear");
    ed.select_history(1,false);
    ed.press("Approx");
    check(ed.selection && ed.history.size()==3 && ed.input.empty(),"approx preserves selection");
    ed.press("Enter");
    check(ed.input.find("approx")==std::string::npos && !ed.input.empty(),"recall has no wrapper");
    ed.press("Enter");
    check(ed.result=="1/2" && !ed.history.back().approximate,"recalled expression is exact by default");
    ed.recall(1,true);
    check(ed.input=="0.5" && ed.cursor==3,"recall decimal answer without visual marker");
    ed.press("Clear");
    for (auto key:{"Frac","1","Next","Approx"}) ed.press(key);
    check(ed.error && ed.history.size()==4 && ed.cursor==5 && ed.can_undo(),
          "approx missing denominator preserves draft and targets missing field");
    ed.press("2"); ed.press("Approx");
    check(!ed.error && ed.result=="0.5" && ed.history.back().fraction_bars.size()==1,
          "approx on a corrected fraction preserves the template");
    ed.press("1+*2"); ed.press("Approx");
    check(ed.error && ed.input=="1+*2" && ed.history.size()==5 && cas.evaluate("ans()").text=="0.5",
          "invalid approx preserves last success and draft");
    ed.press("Clear");
    check(cas.evaluate("1/3",approx).text=="0.333333333333" &&
          cas.evaluate("sqrt(2)",approx).text=="1.41421356237","Giac rounds rational and radical");
    check(cas.evaluate("apcheck:=0").ok && cas.evaluate("apcheck:=apcheck+1/3",approx).ok &&
          cas.evaluate("apcheck").text=="1/3","assignment runs once and stores its exact value");
    check(cas.evaluate("purge(apcheck)").ok,"remove test variable");
    check(cas.evaluate("1/3").text=="1/3","approx does not change session mode");
    const auto shared=openpicalc::diagnostics::check_approximation();
    check(!shared,shared ? shared : "portrait and landscape approx touch, ans and recall");
    for (const auto geometry:{Workspace{720,1280,false},Workspace{1280,720,true}}) {
        const auto b=geometry.approximate_button();
        check(geometry.header_hit(b.x,b.y)=="Approx" &&
              geometry.header_hit(b.x+b.w-1,b.y+b.h-1)=="Approx" &&
              geometry.header_hit(b.x+b.w,b.y).empty() &&
              geometry.header_hit(b.x,b.y+b.h).empty() &&
              geometry.header_hit(geometry.width-150,12)=="Angle","approx button bounds avoid angle");
    }
    Editor wrapped;
    // Account for the approximation sign before fitting the first row.
    const int capacity=(720-2*Worksheet::margin-history_math_size)/math_advance('7',history_math_size);
    for (int len:{capacity,capacity+1,101,160}) {
        wrapped.history.emplace_back("x+1",std::string(len,'7'));
        wrapped.history.back().approximate=true;
        const auto sheet=compose(wrapped,720,592);
        const auto& line=row(sheet,RowKind::answer,wrapped.history.size()-1);
        check(line.approx_width==history_math_size && line.math.rows.empty()==(len==capacity) &&
              line.approx_left()>=Worksheet::margin && line.x+line.math.width<=720-Worksheet::margin &&
              line.contains(line.approx_left(),line.axis),"approximate answer wraps just past the available width and keeps its margin");
        const auto& expression=row(sheet,RowKind::expression,wrapped.history.size()-1);
        check(expression.axis!=line.axis || expression.x+expression.math.width+2*SheetLine::padding <
              line.approx_left(),"approx marker does not steal the original expression");
    }
    cas.set_angle(Session::Angle::degrees);
    check(cas.evaluate("sin(30)",approx).text=="0.5" && cas.angle()==Session::Angle::degrees &&
          cas.evaluate("sin(30)").text=="1/2","single approx respects angle and leaves it intact");
    cas.set_angle(Session::Angle::radians);
}

void catalog_checks() {
    const auto shared=openpicalc::diagnostics::check_catalog();
    check(!shared,shared ? shared : "shared catalog hit, log base and value, recall, ln and gcd");
    const Workspace touch{720,1280,false}, wide{1280,720,true};
    for (const auto display:{touch,wide}) {
        Toolbar menu;
        menu.route("Menu"); menu.route("Down"); menu.route("Down"); menu.route("Enter");
        check(menu.panel==Toolbar::Panel::catalog && menu.pages()==4 &&
              menu.row_bounds(display,menu.count()-1).y+70<=display.tabs_top(),
              "catalog fits between toolbar and keyboard in both orientations");
        auto tap=[&](Bounds b){return menu.route(menu.hit(display,b.x+b.w/2,b.y+b.h/2));};
        for (const auto& fn:functions) {
            auto entry=menu.item(menu.focus);
            check(std::string_view(entry.action)==fn.action && std::string_view(entry.title)==fn.signature,
                  "A-Z catalog visits each signature in order across page breaks");
            menu.route("Down");
        }
        check(menu.page==0 && menu.focus==1,"catalog wraps after last function");
        tap(menu.cell(display,7,0));
        check(menu.page==3,"previous wraps to last page");
        tap(menu.cell(display,7,2));
        check(menu.page==0,"next wraps to first page");
        tap(menu.cell(display,0,int(Group::numbers)));
        menu.route("Right"); menu.route("Down"); menu.route("Down");
        check(menu.group==Group::numbers && menu.page==1 && menu.focus==3 &&
              tap(menu.row_bounds(display,6)).empty() && menu.open(),"blank rows never insert");
        menu.route("Next");
        check(menu.group==Group::trig && menu.page==0 && menu.focus==1,"Tab changes category");
        menu.route("F");
        check(menu.route("Enter")=="factor" && !menu.open(),"jump to F, Enter inserts factor");
        Editor draft;
        draft.press("7");
        menu.route("Catalog");
        for (auto k:{"5","Undo","Del","Clear","Approx","Escape"})
            if (auto action=menu.route(k); !action.empty()) draft.press(std::string(action));
        check(!menu.open() && draft.input=="7" && draft.can_undo() && draft.history.empty(),
              "cancel catalog preserves cursor, undo and draft");
    }
    Keyboard keys;
    for (const auto& fn:functions) {
        Editor ed;
        keys.select("Functions");
        bool inserted=false;
        for (int r=0;r<keys.rows && !inserted;++r) for (int c=0;c<keys.columns();++c)
            if (std::string_view(keys.label(r,c))==fn.action) {
                inserted=keys.activate(r,c,ed);
                break;
            }
        check(inserted && keys.page()==Keyboard::Page::numbers && ed.history.empty() &&
              ed.draft_layout().fields.size()==(fn.binary || std::string_view(fn.action)=="logBase" ? 2u : 1u),
              "quick key inserts editable fields and returns to numbers");
        ed.press("Del");
        check(ed.input.empty() && ed.cursor==0,"empty function deletion");
    }
    for (const auto& example: {std::pair{"log(100)","2"},{"ln(1)","0"},{"log(8,2)","3"},
         {"log(2,8)","1/3"},{"log(1/100)","-2"},{"log(8,1/2)","-3"},{"log(8,4)","3/2"},
         {"log(0.00000000000001)","-14.0"},{"log(100,10)","2"},{"log(8,1+1)","3"},
         {"log(log(10000),2)","2"},{"log(gcd(8,4),2)","2"},{"log(8,log(100))","3"},
         {"2log(100)","4"},{"diff(log(x),x)","1/x/ln(10)"},{"log10(100)","2"},
         {"mylog(100)","mylog(100)"},{"lcm(12,18)","36"},{"gcd(84,30)","6"},
         {"simplify((x^2-1)/(x-1))","x+1"},{"atan(1)","pi/4"},{"asin(0)","0"},
         {"acos(1)","0"},{"tan(0)","0"},{"exp(0)","1"},{"floor(-3/2)","-2"},
         {"ceil(-3/2)","-1"},{"abs(-8)","8"},{"round(2.3)","2"},{"exact(0.125)","1/8"},
         {"numer(9/12)","3"},{"denom(9/12)","4"}}) {
        Editor ed;
        type(ed,example.first); ed.press("Enter");
        check(!ed.error && ed.result==example.second && ed.history.size()==1,example.first);
    }
    using openpicalc::Session;
    auto& cas=Session::current();
    auto calc=[&](std::string s){return cas.evaluate(s,Session::Evaluation::standard,Session::Syntax::calculator);};
    check(calc("log (100)").text=="2" && cas.evaluate("log(100)").text=="ln(100)" &&
          calc("\"log(100)\"").text=="\"log(100)\"","calculator log preserves native Giac and strings");
    check(calc("log(8,2)").text=="3" && cas.evaluate("quest()").text=="log(8,2)",
          "Giac input history preserves calculator spelling");
    check(calc("logcounter:=1").ok && calc("log(8,(logcounter:=logcounter+1))").text=="3" &&
          calc("logcounter").text=="2" && calc("purge(logcounter)").ok,"log base assignment runs once");
    Editor ed;
    for (auto s:{"log(0)","log(-2)","log(8,0)","log(8,2-1)","log(8,-2)","log(8,2,3)"}) {
        type(ed,s); ed.press("Enter");
        check(ed.error && ed.history.empty() && ed.input==s,"invalid log base or arity preserves draft");
        ed.press("Clear");
    }
    type(ed,"log(2)"); ed.press("Approx");
    check(!ed.error && ed.result=="0.301029995664","log(2) approximation after errors");
    ed.recall(0,false); ed.press("Enter");
    check(ed.result=="ln(2)/ln(10)" && ed.history.back().input=="log(2)","exact recalled log(2)");
    for (auto key:{"logBase","2","Next","8",")","+","1","Enter"}) ed.press(key);
    check(ed.result=="4" && ed.history.back().input=="log(8,2)+1","close log template at value");
    ed.press("logBase"); ed.press("Next");
    check(ed.input=="log(,10)" && ed.cursor==4,"Next supplies the default base");
    ed.press("Undo");
    check(ed.input=="log(,)" && ed.cursor==5,"undo default base");
    ed.press("2"); ed.press("Enter");
    check(ed.error && ed.cursor==4,"missing log value focused");
    ed.press("8"); ed.press("Next");
    check(ed.input=="log(8,2)" && ed.cursor==8,"Next after value exits template");
    ed.press("Left"); ed.press("Left"); ed.press("Left");
    check(ed.cursor==7,"left from value reaches end of subscript");
    ed.press("Del"); ed.press("Del");
    check(ed.input=="log(8)" && ed.cursor==5,"delete empty base keeps the argument");
    ed.press("Undo"); ed.press("Undo");
    check(ed.input=="log(8,2)" && ed.cursor==7,"restore base and caret");
    ed.press("Del"); ed.press("4"); ed.press("Next"); ed.press("Right"); ed.press("Del"); ed.press("16");
    ed.press("Enter");
    check(ed.result=="2" && ed.history.back().input=="log(16,4)","edit both log fields");
    ed.press("logBase"); ed.press("2"); ed.press("Next"); ed.press("Frac"); ed.press("16");
    ed.press("Next"); ed.press("4"); ed.press("Enter");
    check(ed.result=="2" && ed.history.back().input=="log((16)/(4),2)","fraction inside log");
    ed.recall(ed.history.size()-1,false);
    check(ed.fraction_bars.size()==1 && ed.draft_layout().fields.size()==4,
          "recall preserves fraction and log fields");
}

#include "input_parity.hpp"
#include "number_input.hpp"
#include "template_roundtrip.hpp"
#include "edit_selection.hpp"
#include "history_undo.hpp"
#include "log_selection.hpp"
#include "selection_scroll.hpp"
#include "landscape_background.hpp"
#include "response_probe.hpp"
#include "short_taps.hpp"
#include "submission.hpp"

void math_raster_checks() {
    using openpicalc::tab5::math_raster;
    // FreeSerif24pt7b 0,3,5,6,8,9 and italic x end two rows below
    // the baseline. The upright left parenthesis ends nine rows below.
    constexpr int ascent=33;
    const auto last_row=[](int height,int end) {
        const auto r=math_raster(height,ascent,end-ascent);
        const int sy=int(r.size_y()*65536);
        return (end*sy>>16)-((end-1)*sy>>16);
    };
    check(last_row(active_math_size,35)==1 && last_row(history_math_size,42)==1,
          "preserve the curved lower edge in drafts, recent answers and compact history");

    bool inside=true, stable=true;
    for (int height=20;height<=active_math_size;height+=2) {
        const int original=height*65536/46;
        // Bottom offsets in the two 24pt faces, including tall descenders.
        for (int end:{10,14,19,20,25,34,35,37,38,40,41,42,43,44}) {
            const auto r=math_raster(height,ascent,end-ascent);
            const int sy=int(r.size_y()*65536);
            const int top=r.baseline+(-ascent*sy>>16);
            inside &= top>=0 && top+(end*sy>>16)<=height && last_row(height,end)==1;
            if ((end*original>>16)!=((end-1)*original>>16))
                stable &= sy==original && r.baseline==3*height/4;
        }
    }
    check(inside && stable,"all math sizes preserve the last row within the cell and leave intact glyphs alone");
}

int main() {
    math_raster_checks();
    input_parity::checks();
    number_input::checks();
    submission_checks();
    edit_selection_checks();
    history_undo_checks();
    response_probe_checks();
    short_taps::checks();
    catalog_checks();
    approximation_checks();
    input_routing_checks();
    keyboard_dock_checks();
    for (bool reverse:{false,true}) keyboard_handoff_checks(reverse);
    polynomial_checks();
    check(!openpicalc::diagnostics::check_draft_operators(),"draft arithmetic operators have no empty slot");
    const auto product_issue=openpicalc::diagnostics::check_product_recall();
    check(!product_issue,product_issue ? product_issue : "recalled dot and new cross evaluate and recall as dots");
    fraction_selection_checks();
    endpoint_checks();
    log_selection_checks();
    selection_scroll_checks();
    landscape_background_checks();
    const auto edge_issue=openpicalc::diagnostics::check_selection_edges();
    check(!edge_issue,edge_issue ? edge_issue : "shared log, decimal, scientific and long answer diagnostics");
    radical_selection_checks();
    history_selection_checks();
    recall_integrity_checks();
    check(!openpicalc::diagnostics::check_expand_recall(1280,300),"expand a recalled factorization through the catalog and Undo");
    check(!openpicalc::diagnostics::check_fraction_undo(),"shared device check restores the denominator and computes 4/115");
    const auto undo_issue=openpicalc::diagnostics::check_submission_undo();
    check(!undo_issue,undo_issue ? undo_issue : "eight Undo steps distinguish the original draft from Clear");
    Editor direct_expand;
    type(direct_expand,"expand((x+2)^2)");
    direct_expand.press("Enter");
    check(direct_expand.result=="x^2+4*x+4","direct expand computes a different polynomial");
    direct_expand.press("expand");
    direct_expand.press("Enter");
    check(direct_expand.error && direct_expand.result=="Fill the argument" && direct_expand.cursor==7,
          "empty expand leaves focus on its required argument");
    {
        Editor workload;
        auto redraw=[&] { (void)compose(workload,1280,300); };
        check(openpicalc::diagnostics::fill_history(workload,redraw),"memory diagnostic commits 100 verified Giac answers");
        check(vertical_sheet(workload,1280,300).scroll_limit>0,"memory diagnostic history can scroll");
        check(openpicalc::diagnostics::correct_fraction(workload,redraw),"memory diagnostic recalls and edits inner denominator");
    }
    mixed_operand_checks();
    function_field_checks();
    nested_template_checks();
    template_roundtrip::checks();
    missing_field_checks();
    draft_space_checks();
    wrapping_checks();
    operator_display_checks();
    product_recall_checks();
    argument_recall_checks();
    history_hit_checks();
    draft_undo_checks();
    division_checks();
    power_recall_checks();
    backspace_checks();
    CaretBlink blink;
    const int64_t started=5000000000LL;
    blink.restart(started);
    check(blink.visible(started) && blink.visible(started+499999),"caret is immediately visible for half a second");
    check(!blink.visible(started+500000) && !blink.visible(started+999999) && blink.visible(started+1000000),
          "idle caret alternates hidden and visible every 500 ms");
    blink.restart(started+650000);
    check(blink.visible(started+650000) && blink.visible(started+1149999) && !blink.visible(started+1150000),
          "editing during the dark phase restarts a full visible interval");
    openpicalc::WorksheetRecovery recovery;
    recovery.rebuilt();
    check(!recovery.pending() && !recovery.missing(),"ordinary layout never blocks input");
    recovery.fail();
    recovery.submitted(50); // The error page itself cannot restore editing.
    recovery.refresh(53);
    check(recovery.missing() && !recovery.pending(),"warning frames leave the worksheet unavailable");
    recovery.rebuilt();
    recovery.refresh(56);
    check(recovery.pending() && !recovery.missing(),"no edits before a restored frame can be submitted");
    recovery.submitted(56);
    recovery.refresh(57);
    check(recovery.pending(),"a single racing refresh cannot resume editing");
    recovery.fail();
    recovery.refresh(58);
    check(recovery.missing(),"another failed redraw cancels the previous recovery");
    recovery.rebuilt();
    recovery.submitted(UINT32_MAX);
    recovery.submitted(0);
    recovery.refresh(0);
    check(recovery.pending(),"recovery waits across refresh counter wrap");
    recovery.refresh(1);
    check(!recovery.missing() && !recovery.pending(),"first restored frame resumes input after two refreshes");
    openpicalc::DisplayPages ring;
    uint32_t epoch=UINT32_MAX-1;
    check(ring.writable(epoch)==1,"initial draw avoids active page zero");
    check(ring.writable(epoch,2)==2 && ring.writable(epoch,0)==1,"prefer a matching cached blink page but never the active page");
    ring.submit(1,epoch);
    check(ring.writable(epoch,2)==-1 && ring.writable(epoch+1,0)==2 && ring.writable(epoch+2,0)==0,
          "cached blink pages respect DMA retirement across refresh counter wrap");
    check(ring.writable(epoch)==-1 && ring.writable(epoch+1)==2,"pending page and just retired page remain protected");
    ring.submit(2,epoch+1);
    check(ring.writable(0)==0,"retired page becomes writable after two refreshes across wrap");
    Editor scroll_editor;
    for (int i=0;i<16;++i) scroll_editor.history.push_back({"sqrt(4/9)","2/3"});
    const auto retained=vertical_sheet(scroll_editor,1280,300);
    bool aligned=true;
    for (int offset : {0,17,148,retained.scroll_limit}) {
        auto visible=compose(scroll_editor,1280,300,offset);
        for (const auto& line:visible.lines) {
            const auto& base=row(retained,line.kind,line.index);
            aligned &= base.top+offset==line.top && base.axis+offset==line.axis && base.x==line.x;
        }
    }
    check(aligned,"vertical translation matches independent layout from newest to oldest");
    history_checks();
    auto& cas=openpicalc::Session::current();
    using Angle=openpicalc::Session::Angle;
    cas.evaluate("17");
    cas.set_angle(Angle::degrees);
    check(cas.angle()==Angle::degrees && cas.evaluate("ans()").text=="17" &&
          cas.evaluate("sin(30)").text=="1/2","DEG changes real math, preserves previous answer");
    cas.set_angle(Angle::radians);
    check(cas.angle()==Angle::radians && cas.evaluate("sin(pi/6)").text=="1/2",
          "RAD restores exact trigonometry");
    const auto mode_issue=openpicalc::diagnostics::check_input_modes();
    check(!mode_issue,mode_issue ? mode_issue : "portrait and A164 landscape share draft and selections");
    check(!openpicalc::diagnostics::check_expand_recall(720,592),"portrait expand from history");
    {
        // Same eight touch targets and intermediate drafts as --touch-test.
        Workspace panel{720,1280,false};
        Keyboard pad;
        Editor draft;
        struct Hit { int row,col; const char* expected; };
        const Hit path[]={{4,0,"1"},{4,1,"12"},{5,3,"12+"},{4,2,"12+3"},
                          {3,1,"12+35"},{2,4,"12+3"},{3,0,"12+34"},{5,4,""}};
        for (auto hit:path) {
            auto cell=panel.key(hit.row,hit.col,pad.columns());
            auto key=pad.hit(panel,cell.x+cell.w/2,cell.y+cell.h/2);
            check(pad.apply(key,draft) && draft.input==hit.expected &&
                  draft.cursor==int(draft.input.size()),"portrait touch trace key and caret");
        }
        check(draft.history.size()==1 && draft.result=="46","touch trace commits exactly one answer");
    }
    {
        using openpicalc::diagnostics::prepare_recall_history;
        Editor trial;
        trial.press("7");
        check(prepare_recall_history(trial) && trial.input=="7" && trial.cursor==1,
              "manual setup refuses an active draft");
        trial.press("Undo");
        check(prepare_recall_history(trial) && trial.can_redo(),"manual setup preserves redo");
        trial.press("Redo");
        trial.press("Clear");
        check(prepare_recall_history(trial) && trial.can_undo(),"manual setup preserves undo");
        trial.reset_draft();
        check(!prepare_recall_history(trial) && trial.history.size()==100 &&
              trial.history.front().input=="(3)/(4)" && trial.result=="100" && trial.input.empty(),
              "manual setup leaves numbered live rows");
        check(prepare_recall_history(trial) && trial.history.size()==100 &&
              trial.history.front().input=="(3)/(4)","manual setup cannot overwrite history");
        const auto top=vertical_sheet(trial,720,592);
        const auto& first=row(top,RowKind::expression,0);
        check(first.top+top.scroll_limit==0 && top.tap(trial,first.x,first.axis) &&
              first.selected(trial) && top.tap(trial,first.x,first.axis) && trial.input=="(3)/(4)",
              "two taps at maximum portrait scroll retrieve the first template");
        tap_digit_end(trial,'4');
        for (auto key:{"Del","6","Enter"}) trial.press(key);
        check(trial.result=="1/2" && trial.history.size()==100 && trial.history.front().input=="2",
              "manual edit of oldest denominator retains rows 2 to 101");
    }
    check(!openpicalc::diagnostics::check_history_windows(720,592),"portrait 100/32 checks");
    check(!openpicalc::diagnostics::check_long_draft(720,592),"portrait wraps long answers");
    check(!openpicalc::diagnostics::check_long_draft(1280,664),"landscape wraps long answers");
    const auto history_issue=openpicalc::diagnostics::check_history_windows(1280,300);
    check(!history_issue,history_issue ? history_issue : "100 rows, 32 CAS pairs, edit oldest fraction and roll over");
    Keyboard keys;
    Editor from_keys;
    const Workspace touch{720,1280,false};
    for (int start:{100,240,450}) {
        keys.select(keys.hit(touch,start,678));
        keys.select(keys.hit(touch,1,678));
        check(keys.page()==Keyboard::Page::numbers && std::string(keys.label(4,3))=="-",
              "fixed left tab returns to digits and operators");
    }
    keys.select("ABC");
    keys.activate(0,5,from_keys);
    keys.select("123 + -");
    keys.activate(0,3,from_keys);
    keys.activate(4,1,from_keys);
    check(from_keys.input=="f^(2)","letter then exponent template and digit across fixed tabs");
    from_keys.press("Clear");
    keys.select("ABC");
    for (const auto& key : {std::pair{0,5},{0,0},{0,2},{3,1},{2,2},{2,5},{4,2}})
        keys.activate(key.first,key.second,from_keys); // factor(
    keys.select("123 + -");
    auto argument=[&] {
        for (const auto& key : {std::pair{1,0},{0,3},{4,1},{0,4},{4,3},{4,0}})
            keys.activate(key.first,key.second,from_keys);
    };
    argument();
    std::string typed=from_keys.input;
    keys.activate(3,4,from_keys); // Clear
    keys.select("Functions");
    keys.activate(0,0,from_keys);
    argument();
    check(typed=="factor(x^(2)-1)" && from_keys.input==typed && from_keys.result.empty(),"keyboard pages produce same unevaluated input");
    keys.activate(5,4,from_keys);
    check(from_keys.result=="(x-1)*(x+1)","onscreen Enter invokes Giac");
    Editor direct, menu;
    type(direct,"factor(x^2-1)");
    menu.press("factor");
    check(menu.input=="factor()" && menu.cursor==7 && menu.result.empty(),"editable factor slot");
    type(menu,"x^2-1");
    check(direct.input==menu.input && menu.input=="factor(x^2-1)" && menu.result.empty(),"same expression before Enter");
    menu.press("Enter");
    check(!menu.error && menu.result=="(x-1)*(x+1)","Giac factor");
    auto product=layout(menu.result,true);
    std::string glyphs;
    for (auto m:product.marks) if (m.kind==Mark::letter) glyphs+=m.character;
    check(glyphs=="(x-1)(x+1)" && product.marks.at(5).kind==Mark::dot,"centered dot between factors");
    Editor frac;
    frac.press("Frac"); frac.press("2");
    auto slots=frac.draft_layout();
    for (auto m:slots.marks) if (m.kind==Mark::slot)
        frac.cursor=slots.hit(m.x+m.w/2,m.y+m.h/2);
    frac.press("5");
    check(frac.input=="(2)/(5)","tap empty denominator");
    tap_digit_end(frac,'2'); frac.press("Del"); frac.press("3");
    check(frac.input=="(3)/(5)","tap and correct numerator only");
    tap_digit_end(frac,'5'); frac.press("Del"); frac.press("6");
    check(frac.input=="(3)/(6)","tap and correct denominator only");
    frac.press("Enter");
    check(!frac.error && frac.result=="1/2","Giac exact after both corrections");
    auto exact=layout(frac.result,true);
    check(exact.caret(0).y<0 && exact.caret(2).y>0,"stacked exact result");
    Editor nest;
    nest.press("sqrt"); nest.press("factor"); type(nest,"(2+1)^2"); nest.press(")"); nest.press(")");
    check(nest.input=="sqrt(factor((2+1)^2))","nested templates and parentheses");
    nest.press("Enter");
    check(nest.result=="3","Giac nested root and power");
    nest.press("Clear"); nest.press("3"); nest.press("Power"); nest.press("Enter");
    check(nest.error,"empty exponent handled");
    nest.press("2"); nest.press("Right"); type(nest,"-1"); nest.press("Enter");
    check(nest.result=="8","continue after incomplete expression");
    nest.recall(nest.history.size()-1,false);
    nest.press("Left"); nest.press("Right"); nest.press("Del"); nest.press("2"); nest.press("Enter");
    check(nest.result=="7","cursor and deletion");
    Editor power;
    power.press("3"); power.press("Power"); type(power,"2+1");
    auto view=power.draft_layout();
    check(view.field_at(power.cursor) && view.caret(power.cursor).y<0,"exponent stays active through addition");
    power.press("Left"); power.press("Right");
    check(power.cursor==6 && power.input=="3^(2+1)","right advances one character inside exponent");
    power.press("Enter");
    check(power.result=="27","compound exponent evaluates exactly");
    power.press("Power"); power.press("2");
    check(power.input=="27^(2)","power key continues from previous exact result");
    power.press("Clear"); power.press("3"); power.press("Power"); power.press("2"); power.press("Right");
    view=power.draft_layout();
    check(!view.field_at(power.cursor) && view.caret(power.cursor).y==0,"exit exponent restores baseline and removes highlight");
    type(power,"+1"); power.press("Enter");
    check(power.result=="10","baseline addition evaluates outside power");
    for (bool outside : {false,true}) {
        Editor root;
        root.press("sqrt"); root.press("Frac"); root.press("9");
        keys.activate(0,4,root); root.press("4");
        check(root.input=="sqrt((9)/(4))" && root.history.empty(),"Next fills denominator without evaluating");
        root.press("Right");
        view=root.draft_layout();
        const auto* field=view.field_at(root.cursor);
        check(field && field->begin==5 && view.caret(root.cursor).y==0,"exit fraction returns to radical field");
        if (outside) root.press("Right");
        type(root,"+1");
        check(root.input==(outside ? "sqrt((9)/(4))+1" : "sqrt((9)/(4)+1)"),"nested addition lands in selected scope");
        root.press("Enter");
        check(outside ? root.result=="5/2" : (root.result=="2*sqrt(13)/4" || root.result=="sqrt(13)/2"),
              "Giac distinguishes adding outside and inside radical");
    }
    Editor nested_power;
    nested_power.press("Frac"); nested_power.press("Next"); nested_power.press("3");
    nested_power.press("Power"); nested_power.press("2"); nested_power.press("Right");
    view=nested_power.draft_layout();
    const auto* denominator=view.field_at(nested_power.cursor);
    check(denominator && view.caret(nested_power.cursor).y==denominator->axis && denominator->axis>0,
          "leaving a nested exponent puts caret on denominator axis");
    tap_digit_end(nested_power,'2');
    nested_power.press("+"); nested_power.press("1");
    check(nested_power.input=="()/(3^(2+1))","tap superscript to edit exponent independently");
    nested_power.press("Next"); nested_power.press("Next"); nested_power.press("Left");
    view=nested_power.draft_layout();
    check(view.field_at(nested_power.cursor) && view.field_at(nested_power.cursor)->axis>0,
          "left from fraction end re-enters denominator");
}
