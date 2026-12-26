#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "chordscope/ChordEngine.h"
#include "chordscope/NoteDetector.h"

#include <array>
#include <atomic>
#include <optional>
#include <vector>

/** Passes audio through untouched and keeps track of which MIDI notes are held,
    so the editor can show how they read as a chord. */
class ChordScopeProcessor final : public juce::AudioProcessor
{
public:
    ChordScopeProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                         { return true; }

    const juce::String getName() const override             { return "ChordScope"; }
    bool acceptsMidi() const override                       { return true; }
    bool producesMidi() const override                      { return false; }
    bool isMidiEffect() const override                      { return false; }
    double getTailLengthSeconds() const override            { return 0.0; }

    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    /** The MIDI notes currently held, lowest first. Safe to call from the UI thread. */
    std::vector<int> getHeldNotes() const;

    /** The key chosen by the user, or nothing when the key is set to Off. */
    std::optional<chordscope::KeyContext> getKey() const;

    bool isHoldEnabled() const;

    enum class InputSource { midiAndAudio, midiOnly, audioOnly };
    InputSource getInputSource() const;

    /** Runs note detection on the audio received since the last call and returns the
        notes currently heard. Call regularly from the UI thread only. */
    std::vector<int> pollAudioNotes();

    juce::AudioProcessorValueTreeState parameters;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void clearHeldNotes();
    void publishHeldNotes();

    // Audio thread only: how many note-ons are outstanding per note (across channels).
    std::array<juce::uint8, 128> noteCounts {};

    // Published to the UI thread: one bit per MIDI note.
    std::array<std::atomic<juce::uint64>, 2> heldBits {};

    std::atomic<float>* keyRootParam = nullptr;
    std::atomic<float>* keyModeParam = nullptr;
    std::atomic<float>* holdParam = nullptr;
    std::atomic<float>* sourceParam = nullptr;

    // Mono mix of the input, handed from the audio thread to the UI thread for analysis.
    juce::AbstractFifo audioFifo { 32768 };
    std::vector<float> audioFifoBuffer = std::vector<float> (32768, 0.0f);
    std::atomic<double> currentSampleRate { 0.0 };

    // UI thread only.
    chordscope::NoteDetector detector;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordScopeProcessor)
};
