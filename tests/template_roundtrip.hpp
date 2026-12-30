#pragma once

namespace template_roundtrip {
using namespace openpicalc::ui;

// Each layer maps the seed back to itself. Combine three layers using actual
// keystrokes, including Next to exit every slot. No generated Giac source.
struct Layer {
    std::vector<std::string> before, after;
};

void exercise(const std::string& seed) {
    const std::string square=seed=="2" ? "4" : "9";
    const std::string previous=seed=="2" ? "1" : "2";
    const Layer layers[]={
        {{"Frac"},{"+",seed,"Next","2","Next"}},
        {{"Frac",square,"Next"},{"Next"}},
        {{"sqrt"},{"*",seed,"Next"}},
        {{"logBase"},{"Next",seed,"Power",seed,"Next","Next"}},
        {{"logBase",seed,"Next",seed,"Power"},{"Next","Next"}},
        {{seed,"Power"},{"-",previous,"Next"}},
        {{"s","q","r","t","Frac"},{"*",seed,"Next","1","Next"}},
        {{},{"/","1"}},
        {{"sqrt",square,"*"},{"/",seed,"Next"}},
        {{},{"Power","1","Next"}}
    };
    int count=0,positions=0;
    for (const auto& outer:layers) for (const auto& middle:layers) for (const auto& inner:layers) {
        Editor ed;
        for (auto layer:{&outer,&middle,&inner}) for (auto& k:layer->before) ed.press(k);
        ed.press(seed);
        for (auto layer:{&inner,&middle,&outer}) for (auto& k:layer->after) ed.press(k);
        const auto input=ed.input;
        auto require=[&](bool ok,const char* name) {
            if (!ok) {
                std::cerr<<"FAIL "<<name<<" seed="<<seed<<" sample="<<count<<" source="<<input
                         <<" draft="<<ed.input<<" cursor="<<ed.cursor<<" result="<<ed.result<<'\n';
                std::exit(1);
            }
        };
        const int end=int(input.size());
        require(!ed.error && ed.cursor==end && ed.history.empty(),"exit nested fields");
        const auto draft=ed.draft_layout();
        for (bool right:{true,false}) {
            const auto direction=right ? "Right" : "Left";
            int steps=0;
            for (int pos=right ? 0 : end;pos!=(right ? end : 0);pos=draft.move(pos,direction)) {
                require(pos>=0 && pos<=end && ++steps<=end+1,"navigate without a cycle");
                if (!pos) continue;
                ++positions;
                auto copy=ed;
                copy.cursor=pos;
                copy.press("Del");
                if (copy.input==input) {
                    require(copy.cursor!=pos && copy.fraction_bars==ed.fraction_bars,"re-enter filled field");
                    continue;
                }
                const bool visible=std::any_of(draft.marks.begin(),draft.marks.end(),[&](const Mark& m) {
                    return m.source==pos-1 && (m.kind==Mark::letter || m.kind==Mark::times);
                });
                require(visible && copy.input==std::string(input).erase(pos-1,1) &&
                        fraction_spans(copy.input,copy.fraction_bars).size()==ed.fraction_bars.size(),
                        "delete a visible character without breaking a template");
                copy.press("Undo");
                require(copy.input==input && copy.cursor==pos && copy.fraction_bars==ed.fraction_bars,
                        "undo one nested deletion");
            }
        }
        ed.press("Enter");
        require(!ed.error && ed.history.size()==1 && ed.result==seed,"first nested calculation");
        ed.press("Up"); ed.press("Up"); ed.press("Enter");
        const auto recalled=ed.input;
        const auto bars=ed.fraction_bars;
        require(!ed.error && ed.history.size()==1 && !recalled.empty() &&
                bars.size()==size_t(std::count(input.begin(),input.end(),'/')) &&
                fraction_spans(recalled,bars).size()==bars.size(),"insert editable original once");
        ed.press("Enter");
        require(!ed.error && ed.history.size()==2 && ed.result==seed,"same value after recall");
        ed.recall(1,false);
        require(!ed.error && ed.input==recalled && ed.fraction_bars==bars,"stable second recall");
        ++count;
    }
    std::cout<<"Nested templates seed="<<seed<<" samples="<<count<<" deletion positions="<<positions<<'\n';
    check(count==1000 && positions>0,"three nested layers keep values, fields and undo positions");
}

void grouping_checks() {
    struct Sample { const char* expression; const char* expected; };
    const Sample cases[]={
        {"1e308*2/2","1e+308"}, {"sqrt(0.3*3/3-0.3)","0.0"}, {"sqrt(2)*2/2","sqrt(2)"},
        {"9/3*2","6"}, {"9/3^2","1"}, {"9/3**-2","81"}, {"2**3**2","512"},
        {"2^(8/2**2)","4"}, {"sqrt(9/3**2)","1"}, {"log(8/2**3,2)","0"},
        {"1/2*3/4","3/8"}, {"1/2..3/4","(1/2) .. (3/4)"}, {"sqrt(9)./2","3/2"},
        {"4/2^^2","0"}, {"1/-2","-1/2"}, {"1./3","0.333333333333"}
    };
    for (const auto& sample:cases) {
        Editor ed;
        type(ed,sample.expression);
        ed.press("Enter");
        const std::string label=std::string("operator grouping ")+sample.expression;
        check(!ed.error && ed.result==sample.expected,(label+" first submission").c_str());
        auto sheet=compose(ed,720,592);
        const auto& source=row(sheet,RowKind::expression);
        sheet.tap(ed,source.x+2,source.axis);
        ed.press("Enter");
        check(!ed.error && !ed.input.empty() && ed.history.size()==1,(label+" insert original").c_str());
        ed.press("Enter");
        check(!ed.error && ed.result==sample.expected && ed.history.size()==2,(label+" recalculation").c_str());
    }
    Editor ed;
    for (auto k:{"9","/","3","*","*","Frac","4","Next","2","Enter"}) ed.press(k);
    check(ed.result=="1" && ed.history.size()==1 && ed.history[0].input=="9/3^(4)/(2)" &&
          ed.history[0].fraction_bars==std::vector<int>{7},"power alias keeps the following exponent fraction");
    ed.recall(0,false); ed.press("Enter");
    check(!ed.error && ed.result=="1","recalled divisor contains the entire fractional exponent");

    auto recovered=[](std::string expression) {
        Editor e;
        type(e,expression); e.press("Enter"); e.recall(0,false);
        return e.input;
    };
    check(recovered("2*3/4")=="2*(3)/(4)" && recovered("(2*3)/4")=="(2*3)/(4)",
          "explicit numerator grouping remains different from a multiplication chain");
    Editor fraction;
    for (auto k:{"Frac","2","*","3","Next","4","Enter"}) fraction.press(k);
    fraction.recall(0,false);
    check(fraction.input=="(2*3)/(4)" && fraction.fraction_bars==std::vector<int>{5},
          "an explicit Frac keeps both factors in its numerator");
}

void correction_checks() {
    auto& session=openpicalc::Session::current();
    for (auto op:{"/","*"}) for (auto submit:{"Enter","Approx"}) {
        Editor ed;
        ed.press("7"); ed.press("Enter");
        for (auto key:{"9","/","3",op,"2","Left","Left","Del",submit}) ed.press(key);
        check(ed.error && ed.cursor==2 && ed.input=="9/"+std::string(op)+"2" &&
              ed.result=="Check /"+std::string(op) && ed.history.size()==1 &&
              session.evaluate("ans()").text=="7","operator error keeps the draft and previous result");
        ed.press("Undo");
        check(ed.input=="9/3"+std::string(op)+"2" && ed.cursor==3 && !ed.error,
              "error adds no extra undo step");
        ed.press("Redo"); ed.press("3"); ed.press("Enter");
        check(!ed.error && ed.history.size()==2 && ed.result==(op[0]=='/' ? "3/2" : "6"),
              "repair a missing operand and submit exactly once");
    }
    using openpicalc::Session;
    auto calc=[&](const std::string& s) {
        return session.evaluate(s,Session::Evaluation::standard,Session::Syntax::calculator);
    };
    check(calc("\"a//b/*c\"").text=="\"a//b/*c\"" && session.evaluate("9//2").text=="9",
          "quoted text and raw Giac retain their native comment handling");
    check(calc("opcguard:=7").ok && !calc("opcguard:=9//2").ok && calc("opcguard").text=="7",
          "a rejected operator never runs the preceding assignment");
    calc("purge(opcguard)");
    for (auto submit:{"Enter","Approx"}) {
        Editor missing;
        for (auto k:{"7","Enter","sqrt","4","Next","sqrt","9",submit}) missing.press(k);
        check(missing.error && missing.result=="Syntax error" && missing.input=="sqrt(4)sqrt(9)" &&
              missing.history.size()==1 && session.evaluate("ans()").text=="7",
              "a parser error cannot publish a partial expression as a result");
        missing.press("Left"); missing.press("Left");
        check(missing.cursor==7,"move from inside the second radical to the gap");
        missing.press("*"); missing.press("Enter");
        check(!missing.error && missing.result=="6","insert missing multiplication after a parser error");
    }
    Editor invalid;
    type(invalid,"3****2"); invalid.press("Enter");
    check(invalid.error && invalid.input=="3****2" && invalid.history.empty(),
          "display normalization cannot turn malformed input into a valid operator");
    Editor nested;
    for (auto k:{"logBase","2","Next","8","/","/","2","Enter"}) nested.press(k);
    check(nested.input=="log(8//2,2)" && nested.result=="Check //" && nested.history.empty(),
          "nested operators cannot turn a failed log into a string result");
}

void recall_grouping_checks() {
    auto quotient=[](int n) {
        std::string s="1";
        for (int i=0;i<n;++i) s+="/2";
        return s;
    };
    Editor nested;
    type(nested,quotient(22)); nested.press("Enter");
    type(nested,"1/"); nested.recall(0,false);
    check(nested.input=="1/("+quotient(22)+")" && nested.fraction_bars.empty(),
          "a compact divisor still needs its outer parentheses");
    nested.press("Enter");
    check(!nested.error && nested.result=="4194304","preserve the complete divisor");

    for (int n:{60,61}) {
        Editor ed;
        type(ed,quotient(n)); ed.press("Enter");
        for (auto key:{"Frac","1","Next","5","Undo"}) ed.press(key);
        ed.recall(0,false);
        if (n==60) {
            check(!ed.error && ed.input=="(1)/("+quotient(n)+")" && ed.cursor==126 &&
                  ed.fraction_bars==std::vector<int>{3},"reuse the empty field's own delimiters");
            ed.press("Enter");
            check(!ed.error && ed.result=="1152921504606846976","evaluate the full field");
        } else {
            check(ed.error && ed.input=="(1)/()" && ed.cursor==5 && ed.history.size()==1 &&
                  ed.fraction_bars==std::vector<int>{3} && ed.can_redo(),
                  "real overflow preserves the empty template and redo stack");
            ed.press("Redo");
            check(ed.input=="(1)/(5)","retry after an oversized recall");
        }
    }

    Editor partial;
    type(partial,quotient(22)); partial.press("Enter");
    for (auto key:{"7","+","Up","Up","Shift+Left","Enter"}) partial.press(key);
    check(partial.error && partial.result=="Select a complete expression" && partial.input=="7+" &&
          partial.cursor==2 && partial.history.size()==1,"validate the final division before falling back");

    Editor root;
    const std::string text="1/"+std::string(108,'1');
    type(root,text); root.press("Enter");
    type(root,"sqrt");
    for (auto key:{"Frac","9","Next","4","Left","Left","Left","Left"}) root.press(key);
    root.recall(0,false);
    check(!root.error && root.input=="sqrt(("+text+")(9)/(4))" &&
          root.fraction_bars==std::vector<int>{120},"reserve the enclosing radical's own parentheses");
    root.press("Undo");
    check(root.input=="sqrt(9)/(4)" && root.cursor==4 && root.fraction_bars==std::vector<int>{7},
          "undo restores the shared radical boundary");
}

void boundary_checks() {
    Editor root;
    type(root,"sqrt");
    for (auto k:{"Frac","9","Next","4","Left","Left","Left","Left"}) root.press(k);
    check(root.cursor==4 && root.input=="sqrt(9)/(4)","move between the radical and the inner fraction");
    root.press("Del");
    check(root.cursor==0 && root.input=="sqrt(9)/(4)" && root.fraction_bars==std::vector<int>{7},
          "backspace at the shared boundary cannot remove part of sqrt");
    root.press("Right"); root.press("4"); root.press("*");
    check(root.input=="sqrt(4*(9)/(4))" && root.fraction_bars==std::vector<int>{10},
          "editing before the fraction keeps both operands under the radical");
    root.press("Undo"); root.press("Undo");
    check(root.input=="sqrt(9)/(4)" && root.cursor==4 && root.fraction_bars==std::vector<int>{7},
          "undo at the radical boundary restores the compact draft");
    root.press("Redo"); root.press("Redo"); root.press("Enter");
    check(!root.error && root.result=="3","a corrected radical has the intended scope");
    Editor full;
    type(full,"sqrt");
    for (auto k:{"Frac","9","Next","4","Next","+"}) full.press(k);
    type(full,std::string(114,'1'));
    full.cursor=4;
    const auto before=full.input;
    full.press("2");
    check(full.error && full.cursor==4 && full.input==before && full.fraction_bars==std::vector<int>{7},
          "extra root delimiters count toward the input limit before editing");

    Editor power;
    for (auto k:{"Frac","2","Power","3","Next","Power","Left","Left"}) power.press(k);
    check(power.cursor==5 && power.draft_layout().move(5,"Next")==6,
          "Next leaves the first exponent without leaving the numerator");
    power.press("Left"); power.press("Left");
    check(power.cursor==2 && power.draft_layout().move(2,"Right")==4,
          "arrows bypass the hidden caret operator of an earlier exponent");
    power.press("Right"); power.press("Right"); power.press("Del"); power.press("Enter");
    check(power.cursor==4 && power.result=="Fill the exponent" && power.input=="(2^()^())/()",
          "an erased earlier exponent keeps its missing-field hint");
    for (auto k:{"3","Next","Right","2","Next","Next","4","Enter"}) power.press(k);
    check(!power.error && power.result=="128","completing both exponents preserves right association");
}

void radical_display_checks() {
    using namespace input_parity;
    for (const auto* name:{"mysqrt","sqrt2"}) {
        Editor variable;
        type(variable,name);
        const auto math=variable.draft_layout();
        check(letters(math)==name && std::none_of(math.marks.begin(),math.marks.end(),
              [](const Mark& m) { return m.hook_left!=0; }),
              "a root name inside an identifier remains ordinary text");
    }
    for (bool physical:{false,true}) {
        Calculator c;
        if (physical) {
            for (uint8_t code:{0xb3,0xa1,0xa4,0xa5}) c.press(code); // s q r t
        } else {
            c.tap(tall.tab(1));
            for (auto pos:{18,16,17,19}) c.tap(tall.key(pos/6,pos%6,6));
        }
        auto& draft=c.ed;
        check(draft.input=="sqrt" && draft.cursor==4,"the typed name is a single visible radical");
        auto arrow=[&](bool right) {
            if (physical) c.press(right ? 0xcc : 0xca);
            else c.tap(tall.key(5,right ? 2 : 1,6));
        };
        arrow(false);
        check(draft.cursor==0,"Left crosses the complete radical sign");
        arrow(true);
        check(draft.cursor==4,"Right crosses the complete radical sign");
        arrow(false);
        draft.press("2"); draft.press("Right");
        type(draft,"(9)"); draft.press("Enter");
        check(!draft.error && draft.result=="6","inserting before a radical keeps its name intact");
    }
    Editor short_root;
    type(short_root,"sqrt");
    check(short_root.input=="sqrt" && shows_radical(short_root.draft_layout()),
          "a directly typed root uses its sign before the opening parenthesis");
    type(short_root,"(2)");
    short_root.press("Enter");
    const auto small=compose(short_root,tall.width,tall.paper_height());
    check(shows_radical(row(small,RowKind::expression).math) &&
          shows_radical(row(small,RowKind::answer).math),
          "a typed root and its exact answer both use radical signs");

    Calculator c;
    auto& ed=c.ed;
    for (auto key:{"2","Power","9","0","Enter"}) ed.press(key);
    const std::string digits="1237940039285380274899124224";
    check(ed.result==digits,"2 to the 90th supplies the complete radicand");
    c.tap(tall.key(0,2,c.keys.columns()));
    const auto source=compose(ed,tall.width,tall.paper_height());
    const auto& answer=row(source,RowKind::answer);
    c.route.tap(source,answer.x+12,answer.axis);
    c.enter(false);
    const auto portrait=compose(ed,tall.width,tall.paper_height());
    const auto& draft=row(portrait,RowKind::draft);
    check(ed.input=="sqrt("+digits+")" && shows_radical(draft.math) && letters(draft.math)==digits,
          "all 28 digits appear under a radical in the portrait draft");
    const auto first=std::find_if(draft.math.marks.begin(),draft.math.marks.end(),[](const Mark& m) {
        return m.kind==Mark::letter && m.source==5;
    });
    check(first!=draft.math.marks.end(),"the first digit retains its source position");
    c.route.tap(portrait,draft.x+first->x+1,draft.axis+first->y+first->h/2);
    const auto landscape=compose(ed,wide.width,wide.paper_height());
    const auto& rotated=row(landscape,RowKind::draft).math;
    check(ed.cursor==5 && rotated.caret(ed.cursor).tappable && shows_radical(rotated),
          "tapping before the first digit keeps the caret inside the radical after docking");
    c.press(0xa0); // Tab
    check(ed.cursor==int(ed.input.size()),"Tab leaves the whole radical");
    c.press(0x8c); c.press(0x81); c.enter(true); // +1
    const std::string original="sqrt("+digits+")+1";
    const auto history=compose(ed,tall.width,tall.paper_height());
    const auto& line=row(history,RowKind::expression,1);
    check(ed.result=="35184372088833" && shows_radical(line.math) && letters(line.math)==digits+"+1",
          "addition stays outside the radical in portrait history");
    c.route.tap(history,line.x+6,line.axis);
    c.enter(false);
    check(ed.history.size()==2 && ed.input==original &&
          shows_radical(ed.draft_layout(tall.width-2*Worksheet::margin)),
          "recalling the original preserves the radical without submitting it");
    c.enter(true);
    check(ed.result=="35184372088833" && ed.history.size()==3,
          "resubmitting the recalled radical produces the same result once");
}

void checks() {
    radical_display_checks();
    grouping_checks();
    correction_checks();
    boundary_checks();
    recall_grouping_checks();
    exercise("2");
    exercise("3");
}
}
