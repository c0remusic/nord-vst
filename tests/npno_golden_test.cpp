// Holds the C++ .npno reader to exactly what the Python one produces, then
// checks the two things the player does differently for it.
//
// tools/npno_decode.py is the specification. tools/make_golden_npno.py writes
// one row per stroke of the corpus; this re-decodes every stroke and compares
// root, kind, velocity bound (raw and in MIDI), channels, frame count, loop
// fields and a CRC-32 over the samples. The CRC is what catches a predictor or a page overlap that
// drifts only deep into a stroke.
//
// Player properties, on the first file that has key-off strokes:
//   - a note-off starts the key's release stroke once, a second note-off
//     neither cuts it nor starts another, and it plays to its own end;
//   - a held note on a seamless loop equals the decoded stroke, sample for
//     sample, through two loop lengths past the end of the stroke, times the
//     hold's F17 fall on a 6.x piano (npno/damper.hpp).
// And one known-bad input: a flipped payload bit must change the CRC.
//
// Usage:
//     npno_golden_test <piano-dir> <golden.tsv>

#include "../source/npno/npno.hpp"
#include "../source/nsmp/player.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::uint32_t crc32(const std::vector<std::vector<nordvst::nsmp::Sample>>& chans) {
    static std::uint32_t table[256];
    static bool built = false;
    if (!built) {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        built = true;
    }
    std::uint32_t c = 0xFFFFFFFFu;
    const std::size_t n = chans.empty() ? 0 : chans[0].size();
    for (std::size_t i = 0; i < n; ++i)
        for (const auto& ch : chans) {
            const auto v = std::uint32_t(std::uint64_t(ch[i]) & 0xFFFFFFFFull);
            for (int shift : {0, 8, 16, 24})
                c = table[(c ^ (v >> shift)) & 0xFFu] ^ (c >> 8);
        }
    return c ^ 0xFFFFFFFFu;
}

struct Row {
    std::string file;
    int stroke = 0, root = 0, kind = 0, vel = 0, channels = 0;
    long long frames = 0, loopStart = 0, loopLen = 0;
    std::string crc;
};

std::vector<Row> readGolden(const std::string& path) {
    std::vector<Row> rows;
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ss(line);
        std::string f;
        auto next = [&]() { std::getline(ss, f, '\t'); return f; };
        Row r;
        r.file = next();
        r.stroke = std::stoi(next());
        r.root = std::stoi(next());
        r.kind = std::stoi(next());
        r.vel = std::stoi(next());
        r.channels = std::stoi(next());
        r.frames = std::stoll(next());
        r.loopStart = std::stoll(next());
        r.loopLen = std::stoll(next());
        r.crc = next();
        rows.push_back(r);
    }
    return rows;
}

std::vector<std::uint8_t> readFile(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string hex32(std::uint32_t v) {
    char buf[9];
    std::snprintf(buf, sizeof buf, "%08x", unsigned(v));
    return buf;
}

// Every check here runs the player at 35 kHz output on a stroke's own root, so
// the increment is exactly 1 and Hermite interpolation lands on whole samples:
// the output is the decoded stroke times a constant gain, and anything else is
// a defect, not an interpolation artefact.
constexpr double kRate = nordvst::npno::kSampleRate;
constexpr std::size_t kBlock = 512;

int checkPlayer(const nordvst::nsmp::Instrument& inst, const std::string& name) {
    using namespace nordvst::nsmp;
    int fails = 0;
    auto fail = [&](const std::string& what) {
        std::cerr << "PLAYER  " << name << ": " << what << "\n";
        ++fails;
    };
    std::vector<float> l(kBlock), r(kBlock);
    auto block = [&](Player& p) {
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        p.render(l.data(), r.data(), kBlock);
    };

    // --- key-off strokes ---------------------------------------------------
    const Zone* rz = nullptr;
    for (const auto& z : inst.releaseZones)
        if (z.velocityHigh >= 100 && z.velocityLow <= 100
            && z.keyLow <= z.rootKey && z.rootKey <= z.keyHigh) { rz = &z; break; }
    if (!rz) { fail("no release zone at velocity 100"); return fails; }
    const int key = rz->rootKey;
    // A key-up is looked up from its held voice (npno/keyup.hpp),
    // here one still on its first page.
    const Zone* picked = nullptr;
    namespace npno = nordvst::npno;
    const int position = npno::velocityPosition(npno::Touch::medium, 100);
    if (const Zone* z = inst.zoneFor(key, position)) {
        const double gain =
            npno::noteQ23(z->level, position, inst.keySum[std::size_t(key)], 0, inst.harpsichord()) / 8388608.0;
        const auto* rec = inst.keyUpFor(
            key, npno::heldVoice(key, z->bound, position, 0),
            npno::heldA(npno::meterLevel(gain, inst.strokes[std::size_t(z->stroke)].attenuationAt(0.0)),
                        inst.harpsichord()));
        if (rec) picked = &inst.releaseZones[std::size_t(rec->zone)];
    }
    if (!picked) { fail("no key-up zone at velocity 100"); return fails; }
    const Stroke* off = inst.strokeFor(*picked);
    if (!off) { fail("release zone without a stroke"); return fails; }

    Player p;
    p.prepare(kRate, kBlock);
    p.setInstrument(&inst);
    p.setRelease(0.003f);  // the held voice must be gone well inside a few blocks
    p.noteOn(key, 100);
    block(p);
    if (p.activeVoices() != 1) fail("note-on did not start exactly one voice");
    p.noteOff(key);
    if (p.activeVoices() != 2) fail("note-off did not start the key-off stroke");
    p.noteOff(key);
    if (p.activeVoices() != 2) fail("a second note-off started another key-off stroke");
    for (int i = 0; i < 8; ++i) block(p);
    if (p.activeVoices() != 1)
        fail("after the held voice's release, " + std::to_string(p.activeVoices())
             + " voices instead of the key-off stroke alone");
    // It plays to its own end: length - 1 frames at increment 1, counted from
    // the note-off, to within one block.
    std::size_t played = 8 * kBlock;  // the 8 blocks rendered since the note-off
    while (p.activeVoices() > 0 && played < off->audio.channels[0].size() + 4 * kBlock) {
        block(p);
        played += kBlock;
    }
    const auto expect = off->audio.channels[0].size() - 1;
    if (played + kBlock < expect || played > expect + kBlock)
        fail("key-off stroke played " + std::to_string(played) + " frames, expected "
             + std::to_string(expect));

    // --- sustain pedal --------------------------------------------------------
    // A key that comes up with the pedal down keeps sounding and starts no
    // key-off stroke; lifting the pedal releases it and starts that stroke then.
    {
        Player q;
        q.prepare(kRate, kBlock);
        q.setInstrument(&inst);
        q.setRelease(0.003f);
        q.setSustain(true);
        q.noteOn(key, 100);
        block(q);
        q.noteOff(key);
        for (int i = 0; i < 8; ++i) block(q);
        if (q.activeVoices() != 1)
            fail("with the pedal down, a key-up left " + std::to_string(q.activeVoices())
                 + " voices instead of the held one");
        q.setSustain(false);
        if (q.activeVoices() != 2) fail("pedal up did not start the key-off stroke");
        for (int i = 0; i < 8; ++i) block(q);
        if (q.activeVoices() != 1) fail("pedal up did not release the held voice");
        // A key still down when the pedal comes up keeps sounding.
        q.reset();
        q.setSustain(true);
        q.noteOn(key, 100);
        q.setSustain(false);
        for (int i = 0; i < 8; ++i) block(q);
        if (q.activeVoices() != 1) fail("pedal up released a key that was still down");
        // A key released under the pedal and struck again: pedal up ends the
        // first voice and keeps the second, which is still held.
        q.reset();
        q.setSustain(true);
        q.noteOn(key, 100);
        q.noteOff(key);
        q.noteOn(key, 100);
        q.setSustain(false);
        for (int i = 0; i < 8; ++i) block(q);
        if (q.activeVoices() != 2)
            fail("pedal up after a re-struck key left " + std::to_string(q.activeVoices())
                 + " voices instead of the held one and its key-off stroke");
        q.noteOff(key);
        for (int i = 0; i < 8; ++i) block(q);
    }

    // --- seamless loop, sample for sample ----------------------------------
    // Its stroke and level are KB TOUCH's (npno/touch.hpp, MED by default).
    const Zone* sz = inst.zoneFor(key, position);
    const Stroke* s = sz ? inst.strokeFor(*sz) : nullptr;
    if (!s || s->loopStart < 0 || s->rootKey != key) {
        fail("no seamless sustain stroke on its own root at " + std::to_string(key));
        return fails;
    }
    Player q;
    q.prepare(kRate, kBlock);
    q.setInstrument(&inst);
    q.noteOn(key, 100);
    const auto& data = s->audio.channels;
    const auto n = data[0].size();
    const auto a = std::size_t(s->loopStart), len = std::size_t(s->loopEnd - s->loopStart);
    const double strike =
        double(float(npno::noteQ23(sz->level, position, inst.keySum[std::size_t(key)], 0, inst.harpsichord()))
               / 8388608.0f);
    const double gain = strike * q.gain() / kFullScale;
    const std::size_t attack = std::size_t(0.003 * kRate) + 2;
    // A held voice falls at its F17 from note-on, its loop's once on it (npno/damper.hpp): the
    // same damper, stepped as the player steps it, scales what it must equal. This holds where the
    // rate changes; the rates themselves are npno_damper's.
    auto hold = nordvst::npno::holdDamper(*sz, key);
    const double updates = nordvst::fx::sharc::kFirmwareRateHz / 2.0 / kRate;
    double worst = 0.0;
    std::size_t at = 0;
    // Through the whole stroke and two loop lengths past its end.
    while (at < n + 2 * len) {
        block(q);
        for (std::size_t i = 0; i < kBlock; ++i, ++at) {
            const std::size_t src = at < a + len ? at : a + (at - a) % len;
            hold.advance(updates, src > a);
            if (at < attack) continue;
            for (std::size_t c = 0; c < 2; ++c) {
                const auto& ch = data[std::min(c, data.size() - 1)];
                const double want = double(ch[src]) * gain * hold.fallen;
                const double got = c ? r[i] : l[i];
                worst = std::max(worst, std::abs(got - want));
            }
        }
    }
    if (q.activeVoices() != 1) fail("held note stopped");
    // float output of a 14-bit sample at a quarter gain: 1e-6 is far below one
    // step (about 2e-5 here) and far above float rounding.
    if (worst > 1e-6) fail("looped output departs from the decoded stroke by "
                           + std::to_string(worst));
    std::cout << "player  " << name << ": key " << key << ", key-off " << played
              << " frames, loop worst error " << worst << ", "
              << (fails ? "FAIL" : "ok") << "\n";
    return fails;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: npno_golden_test <piano-dir> <golden.tsv>\n";
        return 2;
    }
    const std::filesystem::path dir = argv[1];
    const auto golden = readGolden(argv[2]);
    if (golden.empty()) {
        std::cerr << "golden file is empty: " << argv[2] << "\n";
        return 2;
    }
    std::map<std::string, std::vector<const Row*>> byFile;
    for (const auto& r : golden) byFile[r.file].push_back(&r);

    std::size_t checked = 0, failures = 0, missing = 0;
    bool playerDone = false;
    for (const auto& [name, rows] : byFile) {
        const auto bytes = readFile(dir / name);
        if (bytes.empty()) {
            std::cerr << "MISSING  " << name << "\n";
            ++missing;
            continue;
        }
        nordvst::npno::Bytes data(bytes);
        const auto h = nordvst::npno::parseHeader(data);
        if (!h.ok || h.records.size() != rows.size()) {
            std::cerr << "HEADER   " << name << "\n";
            ++failures;
            continue;
        }
        for (const Row* row : rows) {
            const auto& rec = h.records[std::size_t(row->stroke)];
            const auto x = nordvst::npno::decodeRecord(data, h.channels, rec);
            const long long frames = x.empty() ? -1 : (long long)x[0].size();
            const auto crc = x.empty() ? std::string("-") : hex32(crc32(x));
            const bool ok = rec.root == row->root && rec.kind == row->kind
                         && rec.velocityLow == row->vel && h.channels == row->channels
                         && frames == row->frames && rec.loopStart == row->loopStart
                         && rec.loopLength == row->loopLen && crc == row->crc;
            ++checked;
            if (!ok) {
                ++failures;
                if (failures <= 10)
                    std::cerr << "DIFF     " << name << " #" << row->stroke << ": frames "
                              << frames << " vs " << row->frames << ", crc " << crc
                              << " vs " << row->crc << "\n";
            }
        }
        if (!playerDone) {
            auto inst = nordvst::npno::loadInstrument(data);
            // These checks end the held voice on the player's release envelope;
            // the firmware damper's own fall is npno_damper's.
            inst.damperFamily = -1;
            if (!inst.releaseZones.empty()) {
                failures += std::size_t(checkPlayer(inst, name));
                playerDone = true;
            }
        }
    }
    // Known-bad input: one flipped payload bit must move the CRC, or the
    // comparison above was not looking at the audio.
    if (!golden.empty()) {
        const Row& row = golden.front();
        auto bytes = readFile(dir / row.file);
        nordvst::npno::Bytes view(bytes);
        const auto h = nordvst::npno::parseHeader(view);
        if (h.ok) {
            const auto& rec = h.records[std::size_t(row.stroke)];
            bytes[rec.offset + 2 + 100] ^= 0x01;
            const auto x = nordvst::npno::decodeRecord(nordvst::npno::Bytes(bytes),
                                                       h.channels, rec);
            if (!x.empty() && hex32(crc32(x)) == row.crc) {
                std::cerr << "BLIND    a flipped bit left the CRC unchanged\n";
                ++failures;
            } else {
                std::cout << "mutation " << row.file << " #" << row.stroke << ": detected\n";
            }
        }
    }
    std::cout << checked << " strokes checked, " << failures << " failures, "
              << missing << " files missing\n";
    if (!playerDone) {
        std::cerr << "no file with key-off strokes: player not checked\n";
        return 1;
    }
    return (failures || missing) ? 1 : 0;
}