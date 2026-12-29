#pragma once

#include <bitset>
#include <cstdint>
#include <string>

namespace openpicalc::tab5 {
// M5Stack A164 Normal packets, not USB HID. Keep the matrix out of the editor.
// See M5Unit-KEYBOARD src/unit/unit_Tab5Keyboard.{hpp,cpp}.
struct A164 {
    static constexpr uint8_t address=0x6d;
    static constexpr uint8_t version_reg=0xfe, address_reg=0xff, mode_reg=0x10;
    static constexpr uint8_t count_reg=0x02, event_reg=0x20;
    bool attached=false;
    uint8_t modifiers=0;
    // The display stays in landscape until the third failed poll.
    bool disconnect_pending() const { return attached && misses!=0; }
    enum : uint8_t { sym=1, aa=2, ctrl=4, alt=8 };

    // The same timing and I/O decisions run in host tests with a fake bus.
    // An address ACK alone must never switch off the only working input.
    template<class Bus,class Dispatch>
    void poll(int64_t us,Bus& bus,Dispatch dispatch) {
        poll_packets(us,bus,[](uint8_t){},[&](const std::string& action) {
            if (!action.empty()) dispatch(action);
        });
    }

    // Report the FIFO depth, then every packet consumed, including releases
    // and modifiers. A group already in the FIFO may span several polls.
    template<class Bus,class Depth,class Packet>
    void poll_packets(int64_t us,Bus& bus,Depth depth,Packet packet) {
        if (us<next_poll) return;
        if (!attached || us>=next_identity) {
            uint8_t addr=0,version=0,mode=0;
            if (!bus.read(address_reg,addr) || addr!=address ||
                !bus.read(version_reg,version) || version==0xff ||
                !bus.read(mode_reg,mode) || mode>2) {
                miss(us);
                return;
            }
            if (!attached && ++hits<2) { next_poll=us+80000; return; }
            // Select the volatile protocol only after matching the identity twice.
            if (mode!=0 && (!bus.normal() || !bus.read(mode_reg,mode) || mode!=0)) {
                miss(us);
                return;
            }
            next_identity=us+250000;
        }
        uint8_t count=0;
        if (!bus.read(count_reg,count) || count>32) { miss(us); return; }
        depth(count);
        if (!attached) {
            attached=true;
            hits=0;
            // Rotate before dispatching the first key. Leave the queue intact.
            next_poll=us+10000;
            return;
        }
        for (unsigned i=0;i<count && i<8;++i) {
            uint8_t raw;
            if (!bus.read(event_reg,raw)) { miss(us); return; }
            if (raw==0xff) { depth(0); break; }
            packet(decode(raw));
        }
        misses=0;
        next_poll=us+10000;
    }
private:
    std::bitset<128> held; // Physical key codes, independent of modifier release order.
    int64_t next_poll=0, next_identity=0;
    unsigned hits=0,misses=0;
    void miss(int64_t us) {
        hits=0;
        next_identity=0;
        if (attached && ++misses>=3) {
            attached=false;
            misses=0;
            modifiers=0;
            held.reset();
        }
        next_poll=us+(attached ? 80000 : 200000);
    }
    std::string decode(uint8_t raw) {
        const int r=(raw>>4)&7, c=raw&15;
        if (r>=5 || c>=14) return {};
        const bool down=(raw&0x80)!=0;
        if ((r==3 || r==4) && c<2) {
            const unsigned bit=1u<<((r-3)*2+c);
            if (down) modifiers|=bit;
            else modifiers&=~bit;
            return {};
        }
        // Only Enter and one-shot shortcuts consume repeat packets. A
        // repeated Z after Ctrl goes up would otherwise discard Redo.
        const auto key=raw&0x7f;
        if (!down) { held[key]=false; return {}; }
        if (held[key]) return {};
        if (raw==0xbd) held[key]=true; // Enter, even across a modifier change.
        if (modifiers&alt) return {};
        const bool shift=modifiers&aa, layer=modifiers&sym;
        if (modifiers&ctrl) {
            auto once=[&](const char* action) { held[key]=true; return action; };
            if (raw==0xa0) return once("SwitchEdge"); // Tab
            if (raw==0xc2) return once("Undo"); // Z
            if (raw==0xa6) return once("Redo"); // Y
            if (raw==0x8d || raw==0xad) return "Clear";
            if (raw==0x98) return once("Frac");
            if (raw==0xb9) return once("Catalog"); // K
            if (raw==0xbd) return "Approx"; // Ctrl+Enter
            return {};
        }
        switch (raw) {
        case 0x80: return "Escape";
        case 0x8d: case 0xad: return "Del";
        case 0xa0: return "Next";
        case 0xbb: return "Up";
        case 0xbd: return "Enter";
        case 0xca: return shift ? "Shift+Left" : "Left";
        case 0xcb: return "Down";
        case 0xcc: return shift ? "Shift+Right" : "Right";
        case 0x96: return "Power";
        case 0x98: return layer ? "/" : "*";
        case 0xbc: return layer ? "=" : "_";
        case 0xc9: return layer ? "," : ".";
        case 0xab: return layer ? ":" : ";";
        default: break;
        }
        constexpr const char* keys[]={
            " 1234567890-+ ", " ! #$% & ()[] ", " qwertyuiop   ",
            "  asdfghjkl   ", "  zxcvbnm     "
        };
        char ch=keys[r][c];
        if (ch==' ') return {};
        if (layer && r==1 && c>=9 && c<=12) ch="<>{}"[c-9];
        if (shift && ch>='a' && ch<='z') ch=char(ch-'a'+'A');
        return std::string(1,ch);
    }
};
}
