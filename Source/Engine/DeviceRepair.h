// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#pragma once
#include <JuceHeader.h>

namespace sj::devpolicy {

/** FtheBand is a stereo-output app (the Audio tab selector is fixed at 2 output channels), so a setup with fewer than
    two output channels enabled is always a bug, never a choice. It happens in the wild: a saved DEVICESETUP with
    audioDeviceOutChans="0" (seen with ASIO GX) opens the device input-only - the UI still names the output device,
    the band plays, and nothing comes out. Repair = enable the first stereo pair. Returns true if it changed anything.
    (Channel-mask level, not AudioDeviceSetup, so the CLI test target needs no juce_audio_devices.) */
inline bool ensureStereoOutputChannels (juce::BigInteger& outputChannels, bool& useDefaultOutputChannels)
{
    if (outputChannels.countNumberOfSetBits() >= 2 && ! useDefaultOutputChannels) return false;
    if (outputChannels.countNumberOfSetBits() < 2) { outputChannels.clear(); outputChannels.setRange (0, 2, true); }
    useDefaultOutputChannels = false;
    return true;
}

/** Same repair on a saved DEVICESETUP element BEFORE initialise(), so the device opens with outputs the first time
    instead of opening silent and needing a reopen. JUCE stores channel bitmasks as decimal integers
    (audioDeviceOutChans="3" = channels 1+2). Returns true if it changed anything. */
inline bool repairSavedDeviceXml (juce::XmlElement& dev)
{
    const auto out = dev.getStringAttribute ("audioDeviceOutChans");
    int bits = 0; for (auto v = (juce::uint64) out.getLargeIntValue(); v != 0; v >>= 1) bits += (int) (v & 1);
    if (bits >= 2) return false;
    dev.setAttribute ("audioDeviceOutChans", 3);   // first stereo pair
    return true;
}

} // namespace sj::devpolicy
