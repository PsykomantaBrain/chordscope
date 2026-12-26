#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"

#include <memory>
#include <set>

class ChordScopeEditor final : public juce::AudioProcessorEditor,
                               private juce::Timer
{
public:
    explicit ChordScopeEditor (ChordScopeProcessor&);
    ~ChordScopeEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void refresh();

    void paintNotesRow (juce::Graphics&, juce::Rectangle<int> area) const;
    void paintKeyboard (juce::Graphics&) const;
    void paintMainReading (juce::Graphics&, juce::Rectangle<int> area) const;
    void paintOtherReadings (juce::Graphics&, juce::Rectangle<int> area) const;

    juce::Rectangle<float> keyBounds (int note) const;
    int noteAt (juce::Point<float> position) const;

    ChordScopeProcessor& chordProcessor;

    juce::Label keyLabel;
    juce::ComboBox keyRootBox, keyModeBox, sourceBox;
    juce::ToggleButton holdButton { "Hold" };
    juce::TextButton clearButton { "Clear" };
    juce::TooltipWindow tooltipWindow { this };

    using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<ComboAttachment> keyRootAttachment, keyModeAttachment, sourceAttachment;
    std::unique_ptr<ButtonAttachment> holdAttachment;

    // Notes toggled by clicking the on-screen keyboard; merged with incoming MIDI.
    std::set<int> pinnedNotes;

    // What is currently on screen.
    std::vector<int> shownNotes;
    bool shownLive = false;                     // false while showing a held (released) chord
    std::optional<chordscope::KeyContext> shownKey;
    std::vector<chordscope::ChordReading> readings;

    juce::Rectangle<int> notesArea, keyboardArea, mainArea, listArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordScopeEditor)
};
