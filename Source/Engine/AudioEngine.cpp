// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#include "Engine/AudioEngine.h"

namespace sj {
static constexpr int NumFixedChannels = 3;   // GuitarDI (mono) + GuitarFX L/R (wet stereo)

AudioEngine::AudioEngine() : juce::Thread ("Analysis")
{
    fifoBuf.resize ((size_t) fifo.getTotalSize());
    buses.setSize (NumBuses, MaxChunk); recTap.setSize (NumBuses, MaxChunk);
    for (auto& m : chairMidi) m.ensureSize (8192);
    for (auto& d : stemDelay) d.prepare (MaxChunk);
    for (int i = 0; i < MaxChairs; ++i) { chairGain[(size_t) i] = 0.8f; chairMute[(size_t) i] = false; chairSolo[(size_t) i] = false; }
    library = std::make_shared<SampleLibrary>(); library->load();
    band.prepare (sampleRate.load());
    // First-run demo lineup: Drums, Bass, Keys/EP, Percussion.
    setChairs ({ { ChairType::Drums, 0, 0.9f }, { ChairType::Bass, 0, 0.95f }, { ChairType::Keys, 0, 0.6f },
                 { ChairType::Percussion, 0, 0.5f } });
    tracker.setInstrument ((InputInstrument) instrument.load()); tracker.prepare (sampleRate.load());
    startThread (juce::Thread::Priority::high);
}
AudioEngine::~AudioEngine() { stopThread (2000); }

// ------------------------------------------------------------------------------------------------ band chairs
std::unique_ptr<BandConfig> AudioEngine::makeConfig (const std::vector<ChairSpec>& specs)
{
    auto cfg = std::make_unique<BandConfig>(); auto names = chairTypeNames();
    for (size_t i = 0; i < specs.size() && i < (size_t) MaxChairs; ++i) {
        auto c = std::make_unique<Chair>(); c->type = specs[i].type; c->role = specs[i].role; c->name = names[(int) specs[i].type];
        c->inst = makeInstrument (specs[i].type, library.get(), drummerById (drummerId).kit);
        c->gain = chairGain[i].load(); c->mute = chairMute[i].load(); c->solo = chairSolo[i].load();
        cfg->chairs.push_back (std::move (c));
    }
    return cfg;
}
void AudioEngine::setChairs (const std::vector<ChairSpec>& specs)
{
    { const juce::ScopedLock sl (chairLock); chairs = specs; if (chairs.size() > (size_t) MaxChairs) chairs.resize ((size_t) MaxChairs); }
    for (size_t i = 0; i < specs.size() && i < (size_t) MaxChairs; ++i) { chairGain[i] = specs[i].gain; chairMute[i] = specs[i].mute; chairSolo[i] = specs[i].solo; }
    rebuildBand();
}
std::vector<ChairSpec> AudioEngine::getChairs() const
{
    const juce::ScopedLock sl (chairLock); auto c = chairs;
    for (size_t i = 0; i < c.size(); ++i) { c[i].gain = chairGain[i].load(); c[i].mute = chairMute[i].load(); c[i].solo = chairSolo[i].load(); }
    return c;
}
void AudioEngine::rebuildBand()
{
    std::vector<ChairSpec> c; { const juce::ScopedLock sl (chairLock); c = chairs; }
    // The audio thread swaps the config in on its next block and retires the old one; retry while a swap is in flight.
    for (int attempt = 0; attempt < 50; ++attempt) {
        if (band.submit (makeConfig (c))) return;
        juce::Thread::sleep (10);
    }
    jassertfalse;   // audio thread not running: the next device start installs the chairs with setConfigNow()
}
void AudioEngine::installLibrary (std::shared_ptr<SampleLibrary> lib)
{
    if (lib == nullptr) return;
    oldLibraries.push_back (library); library = std::move (lib); libraryIdleTicks = 0;
    rebuildBand();
}
void AudioEngine::collectLibraries()
{
    if (oldLibraries.empty()) return;
    if (! band.swapIdle()) { libraryIdleTicks = 0; return; }
    if (++libraryIdleTicks >= 2) oldLibraries.clear();   // the running config was built from `library`
}
std::vector<StemRecorder::StemSpec> AudioEngine::stemSpecs() const
{
    std::vector<StemRecorder::StemSpec> s { { "GuitarDI", 1 }, { "GuitarFX", 2 } };
    auto names = chairTypeNames();
    std::map<int, int> seen;
    for (auto& c : getChairs()) { auto n = names[(int) c.type].replaceCharacters ("/ ", "--");
        const int k = ++seen[(int) c.type]; s.push_back ({ k > 1 ? n + juce::String (k) : n, 2 }); }
    if (micActive.load()) s.push_back ({ "Mic", 1 });
    return s;
}
juce::StringArray AudioEngine::stemNames() const
{
    juce::StringArray s; for (auto& sp : stemSpecs()) s.add (sp.name); return s;
}
bool AudioEngine::loadMidiFile (const juce::File& f)
{
    auto song = std::make_shared<MidiSong>();
    juce::String err;
    if (! loadMidiSong (f, *song, err)) { midiError = err; return false; }
    midiError.clear();
    midiSong = song;
    midiSettings.song = song;
    midiSettings.tracks.clear();
    for (auto& t : song->tracks) { MidiTrackSettings ts; ts.chair = t.assignedChair; midiSettings.tracks.push_back (ts); }
    // Ensure every assigned chair type exists (preserve Shaun's existing chairs/gains; append missing, max 4).
    auto specs = getChairs();
    for (auto& t : song->tracks) {
        if (t.assignedChair < 0 || specs.size() >= (size_t) MaxChairs) continue;
        if (std::none_of (specs.begin(), specs.end(), [&] (const ChairSpec& c) { return (int) c.type == t.assignedChair; })) {
            const float g = t.assignedChair == 0 ? 0.9f : t.assignedChair == 1 ? 0.95f : t.assignedChair == 3 ? 0.5f : 0.6f;
            specs.push_back ({ (ChairType) t.assignedChair, 0, g, false, false });
        }
    }
    setChairs (specs);
    submitMidiSettings();
    band.midiStop();
    return true;
}
void AudioEngine::submitMidiSettings()
{
    if (midiSong == nullptr) return;
    midiSettings.song = midiSong;
    for (int attempt = 0; attempt < 50; ++attempt) {
        if (band.submitMidiConfig (std::make_unique<MidiConfig> (midiSettings))) return;
        juce::Thread::sleep (10); band.collectGarbage();
    }
}
bool AudioEngine::startRecording (const juce::File& folder)
{
    const auto specs = stemSpecs();
    recordMic.store (micActive.load());    // fixed for the whole take (stem count must not change mid-take)
    return recorder.start (folder, specs, getSampleRate());
}

// ------------------------------------------------------------------------------------------------ latency compensation
void AudioEngine::setLatencyPaths (int outLatency, int guitarIn, int micIn)
{
    outLatSmp = juce::jmax (0, outLatency); guitarInSmp = juce::jmax (0, guitarIn); micInSmp = juce::jmax (0, micIn);
    updateStemDelays();
}
/** Recorder-tap delays, all relative to "when it was played":
      GuitarFX has the insert latency L baked in; DI gets L so it lines up with FX.
      Band stems: what the band played at t reached the player at t + out, and the player's answer reached us
      out + in later: delay them by L + RT (RT = out + guitar input path + trim).
      Mic: its own input path; whichever input is faster is delayed to the slower one (P = max of the two). */
void AudioEngine::updateStemDelays()
{
    const int L = plugins.getTotalLatencySamples();
    const int g = guitarInSmp.load(), mIn = micActive.load() ? micInSmp.load() : g, P = juce::jmax (g, mIn);
    const int rt = juce::jmax (0, outLatSmp.load() + g + latencyTrimSamples.load());
    stemDelay[0].setDelay (L + (P - g));
    stemDelay[FxL].setDelay (P - g); stemDelay[FxR].setDelay (P - g);
    for (int c = 0; c < MaxChairs; ++c) {
        stemDelay[(size_t) chairBusL (c)].setDelay (L + rt + (P - g));
        stemDelay[(size_t) chairBusL (c) + 1].setDelay (L + rt + (P - g));
    }
    stemDelay[(size_t) MicBus].setDelay (L + (P - mIn));
    appliedPdcSamples = L; appliedRtSamples = rt; appliedMicSkew = mIn - g; followerRt = rt;
}

// ------------------------------------------------------------------------------------------------ session control
void AudioEngine::startSession() { stopRequest = false; bandStartReq = startMode.load() == 1; learnRequest = true; sessionRequest.fetch_add (1); }
void AudioEngine::stopSession()  { stopRequest = true; bandStartReq = false; band.requestStop(); }
void AudioEngine::learnNoiseNow() { learnRequest = true; }

// ------------------------------------------------------------------------------------------------ device
void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* dev)
{
    prepareOffline (dev->getCurrentSampleRate(), dev->getCurrentBufferSizeSamples());
}
void AudioEngine::prepareOffline (double sr, int bs)
{
    sampleRate = sr; blockSize = bs;
    buses.setSize (NumBuses, MaxChunk, false, true, true); recTap.setSize (NumBuses, MaxChunk, false, true, true);
    plugins.prepare (sampleRate.load(), MaxChunk);    // the chain only ever sees MaxChunk-sized pieces (no extra block of delay)
    updateStemDelays();
    band.collectGarbage();
    band.prepare (sampleRate.load());
    { std::vector<ChairSpec> c; { const juce::ScopedLock sl (chairLock); c = chairs; } band.setConfigNow (makeConfig (c)); }
    sessionRequest.fetch_add (1);                    // fresh session clock for the new device (tracker re-prepared at the new rate)
}
void AudioEngine::audioDeviceStopped() { recorder.stop(); plugins.release(); }

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                    int n, const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals nd;
    const int64_t t0 = juce::Time::getHighResolutionTicks();
    const double tps = (double) juce::Time::getHighResolutionTicksPerSecond();
    const double budget = n / juce::jmax (1.0, sampleRate.load());          // seconds of audio this callback must deliver
    if (lastCbTicks != 0 && cbCount.load (std::memory_order_relaxed) > 50 && (double) (t0 - lastCbTicks) / tps > 1.8 * budget)
        cbGaps.fetch_add (1);                                               // driver called us late / skipped a period
    lastCbTicks = t0;
    const float* input = (numIn > 0) ? in[0] : nullptr;
    float* outs[2] = { numOut > 0 ? out[0] : nullptr, numOut > 1 ? out[1] : nullptr };
    for (int c = 2; c < numOut; ++c) if (out[c]) juce::FloatVectorOperations::clear (out[c], n);
    inPull.store (true);                                    // Dekker handshake with setSplitInputActive (false)
    const bool split = splitActive.load(), mic = micActive.load();
    for (int pos = 0; pos < n; pos += MaxChunk) {           // any device block size: process in pre-sized chunks
        const int len = juce::jmin (MaxChunk, n - pos);
        float* o[2] = { outs[0] ? outs[0] + pos : nullptr, outs[1] ? outs[1] + pos : nullptr };
        if (mic) driftMic.pull (micBuf.data(), len);
        if (split) { driftIn.pull (splitBuf.data(), len); processChunk (splitBuf.data(), mic ? micBuf.data() : nullptr, o, 2, len); }
        else processChunk (input ? input + pos : nullptr, mic ? micBuf.data() : nullptr, o, 2, len);
    }
    inPull.store (false);
    const double dur = (double) (juce::Time::getHighResolutionTicks() - t0) / tps;
    cbCount.fetch_add (1);
    if (dur > 0.7 * budget) cbLate.fetch_add (1);                           // >70 % of the period: the driver's own work will push it over
    const int us = (int) (dur * 1e6); if (us > cbMaxUs.load()) cbMaxUs.store (us);
    cbBudgetUs.store ((int) (budget * 1e6));
}

void AudioEngine::processChunk (const float* in, const float* mic, float* const* out, int numOut, int n)
{
    // ---- session (re)start: band clock and analysis stream restart on the same sample
    const uint32_t req = sessionRequest.load();
    if (req != sessionApplied) {
        sessionApplied = req; sessionClock = 0; follower = {}; seenLock = 0;
        band.reset(); band.bpm = fallbackBpm.load();
        sessionStartAt.store (fifoWritten.load()); sessionStartGen.store (req);
    }
    buses.clear (0, n);
    float* di = buses.getWritePointer (0);
    float* fxL = buses.getWritePointer (FxL); float* fxR = buses.getWritePointer (FxR);
    float* fx = fxL;   // mono view for level/auto-level maths below
    if (in != nullptr) juce::FloatVectorOperations::copy (di, in, n);

    float peak = 0, sumSq = 0;
    for (int i = 0; i < n; ++i) { const float x = di[i]; peak = juce::jmax (peak, std::abs (x)); sumSq += x * x; fxL[i] = x; fxR[i] = x; }
    inputPeak = juce::jmax (peak, inputPeak.load() * 0.95f); inputRms = std::sqrt (sumSq / (float) juce::jmax (1, n));
    // Guitar chair: both VST slots, stereo. GuitarFX stem (below) is this wet signal;
    // GuitarDI stays dry. This is the processed-guitar stem Shaun asked to keep.
    plugins.processChair (PluginChain::GuitarChair, fxL, fxR, n);

    // ---- feed the analysis thread: lock-free, no wake-up call (the analysis thread polls every 2 ms)
    if (fifo.getFreeSpace() >= n) {
        auto w = fifo.write (n);
        if (w.blockSize1 > 0) juce::FloatVectorOperations::copy (fifoBuf.data() + w.startIndex1, di, w.blockSize1);
        if (w.blockSize2 > 0) juce::FloatVectorOperations::copy (fifoBuf.data() + w.startIndex2, di + w.blockSize1, w.blockSize2);
        fifoWritten.fetch_add (n);
    } else analysisDropped.fetch_add (n);   // the whole block is skipped; the analysis clock notices via fifoWritten

    // ---- latest follower state; on a fresh count-in lock, re-phase the band so bar 1 lands on the next downbeat
    audioStatus.consume();
    const int64_t rtNow = followerRt.load (std::memory_order_relaxed);
    const auto& s = audioStatus.front();
    if (s.session == sessionApplied) {
        follower.chord = s.chord; follower.keyTonic = s.key.tonic; follower.keyMinor = s.key.minor; follower.intensity = s.intensity;
        follower.silent = s.silent; follower.countIn = s.countIn; follower.lastOnsetSample = s.lastOnset - rtNow; follower.lastActiveSample = s.lastActive - rtNow;   // input time -> when it was played
        const bool midiAuthority = band.midiLoaded.load() && band.midiPlayingNow.load();
        if (s.beatLocked && s.lockGeneration != seenLock && s.bpm > 0) {
            seenLock = s.lockGeneration;
            if (! midiAuthority) {   // guitar count-in lock only counts when no arrangement is in charge
                band.bpm = s.bpm;
                band.alignBeatTo (s.beatPhase - rtNow + (int64_t) std::llround (60.0 * sampleRate.load() / s.bpm), true);
            }
        } else if (s.beatLocked && s.bpm > 0 && followTempo.load() && ! midiAuthority) {
            // Continuous following: ease band BPM toward tracker (slew <= ~3%/s, no lurch) and
            // nudge grid phase toward player anchor (<=0.15 ms per 512-sample block).
            const double maxRatio = std::exp (0.03 * (double) n / sampleRate.load());
            band.bpm = juce::jlimit (band.bpm / maxRatio, band.bpm * maxRatio, s.bpm);
            band.nudgePhaseTo ((double) (s.beatPhase - rtNow), 0.02, 0.00015 * sampleRate.load());
        }
        followBpmNow = (float) band.bpm; followConfidence = (float) s.tempoConfidence;
    } else { follower.silent = true; follower.countIn = true; }
    if (! s.beatLocked || s.session != sessionApplied) band.bpm = fallbackBpm.load();
    if (band.midiLoaded.load() && band.midiPlayingNow.load() && band.midiBpmNow.load() > 0) band.bpm = band.midiBpmNow.load();

    // ---- MIDI AUTHORITY: file tempo/bars/chords win; generative/hybrid chairs subordinate.
    // Exact mode preserved (generative chairs off, follower unused for them).
    const bool midiPlaying = band.midiPlayingNow.load();
    if (band.midiLoaded.load() && midiPlaying && band.midiModeNow.load() != (int) MidiMode::Exact) {
        applyMidiAuthority (follower, band.midiChordRoot.load(), band.midiChordType.load(), sessionClock);
        if (! prevMidiPlaying && band.state == Band::Out) band.requestStart();
    }
    prevMidiPlaying = midiPlaying;
    // ---- band
    band.style = style.load();
    band.humanize = humanize.load(); band.swingScale = swingScale.load(); band.laybackMs = laybackMs.load();
    band.ghostDensity = ghostDensity.load(); band.fillFrequency = fillFrequency.load();
    band.velocityCurve = velocityCurve.load(); band.rideAmount = rideAmount.load();
    band.tomHigh = tomHigh.load(); band.tomMid = tomMid.load(); band.tomLow = tomLow.load();
    band.grooveBlend = grooveBlend.load(); band.groovePattern = groovePattern.load();
    { int seed = 0; for (size_t i = 0; i < drummerPresets().size(); ++i) if (drummerId == drummerPresets()[i].id) seed = (int) i;
      band.grooveDrummerSeed = seed; }
    band.playerIsBass = bassGiveWay.load(); band.holdBars = holdBars.load(); band.startMode = startMode.load(); band.countInClick = countInClick.load();
    if (phaseAtomic.load() == (int) Phase::Listening && bandStartReq.exchange (false)) band.requestStart();
    band.muteBassForBassPlayer = muteBassChair.load();
    const int nc = juce::jmin (band.numChairs(), MaxChairs);
    if (auto* cfg = band.current())
        for (int c = 0; c < nc; ++c) { auto& ch = *cfg->chairs[(size_t) c];
            ch.gain = chairGain[(size_t) c].load(); ch.mute = chairMute[(size_t) c].load(); ch.solo = chairSolo[(size_t) c].load(); }
    float* chairL[MaxChairs]; float* chairR[MaxChairs];
    for (int c = 0; c < MaxChairs; ++c) { chairL[c] = buses.getWritePointer (chairBusL (c));
                                          chairR[c] = buses.getWritePointer (chairBusL (c) + 1); }
    band.processStereo (follower, chairL, chairR, MaxChairs, n);
    // ---- auto-level rider: measure guitar (FX, as monitored) vs band sum, ease trim toward equal loudness.
    // Slow + bounded + frozen in silence, so it rides levels instead of pumping; off = trim eases back to 1.
    {
        float gSq = 0, bSq = 0;
        for (int i = 0; i < n; ++i) gSq += fx[i] * fx[i];
        for (int c = 0; c < nc; ++c) for (int i = 0; i < n; ++i) bSq += 0.5f * (chairL[c][i] * chairL[c][i] + chairR[c][i] * chairR[c][i]);
        const float gRms = std::sqrt (gSq / (float) juce::jmax (1, n)) * guitarGain.load();
        const float bRms = std::sqrt (bSq / (float) juce::jmax (1, n)) * bandGain.load();
        const float envK = 1.0f - std::exp (-(float) n / (0.7f * (float) sampleRate.load()));   // ~0.7 s envelope
        autoGtrEnv += (gRms - autoGtrEnv) * envK;
        autoBandEnv += (bRms - autoBandEnv) * envK;
        float target = 1.0f;
        if (autoLevel.load() && autoGtrEnv > 0.008f && autoBandEnv > 0.004f && (band.state == Band::Playing || band.midiPlayingNow.load()))
            target = juce::jlimit (0.3f, 3.0f, (0.85f * autoGtrEnv) / autoBandEnv);   // env is pre-trim; band a touch under guitar
        else if (autoLevel.load())
            target = autoTrim;   // frozen: silence / band out keeps the last trim instead of hunting
        const float rideK = 1.0f - std::exp (-(float) n / (1.5f * (float) sampleRate.load()));  // ~1.5 s ride
        autoTrim += (target - autoTrim) * rideK;
        autoLevelTrim = autoTrim;
    }
    // Chair MIDI -> instrument slots. An active instrument replaces the sampler for that
    // chair (clear its audio; the instrument generates, the other slot effects it).
    // No/bypassed/failed instrument = sampler fallback through the effect slots.
    for (int c = 0; c < MaxChairs; ++c) chairMidi[(size_t) c].clear();
    for (int i = 0; i < band.nMidiTap; ++i) {
        const auto& e = band.midiTap[(size_t) i];
        if (e.offset >= n) continue;
        chairMidi[e.chair].addEvent (e.on ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.vel)
                                          : juce::MidiMessage::noteOff (1, e.note, (juce::uint8) 64),
                                     e.offset);
    }
    for (int c = 0; c < nc; ++c) {
        if (plugins.chairHasInstrument (c + 1)) {
            juce::FloatVectorOperations::clear (chairL[c], n);
            juce::FloatVectorOperations::clear (chairR[c], n);
        }
        plugins.processChair (c + 1, chairL[c], chairR[c], n, chairMidi[(size_t) c]);
    }
    for (int c = 0; c < nc; ++c) { juce::FloatVectorOperations::multiply (chairL[c], bandGain.load() * autoTrim, n);
                                   juce::FloatVectorOperations::multiply (chairR[c], bandGain.load() * autoTrim, n); }
    bandState = (int) band.state; bandChairs = band.numChairs();
    sessionClock += n;

    // ---- stereo mix (equal-power pans), master gain, hard ceiling
    static constexpr float pans[] = { 0.0f, 0.0f, 0.25f, -0.35f, 0.4f, -0.15f, 0.3f, -0.3f };
    float* L = out[0]; float* R = numOut > 1 ? out[1] : nullptr;
    if (L) juce::FloatVectorOperations::clear (L, n); if (R) juce::FloatVectorOperations::clear (R, n);
    auto add = [&] (const float* src, float pan, float g) {
        const float a = (pan + 1) * juce::MathConstants<float>::halfPi * 0.5f;
        if (L) juce::FloatVectorOperations::addWithMultiply (L, src, std::cos (a) * g * 1.4142f, n);
        if (R) juce::FloatVectorOperations::addWithMultiply (R, src, std::sin (a) * g * 1.4142f, n); };
    const float mix = juce::jlimit (-1.0f, 1.0f, inputBandMix.load());
    const float gtrMix = std::pow (10.0f, -6.0f * mix / 20.0f), bandMix = std::pow (10.0f, 6.0f * mix / 20.0f);
    auto addStereo = [&] (const float* srcL, const float* srcR, float g) {
        if (L) juce::FloatVectorOperations::addWithMultiply (L, srcL, g, n);
        if (R) juce::FloatVectorOperations::addWithMultiply (R, srcR, g, n); };
    if (monitorGuitar.load()) addStereo (fxL, fxR, guitarGain.load() * gtrMix);
    buses.applyGain (FxL, 0, n, guitarGain.load());   // GuitarFX wet stem = what you hear (DI stays raw)
    buses.applyGain (FxR, 0, n, guitarGain.load());
    for (int c = 0; c < nc; ++c) addStereo (chairL[c], chairR[c], bandMix);   // per-drum pan already in the chair bus
    (void) pans;
    // ---- microphone: own bus (Mic stem), never into the analysis FIFO; monitored only on request
    float* mb = buses.getWritePointer (MicBus);
    if (mic != nullptr) {
        juce::FloatVectorOperations::copyWithMultiply (mb, mic, micGain.load(), n);
        float mp = 0; for (int i = 0; i < n; ++i) mp = juce::jmax (mp, std::abs (mb[i]));
        micPeak = juce::jmax (mp, micPeak.load() * 0.95f);
        if (micMonitor.load()) add (mb, 0.0f, 1.0f);
    } else micPeak = micPeak.load() * 0.95f;
    // ---- NaN/inf guard: one bad sample would poison every filter/reverb downstream (constant static or silence)
    {
        auto bad = [n] (const float* p) { float s = 0; for (int i = 0; i < n; ++i) s += p[i] * 0.0f; return ! std::isfinite (s); };
        int src = 0;
        if (bad (fx)) src |= 1;
        if (mic != nullptr && bad (mb)) src |= 2;
        for (int c = 0; c < nc; ++c) if (bad (chairL[c]) || bad (chairR[c])) src |= 4 << c;
        if ((L && bad (L)) || (R && bad (R)) || src) {
            nanEvents.fetch_add (1); nanSource.store (nanSource.load() | src | (src == 0 ? 1 << 30 : 0));
            if (L) juce::FloatVectorOperations::clear (L, n); if (R) juce::FloatVectorOperations::clear (R, n);
            for (int b = 0; b < NumBuses; ++b) { auto* p = buses.getWritePointer (b); for (int i = 0; i < n; ++i) if (! std::isfinite (p[i])) p[i] = 0; }
            band.reset();                                                     // flush poisoned voice state
        }
    }
    const float mg = masterGain.load();
    for (auto* ch : { L, R }) if (ch) juce::FloatVectorOperations::multiply (ch, mg, n);
    // ---- safety limiter (was a hard clip at +-1: monitored guitar + band + inserts summed past 0 dBFS = crackle on every peak)
    {   const float ceil = 0.94f, rel = 1.0f - std::exp (-1.0f / (0.08f * (float) sampleRate.load())); int64_t overs = 0;
        for (int i = 0; i < n; ++i) {
            const float pk = juce::jmax (L ? std::abs (L[i]) : 0.0f, R ? std::abs (R[i]) : 0.0f);
            if (pk > 1.0f) ++overs;
            if (pk * limG > ceil) limG = ceil / pk; else limG += (1.0f - limG) * rel;
            if (L) L[i] *= limG; if (R) R[i] *= limG; }
        if (overs) clipSamples.fetch_add (overs, std::memory_order_relaxed);
        for (auto* ch : { L, R }) if (ch) juce::FloatVectorOperations::clip (ch, ch, -1.0f, 1.0f, n); }

    // ---- stems: all buses of this chunk in one call (the recorder keeps them sample-aligned)
    // delay-compensated tap: every line runs every chunk so it is always full; the monitor mix above is undelayed
    for (int b = 0; b < NumBuses; ++b) { recTap.copyFrom (b, 0, buses, b, 0, n); stemDelay[(size_t) b].process (recTap.getWritePointer (b), n); }
    const float* ptrs[NumBuses]; int ns = 0;
    for (int i = 0; i < NumFixedChannels + 2 * nc; ++i) ptrs[ns++] = recTap.getReadPointer (i);
    if (recordMic.load (std::memory_order_relaxed)) ptrs[ns++] = recTap.getReadPointer (MicBus);
    recorder.write (ptrs, ns, n);
}

// ------------------------------------------------------------------------------------------------ analysis thread
void AudioEngine::run()
{
    juce::ScopedNoDenormals nd;
    std::vector<float> chunk (4096), learnBuf, lastLearn;
    int64_t readTotal = 0;            // fifo index of the next sample we read
    uint32_t gen = 0;                 // session generation in effect
    int64_t sessIdx = 0, trackerOffset = 0;   // session-relative sample index; session index of the tracker's sample 0
    bool tracking = false, learning = false, learningMidSession = false;
    uint32_t lockGen = 0; bool wasLocked = false;
    int cInst = -1, cTun = -1; float cCents = 0; bool cStr = false; double cSr = 0;

    auto configure = [&] {
        cInst = instrument.load(); cTun = tuning.load(); cCents = customCents.load(); cStr = strangle.load(); cSr = sampleRate.load();
        tracker.setInstrument ((InputInstrument) cInst, (Tuning) cTun, cCents); tracker.strangleHint = cStr; tracker.prepare (cSr);
        if (! lastLearn.empty()) tracker.learnNoiseFrom (lastLearn.data(), (int) lastLearn.size());
        trackerOffset = sessIdx; wasLocked = false;
    };
    auto publish = [&] {
        for (auto* tb : { &audioStatus, &uiStatus }) {
            auto& s = tb->back();
            s.chord = tracker.chord; s.key = tracker.key; s.chroma = tracker.chroma;
            s.bpm = tracker.beat.bpm; s.beatLocked = tracker.beat.locked; s.beatPhase = tracker.beat.beatPhase + trackerOffset; s.lockGeneration = lockGen;
            s.tempoConfidence = tracker.beat.confidence; s.phaseErrMs = tracker.beat.phaseErrMs;
            s.countIn = ! tracking || tracker.countInActive(); s.silent = ! tracking || tracker.isSilent();
            s.intensity = tracker.intensity; s.rmsDb = tracker.rmsDb; s.gateDb = tracker.gate(); s.floorDb = tracker.noiseFloorDb;
            s.lastOnset = tracker.lastOnset + trackerOffset; s.lastActive = tracker.lastActive + trackerOffset; s.onsetCount = tracker.onsetCount; s.bassMidi = tracker.bassMidi;
            s.strangleDetected = tracker.strangleDetected; s.lowRatioDb = tracker.lowRatioDb;
            s.nNotches = tracker.nNotches; for (int k = 0; k < tracker.nNotches; ++k) s.notchHz[k] = tracker.notchHz[k];
            s.noiseLearned = tracker.noiseLearned; s.session = gen;
            tb->publish();
        }
    };
    auto finishLearning = [&] {
        lastLearn = learnBuf; learnBuf.clear();
        tracker.learnNoiseFrom (lastLearn.data(), (int) lastLearn.size());
        learning = learningMidSession = false; learnProgressAtomic = 1.0f;
    };

    while (! threadShouldExit()) {
        const int ready = fifo.getNumReady();
        if (ready == 0) { wait (2); continue; }      // polling: the audio thread never signals (no mutex in the callback)
        const int k = juce::jmin (ready, (int) chunk.size());
        { auto r = fifo.read (k);
          if (r.blockSize1 > 0) std::copy_n (fifoBuf.data() + r.startIndex1, r.blockSize1, chunk.data());
          if (r.blockSize2 > 0) std::copy_n (fifoBuf.data() + r.startIndex2, r.blockSize2, chunk.data() + r.blockSize1); }
        int pos = 0;
        // session boundary inside (or before) this chunk?
        const uint32_t g = sessionStartGen.load();
        if (g != gen) {
            const int64_t at = sessionStartAt.load();
            if (at < readTotal + k) {
                pos = (int) juce::jlimit<int64_t> (0, k, at - readTotal);
                gen = g; sessIdx = 0; lockGen = 0; tracking = true;
                learning = learnRequest.exchange (false); learningMidSession = false; learnBuf.clear(); learnProgressAtomic = 0;
                configure();
                phaseAtomic = (int) (learning ? Phase::Learning : Phase::Listening);
            }
        }
        if (stopRequest.exchange (false)) { tracking = false; learning = false; phaseAtomic = (int) Phase::Idle; }
        if (! learning && learnRequest.exchange (false)) { learning = learningMidSession = true; learnBuf.clear(); learnProgressAtomic = 0; }
        if (instrument.load() != cInst || tuning.load() != cTun || customCents.load() != cCents || strangle.load() != cStr) configure();

        const int need = (int) (learnSeconds.load() * cSr);
        while (pos < k) {
            int m = k - pos;
            if (learning) {
                m = juce::jmin (m, need - (int) learnBuf.size());
                learnBuf.insert (learnBuf.end(), chunk.begin() + pos, chunk.begin() + pos + m);
                learnProgressAtomic = (float) learnBuf.size() / (float) juce::jmax (1, need);
                if (! learningMidSession) { trackerOffset = sessIdx + m; }   // session start: the tracker begins after the learnt second
                if ((int) learnBuf.size() >= need) { finishLearning(); phaseAtomic = (int) (tracking ? Phase::Listening : Phase::Idle); }
                if (learningMidSession && tracking) tracker.process (chunk.data() + pos, m);
            } else if (tracking) tracker.process (chunk.data() + pos, m);
            pos += m; sessIdx += m;
        }
        if (tracker.beat.locked && ! wasLocked) ++lockGen;
        wasLocked = tracker.beat.locked;
        readTotal += k;
        publish();
    }
}
} // namespace sj
