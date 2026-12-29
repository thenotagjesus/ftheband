// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 FtheBand contributors
#include "UI/PluginUI.h"

namespace sj {
juce::File PluginLibrary::dir()
{ return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Ftheband"); }

PluginLibrary::PluginLibrary (PluginChain& c) : chain (c)
{
    dir().createDirectory();
    juce::PropertiesFile::Options o;
    o.applicationName = "scanner"; o.filenameSuffix = ".settings"; o.folderName = "Ftheband";
    o.osxLibrarySubFolder = "Application Support";
    props = std::make_unique<juce::PropertiesFile> (dir().getChildFile ("scanner.settings"), o);
    if (auto xml = juce::XmlDocument::parse (dir().getChildFile ("plugins.xml")))
        chain.knownPlugins.recreateFromXml (*xml);
    chain.knownPlugins.addChangeListener (this);
}
PluginLibrary::~PluginLibrary() { chain.knownPlugins.removeChangeListener (this); }

void PluginLibrary::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (auto xml = chain.knownPlugins.createXml()) xml->writeTo (dir().getChildFile ("plugins.xml"));
}

void PluginLibrary::showScanner()
{
    auto* list = new juce::PluginListComponent (chain.formatManager, chain.knownPlugins,
                                                dir().getChildFile ("scan-crash.tmp"), props.get(), false);
    list->setSize (920, 640);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (list); o.dialogTitle = "Plug-ins (use Options... to scan / add folders)";
    o.dialogBackgroundColour = juce::Colour (0xff22252b); o.useNativeTitleBar = true; o.resizable = true;
    o.launchAsync();
}

//==============================================================================
struct PluginSlotRow::EditorWindow : juce::DocumentWindow {
    EditorWindow (const juce::String& title, juce::AudioProcessorEditor* ed, std::function<void()> onClose)
        : DocumentWindow (title, juce::Colours::darkgrey, closeButton), closed (std::move (onClose)) {
        setUsingNativeTitleBar (true); setContentOwned (ed, true);
        setResizable (true, false); setResizeLimits (320, 200, 2400, 1600);
        centreWithSize (juce::jmax (getWidth(), 480), juce::jmax (getHeight(), 320)); setVisible (true);
    }
    ~EditorWindow() override { clearContentComponent(); }
    void closeButtonPressed() override { if (closed) juce::MessageManager::callAsync (closed); }
    std::function<void()> closed;
};
namespace {
std::array<std::unique_ptr<PluginSlotRow::EditorWindow>, PluginChain::NumSlots>& editorRegistry()
{
    static std::array<std::unique_ptr<PluginSlotRow::EditorWindow>, PluginChain::NumSlots> editors;
    return editors;
}
juce::String slotTitle (int slot)
{
    const int chair = slot / PluginChain::SlotsPerChair, sub = slot % PluginChain::SlotsPerChair;
    return (chair == 0 ? juce::String ("Guitar") : "Chair " + juce::String (chair))
         + (sub == 0 ? " A" : " B");
}
} // namespace

void PluginSlotRow::closeEditorFor (int slot)
{
    if (slot >= 0 && slot < PluginChain::NumSlots) editorRegistry()[(size_t) slot].reset();
}

PluginSlotRow::PluginSlotRow (PluginChain& c, int s, const juce::String& text)
    : chain (c), slot (s), label ({}, text)
{
    // One chain in the app: the row set owns the will-change hook (close editor before
    // the instance dies). Reassigned identically by every row.
    chain.onSlotWillChange = [] (int changed) { PluginSlotRow::closeEditorFor (changed); };
    label.setJustificationType (juce::Justification::centred);
    nameButton.onClick = [this] { showSlotMenu(); };
    editButton.onClick = [this] { openEditor(); };
    bypassButton.onClick = [this] { chain.setBypassed (slot, bypassButton.getToggleState());
                                    if (onChainChanged) onChainChanged(); };
    for (juce::Component* x : { (juce::Component*) &label, (juce::Component*) &nameButton,
                                (juce::Component*) &editButton, (juce::Component*) &bypassButton })
        addAndMakeVisible (x);
    refresh();
}
PluginSlotRow::~PluginSlotRow() = default;

void PluginSlotRow::refresh()
{
    const auto text = chain.slotName (slot)
        + (chain.isInstrumentSlot (slot) ? " (instrument)" : "")
        + juce::String::fromUTF8 (" \xe2\x96\xbe");
    if (nameButton.getButtonText() != text) nameButton.setButtonText (text);
    editButton.setEnabled (chain.getInstance (slot) != nullptr);
    bypassButton.setToggleState (chain.isBypassed (slot), juce::dontSendNotification);
}

void PluginSlotRow::openEditor()
{
    auto* p = chain.getInstance (slot);
    if (p == nullptr) return;
    auto& ed = editorRegistry()[(size_t) slot];
    if (ed) { ed->toFront (true); return; }
    auto* editor = p->createEditorIfNeeded();
    if (editor == nullptr) editor = new juce::GenericAudioProcessorEditor (*p);
    const int s = slot;
    ed = std::make_unique<EditorWindow> (slotTitle (slot) + ": " + p->getName(), editor,
                                         [s] { PluginSlotRow::closeEditorFor (s); });
}

void PluginSlotRow::showSlotMenu()
{
    auto types = chain.knownPlugins.getTypes();
    juce::PopupMenu m, plugins;
    juce::KnownPluginList::addToMenu (plugins, types, juce::KnownPluginList::sortByManufacturer,
                                      chain.getInstance (slot) ? chain.getInstance (slot)->getPluginDescription().createIdentifierString() : juce::String());
    enum { idRemove = 1000000, idEdit, idScan };
    if (! types.isEmpty()) m.addSubMenu ("Load plug-in", plugins);
    m.addItem (idEdit, "Show editor", chain.getInstance (slot) != nullptr);
    m.addItem (idRemove, "Remove", chain.getInstance (slot) != nullptr);
    m.addSeparator();
    m.addItem (idScan, "Scan for VST3 plug-ins...");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&nameButton),
        [this, types] (int r) {
            if (r == idScan) { if (onScanRequested) onScanRequested(); return; }
            else if (r == idRemove) chain.unload (slot);
            else if (r == idEdit) { openEditor(); return; }
            else if (r > 0) {
                const int idx = juce::KnownPluginList::getIndexChosenByMenu (types, r);
                if (idx < 0) return;
                juce::String err;
                if (! chain.loadPlugin (slot, types.getReference (idx), err))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not load plug-in", err);
                else openEditor();
            } else return;
            refresh(); if (onChainChanged) onChainChanged();
        });
}

void PluginSlotRow::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromLeft (22));
    bypassButton.setBounds (r.removeFromRight (72));
    editButton.setBounds (r.removeFromRight (46)); r.removeFromRight (4);
    nameButton.setBounds (r);
}
} // namespace sj
