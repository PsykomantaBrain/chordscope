#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace ids
{
    const juce::String keyRoot { "keyRoot" };
    const juce::String keyMode { "keyMode" };
    const juce::String hold    { "hold" };
    const juce::String source  { "source" };
}

ChordScopeProcessor::ChordScopeProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "ChordScope", createParameterLayout())
{
    keyRootParam = parameters.getRawParameterValue (ids::keyRoot);
    keyModeParam = parameters.getRawParameterValue (ids::keyMode);
    holdParam    = parameters.getRawParameterValue (ids::hold);
    sourceParam  = parameters.getRawParameterValue (ids::source);
}

juce::AudioProcessorValueTreeState::ParameterLayout ChordScopeProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    // Index 0 is "no key"; indices 1..12 are the tonic pitch classes C..B.
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { ids::keyRoot, 1 }, "Key",
        juce::StringArray { "Off", "C", "C# / Db", "D", "Eb", "E", "F", "F# / Gb", "G", "Ab / G#", "A", "Bb", "B" }, 1));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { ids::keyMode, 1 }, "Mode", juce::StringArray { "Major", "Minor" }, 0));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ids::hold, 1 }, "Hold last chord", true));

    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { ids::source, 1 }, "Input",
        juce::StringArray { "MIDI + Audio", "MIDI only", "Audio only" }, 0));

    return layout;
}

void ChordScopeProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate.store (sampleRate);
    clearHeldNotes();
}

void ChordScopeProcessor::releaseResources() {}

void ChordScopeProcessor::reset()
{
    clearHeldNotes();
}

bool ChordScopeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;

    return layouts.getMainInputChannelSet() == out;
}

void ChordScopeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // Audio passes straight through; only clear outputs that have no matching input.
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // Hand a mono mix of the input to the UI thread for note detection. If the
    // FIFO is full (no editor open to drain it) the audio is simply dropped.
    const int numInputs = juce::jmin (getTotalNumInputChannels(), buffer.getNumChannels());
    const int numSamples = buffer.getNumSamples();

    if (numInputs > 0 && numSamples > 0)
    {
        const auto scope = audioFifo.write (juce::jmin (numSamples, audioFifo.getFreeSpace()));
        const float gain = 1.0f / (float) numInputs;

        const auto mixInto = [&] (int fifoStart, int count, int sourceStart)
        {
            for (int i = 0; i < count; ++i)
            {
                float sum = 0.0f;
                for (int ch = 0; ch < numInputs; ++ch)
                    sum += buffer.getSample (ch, sourceStart + i);

                audioFifoBuffer[(size_t) (fifoStart + i)] = sum * gain;
            }
        };

        mixInto (scope.startIndex1, scope.blockSize1, 0);
        mixInto (scope.startIndex2, scope.blockSize2, scope.blockSize1);
    }

    if (midi.isEmpty())
        return;

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();

        if (message.isNoteOn())
        {
            auto& count = noteCounts[(size_t) message.getNoteNumber()];
            if (count < 255)
                ++count;
        }
        else if (message.isNoteOff())
        {
            auto& count = noteCounts[(size_t) message.getNoteNumber()];
            if (count > 0)
                --count;
        }
        else if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            noteCounts.fill (0);
        }
    }

    publishHeldNotes();
}

void ChordScopeProcessor::clearHeldNotes()
{
    noteCounts.fill (0);
    publishHeldNotes();
}

void ChordScopeProcessor::publishHeldNotes()
{
    juce::uint64 bits[2] = { 0, 0 };

    for (size_t note = 0; note < noteCounts.size(); ++note)
        if (noteCounts[note] > 0)
            bits[note / 64] |= juce::uint64 (1) << (note % 64);

    heldBits[0].store (bits[0], std::memory_order_relaxed);
    heldBits[1].store (bits[1], std::memory_order_relaxed);
}

std::vector<int> ChordScopeProcessor::getHeldNotes() const
{
    const juce::uint64 bits[2] = { heldBits[0].load (std::memory_order_relaxed),
                                   heldBits[1].load (std::memory_order_relaxed) };
    std::vector<int> notes;

    for (int note = 0; note < 128; ++note)
        if ((bits[note / 64] >> (note % 64)) & 1u)
            notes.push_back (note);

    return notes;
}

std::optional<chordscope::KeyContext> ChordScopeProcessor::getKey() const
{
    const int rootIndex = juce::roundToInt (keyRootParam->load());
    if (rootIndex <= 0)
        return std::nullopt;

    const bool minor = juce::roundToInt (keyModeParam->load()) == 1;
    return chordscope::KeyContext { rootIndex - 1, minor ? chordscope::Mode::Minor : chordscope::Mode::Major };
}

bool ChordScopeProcessor::isHoldEnabled() const
{
    return holdParam->load() > 0.5f;
}

ChordScopeProcessor::InputSource ChordScopeProcessor::getInputSource() const
{
    switch (juce::roundToInt (sourceParam->load()))
    {
        case 1:  return InputSource::midiOnly;
        case 2:  return InputSource::audioOnly;
        default: return InputSource::midiAndAudio;
    }
}

std::vector<int> ChordScopeProcessor::pollAudioNotes()
{
    const double sampleRate = currentSampleRate.load();
    if (sampleRate <= 0.0)
        return {};

    if (! juce::approximatelyEqual (detector.getSampleRate(), sampleRate))
        detector.prepare (sampleRate);

    while (audioFifo.getNumReady() > 0)
    {
        const auto scope = audioFifo.read (audioFifo.getNumReady());
        detector.process (audioFifoBuffer.data() + scope.startIndex1, scope.blockSize1);
        detector.process (audioFifoBuffer.data() + scope.startIndex2, scope.blockSize2);
    }

    return detector.getNotes();
}

void ChordScopeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void ChordScopeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (const auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (parameters.state.getType()))
            parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* ChordScopeProcessor::createEditor()
{
    return new ChordScopeEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChordScopeProcessor();
}
