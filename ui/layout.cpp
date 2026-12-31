#include "editor.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <limits>

namespace openpicalc::ui {
namespace {
enum Kind { glyphs, paired_paren, slot_delimiter, sequence, empty_pair, fraction, power,
            radical, group, call, logarithm, root_open, root_close, root_name };
int template_width(int height) { return (6*height+4)/8; }
struct Box {
    Kind kind;
    int a, b, scale, w, up, down;
    std::vector<int> children;
};

// Keep Giac operators outside the worksheet grammar intact. In particular,
// a range, bitwise xor or element-wise division is not a single divisor.
bool can_stack_division(std::string_view text) {
    if (text.find("..")!=text.npos || text.find("^^")!=text.npos) return false;
    for (size_t i=0;i+1<text.size();) {
        if (text[i]=='.' && std::string_view("/*^").find(text[i+1])!=text.npos) return false;
        i=math_token_end(text,i);
    }
    return true;
}

// Annotated Frac templates are whole operands even next to a linear slash.
struct Typesetter {
    std::string_view s;
    bool output;
    bool stack_linear;
    std::vector<FractionSpan> spans;
    std::vector<Box> boxes;
    Layout view;
    // In a linear fallback a radical can cover several rows. Only its first
    // row has a hook. Keep the original offsets for selection and editing.
    struct RootBand {
        int a, b, rise;
        int x0=0,x1=0;
    };
    std::vector<RootBand> bands;

    Typesetter(std::string_view text,bool result,const std::vector<int>* bars,bool stack)
        : s(text), output(result), stack_linear((stack || !bars) &&
              (text.find('/')==text.npos || can_stack_division(text))),
          spans(bars ? fraction_spans(text,*bars) : std::vector<FractionSpan>{}) {}

    const FractionSpan* span_at(int begin,int end) const {
        for (const auto& span:spans)
            if (span.begin==begin && span.end<=end) return &span;
        return nullptr;
    }
    int add(Box box) {
        boxes.push_back(std::move(box));
        return int(boxes.size())-1;
    }
    int literal(int a, int b, int z) {
        int width=a==b ? template_width(z) : 0;
        for (int i=a;i<b;++i) width+=math_advance(s[i],z);
        return add({glyphs,a,b,z,width,z/2,z/2,{}});
    }
    int join(int a, int b, int z, std::vector<int> ids,Kind kind=sequence) {
        Box box{kind,a,b,z,0,z/2,z/2,std::move(ids)};
        for (int id : box.children) {
            const auto& part = boxes[id];
            box.w += part.w;
            box.up = std::max(box.up,part.up);
            box.down = std::max(box.down,part.down);
        }
        return add(std::move(box));
    }
    int close(int a, int b) const {
        int depth = 0;
        for (int i=a; i<b; ++i) {
            if (s[i]=='(') ++depth;
            if (s[i]==')' && --depth==0) return i;
        }
        return b;
    }
    int make_fraction(int a,int bar,int b,int z) {
        int l=parse(a,bar,z,true), r=parse(bar+1,b,z,true);
        const auto& left=boxes[l];
        const auto& right=boxes[r];
        return add({fraction,a,b,z,std::max(left.w,right.w)+12,
                    left.up+left.down+5,right.up+right.down+5,{l,r}});
    }
    int make_call(int open,int end,int z) {
        int comma=log_separator(s,open,end);
        if (comma>=0) {
            int base=parse(comma+1,end,std::max(20,z-8));
            int value=parse(open+1,comma,z);
            const auto& sub=boxes[base];
            const auto& arg=boxes[value];
            return add({logarithm,open,end+1,z,sub.w+2*math_advance('(',z)+arg.w,
                        std::max(z/2,arg.up),std::max(arg.down,sub.up+sub.down),{base,value}});
        }
        std::vector<int> parts{literal(open,open+1,z)};
        int start=open+1;
        for (int i=start; i<=end; ++i) {
            if (s[i]=='(') { i=close(i,end); continue; }
            if (i!=end && s[i]!=',') continue;
            parts.push_back(parse(start,i,z));
            parts.push_back(literal(i,i+1,z));
            start=i+1;
        }
        return join(open,end+1,z,std::move(parts),call);
    }
    int parse(int a, int b, int z, bool strip=false) {
        if (a==b) return literal(a,b,z);
        if (strip && s[a]=='(' && close(a,b)==b-1) {
            int id=parse(a+1,b-1,z);
            const auto& v=boxes[id];
            return add({group,a,b,z,v.w,v.up,v.down,{id}});
        }
        if (const auto* span=span_at(a,b); span && span->end==b)
            return make_fraction(a,span->bar,b,z);
        int depth=0, relation=-1, low=-1, product=-1, division=-1, exponent=-1;
        for (int i=a; i<b; ++i) {
            if (s[i]=='(' && depth==0) {
                if (const auto* span=span_at(i,b)) { i=span->end-1; continue; }
            }
            char c=s[i];
            if (c=='(') ++depth;
            else if (c==')') depth=std::max(0,depth-1);
            else if (depth==0) {
                if (std::isalnum(static_cast<unsigned char>(c)) || c=='_') {
                    // Skip the complete token: 1e-2 has a signed exponent, x1e-2 has a minus.
                    i=int(math_token_end(s.substr(0,b),i))-1;
                    continue;
                }
                if (c=='=') relation=i;
                if (c==',' || ((c=='+' || c=='-') && i>a &&
                    std::string_view("+-*/^,(").find(s[i-1])==std::string_view::npos)) low=i;
                if (c=='^' && i+1<b && s[i+1]=='^') { ++i; continue; }
                if (c=='*') product=i;
                if (c=='/') division=i;
                if (c=='^' && exponent<0) exponent=i;
            }
        }
        // Keep a*b/c as a*(b/c). Turning a*b into a grouped numerator can
        // round or overflow before cancellation. Explicit groups stay intact.
        int op=relation>=0 ? relation : low>=0 ? low : product>=0 ? product :
               division>=0 ? division : exponent;
        if (op>=0) {
            char c=s[op];
            if (c=='/' && stack_linear) return make_fraction(a,op,b,z);
            if (c=='^') {
                int l=parse(a,op,z);
                int r=parse(op+1,b,std::max(20,z-8),true);
                const auto& left=boxes[l];
                const auto& right=boxes[r];
                return add({power,a,b,z,left.w+right.w+2,
                    left.up+right.up+right.down-3,left.down,{l,r}});
            }
            // A missing operand in a linear expression is just a caret position.
            // Only templates create empty fields with a visible slot.
            std::vector<int> parts;
            if (a<op) parts.push_back(parse(a,op,z));
            parts.push_back(literal(op,op+1,z));
            if (op+1<b) parts.push_back(parse(op+1,b,z));
            return join(a,b,z,std::move(parts));
        }
        std::vector<int> parts;
        for (int i=a; i<b;) {
            if (s[i]=='(') {
                if (const auto* span=span_at(i,b)) {
                    parts.push_back(make_fraction(i,span->bar,span->end,z));
                    i=span->end;
                    continue;
                }
            }
            const bool name=i+4<=b && s.compare(i,4,"sqrt")==0 &&
                (i+4==b || (!std::isalnum(static_cast<unsigned char>(s[i+4])) && s[i+4]!='_')) &&
                function_before(s,i+4)=="sqrt";
            const bool root=name && i+4<b && s[i+4]=='(';
            int open=root ? i+4 : i;
            if ((root || s[i]=='(') && open<b) {
                // A typed sqrt immediately before Frac shares its first '('
                // with the numerator. Evaluation groups the entire fraction.
                const auto* operand=root ? span_at(open,b) : nullptr;
                int end=operand ? operand->end-1 : close(open,b);
                if (end<b) {
                    if (root) {
                        int child=operand ? make_fraction(open,operand->bar,operand->end,z)
                                          : parse(open+1,end,z);
                        const auto& v=boxes[child];
                        parts.push_back(add({radical,i,end+1,z,v.w+18,v.up+5,v.down,{child}}));
                    } else if (!function_before(s,open).empty()) {
                        parts.push_back(make_call(open,end,z));
                    } else if (end==open+1) {
                        // Wrap empty parentheses and their placeholder as one unit.
                        parts.push_back(join(open,end+1,z,{literal(open,end,z),literal(end,end,z),
                                                         literal(end,end+1,z)},empty_pair));
                    } else {
                        parts.push_back(literal(i,i+1,z));
                        parts.push_back(parse(open+1,end,z));
                        parts.push_back(literal(end,end+1,z));
                    }
                    i=end+1;
                    continue;
                }
            }
            // A directly typed name can precede its parentheses, or a user
            // may still be repairing an incomplete call.
            if (name) {
                parts.push_back(add({root_name,i,i+4,z,template_width(z),z/2+5,z/2,{}}));
                i+=4;
            } else {
                parts.push_back(literal(i,i+1,z));
                ++i;
            }
        }
        return join(a,b,z,std::move(parts));
    }
    // Compute editable runs from the original boxes. Soft line breaks may split a
    // run, and an oversized template may show source syntax that rotation hides.
    void mark_runs() {
        if (s.size()>Editor::limit) return;
        std::bitset<Editor::limit> blocked, split;
        for (const auto& span:spans) blocked.set(span.bar);
        for (const auto& box:boxes) {
            if (box.kind==radical)
                for (int i=box.a;i<box.a+5;++i) blocked.set(i); // sqrt(
            if (box.kind==power && box.b<int(s.size())) split.set(box.b);
        }
        unsigned char run=0;
        int last=-2;
        for (auto& mark:view.marks) {
            if (mark.kind!=Mark::letter && mark.kind!=Mark::dot) continue;
            const int i=mark.source;
            if (blocked[i] || std::string_view("(),^").find(s[i])!=std::string_view::npos) continue;
            if (i!=last+1 || split[i]) ++run;
            mark.run=run;
            last=i;
        }
    }

    void collect_parts(int id,std::vector<int>& parts) const {
        const auto& box=boxes[id];
        if (box.kind==sequence) {
            for (int child:box.children) collect_parts(child,parts);
        } else parts.push_back(id);
    }

    // Linear fallback has one part per source character. A placeholder
    // consumes no characters, so keep it with its delimiter across a break.
    void wrap_slots(std::vector<int>& parts,int size,int parsed) {
        for (int i=0;i<parsed;++i) {
            const int pos=boxes[i].a;
            if (boxes[i].kind!=glyphs || pos!=boxes[i].b) continue;
            if (pos>0 && s[pos-1]=='^') {
                // A bare exponent may end at EOF or a hidden radical close.
                const int slot=literal(pos,pos,size);
                parts[pos-1]=join(pos-1,pos,size,{parts[pos-1],slot});
                continue;
            }
            // Power can also start with an empty base, just before '^'.
            if (pos>=int(s.size()) || (s[pos]!=')' && s[pos]!=',' && s[pos]!='^')) continue;
            const int delimiter=parts[pos];
            parts[pos]=add({slot_delimiter,pos,pos+1,size,template_width(size)+boxes[delimiter].w,
                            size/2,size/2,{delimiter}});
            if (pos>0 && s[pos-1]=='(' && s[pos]==')') {
                parts[pos]=join(pos-1,pos+1,size,{parts[pos-1],parts[pos]});
                parts[pos-1]=-1;
            }
        }
    }

    // Collapse each hidden prefix and closing delimiter. Attach them to the
    // first and last visible glyph so a break cannot strand an empty hook.
    // Children precede their parents in boxes, including nested radicals.
    void wrap_roots(std::vector<int>& parts,int size,int parsed) {
        for (int i=0;i<parsed;++i) {
            if (boxes[i].kind==root_name) {
                const int a=boxes[i].a;
                parts[a]=i;
                std::fill(parts.begin()+a+1,parts.begin()+a+4,-1);
                continue;
            }
            if (boxes[i].kind!=radical) continue;
            const int a=boxes[i].a, b=boxes[i].b;
            const auto& child=boxes[boxes[i].children.front()];
            const int begin=child.a,end=child.b;
            std::fill(parts.begin()+a,parts.begin()+begin,-1);
            std::fill(parts.begin()+end,parts.begin()+b,-1);
            int first=begin,last=end-1;
            if (begin==end) {
                parts[begin]=literal(begin,end,size);
                last=begin;
            } else {
                while (parts[first]<0) ++first;
                while (parts[last]<0) --last;
            }
            int rise=size/2+5;
            for (const auto& inner:bands)
                if (inner.a>=begin && inner.b<=end) rise=std::max(rise,inner.rise+5);
            const int index=int(bands.size());
            bands.push_back({a,b,rise});
            int head=add({root_open,a,begin,size,16,rise,size/2,{index}});
            int tail=add({root_close,end,b,size,3,size/2,size/2,{index}});
            parts[first]=join(a,boxes[parts[first]].b,size,{head,parts[first]});
            parts[last]=join(boxes[parts[last]].a,b,size,{parts[last],tail});
        }
        parts.erase(std::remove(parts.begin(),parts.end(),-1),parts.end());
    }
    void wrap(int id,int width,int size,bool editing) {
        std::vector<int> parts;
        collect_parts(id,parts);
        // Prefer intact templates. For oversized ones retain radical notation
        // even when surrounding operators need a linear representation.
        const bool linear=std::any_of(parts.begin(),parts.end(),[&](int part) {
            return boxes[part].w>width;
        });
        std::bitset<Editor::limit+1> tappable;
        if (linear) {
            view.literal=true;
            if (!output) {
                place(id,0,0);
                // Text wrapping exposes ^( and )/(. Keep the original
                // field boundaries even when the keyboard changes the width.
                if (editing && s.size()<=Editor::limit)
                    for (const auto& stop:view.stops)
                        if (stop.tappable) tappable.set(stop.offset);
                view.stops.clear();
                view.marks.clear();
            }
            const int parsed=int(boxes.size());
            parts.clear();
            for (int i=0;i<int(s.size());++i) parts.push_back(literal(i,i+1,size));
            // Keep a stacked Frac grouped when a prefix or exponent would
            // otherwise bind to only the numerator or denominator.
            for (const auto& span:spans) {
                const int a=span.begin, b=span.end;
                const bool prefix=a>0 && (s[a-1]=='^' || s[a-1]=='/' ||
                    (a>=2 && s.substr(a-2,2)=="**") || !function_before(s,a).empty());
                const bool base=b<int(s.size()) && (s[b]=='^' || s.substr(b,2)=="**");
                // A shared radical already groups the complete fraction with its bar.
                if ((!prefix && !base) || function_before(s,a)=="sqrt") continue;
                for (int pos:{a,b-1}) {
                    auto& paren=boxes[parts[pos]];
                    paren.kind=paired_paren;
                    paren.w*=2;
                }
            }
            if (editing) wrap_slots(parts,size,parsed);
            wrap_roots(parts,size,parsed);
        }
        view.width=width;
        for (size_t start=0;start<parts.size();) {
            size_t end=start, split=start;
            int used=0;
            while (end<parts.size()) {
                const auto& box=boxes[parts[end]];
                if (end!=start && used+box.w>width) break;
                if (end>start && box.kind==glyphs && box.a<box.b &&
                    std::string_view("+-*/=,").find(s[box.a])!=std::string_view::npos)
                    split=end;
                used+=box.w;
                ++end;
            }
            if (end<parts.size() && split>start) end=split;
            int w=0, up=0, down=0;
            for (size_t i=start;i<end;++i) {
                const auto& box=boxes[parts[i]];
                w+=box.w;
                up=std::max(up,box.up);
                down=std::max(down,box.down);
            }
            for (const auto& band:bands)
                if (band.a<boxes[parts[end-1]].b && band.b>boxes[parts[start]].a)
                    up=std::max(up,band.rise);
            const int axis=start==0 ? 0 : view.below+8+up;
            if (start==0) view.above=up;
            view.below=axis+down;
            int x=output ? width-w : 0;
            view.rows.push_back({x,axis-up,w,axis+down,boxes[parts[start]].a,boxes[parts[end-1]].b});
            for (size_t i=start;i<end;++i) {
                place(parts[i],x,axis);
                x+=boxes[parts[i]].w;
            }
            for (const auto& band:bands) {
                const auto& row=view.rows.back();
                if (band.a>=row.end || band.b<=row.begin) continue;
                const int left=band.a>=row.begin ? band.x0+14 : row.x;
                const int right=band.b<=row.end ? band.x1-1 : row.x+row.width-1;
                stroke(left,axis-band.rise+1,right-left,0,band.a);
            }
            start=end;
        }
        if (linear) {
            // Retain field navigation, with the visible delimiters marking the fields.
            for (auto& f:view.fields) f.width=0;
            if (tappable.any())
                for (auto& stop:view.stops) stop.tappable=tappable[stop.offset];
        }
    }
    void stroke(int x,int y,int dx,int dy,int source) {
        view.marks.push_back({Mark::line,x,y,dx,dy,0,0,source});
    }
    void stop(int offset,int x,int y,int z,bool tappable=true) {
        // An empty field and the delimiter following it share a source offset.
        // Keep the caret on the leading edge in both math and wrapped layouts.
        if (!view.marks.empty()) {
            const auto& prev=view.marks.back();
            if (prev.kind==Mark::slot && prev.source==offset) x=prev.x-2;
        }
        view.stops.push_back({offset,x,y,z,tappable});
    }
    void field(const Box& box,int before,int after,int next,int x,int axis,const char* missing) {
        if (output) return;
        const Box& content=box.kind==group ? boxes[box.children.front()] : box;
        view.fields.push_back({content.a,content.b,before,after,next,x,axis,box.w,box.up,box.down,missing});
    }
    void hook(int x,int y,int up,int down,int source) {
        stroke(x,y,4,0,source);
        stroke(x+4,y,4,down-1,source);
        stroke(x+8,y+down-1,6,-down-up+2,source);
        view.marks.back().hook_left=8;
    }
    void slot(int x,int y,int size,int source) {
        view.marks.push_back({Mark::slot,x+2,y-size/2+3,template_width(size)-4,size-6,0,0,source});
    }
    void place(int id,int x,int y) {
        const auto& v=boxes[id];
        if (v.kind==root_open || v.kind==root_name) {
            hook(x,y,v.up,v.down,v.a);
            if (v.kind==root_open) {
                bands[v.children.front()].x0=x;
                for (int i=v.a;i<v.b;++i) stop(i,x+(i-v.a)*3,y,v.scale,i==v.a);
            } else {
                stroke(x+14,y-v.up+1,v.w-15,0,v.a);
                for (int i=0;i<=4;++i) stop(v.a+i,x+i*v.w/4,y,v.scale,i==0 || i==4);
            }
        } else if (v.kind==root_close) {
            bands[v.children.front()].x1=x+v.w;
            stop(v.b,x+v.w,y,v.scale);
        } else if (v.kind==slot_delimiter) {
            slot(x,y,v.scale,v.a);
            place(v.children.front(),x+template_width(v.scale),y);
        } else if (v.kind==paired_paren) {
            // The two glyphs share a source offset and a single caret step.
            stop(v.a,x,y,v.scale);
            for (int dx:{0,v.w/2})
                view.marks.push_back({Mark::letter,x+dx,y-v.up,v.w/2,v.scale,v.scale,s[v.a],v.a});
            stop(v.b,x+v.w,y,v.scale);
        } else if (v.kind==glyphs) {
            if (v.a==v.b) slot(x,y,v.scale,v.a);
            for (int i=v.a; i<v.b; ++i) {
                stop(i,x,y,v.scale);
                const int width=math_advance(s[i],v.scale);
                view.marks.push_back({s[i]=='*' ? Mark::dot : Mark::letter,
                                      x,y-v.up,width,v.scale,v.scale,s[i],i});
                x+=width;
            }
            stop(v.b,x,y,v.scale);
        } else if (v.kind==sequence || v.kind==empty_pair) {
            for (int child : v.children) { place(child,x,y); x+=boxes[child].w; }
        } else if (v.kind==logarithm) {
            const auto& base=boxes[v.children[0]];
            const auto& value=boxes[v.children[1]];
            const int w=math_advance('(',v.scale);
            stop(v.a,x,y,v.scale);
            field(base,v.a,value.a,value.a,x,y+base.up,"Fill the base or press Next");
            place(v.children[0],x,y+base.up);
            x+=base.w;
            view.marks.push_back({Mark::letter,x,y-v.scale/2,w,v.scale,v.scale,'(',v.a});
            x+=w;
            field(value,base.b,v.b,v.b,x,y,"Fill the value");
            place(v.children[1],x,y);
            x+=value.w;
            view.marks.push_back({Mark::letter,x,y-v.scale/2,w,v.scale,v.scale,')',v.b-1});
            stop(v.b,x+w,y,v.scale);
        } else if (v.kind==call) {
            const bool diff=function_before(s,v.a)=="diff";
            for (size_t i=0;i<v.children.size();++i) {
                const auto& part=boxes[v.children[i]];
                if (i%2==1) {
                    int next=i+2<v.children.size() ? boxes[v.children[i+2]].a : v.b;
                    int before=i>=3 ? boxes[v.children[i-2]].b : v.a;
                    const char* hint=diff && i==1 ? "Fill the expression" :
                                     diff && i==3 ? "Fill the variable" : "Fill the argument";
                    field(part,before,next,next,x,y,hint);
                }
                place(v.children[i],x,y);
                x+=part.w;
            }
        } else if (v.kind==group) {
            place(v.children[0],x,y);
            stop(v.a,x,y,v.scale,false); stop(v.b,x+v.w,y,v.scale,false);
        } else if (v.kind==radical) {
            for (int i=v.a;i<v.a+5;++i) stop(i,x+(i-v.a)*3,y,v.scale,i==v.a);
            hook(x,y,v.up,v.down,v.a);
            stroke(x+14,y-v.up+1,v.w-15,0,v.a);
            field(boxes[v.children[0]],v.a,v.b,v.b,x+16,y,"Fill the radicand");
            place(v.children[0],x+16,y);
            stop(v.b,x+v.w,y,v.scale);
        } else {
            const auto& left=boxes[v.children[0]];
            const auto& right=boxes[v.children[1]];
            if (v.kind==fraction) {
                stroke(x,y,v.w-1,0,left.b);
                int lx=x+(v.w-left.w)/2, ly=y-5-left.down;
                int rx=x+(v.w-right.w)/2, ry=y+5+right.up;
                if (left.kind==group) {
                    field(left,v.a,v.b,right.a+(right.kind==group),lx,ly,"Fill the numerator");
                    stop(v.a,x,y,v.scale);
                }
                if (right.kind==group)
                    field(right,left.b-(left.kind==group),v.b,v.b,rx,ry,"Fill the denominator");
                place(v.children[0],lx,ly);
                place(v.children[1],rx,ry);
                if (right.kind==group) stop(v.b,x+v.w,y,v.scale);
            } else {
                // In a^(b)^(c) the first exponent is also the base of the
                // nested power. Keep the visible parentheses and its own field.
                const bool chained=left.a>0 && s[left.a-1]=='^' && s[left.a]=='(' &&
                                   close(left.a,left.b)==left.b-1;
                const auto first_stop=view.stops.size();
                if (chained && !output) {
                    const int w=math_advance('(',left.scale);
                    view.fields.push_back({left.a+1,left.b-1,left.a-1,left.b,left.b,
                        x+w,y,left.w-2*w,left.up,left.down,"Fill the exponent"});
                }
                place(v.children[0],x,y);
                if (chained) view.stops[first_stop].tappable=false;
                int rx=x+left.w+2, ry=y-left.up-right.down+3;
                if (right.kind==group) field(right,left.b,v.b,v.b,rx,ry,"Fill the exponent");
                place(v.children[1],rx,ry);
                if (right.kind==group) stop(v.b,x+v.w,y,v.scale);
            }
        }
    }
};
}
const std::bitset<Editor::limit>* Editor::history_highlights() {
    if (!selection) return nullptr;
    if (history_marks) return &*history_marks;
    const auto& item=history[selection->index];
    const std::string_view text=selection->answer ? item.answer : item.input;

    // Only the active selection needs a map. Use unwrapped math so rotation
    // cannot turn a selected delimiter back into an invisible character.
    // Long answers are drawn as plain text and never need a per-character map.
    if (text.size()>limit || (text.find_first_of("(^")==text.npos &&
                             text.find("sqrt")==text.npos)) return nullptr;
    Typesetter t{text,true,selection->answer ? nullptr : &item.fraction_bars,true};
    const int root=t.parse(0,int(text.size()),active_math_size);
    t.place(root,0,0);
    std::vector<LogSpan> logs;
    for (const auto& box:t.boxes) if (box.kind==logarithm)
        logs.push_back({box.a,t.boxes[box.children[1]].b,box.b-1});
    std::bitset<limit> visible;
    for (const auto& m:t.view.marks)
        if (m.highlightable()) visible.set(m.source);
    history_logs=std::move(logs);
    history_marks=visible;
    return &*history_marks;
}

bool include_hidden_delimiters(std::string_view text,const std::vector<int>& bars,
                               int& begin,int& end) {
    // The user selects visible glyphs. Complete only crossed template boundaries,
    // from innermost to outermost, leaving a single selected field on its own.
    Typesetter t{text,false,&bars,true};
    t.parse(0,int(text.size()),active_math_size);
    for (const auto& box:t.boxes) {
        // A radical's strokes all refer to the first byte of "sqrt(". If
        // selected without a radicand, keep the incomplete call, never just "s".
        if (box.kind==radical && begin<=box.a && end==box.a+1) end=box.a+5;
        if (box.kind==root_name && begin<=box.a && end==box.a+1) end=box.b;
        if (box.kind==group && begin==box.a+1 && end>=box.b) begin=box.a;
        if ((box.kind==group || box.kind==radical) && end==box.b-1 && begin<=box.a)
            end=box.b;
        // A typed prefix can share the numerator's parentheses. They close
        // the numerator, never a root or exponent spanning the whole fraction.
        if (box.kind==radical || box.kind==power) {
            const auto& arg=t.boxes[box.children.back()];
            if (arg.kind==fraction && begin<arg.a && end>arg.a && end<arg.b) return false;
        }
    }
    return true;
}

bool restore_fractions(std::string& text,std::vector<int>& bars,int room) {
    // Other Giac syntax (strings, lists, assignments, etc.) must round trip verbatim.
    if (!uses_math_characters(text)) return true;
    Typesetter t{text,false,&bars,true};
    if (!t.stack_linear) return true;
    t.parse(0,int(text.size()),active_math_size);
    // Validate every division before falling back to the unmodified source.
    // A trailing "2/" is still incomplete even if earlier fractions fill the draft.
    int length=int(text.size());
    for (const auto& box:t.boxes) {
        if (box.kind!=Kind::fraction) continue;
        for (int id:box.children) {
            const auto& part=t.boxes[id];
            if (part.a==part.b) return false;
            if (part.kind!=group) length+=2;
        }
    }
    if (length>room) return true;
    std::vector<int> opens(text.size()+1), closes(text.size()+1);
    std::vector<bool> fraction(text.size());
    for (const auto& box:t.boxes) {
        if (box.kind!=Kind::fraction) continue;
        fraction[t.boxes[box.children.front()].b]=true;
        for (int id:box.children) {
            const auto& part=t.boxes[id];
            if (part.kind!=group) { ++opens[part.a]; ++closes[part.b]; }
        }
    }
    std::string draft;
    draft.reserve(length);
    bars.clear();
    for (size_t i=0;i<=text.size();++i) {
        draft.append(closes[i],')');
        draft.append(opens[i],'(');
        if (i<text.size()) {
            if (fraction[i]) bars.push_back(int(draft.size()));
            draft+=text[i];
        }
    }
    text.swap(draft);
    return true;
}
Layout layout(std::string_view text,bool result,int font_px,const std::vector<int>* fraction_bars,
              bool stack_linear,int max_width) {
    Typesetter t{text,result,fraction_bars,stack_linear};
    const bool editing=!result && !stack_linear && fraction_bars;
    int id=t.parse(0,int(text.size()),font_px);
    // Fit a slightly oversized radical, including stacked fractions, on one
    // line. Skip reparsing if even a 25% reduction could not fit it.
    if (max_width>0 && t.boxes[id].w>max_width && font_px>history_math_size &&
        t.boxes[id].w*3<=max_width*4 &&
        std::any_of(t.boxes.begin(),t.boxes.end(),[](const Box& b){return b.kind==radical;})) {
        for (int size=font_px-2;size>=history_math_size;size-=2) {
            Typesetter compact{text,result,fraction_bars,stack_linear};
            int root=compact.parse(0,int(text.size()),size);
            if (compact.boxes[root].w>max_width) continue;
            t=std::move(compact);
            id=root;
            break;
        }
    }
    if (max_width>0 && t.boxes[id].w>max_width) {
        t.wrap(id,max_width,font_px,editing);
    } else {
        t.place(id,0,0);
        t.view.width=t.boxes[id].w;
        t.view.above=t.boxes[id].up;
        t.view.below=t.boxes[id].down;
    }
    MathLetters letters(text);
    for (auto& m:t.view.marks)
        if (m.kind==Mark::letter) m.italic=letters.italic_at(m.source);
    if (editing) t.mark_runs();
    return std::move(t.view);
}
bool Layout::same_run(int begin,int end) const {
    unsigned char run=0;
    int count=0;
    for (const auto& m:marks) {
        if (m.source<begin || m.source>=end || !m.run) continue;
        if (run && run!=m.run) return false;
        run=m.run;
        ++count;
    }
    return count==end-begin;
}
Stop Layout::caret(int offset) const {
    for (auto it=stops.rbegin();it!=stops.rend();++it)
        if (it->offset==offset && it->tappable) return *it;
    for (const auto& stop:stops) if (stop.offset==offset) return stop;
    return stops.back();
}
const Field* Layout::field_at(int offset) const {
    for (auto it=fields.rbegin();it!=fields.rend();++it)
        // For sqrt followed directly by Frac, the end of the fraction is
        // already outside the radical. Let the enclosing field handle it.
        if (it->begin<=offset && offset<=it->end && offset!=it->after) return &*it;
    return nullptr;
}
int Layout::move(int offset,const std::string& key) const {
    auto current=field_at(offset);
    if (key=="Next") return current ? current->next : offset;
    if (key=="Right") {
        if (current && offset==current->end) return current->after;
        for (const auto& f:fields) if (f.before==offset) return f.begin;
    } else {
        if (current && offset==current->begin) return current->before;
        for (auto it=fields.rbegin();it!=fields.rend();++it)
            if (it->after==offset) return it->end;
    }
    // Before the opening parenthesis is typed, the sign has no field yet.
    // Its four source characters still occupy a single visible caret step.
    const bool right=key=="Right";
    const int next=right ? std::min(offset+1,stops.back().offset) : std::max(0,offset-1);
    for (const auto& m:marks)
        if (m.hook_left && m.source<next && next<m.source+4)
            return right ? m.source+4 : m.source;
    return next;
}
const MathRow* Layout::row_at(int y) const {
    if (rows.empty()) return nullptr;
    for (const auto& row:rows) if (y<row.bottom+4) return &row;
    return &rows.back();
}
int Layout::hit(int x,int y) const {
    // A nearby baseline can be closer than either edge of the character
    // under the finger. Editable runs exclude structural delimiters.
    for (const auto& mark:marks) {
        if (!mark.run && mark.kind!=Mark::slot) continue;
        if (!mark.highlight_bounds().contains(x,y)) continue;
        if (mark.kind==Mark::slot) return mark.source;
        return mark.source+(2*(x-mark.x)>mark.w);
    }
    const auto* row=row_at(y);
    int best=std::numeric_limits<int>::max(), offset=0;
    for (const auto& stop:stops) {
        if (!stop.tappable) continue;
        if (row && (stop.y<row->top || stop.y>=row->bottom)) continue;
        int dx=x-stop.x, dy=y-stop.y;
        int score=std::abs(dx)+3*std::abs(dy);
        if (score<best) { best=score; offset=stop.offset; }
    }
    return offset;
}
}
