// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#include "Engine/PluginChain.h"

namespace sj {
static constexpr int maxPluginChannels = 8;

PluginChain::PluginChain()
{
    formatManager.addDefaultFormats();  // VST3 always; VST (2.x, which also loads VST1) when JUCE_PLUGINHOST_VST=1
    scratch.setSize (maxPluginChannels, 512);
    midi.ensureSize (16384);
    for (auto& d : dry) for (auto& ch : d) ch.assign ((size_t) DryLen, 0.0f);
}
PluginChain::~PluginChain() { for (int i = 0; i < NumSlots; ++i) unload (i); }

juce::String PluginChain::slotName (int s) const
{ auto* p = getInstance (s); return p ? p->getName() : juce::String ("(empty)"); }

namespace {
/** Keep only the main bus (stereo preferred, mono fallback) and disable every extra
    bus, so multi-output instruments (e.g. MT Power Drum Kit, 16 outs) fit the chain's
    channel cap instead of being rejected. Instruments may have no input bus at all. */
bool configureMainBusOnly (juce::AudioPluginInstance& p)
{
    for (auto set : { juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono() }) {
        auto layout = p.getBusesLayout();
        if (layout.outputBuses.isEmpty()) return false;
        for (int i = 0; i < layout.inputBuses.size(); ++i)
            layout.inputBuses.getReference (i) = i == 0 ? set : juce::AudioChannelSet::disabled();
        for (int i = 0; i < layout.outputBuses.size(); ++i)
            layout.outputBuses.getReference (i) = i == 0 ? set : juce::AudioChannelSet::disabled();
        if (p.setBusesLayout (layout)) return true;
    }
    return false;
}
} // namespace

void PluginChain::prepareInstance (juce::AudioPluginInstance& p)
{
    configureMainBusOnly (p);
    p.setRateAndBufferSizeDetails (sampleRate, blockSize);
    p.prepareToPlay (sampleRate, blockSize);
}

bool PluginChain::loadPlugin (int s, const juce::PluginDescription& d, juce::String& error)
{
    auto inst = formatManager.createPluginInstance (d, sampleRate, blockSize, error);
    if (inst == nullptr) return false;
    configureMainBusOnly (*inst);   // multi-out instruments: main stereo bus only
    if (inst->getTotalNumInputChannels() > maxPluginChannels || inst->getTotalNumOutputChannels() > maxPluginChannels) {
        error = "Plugin has too many channels"; return false;
    }
    if (prepared) prepareInstance (*inst);
    inst->addListener (this);
    const bool isInst = d.isInstrument
        || (inst->acceptsMidi() && inst->getTotalNumInputChannels() == 0);
    std::unique_ptr<juce::AudioPluginInstance> old;
    if (onSlotWillChange) onSlotWillChange (s);
    { const juce::SpinLock::ScopedLockType sl (lock); old = std::move (slots[(size_t) s].instance);
      slots[(size_t) s].instance = std::move (inst); slots[(size_t) s].isInstrument = isInst; }
    if (old != nullptr) { old->removeListener (this); if (prepared) old->releaseResources(); }
    latencyDirty = true;
    return true;
}

void PluginChain::setInstanceForTest (int s, std::unique_ptr<juce::AudioPluginInstance> inst)
{
    if (s < 0 || s >= NumSlots || inst == nullptr) return;
    if (prepared) prepareInstance (*inst);
    inst->addListener (this);
    std::unique_ptr<juce::AudioPluginInstance> old;
    if (onSlotWillChange) onSlotWillChange (s);
    const bool isInst = inst->getPluginDescription().isInstrument
        || (inst->acceptsMidi() && inst->getTotalNumInputChannels() == 0);
    { const juce::SpinLock::ScopedLockType sl (lock); old = std::move (slots[(size_t) s].instance);
      slots[(size_t) s].instance = std::move (inst); slots[(size_t) s].isInstrument = isInst; }
    if (old != nullptr) { old->removeListener (this); if (prepared) old->releaseResources(); }
    latencyDirty = true;
}
bool PluginChain::isInstrumentSlot (int slot) const
{ return slot >= 0 && slot < NumSlots && slots[(size_t) slot].instance != nullptr && slots[(size_t) slot].isInstrument; }
bool PluginChain::chairHasInstrument (int chair) const
{
    for (int sub = 0; sub < SlotsPerChair; ++sub) {
        const int i = slotFor (chair, sub);
        if (isInstrumentSlot (i) && ! slots[(size_t) i].bypassed.load()) return true;
    }
    return false;
}
void PluginChain::unload (int s)
{
    if (slots[(size_t) s].instance == nullptr) return;
    if (onSlotWillChange) onSlotWillChange (s);
    std::unique_ptr<juce::AudioPluginInstance> old;
    { const juce::SpinLock::ScopedLockType sl (lock); old = std::move (slots[(size_t) s].instance);
      slots[(size_t) s].isInstrument = false; }
    old->removeListener (this);
    if (prepared) old->releaseResources();
    latencyDirty = true;
}

int PluginChain::chairLatencySamples (int chair) const
{
    int total = 0;
    for (int sub = 0; sub < SlotsPerChair; ++sub) {
        const int i = slotFor (chair, sub);
        if (i >= 0 && i < NumSlots && slots[(size_t) i].instance && ! slots[(size_t) i].bypassed.load())
            total += slots[(size_t) i].instance->getLatencySamples();
    }
    return total;
}
int PluginChain::getTotalLatencySamples() const
{   // guitar chair latency (both slots) = stem compensation reference
    return chairLatencySamples (GuitarChair);
}

void PluginChain::prepare (double sr, int bs)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    sampleRate = sr; blockSize = bs;
    scratch.setSize (maxPluginChannels, bs, false, true, true);   // == prepared block size
    for (auto& s : slots) if (s.instance) { if (prepared) s.instance->releaseResources(); prepareInstance (*s.instance); }
    prepared = true;
}

void PluginChain::release()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    if (! prepared) return;
    for (auto& s : slots) if (s.instance) s.instance->releaseResources();
    prepared = false;
}

void PluginChain::process (float* mono, int n) { processSlot (0, mono, n); }
void PluginChain::processSlot (int slot, float* mono, int n)
{
    if (slot < 0 || slot >= NumSlots) return;
    auto& d = dry[(size_t) slot][0]; int& pos = dryPos[(size_t) slot];
    for (int i = 0; i < n; ++i) d[(size_t) ((pos + i) & (DryLen - 1))] = mono[i];
    const int startPos = pos; pos = (pos + n) & (DryLen - 1);
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (sl.isLocked() && prepared) {
        auto& s = slots[(size_t) slot];
        lastLatency[(size_t) slot] = juce::jlimit (0, DryLen / 2, (s.instance && ! s.bypassed.load()) ? s.instance->getLatencySamples() : 0);
        const int chunk = scratch.getNumSamples();
        for (int p = 0; p < n; p += chunk) runSlot (slot, mono + p, juce::jmin (chunk, n - p));
        return;
    }
    for (int i = 0; i < n; ++i) mono[i] = d[(size_t) ((startPos + i - lastLatency[(size_t) slot]) & (DryLen - 1))];
}
void PluginChain::runSlot (int slot, float* mono, int n)
{
    auto& s = slots[(size_t) slot]; auto* p = s.instance.get();
    if (p == nullptr || s.bypassed.load()) return;
    const int nIn = p->getTotalNumInputChannels(), nOut = p->getTotalNumOutputChannels();
    const int nCh = juce::jmax (nIn, nOut, 1);
    for (int c = 0; c < nCh; ++c)
        if (c < juce::jmax (nIn, 1)) scratch.copyFrom (c, 0, mono, n); else scratch.clear (c, 0, n);
    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), nCh, n);
    midi.clear(); p->processBlock (view, midi);
    if (nOut <= 0) return;
    juce::FloatVectorOperations::copy (mono, view.getReadPointer (0), n);
    for (int c = 1; c < nOut; ++c) juce::FloatVectorOperations::add (mono, view.getReadPointer (c), n);
    if (nOut > 1) juce::FloatVectorOperations::multiply (mono, 1.0f / (float) nOut, n);
}

void PluginChain::processChair (int chair, float* left, float* right, int n)
{
    for (int sub = 0; sub < SlotsPerChair; ++sub)
        processSlotStereo (slotFor (chair, sub), left, right, n, nullptr);
}
void PluginChain::processChair (int chair, float* left, float* right, int n, const juce::MidiBuffer& midiIn)
{
    for (int sub = 0; sub < SlotsPerChair; ++sub)
        processSlotStereo (slotFor (chair, sub), left, right, n, &midiIn);
}
void PluginChain::processSlotStereo (int slot, float* left, float* right, int n)
{ processSlotStereo (slot, left, right, n, nullptr); }
void PluginChain::processSlotStereo (int slot, float* left, float* right, int n, const juce::MidiBuffer* midiIn)
{
    if (slot < 0 || slot >= NumSlots) return;
    auto& dL = dry[(size_t) slot][0]; auto& dR = dry[(size_t) slot][1];
    int& pos = dryPos[(size_t) slot];
    for (int i = 0; i < n; ++i) { dL[(size_t) ((pos + i) & (DryLen - 1))] = left[i];
                                  dR[(size_t) ((pos + i) & (DryLen - 1))] = right[i]; }
    const int startPos = pos; pos = (pos + n) & (DryLen - 1);
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (sl.isLocked() && prepared) {
        auto& s = slots[(size_t) slot];
        lastLatency[(size_t) slot] = juce::jlimit (0, DryLen / 2, (s.instance && ! s.bypassed.load()) ? s.instance->getLatencySamples() : 0);
        const int chunk = scratch.getNumSamples();
        for (int p = 0; p < n; p += chunk) {
            // MIDI events are offset within the whole block; runSlotStereo slices per chunk.
            chunkBase = p;
            runSlotStereo (slot, left + p, right + p, juce::jmin (chunk, n - p), midiIn);
        }
        return;
    }
    for (int i = 0; i < n; ++i) {
        left[i]  = dL[(size_t) ((startPos + i - lastLatency[(size_t) slot]) & (DryLen - 1))];
        right[i] = dR[(size_t) ((startPos + i - lastLatency[(size_t) slot]) & (DryLen - 1))];
    }
}
void PluginChain::runSlotStereo (int slot, float* left, float* right, int n, const juce::MidiBuffer* midiIn)
{
    auto& s = slots[(size_t) slot]; auto* p = s.instance.get();
    if (p == nullptr || s.bypassed.load()) return;
    const int nIn = p->getTotalNumInputChannels(), nOut = p->getTotalNumOutputChannels();
    const int nCh = juce::jmax (nIn, nOut, 1);
    for (int c = 0; c < nCh; ++c) {
        if (s.isInstrument) scratch.clear (c, 0, n);   // instrument generates; sampler audio is not fed in
        else if (c == 0) scratch.copyFrom (c, 0, left, n);
        else if (c == 1) scratch.copyFrom (c, 0, right, n);
        else if (c < nIn) scratch.copyFrom (c, 0, left, n);
        else scratch.clear (c, 0, n);
    }
    juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), nCh, n);
    midi.clear();
    if (midiIn != nullptr)
        for (const auto meta : *midiIn) {
            const int off = meta.samplePosition - chunkBase;
            if (off >= 0 && off < n) midi.addEvent (meta.getMessage(), off);
        }
    p->processBlock (view, midi);
    if (nOut <= 0) return;
    juce::FloatVectorOperations::copy (left, view.getReadPointer (0), n);
    juce::FloatVectorOperations::copy (right, view.getReadPointer (nOut > 1 ? 1 : 0), n);
}

std::unique_ptr<juce::XmlElement> PluginChain::createStateXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("PluginChain");
    xml->setAttribute ("version", 2);   // v2: two slots per chair, Guitar = chair 0
    xml->setAttribute ("layout", "chair2");
    for (int i = 0; i < NumSlots; ++i) {
        auto* e = xml->createNewChildElement ("Slot");
        e->setAttribute ("index", i);
        e->setAttribute ("bypassed", slots[(size_t) i].bypassed.load());
        e->setAttribute ("instrument", slots[(size_t) i].isInstrument);
        if (auto* p = slots[(size_t) i].instance.get()) {
            if (auto d = p->getPluginDescription().createXml()) e->addChildElement (d.release());
            juce::MemoryBlock mb; p->getStateInformation (mb);
            e->createNewChildElement ("State")->addTextElement (mb.toBase64Encoding());
        }
    }
    return xml;
}

void PluginChain::restoreFromXml (const juce::XmlElement& xml, juce::StringArray& errors, const std::vector<int>& slotMap)
{
    for (auto* e : xml.getChildWithTagNameIterator ("Slot")) {
        const int saved = e->getIntAttribute ("index", -1);
        // No slotMap: v2 identity; legacy v1 (Input + one insert per chair) maps Input ->
        // Guitar slot A and chair insert k -> that chair's slot A (order/bypass preserved).
        const int legacy = saved == 0 ? slotFor (GuitarChair, 0)
                         : saved > 0 ? slotFor (saved, 0) : -1;
        const int i = slotMap.empty() ? (xml.getIntAttribute ("version", 1) >= 2 ? saved : legacy)
                                      : (saved >= 0 && saved < (int) slotMap.size() ? slotMap[(size_t) saved] : -1);
        if (i < 0 || i >= NumSlots) continue;   // belonged to a removed chair: dropped, never reassigned
        setBypassed (i, e->getBoolAttribute ("bypassed"));
        auto* descXml = e->getChildByName ("PLUGIN");
        juce::PluginDescription d;
        if (descXml == nullptr || ! d.loadFromXml (*descXml)) continue;
        juce::String err;
        if (! loadPlugin (i, d, err)) { errors.add (d.name + ": " + err); continue; }
        if (auto* st = e->getChildByName ("State")) {
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding (st->getAllSubText())) getInstance (i)->setStateInformation (mb.getData(), (int) mb.getSize());
        }
    }
}
} // namespace sj
