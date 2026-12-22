// A sample player for decoded Nord content.
//
// The Sample section owns its playback rather than driving a hosted sampler
// (map ticket 09), so this is the engine that decision commits to: voice
// allocation, pitch, interpolation, a loop and an amplitude envelope. Nothing here is Nord-specific DSP — it is the standard machinery a
// sample player needs, kept deliberately plain.
//
// Real-time discipline: `render` allocates nothing, locks nothing and takes no
// branch that depends on the host. Everything that can allocate happens in
// `setInstrument`.

#ifndef NORDVST_NSMP_PLAYER_HPP
#define NORDVST_NSMP_PLAYER_HPP

#include "map.hpp"
#include "../npno/damper.hpp"
#include "../npno/keyup.hpp"
#include "../npno/timbre.hpp"
#include "../npno/touch.hpp"
#include "../npno/unison.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

namespace nordvst::nsmp {

// Measured, not assumed: the largest absolute sample over all 4137 strokes of
// the factory bank is exactly 8192, and the 95th, 99th and 100th percentiles
// are all 8192. The codec's samples are 14-bit signed, so this is full scale.
//
// It matters that this is a *constant* rather than each stroke's own peak.
// Normalising per stroke — which the WAV export does, and which is right for
// inspecting one sample — would flatten the level differences between zones
// that the instrument depends on.
inline constexpr float kFullScale = 8192.0f;

inline constexpr std::size_t kMaxVoices = 64;

// A released `.npno` voice ends 100 dB below its note-on level: the SMP's own fall never reaches 0.
// ASSUMED, the plugin's own: no level is seen to free a looped voice in the SMP or the ARM.
inline constexpr float kSilentGain = 1e-5f;

// One stroke played at a pitch: its position, its loop, read by four-point
// Hermite. The Player's voices play through it, and so do the SYNTH section's SAMPLES voices (synth/analog_voice.h),
// which put their own envelope and gain after it.
struct Playback {
    const Stroke* stroke = nullptr;
    double position = 0.0;    // fractional sample index
    double increment = 1.0;   // advance per output frame
    double loopStart = 0.0;
    double loopEnd = 0.0;
    double end = 0.0;         // the stroke's length in frames

    // `stroke` from its start, `increment` stroke frames per output frame.
    static Playback of(const Stroke& stroke, double increment) {
        Playback p;
        p.stroke = &stroke;
        p.increment = increment;
        p.end = double(stroke.audio.channels[0].size());
        if (!stroke.oneShot && stroke.loopStart >= 0 && stroke.loopEnd > stroke.loopStart) {
            p.loopStart = double(stroke.loopStart);
            p.loopEnd = double(stroke.loopEnd);
        }
        return p;
    }

    // The advance per output frame of `note` played from `zone`'s `stroke` at
    // `outputRate`: equal temperament from the zone's root, as the firmware's pitch
    // block words it (root and sample rate, 0xC01E14B8; tests/sample_unison_test.cpp).
    // In a zone that does not track the key the block words the key itself for the root.
    static double incrementFor(int note, const Zone& zone, const Stroke& stroke, double outputRate) {
        const double ratio = zone.tracksKey ? std::pow(2.0, double(note - zone.rootKey) / 12.0) : 1.0;
        // The stroke carries its own recorded rate, which varies per stroke and
        // is not the file's or the host's.
        return ratio * (double(stroke.sampleRate) / outputRate);
    }

    // Four-point Hermite. Linear interpolation is audibly gritty on samples
    // pitched more than a few semitones off their root, which is the normal
    // case here — zones sit six semitones apart in most factory files.
    float sampleAt(const std::vector<Sample>& data, double position) const {
        const auto n = std::ptrdiff_t(data.size());
        const auto loop = std::ptrdiff_t(loopEnd - loopStart);
        return hermite([&](std::ptrdiff_t k) -> double {
            k = frameAt(k, n, loop);
            return double(data[std::size_t(k)]);
        }, position);
    }

    // Frame `k` of a stroke of `n` frames whose loop is `loop` long (0, none): past the last
    // frame, the one a loop earlier, or the last held.
    static std::ptrdiff_t frameAt(std::ptrdiff_t k, std::ptrdiff_t n, std::ptrdiff_t loop) {
        if (loop > 0)
            while (k >= n) k -= loop;
        return std::clamp<std::ptrdiff_t>(k, 0, n - 1);
    }

    // The interpolation itself, over frames `at(k)` gives: one arithmetic for
    // a stroke held whole and for one streamed (StrokeStream), so the two
    // agree to the bit.
    template <class At>
    static float hermite(At&& at, double position) {
        const auto i = std::ptrdiff_t(position);
        const double t = position - double(i);
        const double y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
        const double c0 = y1;
        const double c1 = 0.5 * (y2 - y0);
        const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
        const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return float(((c3 * t + c2) * t + c1) * t + c0);
    }

    // Both channels at the position, in the stroke's units (kFullScale is full
    // scale); a mono stroke's one channel is read once and given to both.
    void read(float& l, float& r) const { readAt(position, l, r); }

    // read() at `at` instead of the position.
    void readAt(double at, float& l, float& r) const {
        const auto& channels = stroke->audio.channels;
        const bool stereo = channels.size() > 1;
        l = sampleAt(channels[0], at);
        r = stereo ? sampleAt(channels[1], at) : l;
    }

    // Past the start of the loop, on the first pass or a later one: strictly, as the SMP compares (0x1C0A9C).
    [[nodiscard]] bool looping() const { return loopEnd > loopStart && position > loopStart; }

    // One output frame on, at `ratio` times the stroke's pitch (1 is the increment exactly);
    // false once a stroke without a loop has ended.
    bool advance(double ratio = 1.0) {
        position += increment * ratio;
        if (loopEnd > loopStart) {
            while (position >= loopEnd) position -= (loopEnd - loopStart);
        } else if (position >= end - 1.0) {
            return false;
        }
        return true;
    }
};

// Where a Player's voices read their frames when its instrument holds only the
// start of each stroke (npno::StreamedPiano). The audio thread makes every
// call, so none of them may wait or allocate.
class StrokeStream {
public:
    virtual ~StrokeStream() = default;
    // Whether `stroke` may be played now: until it is, the Player touches
    // neither it nor the instrument's stroke, and a note on it is silent.
    virtual bool ready(int stroke) = 0;
    // The whole stroke's length; the instrument's vectors hold only its start.
    [[nodiscard]] virtual std::size_t frames(int stroke) const = 0;
    // Voice `voice` (0 .. kMaxVoices - 1) plays `stroke` from its first frame.
    virtual void start(std::size_t voice, int stroke) = 0;
    // Both channels at `position` of the voice's stroke, as Playback::read
    // gives them; false when a frame is not ready, and the voice ends.
    virtual bool read(std::size_t voice, double position, float& l, float& r) = 0;
};

// What a key-off stroke needs of its note-on; velocity -1 when no voice held the key.
struct KeyOn {
    int velocity = -1;
    float fade = 1.0f;       // the KB ZONE crossfade gain
    npno::HeldVoice held{};  // `.npno`
};

// A voice's place in a PIANO UNISON pair (npno/unison.hpp): its detune and its
// bus gains; none of either without UNISON.
struct Spread {
    double cents = 0.0;
    float left = 1.0f;
    float right = 1.0f;
};

struct VoiceState {
    Playback play;
    KeyOn on;                 // of the note-on, for its key-off stroke
    float left = 1.0f;        // the bus gains: a UNISON pair's pan, 1 elsewhere
    float right = 1.0f;
    float gain = 1.0f;
    float fall = 1.0f;        // the gain's factor per sample: a `.npno` key-up voice's decay
    const Zone* zone = nullptr;  // the zone it was started from
    std::optional<npno::Damper> damper;  // a `.npno` held voice's fall, F17 from note-on, damped from key-up
    float envelope = 0.0f;
    int note = -1;
    unsigned age = 0;
    bool active = false;
    bool releasing = false;
    bool attacking = true;
    bool sustained = false;   // key up while the pedal is down: released at pedal up
};

class Player {
public:
    void prepare(double outputSampleRate, std::size_t /*maxBlockSize*/) {
        outputRate_ = outputSampleRate > 0 ? outputSampleRate : 48000.0;
        updateRates();
        reset();
    }

    // The release time; the attack and the held decay are fixed. Since
    // analog-port ticket 11 the player plays PIANO only: SYNTH's SAMPLES
    // envelope is the section's (synth/analog_section.h).
    void setRelease(float seconds) { release_ = std::max(0.003f, seconds); updateRates(); }

    // With a `stream`, the voices read their frames through it rather than
    // from `instrument`'s strokes.
    void setInstrument(const Instrument* instrument, StrokeStream* stream = nullptr) {
        instrument_ = instrument;
        stream_ = stream;
        reset();
    }

    // Polyphonic headroom. A single note at full velocity reaches full scale,
    // so any chord clips without it: seven voices measured 1.55 before this
    // existed. A quarter keeps a seven-note chord under unity with room to
    // spare, and the value is exposed because the right amount is a mix
    // decision the panel will own, not a property of the decode.
    // **A target, not a value.** Writing a gain straight in scales a whole
    // block by the new number, so the sample either side of a block boundary
    // jumps by whatever the signal happened to be — one click per automation
    // step, and a layer's LEVEL is a control someone sweeps. `render`
    // walks from where the gain is to where it was asked to be, over the
    // block, so the step per sample is a five-hundredth of the move rather
    // than all of it at once.
    void setGain(float gain) { gainTarget_ = gain; }
    [[nodiscard]] float gain() const { return gainTarget_; }

    /** Where the ramp has actually reached. `gain()` is where it is going. */
    [[nodiscard]] float gainNow() const { return gain_; }

    void reset() {
        for (auto& v : voices_) v = VoiceState{};
        counter_ = 0;
        // No ramp out of silence: a reset is not a move, and starting one
        // would fade the first block of every note after a transport stop.
        gain_ = gainTarget_;
        gainStep_ = 0.0f;
    }

    static float juceClamp(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

    // PIANO KB TOUCH; only a `.npno` instrument answers to it.
    void setTouch(npno::Touch touch) { touch_ = touch; }
    // PIANO DYN COMP, 0 OFF .. 3 (npno/touch.hpp), likewise.
    void setDynComp(int setting) { dynComp_ = setting; }
    // PIANO TIMBRE as the firmware's edit value (npno/timbre.hpp), likewise.
    // A new note takes it; a sounding one keeps the gain it started with.
    void setTimbre(int edit) { timbre_ = edit; }
    // PIANO UNISON, 0 OFF .. 3 (npno/unison.hpp), likewise.
    void setUnison(int setting) { unison_ = setting; }
    // PIANO SOFT RELEASE (npno/damper.hpp), likewise; a key coming up takes it.
    void setSoftRelease(bool on) { softRelease_ = on; }

    // `gain` scales the note: KB ZONE's crossfade (plugin/ZoneTable.h), 1 elsewhere.
    void noteOn(int note, int velocity, float gain = 1.0f) {
        if (!instrument_ || !instrument_->ok) return;
        const bool modern = instrument_->touchPositions;
        if (modern && (note < 0 || note > 127)) return;
        const int axis = modern ? npno::velocityPosition(touch_, velocity) : velocity;
        const Zone* zone = instrument_->zoneFor(note, axis);
        if (!zone) return;
        const KeyOn on{velocity, gain, npno::heldVoice(zone->rootKey, zone->bound, axis, dynComp())};
        const double cents = npno::unisonCents(unison_, note);
        start(*zone, note, on, note, gain * level(*zone, note, note, velocity, axis),
              unison_ ? Spread{cents, npno::kUnisonNear, npno::kUnisonFar} : Spread{});
        if (unison_ == 0) return;
        if (const auto second = npno::unisonVoice(*instrument_, *zone, axis); second.zone)
            start(*second.zone, note, on, note, gain * level(*second.zone, note, second.levelKey, velocity, axis),
                  {-cents, npno::kUnisonFar, npno::kUnisonNear});
    }

    // A key coming up releases its voices and, where the instrument has them,
    // plays the key-off stroke for that key at the note-on's velocity. With the
    // sustain pedal down the voices are only marked, and the release, key-off
    // stroke included, waits for the pedal to come up.
    void noteOff(int note) {
        if (sustain_) {
            for (auto& v : voices_)
                if (v.active && v.note == note && !v.releasing) v.sustained = true;
            return;
        }
        KeyUp up;
        for (auto& v : voices_)
            if (v.active && v.note == note && !v.releasing) {
                take(up, v);
                release(v);
            }
        keyOff(note, up);
    }

    /** The sustain pedal, CC 64. Lifting it releases every key that came up
        while it was down, as if each key came up at that moment. */
    void setSustain(bool down) {
        if (down == sustain_) return;
        sustain_ = down;
        if (down) return;
        // Only the voices whose key came up: a key struck again and still
        // down keeps sounding.
        std::array<KeyUp, 128> up{};
        for (auto& v : voices_)
            if (v.active && v.sustained && !v.releasing) {
                if (v.note >= 0 && v.note < 128) take(up[std::size_t(v.note)], v);
                release(v);
                v.sustained = false;
            }
        for (int note = 0; note < 128; ++note) keyOff(note, up[std::size_t(note)]);
    }

    /** The pitch stick, in semitones: every sounding voice and the ones to come, from the next frame. */
    void setBend(double semitones) { bend_ = semitones == 0.0 ? 1.0 : std::exp2(semitones / 12.0); }

    void allNotesOff() {
        for (auto& v : voices_)
            if (v.active) {
                v.releasing = true;
                v.damper.reset();  // the release envelope, not the damper's slow fall
            }
    }

    // Adds into the buffers rather than overwriting, so a caller can mix
    // several players into one bus.
    void render(float* left, float* right, std::size_t frames) {
        // The ramp is a straight line in `i`, computed once and read by every
        // voice, so all of them scale by the same number at the same sample.
        // A per-voice ramp would drift them apart and the sum would not be the
        // chord's own shape any more.
        gainStep_ = frames > 0 ? (gainTarget_ - gain_) / float(frames)
                               : 0.0f;
        for (auto& v : voices_) {
            if (!v.active) continue;
            renderVoice(v, left, right, frames);
        }
        gain_ = gainTarget_;
    }

    [[nodiscard]] std::size_t activeVoices() const {
        std::size_t n = 0;
        for (const auto& v : voices_) n += v.active ? 1u : 0u;
        return n;
    }

private:
    // The voice a key coming up takes its key-off stroke from: its note-on and,
    // on a `.npno`, its `a`, how far it has fallen (npno/keyup.hpp).
    struct KeyUp {
        KeyOn on;
        int a = 1000;  // above any voice's, as the firmware starts
    };

    // Of the voices a key-up releases, a `.npno` takes the least fallen
    // (0xC003A95C), the first of equals; the others take the last.
    void take(KeyUp& up, const VoiceState& v) const {
        int a = 0;
        if (instrument_->touchPositions) {
            a = npno::heldA(npno::meterLevel(v.gain / v.on.fade, v.play.stroke->attenuationAt(v.play.position)),
                            instrument_->harpsichord());
            if (a >= up.a) return;
        }
        up = {v.on, a};
    }

    // The key-off stroke for `note`, where the instrument has one: the
    // firmware's pick, level and decay (npno/keyup.hpp). A `.nsmp` has none.
    void keyOff(int note, const KeyUp& up) {
        if (up.on.velocity < 0 || !instrument_ || !instrument_->ok || !instrument_->touchPositions) return;
        const auto* rec = instrument_->keyUpFor(note, up.on.held, up.a);
        if (!rec) return;
        start(instrument_->releaseZones[std::size_t(rec->zone)], note, up.on, -1,
              up.on.fade * float(instrument_->keyUpLevel(note, up.on.held, up.a, *rec, soft())) / 8388608.0f, {},
              npno::keyUpFall(rec->rate, outputRate_));
    }

    // A held voice's key coming up: on a `.npno` the firmware's damper
    // (npno/damper.hpp) takes it from here: the key-up writes c, k, u into the
    // hold's running damper, as the ARM does; elsewhere the release envelope.
    void release(VoiceState& v) {
        v.releasing = true;
        if (!instrument_ || !v.zone) return;
        const auto up = npno::keyUpDamper(*instrument_, *v.zone, v.note, soft());
        if (!up || !v.damper) {
            v.damper = up;
            return;
        }
        v.damper->c = up->c;
        v.damper->k = up->k;
        v.damper->u = up->u;
    }

    // DYN COMP where the sound answers to it: a 5.x one and a harpsichord stay at OFF (npno/touch.hpp).
    int dynComp() const { return instrument_->five || instrument_->harpsichord() ? 0 : dynComp_; }

    // SOFT RELEASE where the sound answers to it.
    bool soft() const { return softRelease_ && instrument_ && instrument_->softRelease; }

    // Velocity to gain, squared: a linear map makes soft playing louder than
    // it sounds on the instrument. Not the firmware's: what the `.nsmp`
    // strokes play at.
    static float velocityGain(int velocity) {
        const float norm = float(velocity) / 127.0f;
        return norm * norm;
    }

    // A note-on voice's gain from `zone`: on a `.npno` the firmware's level
    // at KB TOUCH position `position`, with `levelKey`'s key sum and the played
    // `note`'s TIMBRE gain; velocity squared elsewhere.
    float level(const Zone& zone, int note, int levelKey, int velocity, int position) const {
        if (!instrument_->touchPositions) return velocityGain(velocity);
        return float(npno::noteQ23(zone.level, position, instrument_->keySum[std::size_t(levelKey)], dynComp(),
                                   instrument_->harpsichord()))
               / 8388608.0f
               * npno::timbreGain(npno::timbreMode(instrument_->soundClass, timbre_), note, velocity);
    }

    // `owner` is the key whose note-off releases the voice. A key-off stroke
    // has none: it plays to its end, and a later note-off must not cut it.
    // `fall` is the gain's factor per sample, 1 but on a `.npno` key-up voice.
    void start(const Zone& zone, int note, KeyOn on, int owner, float gain, Spread spread = {},
               float fall = 1.0f) {
        if (stream_ && !stream_->ready(zone.stroke)) return;
        const Stroke* stroke = instrument_->strokeFor(zone);
        if (!stroke) return;

        VoiceState& v = allocate();
        v = VoiceState{};
        v.note = owner;
        v.on = on;
        v.fall = fall;
        v.zone = &zone;
        v.active = true;
        v.age = ++counter_;
        v.gain = gain;
        v.left = spread.left;
        v.right = spread.right;

        v.attacking = true;
        // A `.npno` note-on voice falls at its F17 while held (npno/damper.hpp).
        if (owner >= 0 && instrument_->touchPositions) v.damper = npno::holdDamper(zone, note);
        v.play = Playback::of(*stroke, Playback::incrementFor(note, zone, *stroke, outputRate_)
                                           * std::exp2(spread.cents / 1200.0));
        if (stream_) {
            stream_->start(std::size_t(&v - voices_.data()), stroke->index);
            v.play.end = double(stream_->frames(stroke->index));
        }
    }

    VoiceState& allocate() {
        for (auto& v : voices_)
            if (!v.active) return v;
        // Steal the oldest. Releasing voices first: they are already fading.
        VoiceState* best = &voices_[0];
        for (auto& v : voices_) {
            const bool better = (v.releasing && !best->releasing)
                             || (v.releasing == best->releasing && v.age < best->age);
            if (better) best = &v;
        }
        return *best;
    }

    void renderVoice(VoiceState& v, float* left, float* right, std::size_t frames) {
        for (std::size_t i = 0; i < frames; ++i) {
            if (v.damper) v.gain *= v.damper->advance(updatesPerSample_, v.play.looping());
            if (v.releasing) {
                if (!v.damper) v.envelope -= releaseRate_ * v.envelope + 1e-5f;
            } else if (v.attacking) {
                v.envelope += attackRate_;
                if (v.envelope >= 1.0f) {
                    v.envelope = 1.0f;
                    v.attacking = false;
                }
            } else if (decayRate_ > 0.0f) {
                // Exponential fall to nothing, which is what a decay sounds
                // like — a linear ramp reads as a fade. The floor is the same
                // one the release uses, so a note left to decay ends rather
                // than thinning for ever.
                v.envelope -= decayRate_ * v.envelope + 1e-5f;
                if (v.envelope < 0.0f) v.envelope = 0.0f;
            }
            // Not only on release: a decay that reaches zero has ended the
            // note too, and a voice left active at silence holds an allocation
            // for nothing.
            //
            // **Released wins over attacking**, and leaving that out was a
            // regression: a note-off arriving before the attack finished
            // leaves `attacking` set for ever — the release branch runs
            // instead of the attack one, so nothing ever clears it — and the
            // voice hung at silence. `!attacking` alone guards the first
            // sample of a normal note, where the envelope is legitimately zero
            // on its way up; it must not guard a note that is already going.
            if ((v.envelope <= 0.0f && (v.releasing || !v.attacking)) || (v.releasing && v.damper && v.damper->fallen < kSilentGain)) {
                v.active = false;
                v.envelope = 0.0f;
                return;
            }

            float l, r;
            if (!stream_) {
                v.play.read(l, r);
            } else if (!stream_->read(std::size_t(&v - voices_.data()), v.play.position, l, r)) {
                v.active = false;  // late: the stream has counted it
                return;
            }

            const float amp = v.envelope * v.gain
                              * (gain_ + gainStep_ * float(i)) / kFullScale;
            left[i] += l * amp * v.left;
            right[i] += r * amp * v.right;
            v.gain *= v.fall;

            if (!v.play.advance(bend_)) {
                v.active = false;
                return;
            }
        }
    }

    void updateRates() {
        attackRate_ = float(1.0 / (double(attack_) * outputRate_));
        // A one-pole coefficient rather than a per-sample step, so each fall is
        // exponential and its time is the same whatever the sample rate.
        // A decay of zero is `Inf` — the coefficient goes to zero and the held
        // note stops falling at all.
        decayRate_ = decay_ <= 0.0f ? 0.0f
            : float(1.0 - std::exp(-1.0 / (double(decay_) * outputRate_)));
        releaseRate_ =
            float(1.0 - std::exp(-1.0 / (double(release_) * outputRate_)));
        updatesPerSample_ = fx::sharc::kFirmwareRateHz / 2.0 / outputRate_;
    }

    const Instrument* instrument_ = nullptr;
    StrokeStream* stream_ = nullptr;
    std::array<VoiceState, kMaxVoices> voices_{};
    float gain_ = 0.25f;         // where the ramp has reached
    float gainTarget_ = 0.25f;   // where it is going
    float gainStep_ = 0.0f;        // per sample, for the block being rendered
    double outputRate_ = 48000.0;
    float attack_ = 0.003f;
    float decay_ = 0.0f;        // zero is `Inf`: a held note does not fall, but at F17 on a `.npno`
    float release_ = 0.300f;
    bool sustain_ = false;
    double bend_ = 1.0;   // setBend, as a ratio
    npno::Touch touch_ = npno::Touch::medium;
    int dynComp_ = 0;
    int timbre_ = 0;
    int unison_ = 0;
    bool softRelease_ = false;
    double updatesPerSample_ = 0.0;  // SMP updates per output sample (npno/damper.hpp)
    float attackRate_ = 1.0f;
    float decayRate_ = 0.0f;
    float releaseRate_ = 0.001f;
    unsigned counter_ = 0;
};

}  // namespace nordvst::nsmp

#endif  // NORDVST_NSMP_PLAYER_HPP
