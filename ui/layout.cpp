#include "editor.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <limits>

namespace openpicalc::ui {
namespace {
enum Kind { glyphs, sequence, fraction, power, radical, group };
int advance(int height) { return (6*height+4)/8; }
struct Box {
    Kind kind;
    int a, b, scale, w, up, down;
    std::vector<int> children;
};

// This only groups visible tokens. Giac receives the original editable text.
struct Typesetter {
    const std::string& s;
    bool output;
    const std::vector<int>* fraction_bars;
    std::vector<Box> boxes;
    Layout view;

    int add(Box box) {
        boxes.push_back(std::move(box));
        return int(boxes.size())-1;
    }
    int literal(int a, int b, int z) {
        return add({glyphs,a,b,z,std::max(1,b-a)*advance(z),z/2,z/2,{}});
    }
    int join(int a, int b, int z, std::vector<int> ids) {
        Box box{sequence,a,b,z,0,z/2,z/2,std::move(ids)};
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
    int parse(int a, int b, int z, bool strip=false) {
        if (a==b) return literal(a,b,z);
        if (strip && s[a]=='(' && close(a,b)==b-1) {
            int id=parse(a+1,b-1,z);
            const auto& v=boxes[id];
            return add({group,a,b,z,v.w,v.up,v.down,{id}});
        }
        int depth=0, relation=-1, low=-1, product=-1, exponent=-1;
        for (int i=a; i<b; ++i) {
            char c=s[i];
            if (c=='(') ++depth;
            else if (c==')') depth=std::max(0,depth-1);
            else if (depth==0) {
                if (c=='=') relation=i;
                bool scientific=i>=a+2 && (s[i-1]=='e' || s[i-1]=='E') &&
                    (std::isdigit(static_cast<unsigned char>(s[i-2])) || s[i-2]=='.');
                if (c==',' || ((c=='+' || c=='-') && i>a && !scientific &&
                    std::string("+-*/^,(").find(s[i-1])==std::string::npos)) low=i;
                if (c=='*' || c=='/') product=i;
                if (c=='^' && exponent<0) exponent=i;
            }
        }
        int op=relation>=0 ? relation : low>=0 ? low : product>=0 ? product : exponent;
        if (op>=0) {
            char c=s[op];
            if (c=='/' && fraction_bars &&
                std::find(fraction_bars->begin(),fraction_bars->end(),op)==fraction_bars->end()) {
                std::vector<int> parts;
                if (a<op) parts.push_back(parse(a,op,z));
                parts.push_back(literal(op,op+1,z));
                if (op+1<b) parts.push_back(parse(op+1,b,z));
                return join(a,b,z,std::move(parts));
            }
            int l=parse(a,op,z,c=='/');
            int r=parse(op+1,b,c=='^' ? std::max(20,z-8) : z,c=='/' || c=='^');
            const auto& left=boxes[l];
            const auto& right=boxes[r];
            if (c=='/') return add({fraction,a,b,z,std::max(left.w,right.w)+12,
                left.up+left.down+5,right.up+right.down+5,{l,r}});
            if (c=='^') return add({power,a,b,z,left.w+right.w+2,
                left.up+right.up+right.down-3,left.down,{l,r}});
            if (output && c=='*' && op>a && op+1<b && s[op-1]==')' && s[op+1]=='(')
                return join(a,b,z,{l,r});
            int sign=literal(op,op+1,z);
            return join(a,b,z,{l,sign,r});
        }
        std::vector<int> parts;
        for (int i=a; i<b;) {
            bool root=s.compare(i,5,"sqrt(")==0 && (i==a || !std::isalpha(static_cast<unsigned char>(s[i-1])));
            int open=root ? i+4 : i;
            if ((root || s[i]=='(') && open<b) {
                int end=close(open,b);
                if (end<b) {
                    int child=parse(open+1,end,z);
                    if (root) {
                        const auto& v=boxes[child];
                        parts.push_back(add({radical,i,end+1,z,v.w+18,v.up+5,v.down,{child}}));
                    } else {
                        parts.push_back(literal(i,i+1,z));
                        parts.push_back(child);
                        parts.push_back(literal(end,end+1,z));
                    }
                    i=end+1;
                    continue;
                }
            }
            parts.push_back(literal(i,i+1,z));
            ++i;
        }
        return join(a,b,z,std::move(parts));
    }
    void stroke(int x,int y,int dx,int dy) {
        view.marks.push_back({Mark::line,x,y,dx,dy,0,0});
    }
    void stop(int offset,int x,int y,int z,bool tappable=true) { view.stops.push_back({offset,x,y,z,tappable}); }
    void field(const Box& box,int before,int after,int next,int x,int axis) {
        if (output) return;
        const Box& content=box.kind==group ? boxes[box.children.front()] : box;
        view.fields.push_back({content.a,content.b,before,after,next,x,axis,box.w,box.up,box.down});
    }
    void place(int id,int x,int y) {
        const auto& v=boxes[id];
        if (v.kind==glyphs) {
            if (v.a==v.b) view.marks.push_back({Mark::slot,x+2,y-v.up+3,v.w-4,v.scale-6,0,0});
            for (int i=v.a; i<v.b; ++i) {
                stop(i,x,y,v.scale);
                view.marks.push_back({Mark::letter,x,y-v.up,0,0,v.scale,s[i]});
                x+=advance(v.scale);
            }
            stop(v.b,x,y,v.scale);
        } else if (v.kind==sequence) {
            for (int child : v.children) { place(child,x,y); x+=boxes[child].w; }
        } else if (v.kind==group) {
            place(v.children[0],x,y);
            stop(v.a,x,y,v.scale,false); stop(v.b,x+v.w,y,v.scale,false);
        } else if (v.kind==radical) {
            for (int i=v.a;i<v.a+5;++i) stop(i,x+(i-v.a)*3,y,v.scale,i==v.a);
            stroke(x,y,4,0); stroke(x+4,y,4,v.down-1);
            stroke(x+8,y+v.down-1,6,-v.down-v.up+2);
            stroke(x+14,y-v.up+1,v.w-15,0);
            field(boxes[v.children[0]],v.a,v.b,v.b,x+16,y);
            place(v.children[0],x+16,y);
            stop(v.b,x+v.w,y,v.scale);
        } else {
            const auto& left=boxes[v.children[0]];
            const auto& right=boxes[v.children[1]];
            if (v.kind==fraction) {
                stroke(x,y,v.w-1,0);
                int lx=x+(v.w-left.w)/2, ly=y-5-left.down;
                int rx=x+(v.w-right.w)/2, ry=y+5+right.up;
                if (left.kind==group) {
                    field(left,v.a,v.b,right.a+(right.kind==group),lx,ly);
                    stop(v.a,x,y,v.scale);
                }
                if (right.kind==group)
                    field(right,left.b-(left.kind==group),v.b,v.b,rx,ry);
                place(v.children[0],lx,ly);
                place(v.children[1],rx,ry);
                if (right.kind==group) stop(v.b,x+v.w,y,v.scale);
            } else {
                place(v.children[0],x,y);
                int rx=x+left.w+2, ry=y-left.up-right.down+3;
                if (right.kind==group) field(right,left.b,v.b,v.b,rx,ry);
                place(v.children[1],rx,ry);
                if (right.kind==group) stop(v.b,x+v.w,y,v.scale);
            }
        }
    }
};
}
void restore_fractions(std::string& text,std::vector<int>& bars) {
    if (text.find('/')==std::string::npos) return;
    // Other Giac syntax (strings, lists, assignments, etc.) must round trip verbatim.
    if (text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.+-*/^()=,")!=std::string::npos) return;
    Typesetter t{text,false,nullptr,{},{}};
    t.parse(0,int(text.size()),32);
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
}
Layout layout(const std::string& text,bool result,int font_px,const std::vector<int>* fraction_bars) {
    Typesetter t{text,result,fraction_bars,{},{}};
    int id=t.parse(0,int(text.size()),font_px);
    t.place(id,0,0);
    t.view.width=t.boxes[id].w;
    t.view.above=t.boxes[id].up;
    t.view.below=t.boxes[id].down;
    return std::move(t.view);
}
Stop Layout::caret(int offset) const {
    for (auto it=stops.rbegin();it!=stops.rend();++it)
        if (it->offset==offset && it->tappable) return *it;
    for (const auto& stop:stops) if (stop.offset==offset) return stop;
    return stops.back();
}
const Field* Layout::field_at(int offset) const {
    for (auto it=fields.rbegin();it!=fields.rend();++it)
        if (it->begin<=offset && offset<=it->end) return &*it;
    return nullptr;
}
int Layout::move(int offset,const std::string& key) const {
    auto current=field_at(offset);
    if (key=="Next") return current ? current->next : offset;
    if (key=="Right") {
        if (current && offset==current->end) return current->after;
        for (const auto& f:fields) if (f.before==offset) return f.begin;
        return std::min(offset+1,stops.back().offset);
    }
    if (current && offset==current->begin) return current->before;
    for (auto it=fields.rbegin();it!=fields.rend();++it)
        if (it->after==offset) return it->end;
    return std::max(0,offset-1);
}
int Layout::hit(int x,int y) const {
    int best=std::numeric_limits<int>::max(), offset=0;
    for (const auto& stop:stops) {
        if (!stop.tappable) continue;
        int dx=x-stop.x, dy=y-stop.y;
        int score=std::abs(dx)+3*std::abs(dy);
        if (score<best) { best=score; offset=stop.offset; }
    }
    return offset;
}
}
