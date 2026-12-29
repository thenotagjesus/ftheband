// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#pragma once
#include <JuceHeader.h>
#include "Engine/PluginChain.h"

namespace sj {
/** Owns persistent plugin-scanner state in AppData/Ftheband: plugins.xml (KnownPluginList),
    scanner.settings (user-added search folders, via PluginListComponent), and a crash "dead man's pedal". */
class PluginLibrary : private juce::ChangeListener {
public:
    explicit PluginLibrary (PluginChain&);
    ~PluginLibrary() override;
    void showScanner();
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    static juce::File dir();
    PluginChain& chain;
    std::unique_ptr<juce::PropertiesFile> props;
};

/** One VST slot row, shown under its chair card (two per chair, Guitar included; there is
    no inserts page): [A/B] [plugin name] [Edit] [Bypass]. The name menu loads/removes a
    plug-in and offers "Scan for VST3 plug-ins...". Editors open in their own windows,
    shared across rows via a static registry keyed by slot (one PluginChain in the app). */
class PluginSlotRow : public juce::Component {
public:
    PluginSlotRow (PluginChain&, int slot, const juce::String& label);
    ~PluginSlotRow() override;
    void resized() override;
    void refresh();
    void openEditor();
    static void closeEditorFor (int slot);
    struct EditorWindow;   // defined in PluginUI.cpp; public for the editor registry
    std::function<void()> onChainChanged;
    std::function<void()> onScanRequested;
private:
    void showSlotMenu();
    PluginChain& chain; int slot;
    juce::Label label; juce::TextButton nameButton, editButton { "Edit" };
    juce::ToggleButton bypassButton { "Bypass" };
};
} // namespace sj
