// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#pragma once
#include <set>
#include <JuceHeader.h>
#include <random>

namespace sj {
/** Multisample instrument: zones keyed by (root note, velocity centre), round-robin among zones sharing both,
    nearest-zone fallback with repitching (keytracked instruments), velocity-to-gain, choke groups and
    short release fades (no clicks on retrigger / note-off). Voices are pre-allocated; render is RT-safe. */
/** Common voice-engine interface for band chairs. All methods are RT-safe after prepare(). */
struct Instrument {
    virtual ~Instrument() = default;
    virtual void prepare (double sampleRate) = 0;
    /** pan: -1 left .. +1 right (equal-power in the stereo render; mono render folds down). */
    virtual void noteOn (int note, int velocity, int offset, float pan = 0.0f) = 0;
    virtual void noteOff (int note) = 0;
    virtual void allNotesOff (float seconds) = 0;
    virtual void render (float* out, int n) = 0;
    /** Stereo render: adds into outL/outR (caller clears). Default folds the mono render to both
        sides at -3 dB; Sampler/PolySynth override with true per-voice pan (+ room layer). */
    virtual void renderStereo (float* outL, float* outR, int n) {
        float scratch[512];
        for (int pos = 0; pos < n; pos += 512) {
            const int len = juce::jmin (512, n - pos);
            juce::FloatVectorOperations::clear (scratch, len);
            render (scratch, len);
            juce::FloatVectorOperations::addWithMultiply (outL + pos, scratch, 0.7071f, len);
            juce::FloatVectorOperations::addWithMultiply (outR + pos, scratch, 0.7071f, len);
        }
    }
    /** Room-layer send 0..1 (stereo render only; 0 = dry). */
    virtual void setRoomSend (float) {}
    // MIDI arrangement controls (default: unsupported instruments ignore them)
    virtual void setPitchBend (float /*semitones*/) {}
    virtual void setGain (float /*gain*/) {}
};

struct SampleZone { juce::AudioBuffer<float> data; int root = 60, vel = 64; bool keytrack = true; double sr = 44100; int group = 0; juce::String name; };
/** Immutable set of zones shared by any number of Sampler instances (owned by SampleLibrary). */
struct ZoneSet {
    // Shared zones: one loaded sample can belong to several sets (its own kit, a composite kit with
    // fallback articulations, the percussion set) without duplicating audio buffers.
    std::vector<std::shared_ptr<SampleZone>> zones; int numGroups = 0;
    std::map<const SampleZone*, int> groupOf;   // per-set RR group (a shared zone groups differently per set)
    void finalise() {   // assign round-robin groups: zones with identical (root, vel)
        std::map<std::pair<int,int>, int> g; groupOf.clear();
        for (auto& z : zones) { auto k = std::make_pair (z->root, z->vel); if (! g.count (k)) g[k] = (int) g.size(); z->group = g[k]; groupOf[z.get()] = g[k]; }
        numGroups = (int) g.size();
    }
    bool hasNote (int note) const { for (auto& z : zones) if (z->root == note) return true; return false; }
};

class Sampler : public Instrument {
public:
    using Zone = SampleZone;
    explicit Sampler (const ZoneSet* set = nullptr) { setZones (set); }
    void setZones (const ZoneSet* set) { zoneSet = set; rr.assign (set ? (size_t) set->numGroups + 1 : 1, 0); }
    bool empty() const { return zoneSet == nullptr || zoneSet->zones.empty(); }
    void prepare (double sampleRate) override { sr = sampleRate; for (auto& v : voices) v.active = false;
        roomL.assign ((size_t) juce::jmax (64, (int) (0.05 * sr)), 0.0f); roomR = roomL; roomPos = 0; roomLpL = roomLpR = 0; }
    float releaseSeconds = 0.08f;
    float gainTrim = 1.0f;
    float pitchBendSemis = 0, midiGain = 1.0f;
    void setPitchBend (float semis) override { pitchBendSemis = semis; }
    void setGain (float g) override { midiGain = juce::jlimit (0.0f, 2.0f, g); }
    std::function<int (int)> chokeGroup;   // note -> group (0 = none); new note kills same-group voices

    void noteOn (int note, int velocity, int offset, float pan = 0.0f) override {
        const Zone* z = pick (note, velocity); if (z == nullptr) return;
        if (chokeGroup) { const int g = chokeGroup (note); if (g != 0) for (auto& v : voices) if (v.active && v.group == g) v.release (sr, 0.02f); }
        Voice* v = nullptr;
        for (auto& c : voices) if (! c.active) { v = &c; break; }
        if (v == nullptr) { v = &voices[0]; for (auto& c : voices) if (c.age > v->age) v = &c; }   // steal oldest
        v->zone = z; v->note = note; v->pos = 0; v->active = true; v->releasing = false; v->age = 0; v->delay = offset;
        v->group = chokeGroup ? chokeGroup (note) : 0;
        v->inc = z->sr / sr * (z->keytrack ? std::pow (2.0, (note - z->root) / 12.0) : 1.0);
        const float vr = (float) velocity / (float) juce::jmax (1, z->vel);
        v->gain = gainTrim * std::pow ((float) velocity / 127.0f, 0.6f) * juce::jlimit (0.5f, 1.6f, std::pow (vr, 0.7f)) * 1.0f;
        v->env = 1.0f; v->relStep = 0;
        const float a = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::halfPi * 0.5f;
        v->gL = std::cos (a) * 1.4142f; v->gR = std::sin (a) * 1.4142f;
    }
    void noteOff (int note) override { for (auto& v : voices) if (v.active && v.note == note && ! v.releasing) v.release (sr, releaseSeconds); }
    void allNotesOff (float seconds) override { for (auto& v : voices) if (v.active) v.release (sr, seconds); }

    void setRoomSend (float send) override { roomSend = juce::jlimit (0.0f, 1.0f, send); }
    float roomSend = 0.18f;
    void render (float* out, int n) override { renderImpl (out, out, n, true); }
    void renderStereo (float* outL, float* outR, int n) override { renderImpl (outL, outR, n, false); }
private:
    /** Dry voices panned per note, plus a room layer: the dry stereo sum through two
        decorrelated one-pole-lowpassed delay taps (~11 ms L / ~17 ms R early reflections)
        at roomSend level. No reverb tail build-up, RT-safe, pre-allocated in prepare(). */
    void renderImpl (float* outL, float* outR, int n, bool mono) {
        float dryL[512], dryR[512];
        for (int base = 0; base < n; base += 512) {
            const int len = juce::jmin (512, n - base);
            juce::FloatVectorOperations::clear (dryL, len); juce::FloatVectorOperations::clear (dryR, len);
            for (auto& v : voices) {
                if (! v.active) continue;
                const float* d = v.zone->data.getReadPointer (0); const int zlen = v.zone->data.getNumSamples();
                int i = 0;
                if (v.delay > 0) { const int skip = juce::jmin (len, v.delay); v.delay -= skip; i = skip; if (i >= len) continue; }
                for (; i < len; ++i) {
                    const int p = (int) v.pos; if (p + 1 >= zlen) { v.active = false; break; }
                    const float fr = (float) (v.pos - p);
                    float smp = d[p] + fr * (d[p + 1] - d[p]);
                    const float fade = v.pos < 72 ? (float) v.pos / 72.0f : 1.0f;
                    const float g = smp * v.gain * v.env * fade * midiGain;
                    dryL[i] += g * v.gL; dryR[i] += g * v.gR;
                    v.pos += v.inc * std::pow (2.0, pitchBendSemis / 12.0);
                    if (v.releasing) { v.env -= v.relStep; if (v.env <= 0) { v.active = false; break; } }
                }
                v.age += len;
            }
            const int roomLen = (int) roomL.size();
            const int tapL = juce::jlimit (1, juce::jmax (1, roomLen - 1), (int) (0.011 * sr));
            const int tapR = juce::jlimit (1, juce::jmax (1, roomLen - 1), (int) (0.017 * sr));
            for (int i = 0; i < len; ++i) {
                float wetL = 0, wetR = 0;
                if (roomSend > 0.001f && roomLen > 2) {
                    roomL[(size_t) roomPos] = dryL[i]; roomR[(size_t) roomPos] = dryR[i];
                    roomLpL += 0.35f * (roomL[(size_t) ((roomPos - tapL + roomLen) % roomLen)] - roomLpL);
                    roomLpR += 0.35f * (roomR[(size_t) ((roomPos - tapR + roomLen) % roomLen)] - roomLpR);
                    wetL = roomLpL * roomSend; wetR = roomLpR * roomSend;
                    roomPos = (roomPos + 1) % roomLen;
                }
                if (mono) outL[base + i] += (dryL[i] + dryR[i]) * 0.5f + (wetL + wetR) * 0.5f;
                else { outL[base + i] += dryL[i] + wetL; outR[base + i] += dryR[i] + wetR; }
            }
        }
    }
    std::vector<float> roomL, roomR; int roomPos = 0; float roomLpL = 0, roomLpR = 0;
    struct Voice {
        const Zone* zone = nullptr; int note = 0, delay = 0, group = 0; double pos = 0, inc = 1; float gain = 1, env = 1, relStep = 0, gL = 1, gR = 1;
        bool active = false, releasing = false; int64_t age = 0;
        void release (double sr, float s) { if (releasing) return; releasing = true; relStep = 1.0f / juce::jmax (1.0f, (float) (s * sr)); }
    };
    std::array<Voice, 48> voices;
    const ZoneSet* zoneSet = nullptr; std::vector<int> rr;
    double sr = 48000;

    const Zone* pick (int note, int vel) {
        if (empty()) return nullptr;
        // nearest note first (exact for drums), then nearest velocity layer; round robin within the chosen group
        float best = 1e9f; const Zone* first = nullptr;
        for (auto& z : zoneSet->zones) {
            if (! z->keytrack && z->root != note) continue;
            const float sc = (float) std::abs (z->root - note) * 40.0f + (float) std::abs (z->vel - vel);
            if (sc < best - 0.01f) { best = sc; first = z.get(); }
        }
        if (first == nullptr) return nullptr;
        auto git = zoneSet->groupOf.find (first); const int grp = git != zoneSet->groupOf.end() ? git->second : first->group;
        int count = 0; for (auto& z : zoneSet->zones) { auto it = zoneSet->groupOf.find (z.get()); if ((it != zoneSet->groupOf.end() ? it->second : z->group) == grp) ++count; }
        int idx = rr[(size_t) grp]++ % count;
        for (auto& z : zoneSet->zones) { auto it = zoneSet->groupOf.find (z.get()); if ((it != zoneSet->groupOf.end() ? it->second : z->group) == grp && idx-- == 0) return z.get(); }
        return first;
    }
};


/** Loads the sounds in three layers, each on its own so a missing or broken layer never costs the others:
      1. the bundled base set: <samples>/samples.map (dest|note|vel|keytrack[|set]);
      2. the bundled catalog packs shipped with the app: <samples>/packs/<id>/pack.map (+ pack.json for credits), exactly the
         layout a downloaded pack has under userSamplesDir(), so no download is needed on first run;
      3. the per-user downloaded packs (userSamplesDir()/samples.map, paths "<pack>/drums/x.wav" relative to that folder).
         A user copy of a pack that is also bundled is skipped (never loaded twice).
    <samples> is the first search path that has a samples.map or a packs folder: $FTHEBAND_SAMPLES, then "samples" next to
    FtheBand.exe (what the release zip ships), then its parent folder, then the build-time default.
    load() does file I/O only (no shared state): safe to run on a background thread, then hand the finished
    library to AudioEngine::installLibrary() on the message thread. */
struct SampleLibrary {
    ZoneSet drums, bass, keys; juce::File folder;
    /** Named drum kits, split by source pack (no more hybrid kit alternating hits between packs):
        drumKits = raw zones per source ("vintage" = bundled Gogodze base, "rusty" = Big Rusty pack,
        "percussion" = VCSL hand percussion, any other drum pack under its pack id);
        kitSets = playable composite per kit id: the kit's own zones plus ONLY the articulations it
        lacks, borrowed from the other main kit (Vintage borrows Big Rusty's ride 51; Rusty borrows
        Vintage pedal-hat/toms 44/41/45/48). percussionSet = VCSL + Vintage side-stick/pedal/low-tom. */
    std::map<juce::String, std::unique_ptr<ZoneSet>> drumKits, kitSets;
    ZoneSet percussionSet;
    const ZoneSet* drumKitFor (const juce::String& kitId) const {
        auto it = kitSets.find (kitId); if (it != kitSets.end() && ! it->second->zones.empty()) return it->second.get();
        auto raw = drumKits.find (kitId); if (raw != drumKits.end() && ! raw->second->zones.empty()) return raw->second.get();
        return drums.zones.empty() ? nullptr : &drums;
    }
    const ZoneSet* percussionZones() const { return percussionSet.zones.empty() ? (drums.zones.empty() ? nullptr : &drums) : &percussionSet; }
    juce::StringArray drumKitIds() const { juce::StringArray ids; for (auto& kv : kitSets) if (! kv.second->zones.empty()) ids.add (kv.first); return ids; } int loaded = 0, loadedUser = 0, loadedBase = 0, loadedBundledPacks = 0;
    juce::StringArray bundledPackIds;
    /** Per-user download root: <userApplicationData>/Ftheband/samples (one sub-folder per pack). */
    static juce::File userSamplesDir() {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Ftheband").getChildFile ("samples");
    }
    static juce::Array<juce::File> searchPaths() {
        juce::Array<juce::File> p;
        auto env = juce::SystemStats::getEnvironmentVariable ("FTHEBAND_SAMPLES", {});
        if (env.isEmpty()) env = juce::SystemStats::getEnvironmentVariable ("SESSIONJAM_SAMPLES", {});   // legacy name
        if (env.isNotEmpty()) p.add (juce::File (env));
        auto exeDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
        p.add (exeDir.getChildFile ("samples"));
        p.add (exeDir.getParentDirectory().getChildFile ("samples"));
       #ifdef FTHEBAND_SAMPLES_DIR
        p.add (juce::File (FTHEBAND_SAMPLES_DIR));
       #endif
        return p;
    }
    /** The bundled samples folder (see above), or an empty File when there is none. */
    static juce::File bundledRoot() {
        for (auto& f : searchPaths()) if (f.getChildFile ("samples.map").existsAsFile() || f.getChildFile ("packs").isDirectory()) return f;
        return {};
    }
    /** Ids of the catalog packs shipped in <samples>/packs (a folder with a pack.map). Sorted. */
    static juce::StringArray bundledPackIdList() {
        juce::StringArray ids; auto root = bundledRoot();
        if (root == juce::File()) return ids;
        for (auto& d : root.getChildFile ("packs").findChildFiles (juce::File::findDirectories, false))
            if (d.getChildFile ("pack.map").existsAsFile()) ids.add (d.getFileName());
        ids.sort (true);
        return ids;
    }
    /** "drums/x.wav" or "<pack>/drums/x.wav" -> its ZoneSet (default keys). */
    ZoneSet& setFor (const juce::String& rel) {
        auto parts = juce::StringArray::fromTokens (rel.replaceCharacter ('\\', '/'), "/", "");
        for (int i = 0; i < parts.size() - 1 && i < 2; ++i) {
            if (parts[i] == "drums") return drums;
            if (parts[i] == "bass")  return bass;
            if (parts[i] == "keys")  return keys;
        }
        return keys;
    }
    /** One map line = dest|note|vel|keytrack[|set]; the file is dir/<prefix><dest>. Lines of skipIds' packs are ignored. */
    int loadLines (const juce::File& dir, const juce::StringArray& lines, const juce::String& prefix, juce::AudioFormatManager& fm,
                   const juce::StringArray& skipIds = {}, const juce::String& sourceId = {}) {
        int n = 0;
        for (auto& l : lines) {
            auto t = juce::StringArray::fromTokens (l, "|", ""); if (t.size() < 4 || l.startsWith ("#")) continue;
            const auto rel = prefix + t[0];
            if (skipIds.size() > 0 && skipIds.contains (rel.replaceCharacter ('\\', '/').upToFirstOccurrenceOf ("/", false, false))) continue;
            auto file = dir.getChildFile (rel);
            if (! file.isAChildOf (dir)) continue;   // no "../" escapes from a downloaded map
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
            if (r == nullptr || r->lengthInSamples <= 1) continue;
            auto z = std::make_unique<SampleZone>();
            const int len = (int) std::min<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 6));
            z->data.setSize (1, len + 1); z->data.clear();
            juce::AudioBuffer<float> tmp ((int) r->numChannels, len); r->read (&tmp, 0, len, 0, true, true);
            for (int c = 0; c < tmp.getNumChannels(); ++c) z->data.addFrom (0, 0, tmp, c, 0, len, 1.0f / (float) tmp.getNumChannels());
            z->root = juce::jlimit (0, 127, t[1].getIntValue()); z->vel = juce::jlimit (1, 127, t[2].getIntValue());
            z->keytrack = t[3].getIntValue() != 0; z->sr = r->sampleRate;
            // trim leading silence (keeps hits on the grid)
            const float* d = z->data.getReadPointer (0); int s0 = 0; while (s0 < len - 1 && std::abs (d[s0]) < 0.003f) ++s0;
            s0 = juce::jmax (0, s0 - 16);
            if (s0 > 0) { juce::AudioBuffer<float> b (1, len + 1 - s0); b.copyFrom (0, 0, z->data, 0, s0, len + 1 - s0); z->data = std::move (b); }
            auto& dst = t.size() >= 5 && t[4] == "drums" ? drums : t.size() >= 5 && t[4] == "bass" ? bass
                      : t.size() >= 5 && t[4] == "keys" ? keys : setFor (rel);   // 5th field = chair set (packs)
            std::shared_ptr<SampleZone> zone (std::move (z));
            dst.zones.push_back (zone);
            if (&dst == &drums) {   // also file it under its own kit, split by source pack
                juce::String src = sourceId;
                if (src.isEmpty()) { auto parts = juce::StringArray::fromTokens (rel.replaceCharacter ('\\', '/'), "/", "");
                    if (parts.size() >= 2 && parts[0] != "drums" && parts[0] != "bass" && parts[0] != "keys") src = parts[0]; }
                const juce::String kit = src == "base" || src.isEmpty() ? "vintage"
                                       : src == "karoryfer-big-rusty-drums" ? "rusty"
                                       : src == "karoryfer-swirly-drums" ? "swirly"
                                       : src == "karoryfer-frankensnare-claps" ? "claps"
                                       : src == "virtuosity-drums-jazz" ? "jazz"
                                       : src == "vcsl-hand-percussion" ? "percussion" : src;
                auto& slot = drumKits[kit]; if (slot == nullptr) slot = std::make_unique<ZoneSet>();
                slot->zones.push_back (zone);
            }
            ++n;
        }
        return n;
    }
    int loadMap (const juce::File& dir, juce::AudioFormatManager& fm, const juce::StringArray& skipIds = {}, const juce::String& sourceId = {}) {
        juce::StringArray lines; dir.getChildFile ("samples.map").readLines (lines);
        return loadLines (dir, lines, {}, fm, skipIds, sourceId);
    }
    /** Build playable composite kits + percussion set from the raw per-pack kits (see drumKits note). */
    void buildKitSets() {
        auto raw = [this] (const juce::String& id) -> ZoneSet* { auto it = drumKits.find (id);
            return it != drumKits.end() && ! it->second->zones.empty() ? it->second.get() : nullptr; };
        auto composite = [this, &raw] (const juce::String& id, const juce::String& primary, const juce::String& fallback,
                                       std::initializer_list<int> fallbackNotes) {
            auto set = std::make_unique<ZoneSet>();
            if (auto* p = raw (primary)) for (auto& z : p->zones) set->zones.push_back (z);
            if (auto* fb = raw (fallback)) {
                auto* prim = raw (primary);
                for (auto& z : fb->zones) {
                    bool wanted = false; for (int n : fallbackNotes) wanted |= z->root == n;
                    if (wanted && (prim == nullptr || ! prim->hasNote (z->root))) set->zones.push_back (z);   // all RR/vel layers of a missing articulation
                }
            }
            if (set->zones.empty()) if (auto* fb = raw (fallback)) for (auto& z : fb->zones) set->zones.push_back (z);
            if (! set->zones.empty()) kitSets[id] = std::move (set);
        };
        composite ("vintage", "vintage", "rusty", { 51, 53, 59 });            // Vintage + Big Rusty ride/bell
        composite ("rusty", "rusty", "vintage", { 44, 41, 45, 48 });          // Rusty + Vintage pedal-hat/toms
        composite ("swirly", "swirly", "vintage", { 36, 37, 41, 45, 48 });    // brushed kit, core gaps from Vintage
        composite ("jazz", "jazz", "vintage", { 37, 41, 45, 48 });            // Virtuosity jazz, core gaps from Vintage
        for (auto& kv : drumKits)   // any other installed drum pack is its own kit, core notes filled from Vintage
            if (kv.first != "vintage" && kv.first != "rusty" && kv.first != "swirly" && kv.first != "jazz"
                && kv.first != "claps" && kv.first != "percussion" && ! kv.second->zones.empty())
                composite (kv.first, kv.first, "vintage", { 36, 37, 38, 41, 42, 44, 45, 46, 48, 49 });
        // Missing-articulation borrowing into EVERY playable kit (only notes the kit lacks, so kit
        // separation / round-robin behaviour is preserved): clap 39, china 52, splash 55,
        // crash2/sizzle 57, flat ride 59.
        for (auto& kv : kitSets) {
            auto borrow = [&] (const char* from, std::initializer_list<int> notes) {
                std::set<int> lacks; for (int n : notes) if (! kv.second->hasNote (n)) lacks.insert (n);
                if (auto* srcSet = raw (from)) for (auto& z : srcSet->zones)
                    if (lacks.count (z->root)) kv.second->zones.push_back (z);   // all layers of a missing note
            };
            borrow ("claps", { 39 }); borrow ("swirly", { 52, 55 }); borrow ("jazz", { 55, 57, 59 });
        }
        if (auto* p = raw ("percussion")) for (auto& z : p->zones) percussionSet.zones.push_back (z);
        if (auto* v = raw ("vintage")) for (auto& z : v->zones)
            if (z->root == 37 || z->root == 44 || z->root == 41) percussionSet.zones.push_back (z);
        if (auto* cl = raw ("claps")) { const bool lacks39 = ! percussionSet.hasNote (39);
            for (auto& z : cl->zones) if (z->root == 39 && lacks39) percussionSet.zones.push_back (z); }
    }
    bool load (bool includeUserPacks = true) {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        folder = bundledRoot();
        if (folder != juce::File()) {
            if (folder.getChildFile ("samples.map").existsAsFile()) loadedBase = loadMap (folder, fm, {}, "base");
            const auto packsDir = folder.getChildFile ("packs");
            for (auto& id : bundledPackIdList()) {   // sorted: the same order on every run
                juce::StringArray lines; packsDir.getChildFile (id).getChildFile ("pack.map").readLines (lines);
                bundledPackIds.add (id);
                loadedBundledPacks += loadLines (packsDir, lines, id + "/", fm, {}, id);
            }
            loaded += loadedBase + loadedBundledPacks;
        }
        if (includeUserPacks && userSamplesDir().getChildFile ("samples.map").existsAsFile()) {
            loadedUser = loadMap (userSamplesDir(), fm, bundledPackIds); loaded += loadedUser;
        }
        buildKitSets();
        for (auto* s : { &drums, &bass, &keys, &percussionSet }) s->finalise();
        for (auto& kv : drumKits) kv.second->finalise();
        for (auto& kv : kitSets) kv.second->finalise();
        return loaded > 0;
    }
};
} // namespace sj
