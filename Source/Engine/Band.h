// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#pragma once
#include <JuceHeader.h>
#include <random>
#include "Engine/Sampler.h"
#include "Engine/PolySynth.h"
#include "Engine/Grooves.h"
#include "Engine/GrooveLibrary.h"
#include "Engine/MidiArrangement.h"
#include "Music/Theory.h"

namespace sj {

/** What the band knows about the player this block (from ChordTracker, possibly via atomics). */
struct FollowerState {
    ChordLabel chord;
    int keyTonic = -1; bool keyMinor = false;
    float intensity = 0;
    bool silent = true;
    bool countIn = false;                 // tracker is inside a count-in: stay out
    int64_t lastOnsetSample = -1000000;   // in the band's sample clock
    int64_t lastActiveSample = -1000000;  // last time the player was audibly sounding (hysteretic presence gate), same clock
};

/** MIDI AUTHORITY (Shaun's rule): an imported MIDI arrangement is the authority for tempo, bars
    and chords. Generative/hybrid chairs are subordinate and must not argue with the file or follow
    the guitar away from it. This forces the follower state generative chairs see to the file's
    chord/key, fixed intensity, not silent, not count-in. Exact mode does not use the follower. */
inline void applyMidiAuthority (FollowerState& f, int chordRoot, int chordType, int64_t songClock)
{
    if (chordRoot >= 0) { f.chord = { chordRoot, chordType, chordRoot, 1.0f }; f.keyTonic = chordRoot; f.keyMinor = false; }
    f.intensity = 0.65f; f.silent = false; f.countIn = false;
    f.lastOnsetSample = songClock; f.lastActiveSample = songClock;
}
enum class ChairType { Drums, Bass, Keys, Percussion, Num };
inline juce::StringArray chairTypeNames() { return { "Drums", "Bass", "Keys/EP", "Percussion" }; }
inline juce::StringArray chairRoleNames() { return { "Style", "Sparse", "Busy", "High" }; }
/** Role = texture for the two percussion-family chairs (same 0..3 slot, names say what you hear). */
inline juce::StringArray chairRoleNamesFor (ChairType t) {
    if (t == ChairType::Percussion) return { "Style texture", "Sparse shaker", "Busy conga", "High claves" };
    return chairRoleNames();
}
inline bool isPercussive (ChairType t) { return t == ChairType::Drums || t == ChairType::Percussion; }

/** One band member: type, role, mixer state (atomics: UI edits never need a config swap) and its own voice engine. */
struct Chair {
    ChairType type = ChairType::Drums; int role = 0; juce::String name;
    std::atomic<float> gain { 0.8f }; std::atomic<bool> mute { false }, solo { false };
    std::unique_ptr<Instrument> inst;
    // generator state (audio thread only)
    int held[8] {}; int nHeld = 0; int voicing[8] {}; int nVoices = 0; int prev[8] { 55,60,64,67 }; int nPrev = 4;
};
/** Immutable chair list built + prepared on the message thread, then swapped into the audio thread. */
struct BandConfig { std::vector<std::unique_ptr<Chair>> chairs; };
static constexpr int MaxChairs = 4;

/** A named drummer: kit + groove family (style) + personality. Selecting one in the UI applies its
    style/humanize/swing/layback defaults (sliders stay editable after); ghostDensity 0..1.5 scales/adds
    ghost snares, fillFrequency 0..1 sets fill gap + phrase-end fills, velocityCurve >1 hits harder,
    rideAmount 0..1 moves closed-hat hits onto the ride (51), tom notes pick the kit's own toms. */
struct DrummerPreset {
    const char* id; const char* name; const char* kit; int style;
    float humanize, swing, laybackMs, ghostDensity, fillFrequency, velocityCurve, rideAmount;
    int tomHigh, tomMid, tomLow; const char* blurb;
};
inline const std::vector<DrummerPreset>& drummerPresets() {
    static const std::vector<DrummerPreset> p {
        { "vintage", "Vintage (Gogodze)", "vintage", 0, 1.10f, 1.0f,  2.0f, 0.50f, 0.50f, 1.00f, 0.35f, 48, 45, 41, "Bundled Gogodze kit, rock groove, ride borrowed from Big Rusty" },
        { "rusty",   "Rusty Rock (Big Rusty)", "rusty", 0, 0.90f, 0.9f, 0.0f, 0.35f, 0.60f, 1.15f, 0.25f, 47, 43, 41, "Big Rusty kit + its own toms/ride, harder hits" },
        { "funk",    "Funk Pocket", "rusty", 1, 1.15f, 1.1f,  4.0f, 1.30f, 0.70f, 0.95f, 0.15f, 47, 43, 41, "Ghost-heavy funk on the Rusty kit, laid back" },
        { "blues",   "Blues Shuffle", "vintage", 2, 1.20f, 1.0f, 6.0f, 0.60f, 0.40f, 0.90f, 0.80f, 48, 45, 41, "Shuffle, ride-led, behind the beat" },
        { "ballad",  "Soft Ballad", "vintage", 3, 1.10f, 1.0f, 5.0f, 0.25f, 0.25f, 0.75f, 0.65f, 48, 45, 41, "Sparse and soft, ride wash, rare fills" },
        { "metal",   "Metal Double-Kick", "rusty", 4, 0.35f, 0.0f, -2.0f, 0.10f, 0.80f, 1.25f, 0.10f, 47, 43, 41, "Tight, hard, double-kick follows your picking" },
        { "ride",    "Ride-Led (Blues/Jazz feel)", "rusty", 2, 1.15f, 1.3f, 3.0f, 0.90f, 0.55f, 0.85f, 1.00f, 47, 43, 41, "Ride cymbal carries the groove, ghosted snare" },
        { "brushes", "Brushes (Swirly)", "swirly", 3, 1.20f, 1.1f, 7.0f, 0.70f, 0.30f, 0.70f, 0.85f, 48, 45, 41, "Brushed kit, soft and behind the beat, ride-led" },
        { "jazz",    "Jazz Ride (Virtuosity)", "jazz", 2, 1.15f, 1.4f, 4.0f, 0.80f, 0.45f, 0.80f, 1.00f, 48, 45, 41, "Contemporary jazz kit, swing, ride carries it" },
    };
    return p;
}
inline const DrummerPreset& drummerById (const juce::String& id) {
    for (auto& p : drummerPresets()) if (id == p.id) return p;
    return drummerPresets().front();
}
inline juce::StringArray drummerNames() { juce::StringArray n; for (auto& p : drummerPresets()) n.add (p.name); return n; }

inline std::unique_ptr<Instrument> makeInstrument (ChairType t, SampleLibrary* lib,
                                                   const juce::String& drumKit = "vintage") {
    auto sampler = [] (const ZoneSet& z, float rel) { auto s = std::make_unique<Sampler> (&z); s->releaseSeconds = rel; return s; };
    const bool have = lib != nullptr && lib->loaded > 0;
    switch (t) {
        case ChairType::Drums: case ChairType::Percussion:
            if (have) { const ZoneSet* kit = t == ChairType::Drums ? lib->drumKitFor (drumKit) : lib->percussionZones();
                if (kit != nullptr && ! kit->zones.empty()) { auto s = sampler (*kit, 0.08f); s->gainTrim = 1.25f;   // drum zones are the quietest samples in the set
                    s->chokeGroup = [] (int n) { return (n == 42 || n == 44 || n == 46) ? 1 : 0; }; return s; } }
            return std::make_unique<PolySynth> (PolySynth::Pluck);
        case ChairType::Bass:  if (have) return sampler (lib->bass, 0.05f); return std::make_unique<PolySynth> (PolySynth::Pluck);
        case ChairType::Keys:  if (have) return sampler (lib->keys, 0.25f); return std::make_unique<PolySynth> (PolySynth::Organ);
        default: return nullptr;
    }
}

/** The adaptive backing band. Sample-accurate clock, plans each 16th one step ahead (humanised timing can be
    early as well as late), lands chord changes on the next beat (or half bar), cues fills on sharp intensity
    changes, breaks down / drops out when the player stops and re-enters on the next downbeat with a crash.
    Chairs are swapped in as a whole prepared BandConfig through an atomic pointer; the old one is handed back
    for deletion on the message thread. process() never allocates or locks. */
class Band {
public:
    enum State { Out, Playing, Breakdown, CountIn, Ending };
    struct LogEntry { int64_t sample; int kind; int a, b; };   // 0 chord(root,type) 1 state 2 fill(bar) 3 note(chair,midi)
    static constexpr int MetalStyle = 4;   // index of "Metal" in Grooves.h / styleNames
    int style = 0; double bpm = 100; bool halfBarQuantize = false;
    /** Optional, both off by default (a Bass VI is played as a low guitar, so the bass chair plays normally):
        playerIsBass = "bass chair gives way": up an octave, sparse root (bar) + fifth (half bar);
        muteBassForBassPlayer = silence the bass chair entirely. Independent of the selected input instrument. */
    std::atomic<bool> playerIsBass { false }, muteBassForBassPlayer { false };
    /** Human timing controls (Band tab): humanize scales all jitter/drift (0 = metronome-tight, 1 = authored,
        up to 2 = loose), swingScale multiplies the style's swing, laybackMs pushes snare/bass/comp behind
        the kick/hat grid (negative = ahead). */
    std::atomic<float> humanize { 1.0f }, swingScale { 1.0f }, laybackMs { 0.0f };
    /** Named-drummer personality (see DrummerPreset): ghost density, fill frequency, velocity curve,
        ride-vs-hat, and the kit's tom notes for fills. */
    std::atomic<float> ghostDensity { 0.5f }, fillFrequency { 0.5f }, velocityCurve { 1.0f }, rideAmount { 0.35f };
    std::atomic<int> tomHigh { 48 }, tomMid { 45 }, tomLow { 41 };
    /** Groove library (GrooveLibrary.h, GMD-derived): grooveBlend 0 = authored Grooves.h only,
        1 = library pattern only; in between crossfades hit probability / velocity / timing.
        groovePattern: -2 = authored only, -1 = auto (style + drummer seed), >=0 = library index. */
    std::atomic<float> grooveBlend { 0.35f };
    std::atomic<int> groovePattern { -1 }, grooveDrummerSeed { 0 };
    /** Stereo room-layer send for chair instruments (Sampler early-reflection layer). */
    std::atomic<float> roomSend { 0.18f };
    int keyTonic = -1; bool keyMinor = false;
    State state = Out; ChordLabel bandChord; int tier = 0; int64_t step = 0;
    std::vector<LogEntry>* log = nullptr;    // offline only
    /** MIDI tap for VST instrument slots: every generative/MIDI-arrangement note the chairs
        play this process call, with sample offset within the call. Fixed-size, RT-safe;
        AudioEngine routes chair c's events to that chair's plug-in slots. When an instrument
        is loaded in a chair slot it replaces the sampler for that chair (fallback otherwise). */
    struct MidiTapEvent { uint8_t chair, on, note, vel; int offset; };
    static constexpr int MaxTapEvents = 1024;
    std::array<MidiTapEvent, MaxTapEvents> midiTap {}; int nMidiTap = 0;
    /** Bars of player silence the band keeps grooving through (pauses, held notes) before it starts a 2-bar
        fade-out (Breakdown) and drops out. Settings: Band tab, persisted. */
    std::atomic<int> holdBars { 4 };
    static constexpr int FadeBars = 2;
    /** How the band starts. 0 = "Start when I play": armed while Out, comes in on the downbeat after the player starts
        (and re-arms after every fade-out). 1 = "Start on button": waits for requestStart(), optional 1-bar click count-in. */
    std::atomic<int> startMode { 0 };
    std::atomic<bool> countInClick { true };
    void requestStart() { startReq.store (true); }
    void requestStop()  { stopReq.store (true); }      // musical stop: play to the next downbeat, final hit, ring out
    bool isActive() const { return state != Out; }

    // ---- Import MIDI Arrangement player (exact events, separate from the 512-event generative queue)
    bool submitMidiConfig (std::unique_ptr<MidiConfig> c) {
        collectGarbage();
        if (retiredMidi.load() != nullptr) return false;
        MidiConfig* expected = nullptr; MidiConfig* raw = c.release();
        if (! pendingMidi.compare_exchange_strong (expected, raw)) { delete raw; return false; }
        return true;
    }
    void midiPlay (bool withCountIn) { midiCountInReq = withCountIn; midiPlayReq = true; }
    void midiPause() { midiPauseReq = true; }
    void midiStop() { midiStopReq = true; }
    void midiSeek (double sec) { midiSeekReq = juce::jmax (0.0, sec); }
    std::atomic<double> midiPositionSec { 0 }, midiDurationSec { 0 }, midiBpmNow { 0 };
    std::atomic<int> midiBarNow { 1 }, midiModeNow { 0 }, midiChordRoot { -1 }, midiChordType { 0 };
    std::atomic<bool> midiPlayingNow { false }, midiCountingIn { false }, midiLoaded { false };
    std::atomic<bool> midiPlayReq { false }, midiPauseReq { false }, midiStopReq { false }, midiCountInReq { true };
    std::atomic<double> midiSeekReq { -1.0 };

    ~Band() { delete cfg; delete pending.exchange (nullptr); delete retired.exchange (nullptr); delete midiCfg; delete pendingMidi.exchange (nullptr); delete retiredMidi.exchange (nullptr); }
    void prepare (double sampleRate) { sr = sampleRate; std::random_device rd; rng.seed (rd()); reset(); }
    double sampleRate() const { return sr; }
    void reset() { if (cfg) for (auto& ch : cfg->chairs) { ch->nHeld = 0; if (ch->inst) ch->inst->allNotesOff (0.3f); }
        startReq = false; stopReq = false; playStart = 0; velScale = 1.0f; breakdownStart = 0; clock = 0; nextStepAt = 0; step = 0; state = Out; nEvents = 0; bandChord = {}; tier = 0; fillBar = -1; fillKind = 0; slowInt = fastInt = contInt = 0; lastFillBar = -100; lastCrashBar = -100;
        midiPlaying = false; midiInCountIn = false; midiPos = 0; midiIdx = 0; clearMidiActive(); publishMidi(); }

    /** Message thread: hand over a fully prepared config. Returns false if a previous swap is still pending. */
    bool submit (std::unique_ptr<BandConfig> c) {
        collectGarbage();
        if (retired.load() != nullptr) return false;
        for (auto& ch : c->chairs) if (ch->inst) ch->inst->prepare (sr);
        BandConfig* expected = nullptr;
        BandConfig* raw = c.release();
        if (! pending.compare_exchange_strong (expected, raw)) { delete raw; return false; }
        return true;
    }
    /** Message thread: delete configs the audio thread has retired. */
    void collectGarbage() { delete retired.exchange (nullptr); delete retiredMidi.exchange (nullptr); }
    /** Message thread: true when no swap is in flight (the running config is the last one submitted). */
    bool swapIdle() { collectGarbage(); return pending.load() == nullptr && retired.load() == nullptr && pendingMidi.load() == nullptr && retiredMidi.load() == nullptr; }
    /** Offline/single-threaded convenience. */
    void setConfigNow (std::unique_ptr<BandConfig> c) { for (auto& ch : c->chairs) if (ch->inst) ch->inst->prepare (sr); delete cfg; cfg = c.release(); nEvents = 0; }
    const BandConfig* current() const { return cfg; }   // audio thread / offline only
    int numChairs() const { return cfg ? (int) cfg->chairs.size() : 0; }

    double stepLen() const { return sr * 60.0 / bpm / 4.0; }
    int64_t now() const { return clock; }
    /** Re-phase the grid so a beat lands on sample t; if asDownbeat that beat starts a bar. */
    void alignBeatTo (int64_t t, bool asDownbeat) {
        const double beat = 4 * stepLen();
        double bt = (double) t; while (bt < (double) clock) bt += beat; while (bt - beat >= (double) clock) bt -= beat;
        nextStepAt = bt; if (asDownbeat) step = ((step + 15) / 16) * 16;
    }
    /** Continuous phase following: ease the step grid toward the player's beat anchor (sample time in
        band clock) by at most maxShift samples this call. Beat boundaries are steps % 4 == 0; the next
        step is step+1 at nextStepAt. Wrapped delta, so it never jumps a whole beat. */
    void nudgePhaseTo (double anchorSample, double gain, double maxShift) {
        if (state == Out || bpm <= 0) return;
        const double beat = 4 * stepLen();
        const int64_t nextStep = step + 1;
        const int stepsToBeat = (int) ((4 - (nextStep % 4)) % 4);
        const double gridBeat = nextStepAt + stepsToBeat * stepLen();
        double delta = std::fmod (anchorSample - gridBeat, beat);
        if (delta > beat / 2) delta -= beat; if (delta < -beat / 2) delta += beat;
        if (std::abs (delta) < 0.002 * sr) return;               // ~2 ms deadband
        nextStepAt += juce::jlimit (-maxShift, maxShift, gain * delta);
    }

    /** Mono compatibility wrapper (offline tools): renders stereo, folds R away. */
    void process (const FollowerState& f, float* const* outs, int numOuts, int n) {
        float scratchR[MaxChairs][512];
        for (int pos = 0; pos < n; pos += 512) {
            const int len = juce::jmin (512, n - pos);
            float* L[MaxChairs]; float* R[MaxChairs];
            for (int c = 0; c < MaxChairs; ++c) { L[c] = c < numOuts ? outs[c] + pos : scratchR[c];
                R[c] = scratchR[c]; juce::FloatVectorOperations::clear (R[c], len); }
            processStereo (f, L, R, numOuts, len);
        }
    }
    /** outsL/outsR[i] = stereo pair for chair i, cleared by the caller. Per-drum/per-voice
        pan comes from the Event; the room layer lives in the instrument. */
    void processStereo (const FollowerState& f, float* const* outsL, float* const* outsR, int numOuts, int n) {
        nMidiTap = 0; tapBaseClock = clock;
        if (auto* p = pending.exchange (nullptr)) {
            if (cfg) for (auto& ch : cfg->chairs) if (ch->inst) ch->inst->allNotesOff (0.01f);
            BandConfig* old = cfg; cfg = p; nEvents = 0;
            if (old) retired.store (old);   // submit() guarantees the slot is empty
        }
        if (! cfg) return;
        processMidiCommands();
        const int nc = juce::jmin (numOuts, (int) cfg->chairs.size());
        int pos = 0;
        while (pos < n) {
            if ((double) clock >= nextStepAt) { onStep (f); ++step; nextStepAt += stepLen(); continue; }
            while (nEvents > 0 && events[0].t <= clock) { fire (events[0]); popFront(); }
            fireMidiDue();
            int64_t until = juce::jmin (clock + (n - pos), (int64_t) std::ceil (nextStepAt));
            if (nEvents > 0) until = juce::jmin (until, events[0].t);
            until = juce::jmin (until, clock + midiSamplesUntilNext());
            if (until <= clock) until = clock + 1;
            const int len = (int) (until - clock);
            for (int c = 0; c < nc; ++c) if (auto* in = cfg->chairs[(size_t) c]->inst.get()) {
                const float rs = roomSend.load (std::memory_order_relaxed)
                    * (cfg->chairs[(size_t) c]->type == ChairType::Bass ? 0.25f
                       : cfg->chairs[(size_t) c]->type == ChairType::Keys ? 0.8f : 1.0f);
                in->setRoomSend (rs);
                in->renderStereo (outsL[c] + pos, outsR[c] + pos, len); }
            advanceMidi (len);
            pos += len; clock += len;
        }
        publishMidi();
        bool anySolo = false; for (int c = 0; c < nc; ++c) anySolo |= cfg->chairs[(size_t) c]->solo.load();
        for (int c = 0; c < nc; ++c) {
            auto& ch = *cfg->chairs[(size_t) c];
            const float g = (ch.mute.load() || (anySolo && ! ch.solo.load())) ? 0.0f : ch.gain.load();
            juce::FloatVectorOperations::multiply (outsL[c], g, n);
            juce::FloatVectorOperations::multiply (outsR[c], g, n);
        }
    }

private:
    struct Event { int64_t t; uint8_t chair, on, note, vel; int8_t pan; };   // pan -127..127
    static constexpr int maxEvents = 512;
    std::array<Event, maxEvents> events; int nEvents = 0;
    double sr = 48000, nextStepAt = 0; int64_t clock = 0;
    BandConfig* cfg = nullptr; std::atomic<BandConfig*> pending { nullptr }, retired { nullptr };
    std::mt19937 rng { 12345 };
    // Correlated human timing: slow whole-band drift + per-instrument offsets that evolve bar to bar
    // (AR(1)), so the snare sits consistently behind / kick pushes, instead of white-noise jitter per hit.
    float driftMs = 0, kickOff = -0.8f, snareOff = 1.6f, hatOff = 0.4f, bassOff = 1.2f, compOff = 0.8f;
    int fillBar = -1, fillKind = 0; float slowInt = 0, fastInt = 0, contInt = 0; int64_t lastFillBar = -100, lastCrashBar = -100;
    int64_t tapBaseClock = 0;
    void tapMidi (int chair, bool on, int note, int vel, int64_t atClock) {
        if (nMidiTap >= MaxTapEvents || chair < 0 || chair >= MaxChairs) return;
        midiTap[(size_t) nMidiTap++] = { (uint8_t) chair, (uint8_t) on,
            (uint8_t) juce::jlimit (0, 127, note), (uint8_t) juce::jlimit (1, 127, vel),
            (int) juce::jmax<int64_t> (0, atClock - tapBaseClock) };
    }
    float velScale = 1.0f; int64_t breakdownStart = 0, playStart = 0, endingStart = 0;
    std::atomic<bool> startReq { false }, stopReq { false };


    // ---- MIDI arrangement player state (audio thread)
    MidiConfig* midiCfg = nullptr;
    std::atomic<MidiConfig*> pendingMidi { nullptr }, retiredMidi { nullptr };
    bool midiPlaying = false, midiInCountIn = false;
    double midiPos = 0, countInElapsed = 0, countInTotal = 0, countInBeat = 0.5;
    int countInBeats = 4, countInNextClick = 0;
    size_t midiIdx = 0;
    int midiActive[MaxChairs][128] {}; int midiSustainHeld[MaxChairs][128] {};
    bool midiSustain[64] {}; float midiVol[64] {}, midiExpr[64] {};
    bool generativeChair (ChairType t) const {
        if (midiCfg == nullptr || ! midiLoaded.load()) return true;
        if (midiCfg->mode == MidiMode::Exact) return false;
        if (midiCfg->mode == MidiMode::Guided) return true;
        return midiCfg->chairSource[(size_t) t] == ChairSource::Generative;
    }
    bool midiChairAudible (int chairType) const {
        if (midiCfg == nullptr) return false;
        if (midiCfg->mode == MidiMode::Guided) return false;
        if (midiCfg->mode == MidiMode::Hybrid) return midiCfg->chairSource[(size_t) chairType] == ChairSource::Midi;
        return true;
    }
    int chairIndexForType (int type) const {
        if (! cfg) return -1;
        for (size_t i = 0; i < cfg->chairs.size(); ++i) if ((int) cfg->chairs[i]->type == type) return (int) i;
        return -1;
    }
    void clearMidiActive() { std::memset (midiActive, 0, sizeof midiActive); std::memset (midiSustainHeld, 0, sizeof midiSustainHeld);
        std::memset (midiSustain, 0, sizeof midiSustain);
        for (int i = 0; i < 64; ++i) { midiVol[i] = 1.0f; midiExpr[i] = 1.0f; } }
    void allMidiNotesOff (float release = 0.05f) {
        if (cfg) for (auto& ch : cfg->chairs) if (ch->inst) { ch->inst->allNotesOff (release); ch->inst->setPitchBend (0); ch->inst->setGain (1.0f); }
        clearMidiActive();
    }
    void publishMidi() {
        midiLoaded = midiCfg != nullptr && midiCfg->song != nullptr;
        midiPlayingNow = midiPlaying; midiCountingIn = midiInCountIn;
        midiPositionSec = midiPos;
        if (midiCfg && midiCfg->song) {
            midiDurationSec = midiCfg->song->durationSec;
            midiModeNow = (int) midiCfg->mode;
            midiBpmNow = midiCfg->song->bpmAt (midiPos) * midiCfg->tempoScale;
            midiBarNow = midiCfg->song->barAt (midiPos);
            auto ch = midiCfg->song->chordAt (midiPos);
            midiChordRoot = ch.root; midiChordType = ch.type;
        } else { midiDurationSec = 0; midiBpmNow = 0; midiBarNow = 1; midiChordRoot = -1; }
    }
    void seekMidiInternal (double sec, bool chase) {
        if (! midiCfg || ! midiCfg->song) return;
        allMidiNotesOff (0.03f);
        midiPos = juce::jlimit (0.0, midiCfg->song->durationSec, sec);
        const auto& ev = midiCfg->song->events;
        midiIdx = (size_t) (std::lower_bound (ev.begin(), ev.end(), midiPos - 1e-9,
            [] (const MidiEvent& e, double v) { return e.sec < v; }) - ev.begin());
        // Chase controllers/sustain state before the seek point.
        for (size_t i = 0; i < midiIdx; ++i) {
            const auto& e = ev[i];
            if (e.kind == MidiEvent::Controller && e.track >= 0 && e.track < 64) {
                if (e.controller == 64) midiSustain[e.track] = e.value >= 64;
                else if (e.controller == 7) midiVol[e.track] = e.value / 127.0f;
                else if (e.controller == 11) midiExpr[e.track] = e.value / 127.0f;
            }
        }
        if (chase && midiPlaying && ! midiInCountIn) {
            std::map<std::tuple<int,int,int>, MidiEvent> active;
            for (size_t i = 0; i < midiIdx; ++i) {
                const auto& e = ev[i];
                auto key = std::make_tuple (e.track, e.channel, e.note);
                if (e.kind == MidiEvent::NoteOn) active[key] = e;
                else if (e.kind == MidiEvent::NoteOff) active.erase (key);
            }
            for (auto& kv : active) fireMidiEvent (kv.second, true);
        }
        publishMidi();
    }
    void processMidiCommands() {
        if (auto* p = pendingMidi.exchange (nullptr)) {
            const bool sameSong = midiCfg && p->song && midiCfg->song && p->song->path == midiCfg->song->path;
            allMidiNotesOff (0.03f);
            MidiConfig* old = midiCfg; midiCfg = p;
            if (old) retiredMidi.store (old);
            if (! sameSong) { midiPlaying = false; midiInCountIn = false; midiPos = 0; midiIdx = 0; }
            else if (midiPlaying) seekMidiInternal (midiPos, true);
            publishMidi();
        }
        if (midiStopReq.exchange (false)) { midiPlaying = false; midiInCountIn = false; allMidiNotesOff(); seekMidiInternal (0, false); }
        if (midiPauseReq.exchange (false)) { midiPlaying = false; midiInCountIn = false; allMidiNotesOff(); }
        const double seek = midiSeekReq.exchange (-1.0);
        if (seek >= 0) seekMidiInternal (seek, true);
        if (midiPlayReq.exchange (false) && midiCfg && midiCfg->song) {
            if (midiPos >= midiCfg->song->durationSec - 0.01) seekMidiInternal (0, false);
            midiPlaying = true;
            if (midiCountInReq.load() && midiCfg->countIn) {
                auto ts = midiCfg->song->timeSigAtTick (0);
                // beat length at current position/tempo (denominator-aware)
                const double bpm = juce::jmax (20.0, midiCfg->song->bpmAt (midiPos) * midiCfg->tempoScale);
                countInBeat = 60.0 / bpm * 4.0 / ts.second;
                countInBeats = ts.first; countInTotal = countInBeat * countInBeats;
                countInElapsed = 0; countInNextClick = 0; midiInCountIn = true;
            } else { midiInCountIn = false; seekMidiInternal (midiPos, true); }
        }
        publishMidi();
    }
    bool trackAudible (int track) const {
        if (! midiCfg || track < 0 || track >= (int) midiCfg->tracks.size()) return false;
        const auto& ts = midiCfg->tracks[(size_t) track];
        if (ts.chair < 0 || ts.mute || ! midiChairAudible (ts.chair)) return false;
        bool anySolo = false; for (auto& t : midiCfg->tracks) anySolo |= t.solo;
        return ! anySolo || ts.solo;
    }
    void fireMidiEvent (const MidiEvent& e, bool chase = false) {
        if (! midiCfg || ! cfg) return;
        if (e.kind == MidiEvent::Controller) {
            if (e.track >= 0 && e.track < 64) {
                if (e.controller == 64) {
                    const bool down = e.value >= 64;
                    if (midiSustain[e.track] && ! down) {
                        for (int c = 0; c < MaxChairs; ++c) for (int n = 0; n < 128; ++n)
                            while (midiSustainHeld[c][n] > 0) { --midiSustainHeld[c][n];
                                if (--midiActive[c][n] <= 0) { midiActive[c][n] = 0;
                                    if (c < (int) cfg->chairs.size() && cfg->chairs[(size_t) c]->inst) cfg->chairs[(size_t) c]->inst->noteOff (n); } }
                    }
                    midiSustain[e.track] = down;
                } else if (e.controller == 7) midiVol[e.track] = e.value / 127.0f;
                else if (e.controller == 11) midiExpr[e.track] = e.value / 127.0f;
                else if (e.controller == 120 || e.controller == 123) allMidiNotesOff (0.03f);
            }
            return;
        }
        if (! trackAudible (e.track)) return;
        const auto& ts = midiCfg->tracks[(size_t) e.track];
        const int ci = chairIndexForType (ts.chair);
        if (ci < 0 || ci >= (int) cfg->chairs.size()) return;
        auto* inst = cfg->chairs[(size_t) ci]->inst.get(); if (! inst) return;
        if (e.kind == MidiEvent::PitchBend) { inst->setPitchBend (e.bendSemis); return; }
        if (e.kind == MidiEvent::Program) return;
        const bool drum = ts.chair == (int) ChairType::Drums || ts.chair == (int) ChairType::Percussion;
        int note = drum ? gmDrumFallback (e.note) : e.note + midiCfg->transpose + ts.transpose;
        note = juce::jlimit (0, 127, note);
        if (e.kind == MidiEvent::NoteOn) {
            const float g = ts.gain * (e.track < 64 ? midiVol[e.track] * midiExpr[e.track] : 1.0f);
            const int vel = juce::jlimit (1, 127, (int) std::lround (e.velocity * g));
            ++midiActive[ci][note];
            tapMidi (ci, true, note, vel, clock);
            inst->noteOn (note, vel, 0, drumPan (note));
            if (log) log->push_back ({ clock, 3, ci * 1000 + note, vel });
        } else if (e.kind == MidiEvent::NoteOff) {
            if (drum) return;   // one-shot drums ring out
            if (e.track < 64 && midiSustain[e.track] && ! chase) { ++midiSustainHeld[ci][note]; return; }
            if (midiActive[ci][note] > 0 && --midiActive[ci][note] > 0) return;
            midiActive[ci][note] = 0;
            tapMidi (ci, false, note, 64, clock);
            inst->noteOff (note);
        }
    }
    void fireMidiDue() {
        if (! midiPlaying || ! midiCfg || ! midiCfg->song) return;
        if (midiInCountIn) {
            while (countInNextClick < countInBeats && countInElapsed >= countInNextClick * countInBeat - 1e-9) {
                int ci = chairIndexForType ((int) ChairType::Drums);
                if (ci < 0) ci = chairIndexForType ((int) ChairType::Percussion);
                if (ci >= 0 && cfg->chairs[(size_t) ci]->inst)
                    cfg->chairs[(size_t) ci]->inst->noteOn (countInNextClick == 0 ? 37 : 42, countInNextClick == 0 ? 112 : 90, 0);
                ++countInNextClick;
            }
            return;
        }
        const auto& ev = midiCfg->song->events;
        while (midiIdx < ev.size() && ev[midiIdx].sec <= midiPos + 1e-9) fireMidiEvent (ev[midiIdx++]);
    }
    int64_t midiSamplesUntilNext() const {
        if (! midiPlaying || ! midiCfg || ! midiCfg->song) return INT64_MAX / 4;
        double dt;
        if (midiInCountIn) {
            const double nextClick = countInNextClick < countInBeats ? countInNextClick * countInBeat : countInTotal;
            dt = juce::jmin (nextClick, countInTotal) - countInElapsed;
        } else {
            const auto& ev = midiCfg->song->events;
            const double nextSec = midiIdx < ev.size() ? ev[midiIdx].sec : midiCfg->song->durationSec;
            dt = (juce::jmin (nextSec, midiCfg->song->durationSec) - midiPos) / juce::jmax (0.1, midiCfg->tempoScale);
        }
        return juce::jmax<int64_t> (1, (int64_t) std::ceil (dt * sr));
    }
    void advanceMidi (int len) {
        if (! midiPlaying || ! midiCfg || ! midiCfg->song) return;
        const double dt = len / sr;
        if (midiInCountIn) {
            countInElapsed += dt;
            if (countInElapsed >= countInTotal - 1e-9) { midiInCountIn = false; seekMidiInternal (midiPos, true); }
            return;
        }
        midiPos += dt * midiCfg->tempoScale;
        if (midiPos >= midiCfg->song->durationSec - 1e-9) {
            if (midiCfg->loop) { seekMidiInternal (0, false); }
            else { midiPos = midiCfg->song->durationSec; midiPlaying = false; allMidiNotesOff (0.3f); }
        }
    }

    /** Kit image (audience perspective): kick/snare centre, hat left, ride right, toms sweep
        high-left to low-right, crashes wide, percussion spread. Harmonic notes centre. */
    static float drumPan (int note) {
        switch (note) {
            case 36: case 38: case 40: return 0.0f;
            case 42: case 44: case 46: return -0.30f;
            case 51: case 53: case 59: return 0.32f;
            case 49: case 55: return -0.45f;
            case 57: case 52: return 0.45f;
            case 48: case 50: return -0.22f;
            case 45: case 47: return 0.05f;
            case 41: case 43: return 0.30f;
            case 37: case 39: return -0.15f;
            case 54: return 0.25f; case 56: return -0.35f;
            case 60: case 63: return -0.25f; case 61: case 64: return 0.25f;
            case 70: return 0.35f; case 75: return -0.40f;
            default: return 0.0f;
        }
    }
    void push (int64_t t, int chair, bool on, int note, int vel) { pushPan (t, chair, on, note, vel, drumPan (note)); }
    void pushPan (int64_t t, int chair, bool on, int note, int vel, float pan) {
        if (nEvents >= maxEvents) return;
        int i = nEvents++;
        while (i > 0 && events[(size_t) i - 1].t > t) { events[(size_t) i] = events[(size_t) i - 1]; --i; }
        if (on) vel = (int) std::lround ((float) vel * velScale);
        events[(size_t) i] = { t, (uint8_t) chair, (uint8_t) on, (uint8_t) juce::jlimit (0, 127, note),
                               (uint8_t) juce::jlimit (1, 127, vel),
                               (int8_t) juce::jlimit (-127, 127, (int) std::lround (pan * 127.0f)) };
    }
    void popFront() { for (int i = 1; i < nEvents; ++i) events[(size_t) i - 1] = events[(size_t) i]; --nEvents; }
    void fire (const Event& e) {
        if (e.chair >= cfg->chairs.size()) return;
        auto* in = cfg->chairs[e.chair]->inst.get(); if (! in) return;
        tapMidi (e.chair, e.on != 0, e.note, e.vel, clock);
        if (e.on) in->noteOn (e.note, e.vel, 0, (float) e.pan / 127.0f); else in->noteOff (e.note);
        if (log && e.on) log->push_back ({ clock, 3, e.chair * 1000 + e.note, e.vel });
    }
    float humanScale() const { return juce::jlimit (0.0f, 2.0f, humanize.load (std::memory_order_relaxed))
        * juce::jlimit (0.7f, 1.3f, std::sqrt (100.0f / (float) juce::jmax (40.0, bpm))); }   // less absolute jitter at fast tempos
    float jitterMs (float sd) { const float s = sd * humanScale(); if (s <= 0.001f) return 0.0f;
        std::normal_distribution<float> g (0, s); return juce::jlimit (-2.5f * s, 2.5f * s, g (rng)); }
    /** Velocity-coupled jitter: loud hits land a touch early, ghost notes drag. */
    float jitterVel (float sd, int vel) { return jitterMs (sd) - (float) (vel - 80) * 0.03f * humanScale(); }
    float layback() const { return juce::jlimit (-10.0f, 20.0f, laybackMs.load (std::memory_order_relaxed)); }
    int humanVel (int v, float spread = 0.08f) { std::uniform_real_distribution<float> u (1 - spread, 1 + spread); return (int) ((float) v * u (rng)); }
    void setState (State s) { if (s == state) return; state = s; if (log) log->push_back ({ clock, 1, (int) s, 0 }); }
    struct StepCtx { int64_t s; int inBar, q; int64_t bar; double t0, L; bool chordChange, entering, inFill, ending; const Groove* g;
        float cont = 0;          // continuous intensity 0..1 (moves within the bar)
        float thin = 0;          // 0 full .. 1 thin together (low intensity / silence approaching)
        int fillKind = 0;        // 0 none, 1 short pickup, 2 four-bar fill, 3 eight-bar big fill
        int crashNote = 0;       // crash on this downbeat (0 = none), varied by phrase/intensity
        bool kickHit = false, bassHit = false;   // authored hits this step (kick-bass lock)
        bool fillSpace = false;  // inside a fill's last beat: harmonic chairs leave space
    };
    bool pendingEnter = false, wantEnd = false;
    const int* drumChair() { static thread_local int idx; if (! cfg) return nullptr;
        for (size_t i = 0; i < cfg->chairs.size(); ++i) if (isPercussive (cfg->chairs[i]->type)) { idx = (int) i; return &idx; }
        return nullptr; }
    /** Ending downbeat: crash + kick, and every harmonic chair re-strikes the current chord and HOLDS it (no note-off
        scheduled) so it rings for the Ending bar; ringOut() then releases with a long envelope. Never a hard cut. */
    void finalHit (const StepCtx& c) {
        if (! cfg) return;
        velScale = std::max (velScale, 0.6f);
        for (size_t i = 0; i < cfg->chairs.size(); ++i) {   // old notes end exactly where the final chord starts (no gap)
            auto& ch = *cfg->chairs[i]; for (int k = 0; k < ch.nHeld; ++k) push ((int64_t) c.t0, (int) i, false, ch.held[k], 1); ch.nHeld = 0; }
        for (size_t i = 0; i < cfg->chairs.size(); ++i) {
            auto& ch = *cfg->chairs[i];
            if (! generativeChair (ch.type)) continue;
            if (isPercussive (ch.type)) {
                push ((int64_t) c.t0, (int) i, true, contInt > 0.7f ? 57 : 49, humanVel (112, 0.05f));
                push ((int64_t) c.t0, (int) i, true, 36, humanVel (105, 0.05f)); continue; }
            if (! bandChord.valid()) continue;
            if (ch.nVoices == 0) { if (bandChord.valid()) buildVoicing (ch); else { std::copy (ch.prev, ch.prev + ch.nPrev, ch.voicing); ch.nVoices = ch.nPrev; } }
            const bool mono = ch.type == ChairType::Bass;
            const int nv = mono ? 1 : ch.nVoices;
            for (int v = 0; v < nv && ch.nHeld < 8; ++v) {
                const int note = mono ? 28 + ((bandChord.root + 12 - 4) % 12) : ch.voicing[v];   // bass: root, E1..D#2
                push ((int64_t) c.t0 + v * 40, (int) i, true, note, humanVel (90)); ch.held[ch.nHeld++] = note; }
        }
    }
    void ringOut() {
        if (! cfg) return;
        nEvents = 0;
        for (auto& ch : cfg->chairs) { ch->nHeld = 0; if (ch->inst && ! isPercussive (ch->type)) ch->inst->allNotesOff (1.5f); }
    }
    void releaseAll() {
        for (size_t c = 0; c < cfg->chairs.size(); ++c) { auto& ch = *cfg->chairs[c]; for (int i = 0; i < ch.nHeld; ++i) push (clock + 1, (int) c, false, ch.held[i], 1); ch.nHeld = 0; }
    }

    // ------------------------------------------------------------------------------------------------ planning

    void onStep (const FollowerState& f) {
        StepCtx c {};
        if (startReq.exchange (false) && (state == Out)) {
            // button start: snap the grid so the coming step is a downbeat
            step = ((step + 1 + 15) / 16) * 16 - 1;
            if (countInClick.load()) { setState (CountIn); playStart = clock; }
            else pendingEnter = true;
        }
        if (stopReq.exchange (false)) { if (state == CountIn) setState (Out); else if (state == Playing || state == Breakdown) wantEnd = true; }
        c.s = step + 1; c.inBar = (int) (c.s % 16); c.q = c.inBar % 4; c.bar = c.s / 16;
        c.g = &groove (style); c.L = stepLen();
        c.t0 = nextStepAt + c.L;
        {   // correlated drift: whole band breathes together; instrument offsets wander slowly per bar
            std::normal_distribution<float> g (0, 0.30f);
            driftMs = juce::jlimit (-3.0f, 3.0f, driftMs * 0.94f + g (rng));
            if (c.inBar == 0) { auto wander = [&] (float& o, float centre) { std::normal_distribution<float> w (0, 0.35f);
                    o = juce::jlimit (centre - 2.0f, centre + 2.0f, o * 0.85f + centre * 0.15f + w (rng)); };
                wander (kickOff, -0.8f); wander (snareOff, 1.6f); wander (hatOff, 0.4f); wander (bassOff, 1.2f); wander (compOff, 0.8f); }
            const float phrase = 1.2f * std::sin ((float) (c.bar % 8) / 8.0f * juce::MathConstants<float>::twoPi);   // 8-bar push/pull
            c.t0 += (driftMs + phrase) * humanScale() * 0.001 * sr;
        }
        const double sw = juce::jlimit (0.0f, 2.0f, swingScale.load (std::memory_order_relaxed));
        if (c.q == 2) c.t0 += sw * c.g->swing8 * 2 * c.L; else if (c.q == 1 || c.q == 3) c.t0 += sw * (c.g->swing16 * c.L + (c.q == 3 ? c.g->swing8 * c.L : 0.0));

        fastInt += (f.intensity - fastInt) * 0.25f;
        slowInt += (f.intensity - slowInt) * 0.02f;
        contInt += (juce::jlimit (0.0f, 1.0f, f.intensity) - contInt) * 0.18f;
        c.cont = contInt;
        const bool sharp = std::abs (fastInt - slowInt) > 0.15f;
        const float fillF = juce::jlimit (0.0f, 1.0f, fillFrequency.load (std::memory_order_relaxed));
        // Phrase awareness: fills belong to phrase ends. Eight-bar ends get the big fill,
        // four-bar ends a medium one; a player surge earns a short pickup. fillFrequency
        // gates how often: rare drummers save it for eight-bar ends, eager ones fill every four.
        const int bar4 = (int) (c.bar % 4), bar8 = (int) (c.bar % 8);
        int wantFill = 0;
        if (bar8 == 7 && fillF >= 0.15f) wantFill = 3;
        else if (bar4 == 3 && fillF >= 0.40f) wantFill = 2;
        else if (bar4 == 3 && fillF >= 0.85f) wantFill = 1;
        if (sharp && fillF >= 0.30f && wantFill == 0) wantFill = 1;
        const int fillGap = wantFill >= 3 ? 4 : wantFill == 2 ? 3 : 2;
        if (state == Playing && wantFill > 0 && tier >= (wantFill >= 2 ? 1 : 0)
            && fillBar < c.bar && c.bar - lastFillBar >= fillGap && c.inBar <= 9) {
            fillBar = (int) c.bar; fillKind = wantFill; lastFillBar = c.bar;
            if (log) log->push_back ({ clock, 2, (int) c.bar, wantFill });
        }
        // Tier may move on any beat now; velocity/density/ghost/hat ride c.cont continuously.
        if (c.q == 0) tier = contInt < 0.33f ? 0 : contInt < 0.62f ? 1 : 2;

        const double beat = 4 * c.L;
        // silence is measured from the last moment the player was SOUNDING (presence gate), not the last pick attack,
        // so held notes and their decay keep the band in; the band holds the groove for holdBars bars of real
        // silence, then fades over FadeBars bars (Breakdown) and drops out. Any new note during the fade = back in on the beat.
        const double bar = 4 * beat;
        const int64_t lastSound = std::max ({ f.lastOnsetSample, f.lastActiveSample, playStart });
        const double silentFor = f.silent ? (double) (clock - lastSound) : 0.0;
        const bool recentOnset = clock - f.lastOnsetSample < (int64_t) (beat * 1.5);
        const double hold = bar * juce::jlimit (1, 16, holdBars.load (std::memory_order_relaxed));
        // Seed the intensity trackers to the player's actual level on entry: starting
        // them at 0 made a steady loud player read as a sharp surge for the first bars,
        // earning off-phrase pickup fills. A real surge after entry still triggers one.
        auto seedIntensity = [&] { fastInt = slowInt = contInt = juce::jlimit (0.0f, 1.0f, f.intensity); };
        if (state == CountIn) {
            if (c.inBar == 0 && clock - playStart > (int64_t) (2 * c.L)) { setState (Playing); c.entering = true; velScale = 1.0f; playStart = clock; seedIntensity(); }
            else if (c.q == 0) { if (auto* d = drumChair()) push ((int64_t) c.t0, *d, true, c.inBar == 0 ? 37 : 42, c.inBar == 0 ? 112 : 90); }   // click: side-stick on 1, hat on 2-4
        }
        if (pendingEnter && c.inBar == 0) { pendingEnter = false; setState (Playing); c.entering = true; velScale = 1.0f; playStart = clock; seedIntensity(); }
        if (wantEnd && c.inBar == 0) { wantEnd = false; setState (Ending); endingStart = clock; c.ending = true; }
        else if (state == Ending && clock - endingStart >= (int64_t) (16 * c.L) - (int64_t) (0.5 * c.L)) {   // last chord has rung a bar: long release
            setState (Out); ringOut(); velScale = 1.0f; }
        if (state == Ending) { if (c.ending) finalHit (c); return; }
        if (state == Out && startMode.load() == 0 && ! f.silent && ! f.countIn && f.chord.valid() && recentOnset && c.inBar == 0) { setState (Playing); c.entering = true; velScale = 1.0f; playStart = clock; seedIntensity(); }
        else if (state == Breakdown && ! f.silent && recentOnset && c.q == 0) { setState (Playing); velScale = 1.0f; }
        else if (state == Playing && silentFor > hold && c.q == 0) { setState (Breakdown); breakdownStart = clock; }
        else if (state == Breakdown && (double) (clock - breakdownStart) >= bar * FadeBars - 0.5 * c.L && c.inBar == 0) { setState (Ending); endingStart = clock; finalHit (c); return; }
        if (state == Breakdown)   // linear fade 0.85 -> 0.35 across the fade bars
            velScale = (float) juce::jlimit (0.35, 0.85, 0.85 - 0.5 * (double) (clock - breakdownStart) / (bar * FadeBars));

        const bool boundary = halfBarQuantize ? (c.inBar % 8 == 0) : (c.q == 0);
        if (boundary && f.chord.valid() && (! bandChord.sameChord (f.chord) || bandChord.bass != f.chord.bass)) {
            c.chordChange = true; bandChord = f.chord; keyTonic = f.keyTonic; keyMinor = f.keyMinor;
            if (log) log->push_back ({ (int64_t) c.t0, 0, bandChord.root, bandChord.type });
            for (auto& ch : cfg->chairs) buildVoicing (*ch);
        }
        // ---- chairs listening to each other + to the phrase (shared StepCtx state)
        {
            const auto& tr = c.g->tiers[juce::jlimit (0, 2, tier)];
            c.kickHit = at (tr.kick, c.s) != '-';
            const char bc = at (tr.bass, c.s);
            c.bassHit = bc != '-' && bc != '_';
            const double holdNow = 16.0 * c.L * juce::jlimit (1, 16, holdBars.load (std::memory_order_relaxed));
            const double silentNow = f.silent ? (double) (clock - std::max ({ f.lastOnsetSample, f.lastActiveSample, playStart })) : 0.0;
            c.thin = state == Breakdown ? 1.0f
                   : juce::jlimit (0.0f, 1.0f, (0.45f - c.cont) * 1.4f
                                    + (float) juce::jlimit (0.0, 0.8, silentNow / juce::jmax (1.0, holdNow) - 0.35));
            c.fillKind = (fillBar >= 0 && c.bar == fillBar && state == Playing) ? fillKind : 0;
            c.fillSpace = c.fillKind > 0 && c.inBar >= (c.fillKind >= 3 ? 8 : 12);
            // Crash variation: entry, downbeat after a fill, and chord changes landing on a
            // phrase start (or a surge) crash; ordinary chord changes do not. Splash 55 soft,
            // crash 49, crash2 57, china 52 at eight-bar peaks. Cooldown keeps it musical.
            const bool afterFill = fillBar == (int) c.bar - 1 && state == Playing;
            if (c.inBar == 0 && state == Playing && c.bar - lastCrashBar >= 2) {
                if (c.entering) c.crashNote = c.cont > 0.75f ? 57 : 49;
                else if (afterFill) c.crashNote = fillKind >= 3 ? (c.cont > 0.7f ? 52 : 57)
                                                : fillKind == 2 ? 49 : (c.cont > 0.45f ? 55 : 0);
                else if (c.chordChange && bar4 == 0 && c.cont > 0.40f) c.crashNote = c.cont > 0.8f ? 57 : 49;
                else if (c.chordChange && sharp && c.cont > 0.65f) c.crashNote = 55;
                if (c.crashNote) lastCrashBar = c.bar;
            }
        }
        if (state == Out || state == CountIn) return;
        const bool drumsOnly = ! bandChord.valid();   // button/space start before the first chord: drums/percussion until one is heard
        c.inFill = fillBar >= 0 && c.bar == fillBar && state == Playing;
        for (size_t i = 0; i < cfg->chairs.size(); ++i) {
            auto& ch = *cfg->chairs[i];
            if (! generativeChair (ch.type)) continue;
            if (drumsOnly && ! isPercussive (ch.type)) continue;
            if (ch.nVoices == 0 && ! drumsOnly) buildVoicing (ch);
            switch (ch.type) {
                case ChairType::Drums: drums (c, (int) i); break;
                case ChairType::Percussion: perc (c, (int) i, ch); break;
                case ChairType::Bass: bass (c, (int) i, ch); break;
                default: comp (c, (int) i, ch); break;
            }
        }
    }
    int tierFor (const Chair& ch) const {
        if (state == Breakdown) return 0;
        return juce::jlimit (0, 2, tier + (ch.role == 1 ? -1 : ch.role == 2 ? 1 : 0));
    }
    int64_t tm (const StepCtx& c, float ms) const { return (int64_t) (c.t0 + ms * 0.001 * sr); }
    static char at (const std::string& p, int64_t s) { return p[(size_t) (s % (int64_t) p.size())]; }

    int drumVel (int v) const {   // drummer velocity curve: >1 hits harder (raises mids), <1 plays softer
        const float curve = juce::jlimit (0.5f, 1.6f, velocityCurve.load (std::memory_order_relaxed));
        return juce::jlimit (1, 127, (int) std::lround (127.0f * std::pow ((float) v / 127.0f, 1.0f / curve)));
    }
    /** Continuous-intensity velocity: same authored hit, softer/harder as the player
        eases off / digs in, moving within the bar. */
    int contVel (const StepCtx& c, int v) const {
        return juce::jlimit (1, 127, (int) std::lround ((float) v * (0.62f + 0.55f * c.cont)));
    }
    bool roll (float p) { std::uniform_real_distribution<float> u (0.0f, 1.0f); return u (rng) < p; }
    /** Groove-library lane decision. p = authored ? (1-blend)+blend*libP : blend*libP, so
        blend 0 is exactly the authored groove, blend 1 the library statistics. Velocity and
        timing offset blend toward the library values. Metal kick blend is capped (the
        library has no metal; authored double-kick stays in charge). */
    bool libraryHit (const StepCtx& c, int lane, bool authored, int& vel, float& offMs) {
        const float blend = juce::jlimit (0.0f, 1.0f, grooveBlend.load (std::memory_order_relaxed));
        if (blend <= 0.001f || groovePattern.load (std::memory_order_relaxed) == -2) return authored;
        int count = 0; const auto* lib = grooveLibrary (count);
        int idx = groovePattern.load (std::memory_order_relaxed);
        if (idx < 0) idx = groovePatternForStyle (style, grooveDrummerSeed.load (std::memory_order_relaxed));
        if (idx < 0 || idx >= count) return authored;
        const auto& pat = lib[idx];
        const int step32 = (int) (c.s % 32);
        const float libP = pat.prob[lane][step32] / 255.0f;
        float b = blend;
        if (style == MetalStyle && lane == 0) b = juce::jmin (b, 0.25f);
        const float p = authored ? (1.0f - b) + b * libP : b * libP;
        if (! roll (p)) return false;
        if (pat.vel[lane][step32] > 0)
            vel = (int) std::lround ((float) vel * (1.0f - b) + (float) pat.vel[lane][step32] * b);
        offMs += b * juce::jlimit (-12.0f, 12.0f, (float) pat.offMs[lane][step32] * 0.5f);
        return true;
    }
    /** Flam/drag/ruff graces before a main snare hit, existing kit notes only: graces on
        side-stick 37 at low velocity (velocity is the articulation), main stays 38, plus a
        40 rim layer on loud accents. kind 1 flam, 2 drag, 3 ruff. */
    void snareArticulation (const StepCtx& c, int ci, int64_t mainT, int mainVel, int kind) {
        if (kind <= 0) return;
        const float ms = 0.001f * (float) sr;
        if (kind >= 3) push (mainT - (int64_t) (62 * ms), ci, true, 37, drumVel (humanVel (26, 0.2f)));
        if (kind >= 2) push (mainT - (int64_t) (44 * ms), ci, true, 37, drumVel (humanVel (32, 0.2f)));
        push (mainT - (int64_t) (26 * ms), ci, true, 37, drumVel (humanVel (40, 0.2f)));
        if (mainVel >= 100 && c.cont > 0.65f)
            push (mainT, ci, true, 40, drumVel (humanVel ((int) (mainVel * 0.55f), 0.08f)));
    }
    void drums (const StepCtx& c, int ci) {
        const auto& tr = c.g->tiers[tierFor (*cfg->chairs[(size_t) ci])];
        if (c.crashNote)
            push (tm (c, jitterMs (1.0f)), ci, true, c.crashNote,
                  drumVel (humanVel (contVel (c, c.crashNote == 55 ? 92 : 118), 0.05f)));
        if (state == Breakdown) {
            if (c.q == 0) push (tm (c, jitterMs (3.0f)), ci, true, 42, humanVel (40));
            if (c.inBar == 0) push (tm (c, jitterMs (1.5f)), ci, true, 36, humanVel (60));
            return;
        }
        // ---- generated phrase fill. Authored groove.fill seeds variant 0; other variants
        // rotate tom order/shape so consecutive phrase ends differ. A drag leads into the crash.
        if (c.fillKind > 0) {
            const int start = c.fillKind >= 3 ? 8 : c.fillKind == 2 ? 12 : 14;
            if (c.inBar >= start) {
                const int variant = (int) ((c.bar / 4) % 3);
                const int toms[3] = { tomHigh.load(), tomMid.load(), tomLow.load() };
                bool hit = false; int note = 38, v = 96;
                if (variant == 0) {
                    for (auto& fp : c.g->fill) if (fp.first == c.inBar && (c.fillKind >= 2 || c.inBar >= 14)) {
                        note = fp.second == 48 ? toms[0] : fp.second == 45 ? toms[1] : fp.second == 41 ? toms[2] : fp.second;
                        hit = true; v = 92 + 3 * (c.inBar - 8);
                    }
                } else if (variant == 1) {
                    const bool dense = c.cont > 0.55f || c.fillKind >= 3;
                    if (dense || c.q % 2 == 0) {
                        const int idx = juce::jlimit (0, 2, (c.inBar - start) * 3 / juce::jmax (1, 16 - start));
                        note = ((c.bar / 8) % 2 == 0) ? toms[idx] : toms[2 - idx];
                        hit = true; v = 88 + 4 * (c.inBar - start);
                    }
                } else {
                    if (c.q % 2 == 0 || c.cont > 0.7f) { note = 38; hit = true; v = 70 + 6 * (c.inBar - start); }
                    if (c.inBar == 12 || c.inBar == 14)
                        push (tm (c, kickOff * humanScale() + jitterVel (1.0f, 100)), ci, true, 36, drumVel (humanVel (contVel (c, 104))));
                }
                if (hit) {
                    const int64_t t = tm (c, jitterMs (2.0f));
                    if (note == 38 && c.inBar == start) snareArticulation (c, ci, t, v, c.fillKind >= 3 ? 3 : 1);
                    push (t, ci, true, note, drumVel (humanVel (contVel (c, v))));
                    if (c.inBar == 15 && c.fillKind >= 2)
                        snareArticulation (c, ci, tm (c, 0) + (int64_t) c.L, 100, 2);
                }
                if (c.inBar >= 12) return;   // fill owns the last beat
            }
        }
        auto vel = [] (char ch) { return ch == 'X' ? 118 : ch == 'x' ? 92 : ch == 'g' ? 34 : 0; };
        // ---- kick (library lane 0; metal double-kick follows picking as before)
        {
            const char kc = at (tr.kick, c.s);
            int v = vel (kc); float off = kickOff * humanScale();
            if (style == MetalStyle) {
                const bool off16 = (c.q == 1 || c.q == 3);
                if (kc != '-' && ! (off16 && kc == 'x' && fastInt < 0.5f)) {
                    v = kc == 'X' ? 112 + (int) (12.0f * fastInt) : 78 + (int) (40.0f * juce::jlimit (0.0f, 1.0f, fastInt));
                    if (libraryHit (c, 0, true, v, off))
                        push (tm (c, off + jitterVel (0.6f, v)), ci, true, 36, drumVel (humanVel (v, 0.04f)));
                }
            } else {
                if (v <= 0) v = 96;
                if (libraryHit (c, 0, vel (kc) > 0, v, off)) {
                    if (c.bassHit && c.q == 0) v = juce::jmin (127, v + 6);   // kick-bass lock accent
                    push (tm (c, off + jitterVel (1.5f, v)), ci, true, 36, drumVel (humanVel (contVel (c, v))));
                }
            }
        }
        // ---- snare + ghosts + articulations (library lane 1)
        {
            const float ghost = juce::jlimit (0.0f, 1.5f, ghostDensity.load (std::memory_order_relaxed))
                              * (0.35f + 0.9f * c.cont) * (1.0f - 0.7f * c.thin);
            int v = vel (at (tr.snare, c.s)); float off = snareOff * humanScale() + layback();
            bool play = false;
            if (v >= 40) play = libraryHit (c, 1, true, v, off);
            else if (v > 0) play = roll (juce::jlimit (0.0f, 1.0f, ghost));
            else { int lv = 34; float lo = off; play = libraryHit (c, 1, false, lv, lo) && lv < 60; v = lv; off = lo; }
            if (play) {
                const int64_t t = tm (c, off + jitterVel (2.0f, v) + (v < 40 ? 4.0f : 0.0f));
                int art = 0;
                if (v >= 90 && c.cont > 0.55f && c.inBar == 4 && (c.bar % 4) == 0) art = 1;
                if (v >= 90 && c.cont > 0.7f && c.inBar == 12 && (c.bar % 4) == 3) art = 2;
                snareArticulation (c, ci, t, v, art);
                push (t, ci, true, 38, drumVel (humanVel (contVel (c, v), v < 40 ? 0.25f : 0.06f)));
            } else if (ghost > 1.0f && (c.q == 1 || c.q == 3) && roll ((ghost - 1.0f) * 0.6f))
                push (tm (c, snareOff * humanScale() + layback() + 4.0f + jitterVel (2.0f, 30)), ci, true, 38,
                      drumVel (humanVel (contVel (c, 30), 0.25f)));
        }
        // ---- hat / ride / bell / half-open (library lanes 2 closed, 3 open, 4 ride)
        {
            const char h = at (tr.hat, c.s);
            int hv = h == 'X' ? 105 : h == 'x' ? (c.q == 0 ? 82 : 62) : h == 'o' ? 80 : h == 'O' ? 105 : 0;
            float off = hatOff * humanScale();
            const float ride = juce::jlimit (0.0f, 1.0f, rideAmount.load (std::memory_order_relaxed));
            const bool authoredOpen = (h == 'o' || h == 'O');
            const bool onRide = ! authoredOpen && hv > 0
                && ((c.q == 0 && ride >= 0.45f) || (h == 'X' && ride >= 0.30f) || (c.q == 2 && ride >= 0.85f));
            if (hv > 0 && (c.q == 1 || c.q == 3) && roll (c.thin * 0.75f)) hv = 0;
            const int lane = authoredOpen ? 3 : onRide ? 4 : 2;
            int v = hv > 0 ? hv : 70;
            if (libraryHit (c, lane, hv > 0, v, off)) {
                int note = authoredOpen ? 46 : onRide ? 51 : c.g->hatNote;
                // Half-open hat: 46 at low velocity (sizzle) on offbeats as intensity rises;
                // velocity encodes the opening. Full open stays authored/peak only.
                if (note == c.g->hatNote && c.q == 2 && c.cont > 0.62f && roll ((c.cont - 0.55f) * 1.4f)) {
                    note = 46; v = juce::jmin (v, 52 + (int) (30.0f * c.cont));
                }
                const int64_t t = tm (c, off + jitterVel (3.0f, v));
                if (onRide && c.q == 0 && ride >= 0.7f && c.cont > 0.6f && (c.inBar == 0 || c.inBar == 8))
                    push (t, ci, true, 53, drumVel (humanVel (contVel (c, (int) (v * 0.8f)), 0.1f)));   // ride bell layer
                push (t, ci, true, note, drumVel (humanVel (contVel (c, onRide ? (int) (v * 0.9f) : v), 0.12f)));
            }
            if (! authoredOpen && ! onRide) {
                int ov = 76; float oo = hatOff * humanScale();
                if (libraryHit (c, 3, false, ov, oo) && c.cont > 0.45f)
                    push (tm (c, oo + jitterVel (3.0f, ov)), ci, true, 46,
                          drumVel (humanVel (contVel (c, juce::jmin (ov, 88)), 0.12f)));
            }
        }
    }
    /** Percussion textures. Core (pedal-hat shaker + side-stick) always plays from the kit samples; the texture
        layer uses the CC0 VCSL hand-percussion pack notes (tambourine 54, cowbell 56, bongo 60/61, conga 63/64,
        shaker 70, claves 75 -- in the drums ZoneSet via the pack category). No pack installed = those exact-note
        zones are absent and the sampler stays silent on them, so the core still carries the chair.
        Role picks the texture: 0 style-aware, 1 sparse shaker, 2 busy conga/bongo, 3 high claves/cowbell.
        Tier (player intensity) still gates density inside each texture. */
    void perc (const StepCtx& c, int ci, const Chair& ch) {
        if (state == Breakdown) return;
        const int t = tierFor (ch);
        const int v = c.q == 2 ? 52 : c.q == 0 ? 30 : 38;
        if ((t >= 1 || c.q % 2 == 0) && ! (c.q % 2 == 1 && roll (c.thin * 0.8f))) push (tm (c, jitterMs (4.0f) + 6.0f), ci, true, 44, humanVel (contVel (c, v), 0.2f));
        if ((c.inBar == 4 || c.inBar == 12) && t >= 1) push (tm (c, jitterMs (2.5f)), ci, true, 37, humanVel (80));
        if (t == 2 && c.inBar == 14) push (tm (c, jitterMs (2.5f)), ci, true, 41, humanVel (70));
        auto hit = [&] (int note, int vel, float ms = 0.0f) { if (c.fillSpace && c.q != 0) return;
            if (c.q % 2 == 1 && roll (c.thin * 0.7f)) return;
            push (tm (c, jitterMs (3.0f) + ms), ci, true, note, humanVel (contVel (c, vel), 0.15f)); };
        const int s = c.inBar;
        switch (ch.role) {
            case 1:   // Sparse shaker: real shaker on 8ths, tambourine only on the backbeat when busy
                if (c.q % 2 == 0) hit (70, c.q == 0 ? 46 : 60, 5.0f);
                if (t == 2 && (s == 4 || s == 12)) hit (54, 72);
                break;
            case 2: { // Busy conga/bongo: tumbao-ish two-bar-feel pattern, density follows tier
                static const int pat[16] = { 64,-1,63,-1, 64,-1,60,61, 64,-1,63,-1, 64,60,61,63 };
                const int n = pat[s];
                if (n > 0 && (t >= 1 || s % 4 == 0)) hit (n, s % 4 == 0 ? 86 : 64);
                if (t == 2 && c.q == 2) hit (70, 44, 5.0f);   // shaker off-8ths on top
                if (s == 12 && t >= 1) hit (54, 66);
                break; }
            case 3:   // High claves/cowbell: son-clave-ish 3-2 in one bar, cowbell answers when busy
                if (s == 0 || s == 3 || s == 6 || s == 10 || s == 12) hit (75, t == 0 ? 62 : 82);
                if (t == 2 && (s == 4 || s == 14)) hit (56, 70);
                if (t >= 1 && c.q % 2 == 0) hit (70, 38, 5.0f);
                break;
            default:  // Style texture
                switch (style) {
                    case 1:   // Funk: cowbell 8ths + conga pops
                        if (c.q % 2 == 0) hit (56, c.q == 0 ? 58 : 74);
                        if (t >= 1 && (s == 7 || s == 15)) hit (63, 78);
                        if (t == 2) hit (70, 40, 5.0f);
                        break;
                    case 2:   // Blues: shaker on the shuffle grid, claves on 2 and 4
                        if (c.q == 0 || c.q == 3) hit (70, c.q == 0 ? 52 : 42, 6.0f);
                        if (t >= 1 && (s == 4 || s == 12)) hit (75, 66);
                        break;
                    case 3:   // Ballad: soft tambourine half notes, shaker only when busy
                        if (s == 0 || s == 8) hit (54, 48);
                        if (t == 2 && c.q % 2 == 0) hit (70, 36, 6.0f);
                        break;
                    case 4:   // Metal: tight tambourine 8ths, cowbell accent into the last beat when digging in
                        if (c.q % 2 == 0) hit (54, c.q == 0 ? 62 : 78);
                        if (t == 2 && s == 14) hit (56, 84);
                        break;
                    default:  // Rock: tambourine backbeat + shaker 8ths
                        if (s == 4 || s == 12) hit (54, t == 0 ? 64 : 84);
                        if (t >= 1 && c.q % 2 == 0) hit (70, 44, 5.0f);
                        break;
                }
                break;
        }
    }
    void bass (const StepCtx& c, int ci, Chair& ch) {
        const auto& tr = c.g->tiers[tierFor (ch)];
        const float lb = c.g->laidBackMs + bassOff * humanScale() + layback();
        auto offAll = [&] (float ms) { for (int i = 0; i < ch.nHeld; ++i) push (tm (c, ms), ci, false, ch.held[i], 1); ch.nHeld = 0; };
        if (muteBassForBassPlayer.load()) { if (ch.nHeld) offAll (lb); return; }
        if (playerIsBass.load()) {
            const bool hit = c.inBar == 0 || (c.inBar == 8 && tierFor (ch) > 0 && state != Breakdown) || (c.chordChange && c.q == 0);
            if (! hit) return;
            const int midi = bassNoteFor (c.inBar == 8 && ! c.chordChange ? '5' : 'R') + 12;
            offAll (lb - 3);
            push (tm (c, lb + jitterMs (2.5f)), ci, true, midi, humanVel (state == Breakdown ? 55 : 78));
            ch.held[0] = midi; ch.nHeld = 1; return;
        }
        char k = state == Breakdown ? (c.inBar == 0 ? 'R' : '_') : at (tr.bass, c.s);
        if (c.chordChange && (k == '_' || k == '-')) k = 'R';
        // Listening: kick-bass lock. When the kick hits a beat the bass pattern rests/holds
        // through, the bass answers on the root with the kick; in a fill's last beat the
        // bass plays one root at the fill start then leaves space.
        if (c.fillSpace) k = c.inBar == (c.fillKind >= 3 ? 8 : 12) ? 'R' : '-';
        else if (c.kickHit && c.q == 0 && (k == '_' || k == '-') && c.cont > 0.30f && state == Playing) k = 'R';
        else if (! c.kickHit && k == 'g' && c.thin > 0.55f) k = '-';
        auto off = [&] (float ms) { for (int i = 0; i < ch.nHeld; ++i) push (tm (c, ms), ci, false, ch.held[i], 1); ch.nHeld = 0; };
        if (k == '-') { off (lb - 8); return; }
        if (k == '_') return;
        const int midi = bassNoteFor (k) + (ch.role == 3 ? 12 : 0);
        int v = k == 'g' ? 45 : (c.q == 0 ? 100 : 86); if (state == Breakdown) v = 60;
        const bool metal = style == MetalStyle;   // locked to the kick: tight timing, accents follow the picking intensity
        if (metal && k != 'g' && state != Breakdown) v = (c.q == 0 ? 96 : 82) + (int) (20.0f * juce::jlimit (0.0f, 1.0f, fastInt));
        off (lb + (metal ? 0.0f : jitterMs (2)) - 3);
        pushPan (tm (c, (c.kickHit && c.q == 0 ? kickOff * humanScale() : lb) + jitterMs (metal ? 0.6f : 2.5f)), ci, true, midi, humanVel (contVel (c, v), metal ? 0.04f : 0.08f), 0.0f);
        if (k == 'g') push (tm (c, lb + 60), ci, false, midi, 1); else { ch.held[0] = midi; ch.nHeld = 1; }
    }
    std::string compPattern (int tierIdx) const { return groove (style).tiers[tierIdx].keys; }
    void comp (const StepCtx& c, int ci, Chair& ch) {
        const int ti = tierFor (ch);
        char k = state == Breakdown ? (c.inBar == 0 ? 'c' : '_') : at (compPattern (ti), c.s);
        if (c.chordChange && (k == '_' || k == '-') && state == Playing) k = 'c';
        if (c.fillSpace && state == Playing) k = '-';
        else if (k == 's' && roll (c.thin * 0.8f)) k = '-';
        const float lb = c.g->laidBackMs + 2.0f + compOff * humanScale() + layback() * 0.7f;
        auto off = [&] (float ms) { for (int i = 0; i < ch.nHeld; ++i) push (tm (c, ms), ci, false, ch.held[i], 1); ch.nHeld = 0; };
        if (k == '-') { off (lb - 10); return; }
        if (k == 'C' || k == 'c' || k == 's') {
            // 's' = short stab (authored in Grooves.h; previously unhandled, so stab patterns
            // silently held the previous chord): strike, then release ~110 ms later.
            off (lb - 4);
            const int base = k == 'C' ? 92 : k == 's' ? 84 : 62;
            for (int i = 0; i < ch.nVoices; ++i) {
                const float pan = ch.nVoices > 1 ? -0.35f + 0.7f * (float) i / (float) (ch.nVoices - 1) : 0.0f;
                pushPan (tm (c, lb + (float) i * (k == 's' ? 1.5f : 4.0f) + jitterMs (1.5f)), ci, true,
                         ch.voicing[i], humanVel (contVel (c, base - i * 3)), pan);
                if (k == 's') pushPan (tm (c, lb + 110.0f), ci, false, ch.voicing[i], 1, pan);
                else ch.held[ch.nHeld++] = ch.voicing[i];
            }
        } else if (k >= '1' && k <= '4' && ch.nVoices > 0) {
            off (lb + 30);
            const int note = ch.voicing[(k - '1') % ch.nVoices];
            pushPan (tm (c, lb + jitterMs (2)), ci, true, note, humanVel (contVel (c, 70)), 0.15f);
            ch.held[0] = note; ch.nHeld = 1;
        }
    }
    int bassNoteFor (char k) const {
        const int bassPc = bandChord.bass >= 0 ? bandChord.bass : bandChord.root;
        const auto& iv = chordIntervals (bandChord.type);
        int pc = bassPc;
        switch (k) {
            case '5': pc = bandChord.root + 7; break;
            case '3': pc = bandChord.root + (bandChord.type == Power || bandChord.type == Sus2 || bandChord.type == Sus4 ? 7 : iv[1]); break;
            case '7': pc = bandChord.root + ((bandChord.type == Dom7 || bandChord.type == Min7 || bandChord.minorish()) ? 10 : 9); break;
            default: break;
        }
        pc = ((pc % 12) + 12) % 12;
        const int rootMidi = 28 + (((bassPc - 4) % 12) + 12) % 12;      // E1..D#2
        if (k == 'R' || k == 'g') return rootMidi;
        if (k == '8') return rootMidi + 12;
        if (k == 'a') return rootMidi - 1 < 28 ? rootMidi + 11 : rootMidi - 1;
        return rootMidi + ((pc - rootMidi % 12) % 12 + 12) % 12;
    }
    void buildVoicing (Chair& ch) {
        if (! bandChord.valid()) { ch.nVoices = 0; return; }
        int pcs[6] {}; int n = 0;
        for (int i : chordIntervals (bandChord.type)) pcs[n++] = (bandChord.root + i) % 12;
        if (bandChord.type == Power) {
            // power chord from the player: keys pick the diatonic third from the key so the band sounds major or minor
            // (Metal keeps power chords as power chords: root + fifth + octave, no third)
            if (keyTonic >= 0 && style != MetalStyle) {
                static const bool majD[12] = { 1,0,1,0,1,1,0,1,0,1,0,1 }, minD[12] = { 1,0,1,1,0,1,0,1,1,0,1,0 };
                const int m3 = (bandChord.root + 3) % 12, d = ((m3 - keyTonic) % 12 + 12) % 12;
                pcs[n++] = (keyMinor ? minD[d] : majD[d]) ? m3 : (bandChord.root + 4) % 12;
            } else pcs[n++] = bandChord.root;
        }
        int lo = 52, hi = 74;
        if (ch.role == 3) { lo += 12; hi += 12; }
        int bestCost = 1 << 30; int best[6] {};
        for (int inv = 0; inv < n; ++inv)
            for (int base = lo; base <= lo + 10; ++base) {
                int v[6] {}; int prev = base - 1;
                for (int i = 0; i < n; ++i) { int pc = pcs[(i + inv) % n]; int m = prev + 1; while (m % 12 != pc) ++m; v[i] = m; prev = m; }
                if (v[n - 1] > hi) continue;
                int cost = std::abs (v[0] - (lo + 5)) / 2;
                for (int i = 0; i < n; ++i) cost += std::abs (v[i] - ch.prev[juce::jmin (i, ch.nPrev - 1)]);
                if (cost < bestCost) { bestCost = cost; std::copy (v, v + n, best); }
            }
        std::copy (best, best + n, ch.voicing); ch.nVoices = n; std::copy (best, best + n, ch.prev); ch.nPrev = n;
    }
};
} // namespace sj
