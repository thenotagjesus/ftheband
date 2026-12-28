// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#pragma once
#include <JuceHeader.h>
#include <algorithm>
#include <map>
#include <set>
#include "Music/Theory.h"

namespace sj {

enum class MidiMode { Exact = 0, Hybrid = 1, Guided = 2 };
enum class ChairSource { Midi = 0, Generative = 1, Off = 2 };

struct MidiTrackInfo {
    juce::String name;
    int index = 0, channel = -1, program = -1, noteCount = 0, minNote = 127, maxNote = 0;
    double firstSec = 0, lastSec = 0;
    int assignedChair = -1;   // ChairType value, -1 = Off
};

struct MidiEvent {
    double sec = 0; int64_t tick = 0;
    int track = 0, channel = 1;
    enum Kind { NoteOn, NoteOff, Controller, PitchBend, Program } kind = NoteOn;
    int note = 0, velocity = 0, controller = 0, value = 0;
    float bendSemis = 0;
};

struct MidiTempoPoint { int64_t tick = 0; double sec = 0, bpm = 120; };
struct MidiTimeSigPoint { int64_t tick = 0; int numerator = 4, denominator = 4; };
struct MidiChordPoint { double sec = 0; int bar = 1; ChordLabel chord; double bpm = 120; };

struct MidiSong {
    juce::String name, path;
    int format = 1, ticksPerQuarter = 480;
    double durationSec = 0;
    std::vector<MidiTrackInfo> tracks;
    std::vector<MidiEvent> events;              // sorted by sec (note-offs before note-ons at same time)
    std::vector<MidiTempoPoint> tempos;
    std::vector<MidiTimeSigPoint> timeSigs;
    std::vector<MidiChordPoint> chords;         // one per bar, for guided/hybrid generative chairs

    double bpmAt (double sec) const {
        double b = tempos.empty() ? 120.0 : tempos.front().bpm;
        for (auto& t : tempos) { if (t.sec <= sec) b = t.bpm; else break; }
        return b;
    }
    int barAt (double sec) const {
        int bar = 1;
        for (auto& c : chords) { if (c.sec <= sec) bar = c.bar; else break; }
        return bar;
    }
    ChordLabel chordAt (double sec) const {
        ChordLabel out;
        for (auto& c : chords) { if (c.sec <= sec) out = c.chord; else break; }
        return out;
    }
    std::pair<int,int> timeSigAtTick (int64_t tick) const {
        std::pair<int,int> ts { 4, 4 };
        for (auto& t : timeSigs) { if (t.tick <= tick) ts = { t.numerator, t.denominator }; else break; }
        return ts;
    }
};

inline int gmDrumFallback (int note) {
    // General MIDI percussion -> notes the named-drummer kits actually have
    // (36 kick, 37 side-stick, 38 snare, 41/43/45/47/48 toms, 42/44/46 hats, 49 crash, 51/53/59 ride/bell,
    //  54 tambourine, 56 cowbell, 60/61 bongo, 63/64 conga, 70 shaker, 75 claves where the pack has them).
    switch (note) {
        case 35: return 36;                    // acoustic bass drum
        case 39: return 39;                    // hand clap (Frankensnare CC0, borrowed into every kit)
        case 40: return 38;                    // electric snare
        case 43: return 43;                    // high floor tom (Rusty has it; Vintage sampler nearest-zone)
        case 47: return 47;                    // low-mid tom (Rusty)
        case 50: return 48;                    // high tom
        case 52: return 52;                    // china (Swirly CC0)
        case 55: return 55;                    // splash (Swirly/Virtuosity CC0)
        case 57: return 57;                    // crash 2 / sizzle (Virtuosity CC0)
        case 58: return 70;                    // vibraslap -> shaker
        case 59: return 59;                    // ride 2 (borrowed ride set)
        case 62: return 64; case 65: return 63; case 66: return 60;   // conga/timbale family
        case 67: return 75; case 68: return 75; // agogo -> claves
        case 69: return 70; case 73: return 70; case 74: return 70; case 82: return 70; // cabasa/guiro/shaker
        case 71: case 72: return 56;           // whistle -> cowbell
        case 76: case 77: return 75;           // wood blocks -> claves
        case 78: return 63; case 79: return 64;  // cuica
        case 80: return 56; case 81: return 51; // triangle -> cowbell / ride ping
        default: return note;
    }
}

inline int autoMapTrack (const MidiTrackInfo& t) {
    // ChairType: Drums0 Bass1 Keys2 Percussion3 ; -1 Off (guitar/DJ/Synth/organ/pad/strings = no chair)
    if (t.noteCount == 0) return -1;
    if (t.channel == 10) return 0;
    const auto n = t.name.toLowerCase();
    auto has = [&] (std::initializer_list<const char*> words) { for (auto* w : words) if (n.contains (w)) return true; return false; };
    if (has ({ "drum", "kit", "beat" })) return 0;
    if (has ({ "perc", "conga", "bongo", "shaker", "tambourine", "cowbell", "clave" })) return 3;
    if (has ({ "bass" })) return 1;
    if (has ({ "guitar", "gtr", "lead guitar", "solo guitar", "rhythm guitar" })) return -1;   // Mute my part / Off
    if (has ({ "dj", "scratch", "turntable" })) return -1;   // DJ chair removed
    if (has ({ "organ", "hammond", "string", "pad", "choir", "ensemble", "synth", "atmos", "lead", "arp", "sampler" })) return -1;   // Synth chair removed
    if (has ({ "piano", "keys", "key", "ep", "rhodes", "clav", "harpsichord", "vibes", "marimba" })) return 2;
    const int p = t.program;
    if (p >= 0) {
        if (p < 16) return 2;                               // piano / chromatic percussion
        if (p >= 16 && p < 24) return -1;                   // organ: no chair
        if (p >= 24 && p < 32) return -1;                   // guitar -> Shaun / Off
        if (p >= 32 && p < 40) return 1;                    // bass
        if (p >= 40 && p < 56) return -1;                   // strings / ensemble / choir: no chair
        if (p >= 56 && p < 80) return 2;                    // brass / reed / pipe -> Keys
        if (p >= 80 && p < 104) return -1;                  // synth lead/pad/effects: no chair
        if (p >= 104 && p < 112) return 2;                  // ethnic
        if (p >= 112 && p < 120) return 3;                  // percussive
        return -1;                                          // sound effects
    }
    const double avg = t.noteCount > 0 ? (t.minNote + t.maxNote) * 0.5 : 60;
    if (t.maxNote < 52 || avg < 50) return 1;
    return 2;
}

inline bool loadMidiSong (const juce::File& file, MidiSong& song, juce::String& error) {
    juce::MidiFile mf;
    auto in = file.createInputStream();
    if (in == nullptr) { error = "Cannot open " + file.getFullPathName(); return false; }
    if (! mf.readFrom (*in)) { error = "Not a readable Standard MIDI File: " + file.getFileName(); return false; }
    const int tpq = mf.getTimeFormat();
    if (tpq <= 0) { error = "SMPTE-division MIDI files are not supported yet (ticks-per-quarter files only)."; return false; }
    song = {};
    song.name = file.getFileNameWithoutExtension();
    song.path = file.getFullPathName();
    song.ticksPerQuarter = tpq;
    song.format = mf.getNumTracks() <= 1 ? 0 : 1;

    struct RawTempo { int64_t tick; double bpm; };
    std::vector<RawTempo> rawTempos;
    int64_t maxTick = 0;
    // First pass: tempo + time signature maps (any track; usually track 0).
    for (int ti = 0; ti < mf.getNumTracks(); ++ti) {
        const auto* seq = mf.getTrack (ti);
        if (seq == nullptr) continue;
        for (int i = 0; i < seq->getNumEvents(); ++i) {
            const auto& m = seq->getEventPointer (i)->message;
            const int64_t tick = (int64_t) std::llround (m.getTimeStamp());
            maxTick = juce::jmax (maxTick, tick);
            if (m.isTempoMetaEvent()) {
                const double spq = m.getTempoSecondsPerQuarterNote();
                if (spq > 0.01) rawTempos.push_back ({ tick, 60.0 / spq });
            } else if (m.isTimeSignatureMetaEvent()) {
                int num = 4, den = 4; m.getTimeSignatureInfo (num, den);
                song.timeSigs.push_back ({ tick, juce::jlimit (1, 32, num), juce::jlimit (1, 32, den) });
            }
        }
    }
    std::sort (rawTempos.begin(), rawTempos.end(), [] (auto& a, auto& b) { return a.tick < b.tick; });
    std::sort (song.timeSigs.begin(), song.timeSigs.end(), [] (auto& a, auto& b) { return a.tick < b.tick; });
    if (rawTempos.empty() || rawTempos.front().tick > 0) rawTempos.insert (rawTempos.begin(), { 0, 120.0 });
    // Dedupe same-tick tempos (last wins) and integrate tick->seconds.
    std::vector<RawTempo> tempos;
    for (auto& t : rawTempos) { if (! tempos.empty() && tempos.back().tick == t.tick) tempos.back() = t; else tempos.push_back (t); }
    double sec = 0; int64_t prevTick = tempos.front().tick;
    for (size_t i = 0; i < tempos.size(); ++i) {
        if (i > 0) sec += (double) (tempos[i].tick - prevTick) / tpq * 60.0 / tempos[i - 1].bpm;
        song.tempos.push_back ({ tempos[i].tick, sec, tempos[i].bpm });
        prevTick = tempos[i].tick;
    }
    auto tickToSec = [&] (int64_t tick) {
        double s = 0; int64_t pt = song.tempos.front().tick; double bpm = song.tempos.front().bpm;
        for (auto& t : song.tempos) {
            if (t.tick > tick) break;
            s = t.sec; pt = t.tick; bpm = t.bpm;
        }
        return s + (double) (tick - pt) / tpq * 60.0 / bpm;
    };

    // Second pass: tracks + events. Type 0 (one track, many channels) is split by channel so mapping works.
    std::map<std::pair<int,int>, int> type0Map;   // (track,channel) -> song track index
    auto trackFor = [&] (int ti, int channel, const juce::String& name) -> int {
        if (song.format == 0 && mf.getNumTracks() == 1) {
            auto key = std::make_pair (ti, channel);
            auto it = type0Map.find (key);
            if (it != type0Map.end()) return it->second;
            MidiTrackInfo t; t.index = (int) song.tracks.size(); t.channel = channel;
            t.name = name.isNotEmpty() ? name : (channel == 10 ? "Drums (ch 10)" : "Channel " + juce::String (channel));
            song.tracks.push_back (t); type0Map[key] = t.index; return t.index;
        }
        while ((int) song.tracks.size() <= ti) {
            MidiTrackInfo t; t.index = (int) song.tracks.size();
            t.name = "Track " + juce::String (t.index + 1);
            song.tracks.push_back (t);
        }
        return ti;
    };
    for (int ti = 0; ti < mf.getNumTracks(); ++ti) {
        const auto* seq = mf.getTrack (ti);
        if (seq == nullptr) continue;
        juce::String trackName;
        for (int i = 0; i < seq->getNumEvents(); ++i) {
            const auto& m = seq->getEventPointer (i)->message;
            if (m.isTrackNameEvent()) { trackName = m.getTextFromTextMetaEvent(); break; }
        }
        if (song.format == 1) { const int idx = trackFor (ti, -1, trackName);
            if (trackName.isNotEmpty()) song.tracks[(size_t) idx].name = trackName; }
        for (int i = 0; i < seq->getNumEvents(); ++i) {
            const auto& m = seq->getEventPointer (i)->message;
            const int64_t tick = (int64_t) std::llround (m.getTimeStamp());
            const double s = tickToSec (tick);
            const int ch = m.getChannel();
            if (m.isNoteOn() || m.isNoteOff()) {
                const bool on = m.isNoteOn() && m.getVelocity() > 0;
                const int idx = trackFor (ti, ch, trackName);
                auto& tr = song.tracks[(size_t) idx];
                if (tr.channel < 0) tr.channel = ch;
                if (on) { ++tr.noteCount; tr.minNote = juce::jmin (tr.minNote, m.getNoteNumber()); tr.maxNote = juce::jmax (tr.maxNote, m.getNoteNumber());
                          if (tr.noteCount == 1) tr.firstSec = s; tr.lastSec = s; }
                MidiEvent e; e.sec = s; e.tick = tick; e.track = idx; e.channel = ch;
                e.kind = on ? MidiEvent::NoteOn : MidiEvent::NoteOff;
                e.note = m.getNoteNumber(); e.velocity = on ? m.getVelocity() : 0;
                song.events.push_back (e);
            } else if (m.isController()) {
                const int idx = trackFor (ti, ch, trackName);
                MidiEvent e; e.sec = s; e.tick = tick; e.track = idx; e.channel = ch; e.kind = MidiEvent::Controller;
                e.controller = m.getControllerNumber(); e.value = m.getControllerValue();
                song.events.push_back (e);
            } else if (m.isPitchWheel()) {
                const int idx = trackFor (ti, ch, trackName);
                MidiEvent e; e.sec = s; e.tick = tick; e.track = idx; e.channel = ch; e.kind = MidiEvent::PitchBend;
                e.bendSemis = (float) ((m.getPitchWheelValue() - 8192) / 8192.0 * 2.0);   // GM default +-2 semis
                song.events.push_back (e);
            } else if (m.isProgramChange()) {
                const int idx = trackFor (ti, ch, trackName);
                auto& tr = song.tracks[(size_t) idx];
                if (tr.channel < 0) tr.channel = ch;
                if (tr.program < 0) tr.program = m.getProgramChangeNumber();
                MidiEvent e; e.sec = s; e.tick = tick; e.track = idx; e.channel = ch; e.kind = MidiEvent::Program;
                e.value = m.getProgramChangeNumber();
                song.events.push_back (e);
            }
        }
    }
    std::stable_sort (song.events.begin(), song.events.end(), [] (const MidiEvent& a, const MidiEvent& b) {
        if (std::abs (a.sec - b.sec) > 1e-9) return a.sec < b.sec;
        const int ra = a.kind == MidiEvent::NoteOff ? 0 : a.kind == MidiEvent::Controller ? 1 : 2;
        const int rb = b.kind == MidiEvent::NoteOff ? 0 : b.kind == MidiEvent::Controller ? 1 : 2;
        return ra < rb;
    });
    song.durationSec = tickToSec (maxTick);
    for (auto& e : song.events) song.durationSec = juce::jmax (song.durationSec, e.sec);
    for (auto& t : song.tracks) {
        if (t.noteCount == 0) { t.minNote = 0; t.maxNote = 0; }
        t.assignedChair = autoMapTrack (t);
    }
    if (song.events.empty()) { error = "MIDI file has no notes: " + file.getFileName(); return false; }

    // Chord timeline: one chord per bar from non-drum note durations (bass-weighted root).
    {
        // Bar boundaries in ticks from the time-signature map.
        std::vector<int64_t> barTicks { 0 };
        int64_t t = 0;
        while (t < maxTick + tpq * 4 && barTicks.size() < 4096) {
            auto ts = song.timeSigAtTick (t);
            const int64_t barLen = (int64_t) std::llround ((double) tpq * 4.0 * ts.first / ts.second);
            t += juce::jmax<int64_t> (tpq, barLen);
            barTicks.push_back (t);
        }
        // Note spans per track (for weighting), drums excluded.
        struct Span { double a, b; int note; };
        std::vector<Span> spans;
        std::map<std::tuple<int,int,int>, std::vector<double>> open;   // track,channel,note -> starts
        for (auto& e : song.events) {
            const bool drums = e.channel == 10 || (e.track >= 0 && e.track < (int) song.tracks.size() && song.tracks[(size_t) e.track].assignedChair == 0);
            if (drums) continue;
            auto key = std::make_tuple (e.track, e.channel, e.note);
            if (e.kind == MidiEvent::NoteOn) open[key].push_back (e.sec);
            else if (e.kind == MidiEvent::NoteOff && ! open[key].empty()) {
                spans.push_back ({ open[key].front(), juce::jmax (e.sec, open[key].front() + 0.05), e.note });
                open[key].erase (open[key].begin());
            }
        }
        for (auto& kv : open) for (double a : kv.second) spans.push_back ({ a, a + 0.5, std::get<2> (kv.first) });
        ChordLabel prev;
        for (size_t bi = 0; bi + 1 < barTicks.size(); ++bi) {
            const double a = tickToSec (barTicks[bi]), b = tickToSec (barTicks[bi + 1]);
            if (a > song.durationSec + 0.01) break;
            double pcW[12] = {}; double bassW[12] = {};
            for (auto& sp : spans) {
                const double ov = juce::jmin (b, sp.b) - juce::jmax (a, sp.a);
                if (ov <= 0) continue;
                pcW[sp.note % 12] += ov;
                if (sp.note < 55) bassW[sp.note % 12] += ov * 2.0;
            }
            double total = 0; for (double w : pcW) total += w;
            ChordLabel best = prev;
            if (total > 0.05) {
                double bestScore = -1e18;
                for (int root = 0; root < 12; ++root)
                    for (int type = 0; type < NumChordTypes; ++type) {
                        double score = bassW[root] * 1.5;
                        for (int pc = 0; pc < 12; ++pc)
                            score += chordContains (root, type, pc) ? pcW[pc] : -pcW[pc] * 0.7;
                        if (type == Power) score -= 0.15 * total;   // prefer a triad when the third is present
                        if (score > bestScore) { bestScore = score; best = { root, type, root, 0.8f }; }
                    }
                int bassPc = best.root; double bw = -1;
                for (int pc = 0; pc < 12; ++pc) if (bassW[pc] > bw) { bw = bassW[pc]; bassPc = pc; }
                if (bw > 0) best.bass = bassPc;
                prev = best;
            }
            song.chords.push_back ({ a, (int) bi + 1, best, song.bpmAt (a) });
        }
        if (song.chords.empty()) song.chords.push_back ({ 0, 1, {}, song.bpmAt (0) });
    }
    return true;
}

struct MidiTrackSettings {
    int chair = -1;          // ChairType or -1 Off
    bool mute = false, solo = false;
    float gain = 1.0f;
    int transpose = 0;
};

/** Immutable playback settings swapped into the audio thread (same pattern as BandConfig). */
struct MidiConfig {
    std::shared_ptr<const MidiSong> song;
    std::vector<MidiTrackSettings> tracks;
    MidiMode mode = MidiMode::Exact;
    std::array<ChairSource, 4> chairSource { ChairSource::Midi, ChairSource::Midi, ChairSource::Midi, ChairSource::Midi };
    bool loop = false, countIn = true;
    double tempoScale = 1.0;
    int transpose = 0;
};

} // namespace sj
