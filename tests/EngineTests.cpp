// Dependency-free tests for the chord engine. Exits non-zero on any failure.
// Run with --dump to also print the full reading list for a few note sets.
#include "chordscope/ChordEngine.h"

#include <algorithm>
#include <cstring>
#include <iostream>

using namespace chordscope;

namespace
{

int failures = 0;
int checks = 0;

void expect (bool ok, const std::string& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::cout << "FAIL: " << what << "\n";
    }
}

void expectEq (const std::string& actual, const std::string& expected, const std::string& what)
{
    expect (actual == expected, what + " - expected \"" + expected + "\", got \"" + actual + "\"");
}

const std::optional<KeyContext> noKey;
std::optional<KeyContext> major (int tonic) { return KeyContext { tonic, Mode::Major }; }
std::optional<KeyContext> minor (int tonic) { return KeyContext { tonic, Mode::Minor }; }

std::string top (const std::vector<int>& notes, const std::optional<KeyContext>& key)
{
    const auto r = analyze (notes, key);
    return r.empty() ? "<none>" : r.front().name;
}

std::string topRoman (const std::vector<int>& notes, const std::optional<KeyContext>& key)
{
    const auto r = analyze (notes, key);
    return r.empty() ? "<none>" : r.front().roman;
}

bool lists (const std::vector<int>& notes, const std::optional<KeyContext>& key, const std::string& name)
{
    const auto r = analyze (notes, key);
    return std::any_of (r.begin(), r.end(), [&] (const ChordReading& c) { return c.name == name; });
}

std::string spelledTones (const std::vector<int>& notes, const std::optional<KeyContext>& key)
{
    const auto r = analyze (notes, key);
    std::string out;
    if (! r.empty())
        for (const auto& t : r.front().tones)
            out += (out.empty() ? "" : " ") + t.name;
    return out;
}

void dump (const std::string& title, const std::vector<int>& notes, const std::optional<KeyContext>& key)
{
    std::cout << "\n" << title << (key ? "  [" + keyName (*key) + "]" : "  [no key]") << "\n";
    for (const auto& r : analyze (notes, key))
    {
        std::cout << "  " << r.score << "  " << r.name;
        if (! r.roman.empty()) std::cout << "  (" << r.roman << ")";
        std::cout << "  - " << r.detail << "  {";
        for (const auto& t : r.tones) std::cout << " " << t.name << ":" << t.degree;
        std::cout << " }\n";
    }
}

// Pitch classes, for readable note lists.
enum { C = 0, Cs, D, Eb, E, F, Fs, G, Ab, A, Bb, B };
int n (int pc, int octave) { return 12 * (octave + 2) + pc; }   // n (C, 3) == 60

} // namespace

int main (int argc, char** argv)
{
    // Triads and inversions
    expectEq (top ({ n (C, 3), n (E, 3), n (G, 3) }, major (C)), "C", "C major triad");
    expectEq (topRoman ({ n (C, 3), n (E, 3), n (G, 3) }, major (C)), "I", "C major is I in C");
    expectEq (top ({ n (E, 3), n (G, 3), n (C, 4) }, major (C)), "C/E", "first inversion");
    expectEq (top ({ n (G, 2), n (C, 3), n (E, 3) }, major (C)), "C/G", "second inversion");
    expectEq (top ({ n (A, 2), n (C, 3), n (E, 3) }, major (C)), "Am", "A minor triad");
    expectEq (topRoman ({ n (A, 2), n (C, 3), n (E, 3) }, major (C)), "vi", "Am is vi in C");
    expectEq (top ({ n (C, 3), n (F, 3), n (G, 3) }, major (C)), "Csus4", "sus4");
    expectEq (top ({ n (C, 3), n (E, 3), n (Ab, 3) }, noKey), "Caug", "augmented takes the bass as root");
    expectEq (top ({ n (C, 2), n (E, 3), n (G, 3), n (C, 4), n (E, 4) }, major (C)), "C", "doublings are ignored");

    // Key context decides between readings of the same notes
    const std::vector<int> c6 { n (C, 3), n (E, 3), n (G, 3), n (A, 3) };
    expectEq (top (c6, major (C)), "C6", "C E G A in C major");
    expectEq (top (c6, minor (A)), "Am7/C", "C E G A in A minor");
    expect (lists (c6, major (C), "Am7/C"), "C6 also lists Am7/C");
    expectEq (top ({ n (A, 2), n (C, 3), n (E, 3), n (G, 3) }, major (C)), "Am7", "A in the bass makes it Am7");

    // Sevenths, shells and extensions
    expectEq (top ({ n (G, 2), n (B, 2), n (D, 3), n (F, 3) }, major (C)), "G7", "dominant seventh");
    expectEq (topRoman ({ n (G, 2), n (B, 2), n (D, 3), n (F, 3) }, major (C)), "V7", "G7 is V7 in C");
    expectEq (top ({ n (C, 3), n (E, 3), n (Bb, 3) }, major (F)), "C7", "shell voicing without the fifth");
    expectEq (top ({ n (C, 3), n (E, 3), n (G, 3), n (B, 3), n (D, 4) }, major (C)), "Cmaj9", "major ninth");
    expectEq (top ({ n (D, 3), n (F, 3), n (A, 3), n (C, 4) }, major (C)), "Dm7", "ii7");
    expectEq (topRoman ({ n (D, 3), n (F, 3), n (A, 3), n (C, 4) }, major (C)), "ii7", "Dm7 is ii7 in C");
    expectEq (top ({ n (E, 2), n (Ab, 3), n (D, 4), n (G, 4) }, minor (A)), "E7#9", "altered dominant");
    expectEq (top ({ n (C, 3), n (Bb, 3), n (E, 4), n (A, 4) }, major (F)), "C13", "13th without 5th or 9th");

    // Rootless and slash readings
    const std::vector<int> bdim { n (B, 2), n (D, 3), n (F, 3) };
    expectEq (top (bdim, major (C)), "Bdim", "diminished triad");
    expect (lists (bdim, major (C), "G7 (no root)"), "Bdim also reads as rootless G7");

    const std::vector<int> em7b5 { n (E, 3), n (G, 3), n (Bb, 3), n (D, 4) };
    expectEq (top (em7b5, major (F)), "Em7b5", "half-diminished");
    expect (lists (em7b5, major (F), "C9 (no root)"), "Em7b5 also reads as rootless C9");
    expect (lists (em7b5, major (F), "Gm6/E"), "Em7b5 also reads as Gm6/E");

    const std::vector<int> cOverD { n (D, 2), n (E, 3), n (G, 3), n (C, 4) };
    expect (lists (cOverD, major (G), "C/D"), "triad over a foreign bass");
    expect (lists (cOverD, major (G), "D9sus4"), "same notes as a sus chord");

    // Function
    expectEq (topRoman ({ n (D, 3), n (Fs, 3), n (A, 3), n (C, 4) }, major (C)), "V7/V", "secondary dominant");
    expectEq (topRoman ({ n (E, 3), n (Ab, 3), n (B, 3), n (D, 4) }, minor (A)), "V7", "dominant of a minor key");
    expectEq (top ({ n (Ab, 2), n (B, 2), n (D, 3), n (F, 3) }, minor (A)), "G#dim7", "leading-tone diminished seventh");
    expectEq (topRoman ({ n (Bb, 2), n (D, 3), n (F, 3) }, major (C)), "bVII", "borrowed chord");

    // Spelling follows the key
    expectEq (top ({ n (Bb, 2), n (D, 3), n (F, 3) }, major (F)), "Bb", "flat key");
    expectEq (top ({ n (Bb, 2), n (Cs, 3), n (F, 3) }, major (B)), "A#m", "sharp key");
    expectEq (spelledTones ({ n (Bb, 2), n (Cs, 3), n (F, 3) }, major (B)), "A# C# E#", "tones spelled from the root");
    expectEq (spelledTones ({ n (C, 3), n (E, 3), n (G, 3), n (Bb, 3) }, major (F)), "C E G Bb", "C7 tones");
    expectEq (top ({ n (Cs, 3), n (F, 3), n (Ab, 3) }, noKey), "C#", "no key: C#");
    expectEq (top ({ n (Eb, 3), n (G, 3), n (Bb, 3) }, noKey), "Eb", "no key: Eb");
    expectEq (pitchClassName (Fs, major (Cs)), "Gb", "Gb in Db major");
    expectEq (pitchClassName (Fs, major (D)), "F#", "F# in D major");
    expectEq (keyName ({ Fs, Mode::Minor }), "F# minor", "key name");
    expectEq (midiNoteName (60, noKey), "C3", "middle C is C3 in Cubase");
    expectEq (midiNoteName (60, noKey, 4), "C4", "middle C is C4 scientifically");

    // Small and odd inputs
    expect (analyze ({}, major (C)).empty(), "no notes, no readings");
    expect (analyze ({ 60 }, major (C)).empty(), "one note, no readings");
    expect (analyze ({ 60, 72, 84 }, major (C)).empty(), "octaves only, no readings");
    expectEq (top ({ n (C, 3), n (G, 3) }, major (C)), "C5", "power chord");
    expect (lists ({ n (C, 3), n (E, 3) }, major (C), "C + E"), "two notes list the interval");
    expect (! analyze ({ n (C, 3), n (E, 3), n (G, 3), n (Cs, 4), n (Fs, 4) }, noKey).empty(), "unusual set still gets a reading");
    analyze ({ n (C, 3), n (Cs, 3), n (D, 3) }, major (C));   // a cluster must not crash
    analyze ({ -5, 200, 60, 64, 67 }, major (C));             // out-of-range notes are ignored

    for (unsigned mask = 0; mask < 4096; ++mask)              // every pitch-class set, every bass
        for (int bass = 0; bass < 12; ++bass)
            for (const auto& r : analyzePitchClasses (mask, bass, minor (D)))
                if (r.name.empty() || r.tones.empty())
                    expect (false, "empty reading for mask " + std::to_string (mask));

    if (argc > 1 && std::strcmp (argv[1], "--dump") == 0)
    {
        dump ("C E G A", c6, major (C));
        dump ("C E G A", c6, minor (A));
        dump ("B D F", bdim, major (C));
        dump ("E G Bb D", em7b5, major (F));
        dump ("D E G C", cOverD, major (G));
        dump ("C E G# ", { n (C, 3), n (E, 3), n (Ab, 3) }, noKey);
        dump ("C E G C# F#", { n (C, 3), n (E, 3), n (G, 3), n (Cs, 4), n (Fs, 4) }, noKey);
        dump ("F A C E G (bass F)", { n (F, 2), n (A, 2), n (C, 3), n (E, 3), n (G, 3) }, major (C));
        dump ("C E", { n (C, 3), n (E, 3) }, major (C));
    }

    std::cout << "\n" << (checks - failures) << "/" << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
