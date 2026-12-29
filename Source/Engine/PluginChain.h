// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#pragma once
#include <JuceHeader.h>

namespace sj {
/** Two VST slots under each chair (Shaun's design, replaces the old inserts page):
    chair 0 = Guitar (the player's instrument), chairs 1..4 = the band chairs in order.
    Slot index = chair * SlotsPerChair + sub (0/1, signal order). There are no other slots.
    Slots are swapped on the message thread under a SpinLock; the audio thread only try-locks,
    so a load/unload never blocks audio: that block passes through dry, delayed by the slot's
    last reported latency so the signal never jumps in time during a swap.
    Stereo: L/R feed plugin channels 0/1 (extra inputs get L), outputs 0/1 are taken as L/R
    (mono-out plugins feed both sides). The mono processSlot() fold-down is kept for tests.
    Instrument hosting: a band-chair slot may hold a VST3 instrument (e.g. Ample Guitar M /
    Ample Bass, user-licensed, never bundled). It receives that chair's MIDI (Band tap) and
    generates the chair audio, replacing the sampler; the other slot then works as its effect
    (instrument in A + chorus in B is the intended layout). No instrument, a bypassed
    instrument, or a failed load = the built-in sampler plays (fallback). The Guitar chair
    is audio-only (NAM etc.): an instrument loaded there receives no MIDI. */
class PluginChain : private juce::AudioProcessorListener {
public:
    static constexpr int SlotsPerChair = 2;
    static constexpr int NumPluginChairs = 5;   // Guitar + four band chairs
    static constexpr int NumSlots = NumPluginChairs * SlotsPerChair;
    static constexpr int slotFor (int chair, int sub) { return chair * SlotsPerChair + sub; }
    static constexpr int GuitarChair = 0;
    PluginChain();
    ~PluginChain() override;

    // ---- message thread
    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    bool loadPlugin (int slot, const juce::PluginDescription&, juce::String& error);
    /** Offline tests only: install an already-created instance (fake processor) in a slot. */
    void setInstanceForTest (int slot, std::unique_ptr<juce::AudioPluginInstance> inst);
    void unload (int slot);
    juce::AudioPluginInstance* getInstance (int slot) const { return slots[(size_t) slot].instance.get(); }
    juce::String slotName (int slot) const;
    void setBypassed (int slot, bool b) { slots[(size_t) slot].bypassed = b; latencyDirty = true; }
    /** Reported latency of one slot (0 when empty); counted in the total only when not bypassed. */
    int slotLatencySamples (int slot) const { auto* p = getInstance (slot); return p ? p->getLatencySamples() : 0; }
    /** Message thread: called after anything that may change getTotalLatencySamples(). */
    std::function<void()> onLatencyChanged;
    /** Message thread (poll from a Timer): fires onLatencyChanged if a slot changed, was (un)bypassed or a plugin
        reported a new latency (that notification may arrive on the audio thread, so it only sets a flag). */
    bool pollLatencyChange() { if (! latencyDirty.exchange (false)) return false; if (onLatencyChanged) onLatencyChanged(); return true; }
    bool isBypassed (int slot) const { return slots[(size_t) slot].bypassed.load(); }
    /** Sum of getLatencySamples() over active (loaded, non-bypassed) slots. */
    int getTotalLatencySamples() const;

    std::unique_ptr<juce::XmlElement> createStateXml() const;
    void restoreFromXml (const juce::XmlElement&, juce::StringArray& errors, const std::vector<int>& slotMap = {});   // slotMap: saved slot -> current slot, -1 drops it (removed chairs)

    // ---- device lifecycle (called from AudioEngine's audioDeviceAboutToStart / audioDeviceStopped)
    void prepare (double sampleRate, int maxBlockSize);
    void release();

    // ---- audio thread
    void process (float* mono, int numSamples);   // legacy mono: guitar slot A
    void processSlot (int slot, float* mono, int numSamples);
    void processSlotStereo (int slot, float* left, float* right, int numSamples);
    void processSlotStereo (int slot, float* left, float* right, int numSamples, const juce::MidiBuffer* midi);
    /** Both slots of one chair, in order, stereo. chair 0 = Guitar, 1..4 = band chairs. */
    void processChair (int chair, float* left, float* right, int numSamples);
    /** As above, with the chair's MIDI for this block (instrument slots consume it). */
    void processChair (int chair, float* left, float* right, int numSamples, const juce::MidiBuffer& midi);
    bool isInstrumentSlot (int slot) const;
    /** True when the chair has a loaded, non-bypassed instrument (sampler is replaced). */
    bool chairHasInstrument (int chair) const;
    /** Sum of active slot latencies for one chair (guitar's is the stem PDC reference). */
    int chairLatencySamples (int chair) const;

    /** Called (message thread) before a slot's instance is deleted, so the UI can close its editor window. */
    std::function<void (int)> onSlotWillChange;

private:
    struct Slot { std::unique_ptr<juce::AudioPluginInstance> instance; std::atomic<bool> bypassed { false }; bool isInstrument = false; };
    std::array<Slot, NumSlots> slots;
    juce::SpinLock lock;
    juce::AudioBuffer<float> scratch;
    static constexpr int DryLen = 1 << 16;          // power of two; > max plugin latency + block
    std::array<std::array<std::vector<float>, 2>, NumSlots> dry; std::array<int, NumSlots> dryPos {}, lastLatency {};   // audio thread only
    void runSlot (int slot, float* mono, int n);
    void runSlotStereo (int slot, float* left, float* right, int n, const juce::MidiBuffer* midiIn);
    juce::MidiBuffer midi; int chunkBase = 0;   // audio thread: MIDI slice offset
    double sampleRate = 48000; int blockSize = 512; bool prepared = false;
    void prepareInstance (juce::AudioPluginInstance&);
    std::atomic<bool> latencyDirty { false };
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { if (d.latencyChanged) latencyDirty = true; }
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
};
} // namespace sj
