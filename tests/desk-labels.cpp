// Pure data checks. No registry, display, network or clipboard access.
#include "../shared/desk_labels.hpp"
#include <cassert>
#include <iostream>
#include <sstream>

namespace {
using desk::Labels;
using std::string;
const string monitor="LHC907D";
string encode(const Labels& l) {
    std::ostringstream out;
    l.write(out);
    return out.str();
}
void check(const Labels& l,int code,const string& title,const string& abbr="") {
    string t,s;
    assert(l.get(monitor,code,t,s) && title==t && abbr==s);
}
void reject(const string& packet,int members=3) {
    Labels l;
    assert(l.set(monitor,0,"Original","",0));
    auto before=encode(l);
    std::istringstream in(packet);
    assert(!l.read(in,members) && encode(l)==before);
}
void concurrent() {
    Labels a,b,c;
    // Selecting a different monitor can precede its first rename. Retain
    // the new scope on disk and ignore delayed packets from the old model.
    Labels selected,prior;
    selected.screen=monitor;
    std::istringstream empty(encode(selected));
    assert(prior.set("ABC0001",0,"Old","",1));
    assert(a.read(empty,2) && a.screen==monitor && !a.merge(prior));
    assert(b.merge(a) && !b.merge(prior));
    assert(a.set(monitor,0,"泰坦军团","",0));
    assert(a.set(monitor,0x11,"HDMI 1","H1",0));
    assert(b.merge(a) && c.merge(a));
    const auto first=encode(b);
    assert(b.set(monitor,0x11,"HDMI 1","H1",1) && encode(b)==first);
    auto late=b;
    // All three edits start at the same logical time. Only the two
    // changes to the same VCP code need a tie break.
    assert(a.set(monitor,0x11,"Desk","A",0));
    assert(b.set(monitor,0x11,"笔记本","Mac",1));
    assert(c.set(monitor,0x12,"USB-C \"work\"\\2","C 2",2));
    assert(a.merge(c) && a.merge(b));
    assert(c.merge(b) && b.merge(c));
    assert(encode(a)==encode(b) && encode(b)==encode(c));
    check(a,0,"泰坦军团");
    check(a,0x11,"笔记本","Mac");
    check(c,0x12,"USB-C \"work\"\\2","C 2");
    assert(!a.merge(late) && !a.merge(a));
    assert(a.set(monitor,0x11,"New","D",0) && c.merge(a));
    check(c,0x11,"New","D");
    Labels other;
    assert(other.set("ABC0001",0,"Other","",0));
    assert(!c.merge(other) && !c.set("ABC0001",0,"Other","",2));
    string t,s;
    assert(!c.get("ABC0001",0,t,s) && !c.get(monitor,0x17,t,s));
    check(c,0,"泰坦军团");

    auto data=encode(c);
    assert(data.front()==' ');
    std::istringstream in(encode(Labels{})+data+" NEXT");
    Labels d;
    assert(d.read(in,1) && d.screen.empty());
    assert(d.read(in,3) && encode(d)==data && (in>>t) && t=="NEXT");
    reject(data,2);
    for (size_t i=0;i<data.size();++i) reject(data.substr(0,i));
}
void validation() {
    Labels l;
    for (auto key:{"","unknown","LHC907d","1HC907D","LHCEFG0","LHC907D\n[abc]","LHC907DA"})
        assert(!l.set(key,0,"Title","",0));
    for (auto text:{""," "," a","a ","a\nname=x","a\rB","a\tb","\x7f",
                    "\x80","\xc0\xaf","\xe0\x80\x80","\xed\xa0\x80","\xf0\x80\x80\x80",
                    "\xf4\x90\x80\x80","\xc2\x85","\xe2\x80\xa8","\xe2\x80\xae","\xe2\x82"})
        assert(!l.set(monitor,0,text,"",1));
    assert(!l.set(monitor,0,string("a\0b",3),"",1));
    assert(!l.set(monitor,-1,"a","",0) && !l.set(monitor,256,"a","",0));
    assert(!l.set(monitor,1,"a","b",3) && !l.set(monitor,1,"a","b",-1));
    assert(!l.set(monitor,0,"a","x",0));
    assert(!l.set(monitor,1,"a|b","c",2) && !l.set(monitor,1,"a","b|c",0));
    assert(!l.set(monitor,1,"a","b\nself=11",0));
    assert(l.screen.empty());
    string emoji="\xf0\x9f\x96\xa5"; // two UTF-16 units
    assert(l.set(monitor,0,string(61,'a')+emoji,"",2));
    assert(!l.set(monitor,0,string(62,'a')+emoji,"",2));
    assert(l.set(monitor,255,string(45,'a')+emoji,string(21,'b')+emoji,0));
    assert(!l.set(monitor,255,string(46,'a')+emoji,"x",0));
    assert(!l.set(monitor,255,"a",string(22,'b')+emoji,0));
    assert(l.set(monitor,1,"DP","",0));
    assert(!l.set(monitor,1,string(24,'x'),"",0));
    reject(" L1 - 0",0);
    reject(" L1 - 0",4);
    reject(" L1 - 1 0 1 0 1:a 0:");
    reject(" L1 LHC907D 1 0 1 0 999999999:x 0:");
    reject(" L1 LHC907D 1 0 0 0 1:a 0:");
    reject(" L1 LHC907D 1 0 1152921504606846976 0 1:a 0:");
    reject(" L1 LHC907D 1 0 -18446744073709551615 0 1:a 0:");
    reject(" L1 LHC907D 1 0 1 0 3:a\nb 0:");
    reject(" L1 LHC907D 1 0 1 0 2:\xc0\xaf 0:");
    reject(" L1 LHC907D 1 1 1 0 3:a|b 0:");
    reject(" L1 LHC907D 2 0 1 0 1:a 0: 0 2 1 1:b 0:");
}
void bounds() {
    Labels a,b;
    string title,abbr,name;
    for (int i=0;i<63;++i) {
        name+="泰";
        if (i<47) title+="兰";
        if (i<23) abbr+="军";
    }
    for (int i=1;i<=16;++i) {
        assert(a.set(monitor,i,title,abbr,0));
        assert(b.set(monitor,i+16,"New","N",1));
    }
    assert(!a.set(monitor,17,"Extra","",0));
    assert(a.set(monitor,0,name,"",0));
    auto packet=encode(a);
    assert(packet.size()<4300);
    Labels parsed;
    std::istringstream in(packet);
    assert(parsed.read(in,1) && encode(parsed)==packet);
    assert(a.merge(b) && b.merge(parsed));
    assert(!a.merge(b) && !b.merge(parsed) && encode(a)==encode(b));
    check(b,0,name);
    check(a,32,"New","N");
    int count=0;
    string t,s;
    for (int i=1;i<=255;++i) if (a.get(monitor,i,t,s)) ++count;
    assert(count==16);
}
} // namespace

int main() {
    concurrent();
    validation();
    bounds();
    std::cout<<"Display and input names: offline edits, deterministic merges, UTF-16 limits and snapshot validation passed.\n";
}
