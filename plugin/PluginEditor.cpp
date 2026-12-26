#include "PluginEditor.h"

namespace
{

namespace colours
{
    const juce::Colour background { 0xff15171c };
    const juce::Colour panel      { 0xff1e2128 };
    const juce::Colour outline    { 0xff2c313b };
    const juce::Colour text       { 0xffe9ecf1 };
    const juce::Colour dim        { 0xff8a93a3 };
    const juce::Colour accent     { 0xff5ec8a8 };
    const juce::Colour whiteKey   { 0xffdfe3ea };
    const juce::Colour blackKey   { 0xff23262d };
}

constexpr int lowestKey = 21;    // A0
constexpr int highestKey = 108;  // C8
constexpr int whiteKeyCount = 52;

bool isBlackKey (int note)
{
    switch (note % 12)
    {
        case 1: case 3: case 6: case 8: case 10: return true;
        default: return false;
    }
}

/** Number of white keys below `note` within the keyboard's range. */
int whiteKeysBelow (int note)
{
    int count = 0;
    for (int n = lowestKey; n < note; ++n)
        if (! isBlackKey (n))
            ++count;
    return count;
}

juce::String fromUtf8 (const std::string& s)
{
    return juce::String::fromUTF8 (s.c_str());
}

juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

bool sameKey (const std::optional<chordscope::KeyContext>& a, const std::optional<chordscope::KeyContext>& b)
{
    if (a.has_value() != b.has_value())
        return false;

    return ! a || (a->tonic == b->tonic && a->mode == b->mode);
}

void drawCaption (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area)
{
    g.setColour (colours::dim);
    g.setFont (font (11.0f, true));
    g.drawText (text, area, juce::Justification::centredLeft);
}

} // namespace

//==============================================================================

ChordScopeEditor::ChordScopeEditor (ChordScopeProcessor& p)
    : AudioProcessorEditor (&p), chordProcessor (p)
{
    keyLabel.setText ("Key", juce::dontSendNotification);
    keyLabel.setColour (juce::Label::textColourId, colours::dim);
    keyLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (keyLabel);

    const auto fillFromParameter = [&p] (juce::ComboBox& box, const juce::String& parameterId)
    {
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p.parameters.getParameter (parameterId)))
            box.addItemList (choice->choices, 1);
    };

    fillFromParameter (keyRootBox, "keyRoot");
    fillFromParameter (keyModeBox, "keyMode");
    fillFromParameter (sourceBox, "source");
    sourceBox.setTooltip ("Where notes are read from: incoming MIDI, the audio input, or both");

    for (auto* box : { &keyRootBox, &keyModeBox, &sourceBox })
    {
        box->setColour (juce::ComboBox::backgroundColourId, colours::panel);
        box->setColour (juce::ComboBox::outlineColourId, colours::outline);
        box->setColour (juce::ComboBox::textColourId, colours::text);
        addAndMakeVisible (*box);
    }

    holdButton.setTooltip ("Keep showing the last chord after the notes are released");
    holdButton.setColour (juce::ToggleButton::textColourId, colours::text);
    holdButton.setColour (juce::ToggleButton::tickColourId, colours::accent);
    addAndMakeVisible (holdButton);

    clearButton.setTooltip ("Clear the display and any notes clicked on the keyboard");
    clearButton.setColour (juce::TextButton::buttonColourId, colours::panel);
    clearButton.setColour (juce::TextButton::textColourOffId, colours::text);
    clearButton.onClick = [this]
    {
        pinnedNotes.clear();
        shownNotes.clear();
        readings.clear();
        repaint();
    };
    addAndMakeVisible (clearButton);

    keyRootAttachment = std::make_unique<ComboAttachment> (p.parameters, "keyRoot", keyRootBox);
    keyModeAttachment = std::make_unique<ComboAttachment> (p.parameters, "keyMode", keyModeBox);
    sourceAttachment  = std::make_unique<ComboAttachment> (p.parameters, "source", sourceBox);
    holdAttachment    = std::make_unique<ButtonAttachment> (p.parameters, "hold", holdButton);

    setResizable (true, true);
    setResizeLimits (720, 460, 1200, 900);
    setSize (760, 560);

    startTimerHz (30);
}

ChordScopeEditor::~ChordScopeEditor()
{
    stopTimer();
}

//==============================================================================

void ChordScopeEditor::timerCallback()
{
    refresh();
}

void ChordScopeEditor::refresh()
{
    using Source = ChordScopeProcessor::InputSource;
    const auto source = chordProcessor.getInputSource();

    // Always poll, so the audio FIFO keeps draining whichever source is selected.
    const auto audioNotes = chordProcessor.pollAudioNotes();

    std::set<int> live (pinnedNotes);

    if (source != Source::audioOnly)
        for (int note : chordProcessor.getHeldNotes())
            live.insert (note);

    if (source != Source::midiOnly)
        for (int note : audioNotes)
            live.insert (note);

    std::vector<int> notes (live.begin(), live.end());
    bool isLive = ! notes.empty();

    if (! isLive)
    {
        // Nothing sounding: keep the last chord on screen if Hold is on.
        if (chordProcessor.isHoldEnabled())
            notes = shownNotes;
    }

    const auto key = chordProcessor.getKey();

    if (notes == shownNotes && isLive == shownLive && sameKey (key, shownKey))
        return;

    const bool needsAnalysis = notes != shownNotes || ! sameKey (key, shownKey);
    shownNotes = std::move (notes);
    shownLive = isLive;
    shownKey = key;

    if (needsAnalysis)
        readings = chordscope::analyze (shownNotes, shownKey);

    repaint();
}

//==============================================================================

void ChordScopeEditor::resized()
{
    auto area = getLocalBounds().reduced (16);

    auto header = area.removeFromTop (30);
    clearButton.setBounds (header.removeFromRight (60));
    header.removeFromRight (8);
    holdButton.setBounds (header.removeFromRight (70));
    header.removeFromRight (8);
    keyModeBox.setBounds (header.removeFromRight (90));
    header.removeFromRight (6);
    keyRootBox.setBounds (header.removeFromRight (100));
    header.removeFromRight (6);
    keyLabel.setBounds (header.removeFromRight (40));
    header.removeFromRight (10);
    sourceBox.setBounds (header.removeFromRight (120));

    area.removeFromTop (14);
    notesArea = area.removeFromTop (50);
    area.removeFromTop (8);
    keyboardArea = area.removeFromTop (64);
    area.removeFromTop (14);
    mainArea = area.removeFromTop (150);
    area.removeFromTop (12);
    listArea = area;
}

void ChordScopeEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    g.setColour (colours::text);
    g.setFont (font (20.0f, true));
    g.drawText ("ChordScope", 16, 16, 200, 30, juce::Justification::centredLeft);

    paintNotesRow (g, notesArea);
    paintKeyboard (g);
    paintMainReading (g, mainArea);
    paintOtherReadings (g, listArea);
}

void ChordScopeEditor::paintNotesRow (juce::Graphics& g, juce::Rectangle<int> area) const
{
    drawCaption (g, shownLive || shownNotes.empty() ? "NOTES" : "NOTES (HELD)", area.removeFromTop (16));
    area.removeFromTop (4);

    const float alpha = shownLive ? 1.0f : 0.55f;
    auto row = area.toFloat();

    for (int note : shownNotes)
    {
        const float width = 46.0f;
        if (row.getWidth() < width)
            break;

        const auto pill = row.removeFromLeft (width);
        row.removeFromLeft (6.0f);

        g.setColour (colours::panel);
        g.fillRoundedRectangle (pill, 6.0f);
        g.setColour (colours::outline);
        g.drawRoundedRectangle (pill.reduced (0.5f), 6.0f, 1.0f);

        g.setColour (colours::text.withAlpha (alpha));
        g.setFont (font (15.0f, true));
        g.drawText (fromUtf8 (chordscope::midiNoteName (note, shownKey)), pill, juce::Justification::centred);
    }
}

juce::Rectangle<float> ChordScopeEditor::keyBounds (int note) const
{
    const auto area = keyboardArea.toFloat();
    const float whiteWidth = area.getWidth() / (float) whiteKeyCount;
    const float x = area.getX() + whiteWidth * (float) whiteKeysBelow (note);

    if (! isBlackKey (note))
        return { x, area.getY(), whiteWidth, area.getHeight() };

    const float blackWidth = whiteWidth * 0.62f;
    return { x - blackWidth * 0.5f, area.getY(), blackWidth, area.getHeight() * 0.62f };
}

int ChordScopeEditor::noteAt (juce::Point<float> position) const
{
    // Black keys sit on top, so test them first.
    for (const bool black : { true, false })
        for (int note = lowestKey; note <= highestKey; ++note)
            if (isBlackKey (note) == black && keyBounds (note).contains (position))
                return note;

    return -1;
}

void ChordScopeEditor::paintKeyboard (juce::Graphics& g) const
{
    const auto isShown = [this] (int note)
    {
        return std::binary_search (shownNotes.begin(), shownNotes.end(), note);
    };

    const auto highlight = colours::accent.withAlpha (shownLive ? 1.0f : 0.5f);

    for (const bool black : { false, true })
    {
        for (int note = lowestKey; note <= highestKey; ++note)
        {
            if (isBlackKey (note) != black)
                continue;

            const auto bounds = keyBounds (note).reduced (0.5f, 0.0f);
            g.setColour (isShown (note) ? highlight : (black ? colours::blackKey : colours::whiteKey));
            g.fillRoundedRectangle (bounds, 1.5f);

            if (black && ! isShown (note))
            {
                g.setColour (colours::background);
                g.drawRoundedRectangle (bounds, 1.5f, 1.0f);
            }
        }
    }
}

void ChordScopeEditor::paintMainReading (juce::Graphics& g, juce::Rectangle<int> area) const
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (area.toFloat(), 10.0f);

    auto inner = area.reduced (18, 12);
    const float alpha = shownLive ? 1.0f : 0.6f;

    if (readings.empty())
    {
        g.setColour (colours::dim);

        if (shownNotes.empty())
        {
            g.setFont (font (17.0f));
            g.drawFittedText ("Play some notes, or click the keyboard above",
                              inner, juce::Justification::centred, 2);
        }
        else
        {
            // A single note (or only octaves): nothing to read as a chord.
            g.setColour (colours::text.withAlpha (alpha));
            g.setFont (font (54.0f, true));
            g.drawText (fromUtf8 (chordscope::pitchClassName (shownNotes.front() % 12, shownKey)),
                        inner, juce::Justification::centred);
        }

        return;
    }

    const auto& best = readings.front();

    auto top = inner.removeFromTop (66);

    if (! best.roman.empty())
    {
        auto romanArea = top.removeFromRight (juce::jmin (220, top.getWidth() / 3));
        g.setColour (colours::accent.withAlpha (alpha));
        g.setFont (font (30.0f, true));
        g.drawFittedText (fromUtf8 (best.roman), romanArea, juce::Justification::centredRight, 1);
    }

    g.setColour (colours::text.withAlpha (alpha));
    g.setFont (font (56.0f, true));
    g.drawFittedText (fromUtf8 (best.name), top, juce::Justification::centredLeft, 1);

    g.setColour (colours::dim);
    g.setFont (font (14.0f));
    g.drawText (fromUtf8 (best.detail), inner.removeFromTop (20), juce::Justification::centredLeft);

    inner.removeFromTop (6);
    auto row = inner.removeFromTop (34).toFloat();

    for (const auto& tone : best.tones)
    {
        const float width = 46.0f;
        if (row.getWidth() < width)
            break;

        auto pill = row.removeFromLeft (width);
        row.removeFromLeft (6.0f);

        g.setColour (colours::background);
        g.fillRoundedRectangle (pill, 6.0f);

        g.setColour (colours::text.withAlpha (alpha));
        g.setFont (font (14.0f, true));
        g.drawText (fromUtf8 (tone.name), pill.removeFromTop (19.0f), juce::Justification::centred);

        g.setColour (colours::accent.withAlpha (alpha));
        g.setFont (font (11.0f));
        g.drawText (fromUtf8 (tone.degree), pill, juce::Justification::centred);
    }
}

void ChordScopeEditor::paintOtherReadings (juce::Graphics& g, juce::Rectangle<int> area) const
{
    if (readings.size() < 2)
        return;

    drawCaption (g, "OTHER READINGS", area.removeFromTop (16));
    area.removeFromTop (4);

    const float alpha = shownLive ? 1.0f : 0.6f;
    const float bestScore = readings.front().score;
    const int rowHeight = 28;

    for (size_t i = 1; i < readings.size(); ++i)
    {
        if (area.getHeight() < rowHeight)
            break;

        const auto& reading = readings[i];
        auto row = area.removeFromTop (rowHeight);

        g.setColour (colours::outline);
        g.fillRect (row.removeFromBottom (1));

        // How close this reading scores to the best one.
        auto bar = row.removeFromRight (60).reduced (0, 11).toFloat();
        const float closeness = juce::jlimit (0.05f, 1.0f, 1.0f - (bestScore - reading.score) / 30.0f);
        g.setColour (colours::outline);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (colours::accent.withAlpha (0.8f * alpha));
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * closeness), 2.0f);
        row.removeFromRight (12);

        g.setColour (colours::text.withAlpha (alpha));
        g.setFont (font (16.0f, true));
        g.drawFittedText (fromUtf8 (reading.name), row.removeFromLeft (170), juce::Justification::centredLeft, 1);

        g.setColour (colours::accent.withAlpha (alpha));
        g.setFont (font (14.0f, true));
        g.drawFittedText (fromUtf8 (reading.roman), row.removeFromLeft (90), juce::Justification::centredLeft, 1);

        g.setColour (colours::dim);
        g.setFont (font (13.0f));
        g.drawFittedText (fromUtf8 (reading.detail), row, juce::Justification::centredLeft, 1);
    }
}

//==============================================================================

void ChordScopeEditor::mouseDown (const juce::MouseEvent& event)
{
    const int note = noteAt (event.position);
    if (note < 0)
        return;

    // Clicking a key toggles it, so chords can be built up without a MIDI keyboard.
    if (pinnedNotes.erase (note) == 0)
        pinnedNotes.insert (note);

    refresh();
}
