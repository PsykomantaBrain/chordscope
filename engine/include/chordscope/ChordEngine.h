// ChordScope chord engine.
// Pure C++17, no JUCE dependency, so it can be unit tested on its own and fed
// from either MIDI notes or (later) pitch classes detected from audio.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace chordscope
{

enum class Mode { Major, Minor };

/** The musical key used to rank readings, spell note names and derive Roman numerals. */
struct KeyContext
{
    int tonic = 0;            // pitch class, 0 = C ... 11 = B
    Mode mode = Mode::Major;
};

/** One sounding chord tone, spelled relative to the chord root. */
struct ChordTone
{
    int pitchClass = 0;
    std::string name;         // "Bb"
    std::string degree;       // "b7"
};

/** One way of reading the sounding notes as a chord. */
struct ChordReading
{
    std::string name;         // "Am7/C"
    std::string roman;        // "vi7" (empty when there is no key)
    std::string detail;       // "1st inversion", "rootless, no 5th", ...
    int root = 0;             // pitch class
    int bass = 0;             // pitch class of the lowest sounding note
    bool rootless = false;
    bool slashOverForeignBass = false;
    float score = 0.0f;       // higher is more plausible; roughly 0..120
    std::vector<ChordTone> tones;
};

struct AnalysisOptions
{
    int maxReadings = 10;
    int maxRootlessReadings = 3;
    bool includeRootless = true;
    float maxScoreGap = 28.0f;   // readings this far below the best one are dropped as noise
};

/** Reads a set of MIDI note numbers as chords, best reading first.
    The lowest note is treated as the bass. Octave doublings are ignored. */
std::vector<ChordReading> analyze (const std::vector<int>& midiNotes,
                                   const std::optional<KeyContext>& key,
                                   const AnalysisOptions& options = {});

/** Same, from a 12-bit pitch-class mask (bit 0 = C) and a bass pitch class.
    This is the entry point the audio detector will use. */
std::vector<ChordReading> analyzePitchClasses (unsigned pitchClassMask,
                                               int bassPitchClass,
                                               const std::optional<KeyContext>& key,
                                               const AnalysisOptions& options = {});

/** Spells a pitch class in the context of a key ("Bb" in F major, "A#" in B major). */
std::string pitchClassName (int pitchClass, const std::optional<KeyContext>& key);

/** Spells a MIDI note with its octave. middleCOctave is 3 for the Cubase/Yamaha
    convention (note 60 = C3) or 4 for the scientific one. */
std::string midiNoteName (int midiNote, const std::optional<KeyContext>& key, int middleCOctave = 3);

/** "C major", "F# minor". */
std::string keyName (const KeyContext& key);

} // namespace chordscope
