// Wave 2 host side: the routine words the ARM writes into the voice core (wave2-port ticket 24),
// ported from the OS v1.24 ARM listing and held to the ARM's own writes
// (docs/research/data/wave2/routine.json, tools/wave2/w2_routine.py; wave2-firmware.md 2.2.21).
//
// Each of four slot records holds two routine words that the fade (w2_fade.h) watches: the
// oscillator word DM(0xC1B0A + 0x3C s) and the filter word one above (address tables
// 0xC01DEEF0 and 0xC01DEB8C). A word is the routine's 24-bit address under a top byte: a count
// in bits 30..24 and, set, bit 31.
// - Oscillator: the routine is the module catalog's, [[0xC0420B2C] + 4 + 4 type] + 8 (+ 4 variant
//   for type 0x2D), built at boot (read from a snapshot after it); the count is the global word
//   0xC0420B30.
// - Filter: the routine is 0xC01DEB70[type]; the count is 0xC041FE38.
// A rebuild writes the old word (the previous type's routine under the count, bit 31 clear:
// 0xC0118600, 0xC0121048), then increments the count and writes the new word with bit 31 set
// (0xC0123088, 0xC010F490). The boot writes every slot's words with type 0 / 6 and count 0, the
// oscillators' old words, then the filters' new words (type 1) and the oscillators' (type 2), slot
// 3 first. The fade swaps a lane whenever its word changes, so every rebuild crossfades.
// The slot is the panel's focus (ticket 25): CC 9 sets it through the generic CC scaling
// 0xC009D76C, value * (n + 1) >> 7 with n = 3 the parameter's maximum ([object + 8]), and a rebuild
// lands in the focused slot.
// The filter type (ticket 26) is the program's kFltType (parameter 0xB6, CC 65, six values)
// through 0xC01D3418 (0..5 to 0..5) while kFltEnable (0xB5, CC 58, two values) is 1, and 6
// (0x125360) when it is 0: the edit-to-module translator 0xC00B88BC / 0xC00B9540 sends it to the
// filter module as message 0x25, value << 16, which keeps (value + 0x8000) >> 16 (0xC000AED0).
// What rebuilds (ticket 27): a rebuilding parameter's CC (CC 39 / 40 / 44 / 46 / 47 for the
// oscillator, CC 58 / 61 / 65 for the filter) goes through the generic scaling, then the
// parameter store 0xC00A50A4 of the focused slot, and rebuilds the lane when the stored value
// changes, the type changed or not. Each slot's values start unset (the store's -1), so a slot's
// first CC of a parameter always rebuilds, and the filter type reads the slot's own enable and
// type (1 and 1 while unset).
// The oscillator type (ticket 28) is the panel's kOscBank (0xA7, 0..4) and kOscWave (0xA8): no
// MIDI reaches either. The translator 0xC00B87B4 clamps the wave to 0xC01CC200[bank], then picks
// the wave object from the bank's list (built at boot, read from a snapshot after it): bank 0
// 0xC03C7784[wave], bank 1 0xC03C798C[wave >> 6], bank 2 0xC03C7B94[wave >> 7], banks 3 and 4
// 0xC03C7D9C[bank]; the object's message 0 is the catalog type, message 8 the variant. Before
// that, an edit whose clamped wave reaches 0xC01D3324[bank] is dropped (0xC00B881C): only bank 3
// has a limit below its last wave (10), so bank 3 with a wave of 10 or more keeps the previous type,
// though the oscillator still rebuilds.
// How a panel edit rebuilds (ticket 29) is the oscillator module's message layer (0xC0009FD0, a
// handler per message): a message stores its field and, unless a rebuild is already pending,
// writes the old word and schedules one (0xC01185FC: the timer handle at [module + 0x11C]); the
// pending rebuild commits once the edit is over (0xC01106B4 to 0xC0122298, the new word).
// Message 0 (the type) to type 49 while the module is built at 49 commits at once instead
// (0xC000BF7C to 0xC000C094), old word or not. A bank edit sends messages 6 and 7, the wave
// object's records, then message 5; a wave edit the records; a dual mode edit (kOscDualMode,
// the CC 39 parameter) 6 and 7. Leaving bank 4 re-applies a fixed list of parameter values
// (0xC00AD734 builds it, 0xC00AD550 sets each through 0xC008D624); kFltEnable = 1 is in it
// only while the filter is on. Its store holds no value until then, so the first departure
// with the filter on changes it and queues its dependents (0xC00A24A0): the filter type goes
// out again as message 0x25, same type, and the filter rebuilds (0xC000AED0 to 0xC0121044).
// Later departures set the same value and send nothing.
// Not ported: the slot records past the fourth; the list's other values (amp envelope and
// 0xC3..0xE7, which change no routine word here).
// The panel state is per slot (ticket 29, follow-up): bank, wave, dual mode, the module's type and
// the leave-bank-4 rebuild are each the focused slot's own, slots 0 and 2 observed.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace nordvst::synth::w2 {

// The oscillator module catalog, routine per type (variant 0), 66 types.
inline constexpr std::uint32_t kOscRoutine[66] = {
    0x120B1Du, 0x120FB5u, 0x12142Du, 0x1216B0u, 0x1216B0u, 0x1216B0u, 0x1249A2u, 0x121105u,
    0x1214CFu, 0x1215CCu, 0x122B5Eu, 0x1249A2u, 0x1249A2u, 0x12176Bu, 0x12176Bu, 0x12176Bu,
    0x12176Bu, 0x12176Bu, 0x121884u, 0x1219B4u, 0x1241F5u, 0x1241F5u, 0x1241F5u, 0x121E16u,
    0x121F96u, 0x1222EBu, 0x122515u, 0x122515u, 0x122515u, 0x123277u, 0x123535u, 0x1238A2u,
    0x1227D8u, 0x122998u, 0x122CE0u, 0x122E82u, 0x1249A2u, 0x123036u, 0x120BF8u, 0x120D87u,
    0x121290u, 0x121CD0u, 0x121AEFu, 0x121B47u, 0x121C68u, 0x123B22u, 0x12406Fu, 0x1249A2u,
    0x12406Fu, 0x1243A9u, 0x1249AEu, 0x1249BAu, 0x1249D2u, 0x1249DEu, 0x1249EAu, 0x1249F6u,
    0x124A02u, 0x124A0Eu, 0x124A1Au, 0x124A26u, 0x124A32u, 0x124A3Eu, 0x124A4Au, 0x124A7Au,
    0x124A86u, 0x124A92u,
};
inline constexpr int kOscVariantType = 0x2D;
inline constexpr std::uint32_t kOscVariantRoutine[5] = {0x123B22u, 0x123DF8u, 0x123DF8u, 0x123DF8u, 0x123B22u};

// 0xC01CC200, the last wave of each bank.
inline constexpr int kLastWave[5] = {0x3C, 0x27F, 0x1FF, 0xA27, 0xA27};
// The wave objects' catalog type, bank 0 (0xC03C7784, 61 objects) and bank 2 (0xC03C7B94, 4).
inline constexpr int kBank0Type[61] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15,
                                       16, 17, 18, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35,
                                       36, 37, 38, 39, 40, 41, 42, 43, 19, 20, 21, 44, 22, 50, 51, 52,
                                       53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65};
inline constexpr int kBank2Type[4] = {46, 47, 48, 46};
// 0xC01D3324, the wave from which a bank's edit is dropped.
inline constexpr int kWaveLimit[5] = {0x3D, 0x280, 0x200, 0xA, 0xA28};

// 0xC01D3418, kFltType to the filter module's type.
inline constexpr int kFltTypeTable[6] = {0, 1, 2, 3, 4, 5};

// 0xC01DEB70, the filter routine per type.
inline constexpr std::uint32_t kFilterRoutine[7] = {0x124A9Eu, 0x124D66u, 0x124B86u, 0x124EB2u,
                                                    0x125080u, 0x1251D4u, 0x125360u};

class RoutineWords {
public:
    struct Write {
        std::uint32_t address, word;
    };
    struct OscType {
        int type, variant;
    };
    static constexpr int kSlots = 4;

    // The oscillator type kOscBank and kOscWave give (0xC00B87B4 and its bank branches), or
    // the previous one when the edit is dropped.
    static constexpr OscType oscType(int bank, int wave, OscType previous) {
        wave = wave < 0 ? 0 : wave > kLastWave[bank] ? kLastWave[bank] : wave;
        if (wave >= kWaveLimit[bank]) return previous;
        switch (bank) {
            case 0: return {kBank0Type[wave], 0};
            case 1: return {kOscVariantType, (wave >> 6) % 5};  // 10 objects: variant, then message 9
            case 2: return {kBank2Type[wave >> 7], 0};
            default: return {49, 0};
        }
    }
    static constexpr std::uint32_t oscAddress(int slot) { return 0xC1B0Au + 0x3Cu * std::uint32_t(slot); }
    static constexpr std::uint32_t filterAddress(int slot) { return oscAddress(slot) + 1; }

    // The focused slot a CC 9 value sets (0xC009D76C: value * (3 + 1) >> 7).
    static constexpr int slotFromCc(int value) { return (value * (kSlots - 1 + 1)) >> 7; }

    // The key-on start flags DM(0xC20BA) / DM(0xC20BB) (w2_env.h AdsrSettings::startFlag) an
    // oscillator rebuild writes (the commit, 0xC012250C..0xC0122598; ticket 67): 1 for type 0, the
    // inverse of the module's SKIP ATK field for type 49, 0 for the others. Type 0x2D takes a path
    // of its own (0xC0123780): 0 for variants 0 and 1 (run); variants 2..4 ASSUMED the same.
    static constexpr bool keyOnStartFlag(OscType t, bool skipField) {
        return t.type == 0 || (t.type == 49 && !skipField);
    }
    // The SKIP ATK field (SmpFastAtk 0xE8): message 5, sent by its edit and by a bank edit, carries
    // 1 when kOscBank is 4 and SKIP ATK is 1, else 0 (0xC00B8508).
    static constexpr bool skipField(int bank, int skipAtk) { return bank == 4 && skipAtk == 1; }

    // The filter type kFltEnable and kFltType give (0xC00B88BC: 0xC01D3418[type] if enabled, else 6).
    static constexpr int filterType(int enable, int type) { return enable == 1 ? kFltTypeTable[type] : 6; }

    // A control change: CC 9 moves the focus; a rebuilding parameter's CC stores its scaled value
    // in the focused slot and, when it changed, rebuilds the lane (the old word, the new).
    std::vector<Write> cc(int number, int value) {
        if (number == 9) {
            focus_ = slotFromCc(value);
            return {};
        }
        for (int p = 0; p < kParams; ++p) {
            if (kParam[p].cc != number) continue;
            const int v = (value * (kParam[p].max + 1)) >> 7;  // 0xC009D76C
            if (value_[focus_][p] == v) return {};
            value_[focus_][p] = v;
            const auto w = kParam[p].filter ? rebuildFilter(focus_, filterType(stored(kEnable), stored(kType)))
                                            : rebuildOsc(focus_, 2);
            return {w[0], w[1]};
        }
        return {};
    }

    // The boot's writes, in order.
    std::vector<Write> boot() {
        std::vector<Write> w;
        for (int s = 0; s < kSlots; ++s) {
            osc_[s] = {0, 0}, filter_[s] = 6;
            w.push_back({oscAddress(s), word(oscRoutine(osc_[s]), 0)});
            w.push_back({filterAddress(s), word(kFilterRoutine[filter_[s]], 0)});
        }
        for (int s = kSlots - 1; s >= 0; --s) w.push_back({oscAddress(s), word(oscRoutine(osc_[s]), oscCount_)});
        for (int s = kSlots - 1; s >= 0; --s) w.push_back(newFilter(s, 1));
        for (int s = kSlots - 1; s >= 0; --s) w.push_back(newOsc(s, {2, 0}));
        return w;
    }

    // A panel edit of the focused slot (raw value; kOscDualMode is CC 39's parameter): its writes.
    enum class Panel { Bank, Wave, DualMode };
    std::vector<Write> panel(Panel p, int value) {
        Slot& slot = slot_[focus_];
        int& held = p == Panel::Bank ? slot.bank : p == Panel::Wave ? slot.wave : value_[focus_][0];
        if ((p == Panel::Bank && value > 4) || held == value) return {};  // kOscBank holds 0..4
        const bool leaving4 = p == Panel::Bank && slot.bank == 4 && !slot.left4 && stored(kEnable) == 1;
        held = value;
        std::vector<Write> w;
        bool pending = false;
        const auto message = [&] {  // the setter 0xC01185FC
            if (!pending) w.push_back({oscAddress(focus_), word(oscRoutine(osc_[focus_]), oscCount_)});
            pending = true;
        };
        if (p != Panel::Wave) message(), message();  // messages 6, 7
        if (p != Panel::DualMode) {
            const int bank = slot.bank < 0 ? 0 : slot.bank, wave = slot.wave < 0 ? 2 : slot.wave;
            const OscType t = oscType(bank, wave, {slot.requested.type, slot.requested.variant});
            const int clamped = wave > kLastWave[bank] ? kLastWave[bank] : wave;
            if (clamped < kWaveLimit[bank]) {  // the records, message 0 first
                slot.requested = {t.type, t.variant};
                if (t.type == 49 && osc_[focus_].type == 49)
                    w.push_back(newOsc(focus_, slot.requested));
                else
                    message();
            }
        }
        if (p == Panel::Bank) message();  // message 5
        if (leaving4) {
            slot.left4 = true;
            w.push_back({filterAddress(focus_), word(kFilterRoutine[filter_[focus_]], filterCount_)});
        }
        if (pending) w.push_back(newOsc(focus_, slot.requested));
        if (leaving4) w.push_back(newFilter(focus_, filter_[focus_]));
        return w;
    }

    // A rebuild of a slot's oscillator (type, and variant for type 0x2D): the old word, the new.
    std::array<Write, 2> rebuildOsc(int slot, int type, int variant = 0) {
        const Write old{oscAddress(slot), word(oscRoutine(osc_[slot]), oscCount_)};
        return {old, newOsc(slot, {type, variant})};
    }

    // A rebuild of a slot's filter with a type: the old word, the new.
    std::array<Write, 2> rebuildFilter(int slot, int type) {
        const Write old{filterAddress(slot), word(kFilterRoutine[filter_[slot]], filterCount_)};
        return {old, newFilter(slot, type)};
    }

private:
    struct Osc {
        int type, variant;
    };
    // The rebuilding parameters: CC, maximum ([object + 8]), lane. kFltEnable and kFltType are 5, 7.
    struct Param {
        int cc, max;
        bool filter;
    };
    static constexpr int kParams = 8, kEnable = 5, kType = 7;
    static constexpr Param kParam[kParams] = {{39, 3, false}, {40, 1, false}, {44, 2, false}, {46, 1, false},
                                              {47, 1, false}, {58, 1, true},  {61, 3, true},  {65, 5, true}};
    int stored(int p) const { return value_[focus_][p] < 0 ? 1 : value_[focus_][p]; }

    static std::uint32_t oscRoutine(Osc o) {
        return o.type == kOscVariantType ? kOscVariantRoutine[o.variant] : kOscRoutine[o.type];
    }
    static std::uint32_t word(std::uint32_t routine, std::uint32_t count) {
        return ((count << 24) & 0x7F000000u) | (routine & 0x00FFFFFFu);
    }
    Write newOsc(int slot, Osc o) {
        osc_[slot] = o;
        return {oscAddress(slot), 0x80000000u | word(oscRoutine(o), ++oscCount_)};
    }
    Write newFilter(int slot, int type) {
        filter_[slot] = type;
        return {filterAddress(slot), 0x80000000u | word(kFilterRoutine[type], ++filterCount_)};
    }

    std::uint32_t oscCount_ = 0, filterCount_ = 0;  // 0xC0420B30, 0xC041FE38
    std::array<Osc, kSlots> osc_{};
    std::array<int, kSlots> filter_{};
    int focus_ = 0;
    // The panel state, per slot: kOscBank, kOscWave (unset, as the CC store's -1), the type the
    // slot's module holds ([module + 0xFC]), built or not, and whether leaving bank 4 has
    // rebuilt its filter.
    struct Slot {
        int bank = -1, wave = -1;
        Osc requested{2, 0};
        bool left4 = false;
    };
    std::array<Slot, kSlots> slot_{};
    std::array<std::array<int, kParams>, kSlots> value_ = [] {
        std::array<std::array<int, kParams>, kSlots> v{};
        for (auto& s : v) s.fill(-1);
        return v;
    }();
};

}  // namespace nordvst::synth::w2
