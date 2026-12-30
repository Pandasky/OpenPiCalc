#pragma once

namespace number_input {
using input_parity::Calculator;
using input_parity::tall;

void select_answer(Calculator& c,bool physical) {
    if (physical) c.press(0xbb);
    else {
        const auto page=compose(c.ed,tall.width,tall.paper_height());
        const auto& line=row(page,RowKind::answer);
        c.route.tap(page,line.x+2,line.axis);
        c.tap(tall.select_button());
    }
}

void integers() {
    using openpicalc::Session;
    const auto raw=Session::current().evaluate("024");
    check(raw.ok && raw.text=="20","native Giac retains its leading-zero convention");
    for (const auto& [input,expected]:{
            std::pair{"024","24"},{"8/010","4/5"},{"1/09","1/9"},{"000","0"},
            {"-010+0024","14"},{"0001234567890123456789012345","1234567890123456789012345"},
            {"010+0x1e2+0b0010","494"},{"010..024","10 .. 24"},{"log(010,10)","1"},
            {"0o10","8"},{"1/010","1/10"},{"0o010+010","18"},{"0o7/0o10","7/8"},
            {"0o3+0x10+0b1","20"},{"1/0o20000000000","-1/2147483648"},
            {"0010x","10*x"},{"a010","a010"},{"\"024x\"","\"024x\""},
            {"0010E-03","0.01"},{".010","0.01"},
            {"110.010","110.01"},{"2e010","20000000000"},{"2e","2*exp(1)"}}) {
        Editor ed;
        type(ed,input);
        ed.press("Enter");
        check(!ed.error && ed.result==expected,input);
    }
    const auto approx=Session::current().evaluate("1/010",Session::Evaluation::approximate,
                                                  Session::Syntax::calculator);
    check(approx.ok && approx.text=="0.1","approximation uses the same decimal denominator");
    for (const auto& quoted:{"\"024\"","\"a\\\"010\"","`n010`"}) {
        auto& session=Session::current();
        auto native=session.evaluate(quoted);
        auto calc=session.evaluate(quoted,Session::Evaluation::standard,Session::Syntax::calculator);
        check(native.ok && calc.ok && native.text==calc.text,"quoted digits stay literal");
    }
    for (bool physical:{false,true}) for (bool fraction:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        for (auto key:{"2","Power","1","0"}) ed.press(key);
        c.enter(physical);
        check(!ed.error && ed.result=="1024","create a real answer with a zero inside");
        if (fraction) {
            if (physical) {
                c.chord(0xc0,0x98); c.press(0x88); c.press(0xa0);
            } else {
                ed.press("Frac"); ed.press("8"); ed.press("Next");
            }
        }
        select_answer(c,physical);
        c.shrink(physical,1,0);
        c.enter(physical);
        const char* text=fraction ? "(8)/(024)" : "024";
        check(!ed.error && ed.input==text && ed.history.size()==1 &&
              ed.cursor==(fraction ? 8 : 3),"first Enter inserts 024 without evaluation");
        c.enter(physical);
        check(!ed.error && ed.result==(fraction ? "1/3" : "24") &&
              ed.history.size()==2 && ed.history.back().input==text &&
              (!fraction || ed.history.back().fraction_bars==std::vector<int>{3}),
              "second Enter uses decimal digits and keeps the original notation");
        ed.recall(1,false);
        check(ed.input==text,"a repeated recall preserves leading zeros");
    }
}

void fraction_recall_limits() {
    // The exact answer is shorter than its editable form by four delimiters.
    for (bool physical:{false,true}) {
        for (int exponent:{402,406,418,420}) {
            Calculator c;
            auto& ed=c.ed;
            type(ed,"1/2"); ed.press("Power"); type(ed,std::to_string(exponent));
            c.enter(physical);
            const auto answer=ed.result;
            const int length=exponent==402 ? 124 : exponent==406 ? 125 : exponent==418 ? 128 : 129;
            check(!ed.error && int(answer.size())==length && answer.find("1/")==0,
                  "create a long exact quotient at the editing limit");
            if (physical) c.press(0xbb);
            else {
                const auto sheet=compose(ed,tall.width,tall.paper_height());
                const auto& line=row(sheet,RowKind::answer);
                check(!line.math.rows.empty(),"long answer is wrapped");
                const auto& tail=line.math.rows.back();
                c.route.tap(sheet,line.x+tail.x+3,line.axis+tail.top+6);
            }
            check(ed.selection && ed.selection->answer,"select the long answer before confirmation");
            c.enter(physical);
            if (length>Editor::limit) {
                check(ed.error && ed.result=="Input limit: 128 characters" && ed.input.empty() &&
                      !ed.can_undo() && ed.history.size()==1,"never truncate an oversized answer");
                continue;
            }
            const bool stacked=length+4<=Editor::limit;
            const auto expected=stacked ? "(1)/("+answer.substr(2)+")" : answer;
            check(!ed.error && ed.input==expected && ed.cursor==int(expected.size()) &&
                  ed.fraction_bars.size()==size_t(stacked) && ed.history.size()==1,
                  "restore a stacked quotient when it fits, otherwise keep the full source");
            c.tap(tall.tab(3));
            check(ed.input.empty() && !ed.can_undo() && ed.can_redo() && ed.history.size()==1,
                  "one Undo removes the complete insertion");
            c.chord(0xc0,0xa6);
            c.enter(physical);
            check(!ed.error && ed.result==answer && ed.history.size()==2,
                  "redo and resubmit the whole exact answer");
        }

        // Keep an explicit Frac in a trimmed selection, including the offset
        // from the enclosing denominator. Losing this bar changes 8/3 to 1/6.
        Calculator c;
        auto& ed=c.ed;
        type(ed,"9+2/");
        for (auto key:{"Frac","3","Next","4","Next"}) ed.press(key);
        for (int i=0;i<16;++i) type(ed,"+1/2");
        const auto part=ed.input.substr(2);
        c.enter(physical);
        check(!ed.error && ed.result=="59/3","create a mixed quotient with an explicit inner fraction");
        ed.press("Frac"); ed.press("1"); ed.press("Next");
        c.select_original(physical);
        c.shrink(physical,2,0);
        c.enter(physical);
        check(!ed.error && ed.input=="(1)/(("+part+"))" && ed.cursor==int(ed.input.size())-1 &&
              ed.fraction_bars==std::vector<int>{3,11} && ed.history.size()==1,
              "preserve both template bars when inserting a long range into a denominator");
        ed.press("Undo");
        check(ed.input=="(1)/()" && ed.cursor==5 && ed.fraction_bars==std::vector<int>{3},
              "undo restores the empty denominator and caret");
        ed.press("Redo"); c.enter(physical);
        check(!ed.error && ed.result=="3/32" && ed.history.size()==2,
              "resubmit the nested quotient with its original grouping");
    }
}

void octal_prefix() {
    for (bool physical:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        if (physical) {
            c.press(0x81); c.chord(0xb0,0x98); // 1 /
            c.press(0x8a); c.press(0xa9); c.press(0x81); c.press(0x8a);
        } else {
            auto key=[&](int r,int col){ c.tap(tall.key(r,col,c.keys.columns())); };
            key(4,0); key(2,3); key(5,0);
            c.tap(tall.tab(1)); key(2,2); c.tap(tall.tab(0));
            key(4,0); key(5,0);
        }
        check(ed.input=="1/0o10" && ed.fraction_bars.empty(),"enter an explicit octal divisor");
        c.enter(physical);
        check(!ed.error && ed.result=="1/8" && ed.history.size()==1 &&
              ed.history.front().input=="1/0o10","do not insert multiplication inside an octal number");
        c.select_original(physical);
        c.enter(physical);
        check(ed.input=="(1)/(0o10)" && ed.fraction_bars==std::vector<int>{3} &&
              ed.history.size()==1,"octal divisor stays together in the recalled fraction");
        c.enter(physical);
        check(!ed.error && ed.result=="1/8" && ed.history.size()==2,
              "resubmitting an octal fraction gives the same answer");
    }
    for (auto text:{"0o","0orange","2o10","x0o10"}) {
        Editor ed;
        type(ed,text);
        const auto request=ed.begin_submission(false);
        const auto s=std::string(text);
        check(request && *request==(s.front()=='x' ? s : s.substr(0,1)+"*"+s.substr(1)),
              "ordinary coefficients and names containing o keep their spelling");
    }
}

void prefixed_coefficients() {
    for (auto [formula,value]:{std::pair{"0x2cos(0)","2"},{"0x2exp(0)","2"},
                               {"0x2abs(-5)","10"},{"0x2diff(3*x,x)","6"},
                               {"0xface","64206"},{"0x1e2","482"},{"0x2a*cos(0)","42"},
                               {"0x2asqrt(9)","126"},{"0x2floor(9.1)","18"}}) {
        Editor ed;
        type(ed,formula);
        ed.press("Enter");
        check(!ed.error && ed.result==value,formula);
    }
    for (const std::string text:{"0x2cosine(0)","x0x2sqrt(9)","0xfacefoo"}) {
        Editor ed;
        type(ed,text);
        check(ed.begin_submission(false)==text,"do not split unknown hexadecimal suffixes");
    }
    for (const std::string prefix:{"0b10","0o2","0x2","0xA","0x1e2"}) {
        const int value=prefix=="0xA" ? 10 : prefix=="0x1e2" ? 482 : 2;
        for (const std::string call:{"sqrt(9)","log(100)","log(8,2)"}) {
            Editor ed;
            type(ed,prefix+call);
            if (call=="sqrt(9)") {
                auto draft=ed.draft_layout();
                check(letters(draft)==prefix+"9" && draft.fields.size()==1,
                      "the radical starts immediately after the complete integer");
            }
            ed.press("Enter");
            auto expected=std::to_string(value*(call=="log(100)" ? 2 : 3));
            check(!ed.error && ed.result==expected && std::string_view(ed.history.back().input)==prefix+"*"+call,
                  "a prefixed integer is one coefficient before a typed call");
            ed.recall(0,false);
            ed.press("Enter");
            check(!ed.error && ed.result==expected && ed.history.size()==2,
                  "a recalled prefixed coefficient keeps the same result");
        }
    }
    for (const std::string prefix:{"0b10","0o2","0x2"}) {
        Editor ed;
        type(ed,"1/"+prefix);
        for (auto k:{"sqrt","9","Next","Enter"}) ed.press(k);
        check(!ed.error && ed.result=="3/2","the next radical stays outside the linear divisor");
        ed.recall(0,false);
        check(ed.input=="(1)/("+prefix+")*sqrt(9)" && ed.fraction_bars==std::vector<int>{3},
              "only the integer is under the recalled fraction bar");
        ed.press("Enter");
        check(!ed.error && ed.result=="3/2","the recalled fraction still multiplies the radical");
    }
}

void ambiguous_hex_calls() {
    for (auto submit:{"Enter","Approx"}) {
        for (auto text:{"0x2acos(0)","1+0x2asin(1)","sqrt(0x2atan(0))","0xfaceacos(0)"}) {
            Editor ed;
            type(ed,"7"); ed.press("Enter");
            type(ed,text);
            const auto before=ed.input;
            const int cursor=ed.cursor;
            ed.press(submit);
            check(ed.error && ed.result=="Insert a multiplication sign" && ed.input==before &&
                  ed.cursor==cursor && !ed.busy() && ed.history.size()==1 &&
                  openpicalc::Session::current().evaluate("ans()").text=="7",
                  "ambiguous hexadecimal calls leave both the draft and previous answer intact");
        }
    }
    for (bool physical:{false,true}) for (bool inverse:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        const std::string prefix=inverse ? "0x2" : "0x2a";
        const std::string formula=prefix+(inverse ? "*acos(0)" : "*cos(0)");
        const auto expected=openpicalc::Session::current().evaluate(formula);
        type(ed,"0x2acos(0)");
        c.enter(physical);
        check(ed.error && ed.result=="Insert a multiplication sign" && !ed.can_redo(),
              "both Enter paths request an explicit sign");
        for (int pos=ed.cursor;pos>int(prefix.size());--pos) ed.press("Left");
        if (physical) c.press(0x98);
        else c.tap(tall.key(3,3,5));
        check(!ed.error && ed.input==formula,"the user decides which side of a gets the sign");
        ed.press("Undo");
        check(ed.input=="0x2acos(0)" && ed.cursor==int(prefix.size()),"undo removes just the inserted sign");
        ed.press("Redo"); c.enter(physical);
        check(expected.ok && !ed.error && ed.result==expected.text && ed.history.size()==1,
              "corrected input matches the explicit product in Giac");

        type(ed,prefix);
        if (physical) {
            c.chord(0xc0,0xb9);
            c.press(inverse ? 0xb2 : 0xc4); // first A or C entry
            c.press(0xcb); c.press(0xbd); // acos or cos
        } else {
            c.tap(tall.tab(2));
            c.tap(tall.key(inverse ? 3 : 0,inverse ? 0 : 4,5));
        }
        const auto empty=prefix+(inverse ? "*acos()" : "*cos()");
        check(!ed.error && ed.input==empty && ed.cursor==int(empty.size())-1 && ed.history.size()==1,
              "the catalog inserts a single unambiguous template and focuses its argument");
        ed.press("Undo");
        check(ed.input==prefix && ed.cursor==int(prefix.size()),"one undo removes the template with its sign");
        ed.press("Redo"); ed.press("0"); ed.press("Next");
        check(ed.input==formula && ed.cursor==int(formula.size()),"typed and catalog products are identical");
        c.enter(physical);
        c.select_original(physical); c.enter(physical);
        check(ed.input==formula && ed.history.size()==2,"recall preserves the chosen function");
        c.enter(physical);
        check(!ed.error && ed.result==expected.text && ed.history.size()==3,
              "recalculation preserves the explicit product");
    }
    for (const std::string text:{"x0x2acos(0)","0x2cosine(1)","\"0x2acos(0)\"","`0x2acos(0)`"}) {
        Editor ed;
        type(ed,text);
        check(ed.begin_submission(false)==text,"quoted text and unrelated identifiers are not ambiguous products");
    }
    for (const std::string name:{"cos","sin","tan"}) {
        for (bool inverse:{false,true}) {
            Editor ed;
            const std::string number=inverse ? "0x2" : "0x2a";
            const auto fn=inverse ? "a"+name : name;
            type(ed,"1+"+number);
            ed.press(fn);
            check(ed.input=="1+"+number+"*"+fn+"()" && ed.cursor==int(ed.input.size())-1,
                  "a catalog choice identifies the function after a hexadecimal digit");
        }
    }
    Editor full;
    type(full,std::string(118,'1')+"+0x2");
    full.press("acos");
    check(full.error && full.input.size()==122 && full.cursor==122,
          "the added multiplication sign counts toward the input limit");
    full.press("Undo");
    check(full.input.size()==121,"an over-limit template leaves no undo step");
}

void scientific() {
    // Number boundaries are determined from the source, including text outside
    // the highlight. The same letters in a name, hex literal or 2*e stay usable.
    struct Example { const char* source; int trim_left,trim_right; const char* expected; };
    const Example cases[]={
        {"1e-3",0,2,nullptr},{"1e-3",0,1,nullptr},{"1e-09",1,0,nullptr},
        {"1/2e-3",0,2,nullptr},{"1E+05",1,3,nullptr},{"3.e-2",1,0,nullptr},
        {"1e-3",0,0,"1e-3"},{"1e-3",0,3,"1"},{"1e-3",3,0,"3"},
        {"1e-3",2,0,"-3"},{"12e+03",1,1,"2e+0"},{".5E+02",0,0,".5E+02"},
        {"x1e2",0,1,"x1e"},{"0x1e2",0,1,"0x1e"},{"2*e+1",0,2,"2*e"}
    };
    for (auto ex:cases) for (bool physical:{false,true}) for (bool answer:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        ed.history.emplace_back(answer ? "1" : ex.source,answer ? ex.source : "1");
        if (!ex.expected) type(ed,"78");
        if (answer) select_answer(c,physical);
        else c.select_original(physical);
        c.shrink(physical,ex.trim_left,ex.trim_right);
        c.enter(physical);
        if (ex.expected) {
            check(!ed.error && ed.input==ex.expected && ed.history.size()==1,
                  "valid numeric selection recalls the highlighted text");
        } else {
            check(ed.error && ed.result=="Select a complete expression" && ed.input=="78" &&
                  ed.cursor==2 && !ed.selection && ed.history.size()==1,
                  "a cut scientific marker cannot silently become Euler's number");
            ed.press("Undo");
            check(ed.input=="7","rejected selection adds no undo step");
        }
    }
    // Exercise the spelling actually returned by Giac, including its padded exponent.
    for (bool physical:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        type(ed,"0.000000001"); c.enter(physical);
        check(ed.result=="1e-09","Giac prints a scientific answer");
        select_answer(c,physical);
        c.shrink(physical,1,0);
        c.enter(physical);
        check(ed.error && ed.input.empty() && ed.result=="Select a complete expression",
              "a partial scientific answer needs its mantissa");
        select_answer(c,physical);
        c.shrink(physical,3,0);
        c.enter(physical);
        check(!ed.error && ed.input=="09" && ed.history.size()==1,
              "selecting the exponent digits clears the hint without evaluating");
        c.enter(physical);
        check(!ed.error && ed.result=="9","recalled exponent digits are exact decimal integers");
    }
    for (bool reverse:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        type(ed,"1e-3"); c.enter(false);
        const auto sheet=compose(ed,tall.width,tall.paper_height());
        const auto& line=row(sheet,RowKind::expression);
        c.route.tap(sheet,line.x+3,line.axis);
        const auto digit=line.x+3, marker=line.x+line.math.marks.at(1).x+3;
        check(line.select_range(ed,reverse ? marker : digit,line.axis,
                                reverse ? digit : marker,line.axis) &&
              ed.selection->begin()==0 && ed.selection->end()==2,"drag selects just 1e");
        c.enter(false);
        check(ed.error && ed.input.empty() && ed.history.size()==1 &&
              ed.result=="Select a complete expression","drag confirmation rejects the cut exponent");
    }
}

void signed_quotients() {
    auto& session=openpicalc::Session::current();
    for (const auto& [input,expected]:{
            std::pair{"1/2/-2","-1/4"},{"1/2/-2==-1/4","true"},{"1/2/-2==1/4","false"},
            {"1+1/2/-2","3/4"},{"1/2/(-2/3)","-3/4"},{"1/2/-3/-4","1/24"},
            {"(-1)/2/-2","1/4"},{"1/2/0x80000000","-1/4294967296"},
            {"0x80000000","-2147483648"},{"1/0x80000000","-1/2147483648"},
            {"1/0o20000000000","-1/2147483648"},{"-0b10000000000000000000000000000000","2147483648"},
            {"0x7fffffff","2147483647"},{"0x80000001","-2147483647"},{"0xffffffff","-1"},
            {"1/2/(-18446744073709551617)","-1/36893488147419103234"}}) {
        const auto result=session.evaluate(input);
        check(result.ok && result.text==expected,input);
    }
    for (bool physical:{false,true}) {
        Calculator c;
        auto& ed=c.ed;
        if (physical) {
            c.press(0x81); c.chord(0xb0,0x98); c.press(0x82);
            c.chord(0xb0,0x98); c.press(0x8b); c.press(0x82);
        } else {
            auto key=[&](int r,int col){ c.tap(tall.key(r,col,c.keys.columns())); };
            key(4,0); key(2,3); key(4,1); key(2,3); key(4,3); key(4,1);
        }
        check(ed.input=="1/2/-2","both keyboards enter the same signed quotient");
        c.enter(physical);
        check(!ed.error && ed.result=="-1/4" && ed.history.size()==1,
              "exact division puts the sign in the numerator");
        c.select_original(physical);
        c.enter(physical);
        check(!ed.error && ed.fraction_bars.size()==2 && ed.history.size()==1,
              "recall restores both divisions without evaluating");
        c.enter(physical);
        check(!ed.error && ed.result=="-1/4" && ed.history.size()==2,
              "nested fractions keep the signed quotient on resubmission");
    }
}

void checks() {
    integers();
    octal_prefix();
    prefixed_coefficients();
    ambiguous_hex_calls();
    fraction_recall_limits();
    signed_quotients();
    scientific();
}
}
