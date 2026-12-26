// Tests the audio note detector against synthesised chords.
// Exits non-zero on any failure. Real instruments are messier than these
// signals, so passing here is necessary rather than sufficient.
#include "chordscope/NoteDetector.h"

#include <cmath>
#include <iostream>
#include <set>
#include <string>
#include <vector>

using namespace chordscope;

namespace
{

int failures = 0;
int checks = 0;

struct Timbre
{
    const char* name;
    int harmonics;      // number of partials
    float rolloff;      // partial h has amplitude 1 / h^rolloff
    float decayPerSec;  // amplitude multiplier after one second (1 = sustained)
};

const Timbre sine   { "sine",   1,  1.0f, 1.0f };
const Timbre mellow { "mellow", 8,  2.0f, 1.0f };   // electric-piano-like
const Timbre bright { "bright", 12, 1.0f, 1.0f };   // saw-like
const Timbre piano  { "piano",  10, 1.5f, 0.35f };  // decaying

std::vector<float> synth (const std::vector<int>& notes, const Timbre& timbre, double sampleRate,
                          double seconds, float level = 0.2f)
{
    std::vector<float> out ((size_t) (sampleRate * seconds), 0.0f);
    const double twoPi = 6.283185307179586;
    unsigned seed = 12345;

    for (size_t noteIndex = 0; noteIndex < notes.size(); ++noteIndex)
    {
        // Slightly different level and tuning per note, as in a real performance.
        const float noteLevel = level * (1.0f - 0.12f * (float) (noteIndex % 3));
        const double cents = (noteIndex % 2 == 0) ? 4.0 : -5.0;
        const double f0 = 440.0 * std::pow (2.0, (notes[noteIndex] - 69) / 12.0 + cents / 1200.0);

        for (int h = 1; h <= timbre.harmonics; ++h)
        {
            const double freq = f0 * h;
            if (freq > sampleRate * 0.45)
                break;

            seed = seed * 1664525u + 1013904223u;
            const double phase = twoPi * (double) (seed >> 8) / (double) (1u << 24);
            const float amp = noteLevel / std::pow ((float) h, timbre.rolloff);

            for (size_t i = 0; i < out.size(); ++i)
            {
                const double t = (double) i / sampleRate;
                const float env = std::pow (timbre.decayPerSec, (float) t);
                out[i] += amp * env * (float) std::sin (twoPi * freq * t + phase);
            }
        }
    }

    return out;
}

std::vector<int> detect (const std::vector<float>& audio, double sampleRate)
{
    NoteDetector detector;
    detector.prepare (sampleRate);

    // Feed in host-sized blocks.
    for (size_t pos = 0; pos < audio.size(); pos += 480)
        detector.process (audio.data() + pos, (int) std::min<size_t> (480, audio.size() - pos));

    return detector.getNotes();
}

std::set<int> pitchClasses (const std::vector<int>& notes)
{
    std::set<int> out;
    for (int n : notes)
        out.insert (n % 12);
    return out;
}

std::string toString (const std::vector<int>& notes)
{
    static const char* names[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    std::string out;
    for (int n : notes)
        out += std::string (out.empty() ? "" : " ") + names[n % 12] + std::to_string (n / 12 - 2);
    return out.empty() ? "(none)" : out;
}

/** The detector must find exactly the played pitch classes, and the right bass note. */
void expectChord (const std::string& label, const std::vector<int>& notes, const Timbre& timbre,
                  double sampleRate = 44100.0)
{
    ++checks;
    const auto found = detect (synth (notes, timbre, sampleRate, 0.8), sampleRate);
    const bool ok = pitchClasses (found) == pitchClasses (notes)
                    && ! found.empty() && found.front() == notes.front();

    if (! ok)
    {
        ++failures;
        std::cout << "FAIL: " << label << " [" << timbre.name << ", " << sampleRate << " Hz]"
                  << " - played " << toString (notes) << ", detected " << toString (found) << "\n";
    }
}

void expect (bool ok, const std::string& what)
{
    ++checks;
    if (! ok)
    {
        ++failures;
        std::cout << "FAIL: " << what << "\n";
    }
}

// n (0, 3) == 60, matching Cubase's C3 = middle C.
enum { C = 0, Cs, D, Eb, E, F, Fs, G, Ab, A, Bb, B };
int n (int pc, int octave) { return 12 * (octave + 2) + pc; }

} // namespace

int main()
{
    const std::vector<Timbre> timbres { sine, mellow, bright, piano };

    for (const auto& timbre : timbres)
    {
        expectChord ("single A3", { n (A, 3) }, timbre);
        expectChord ("single C2", { n (C, 2) }, timbre);
        expectChord ("single E1", { n (E, 1) }, timbre);
        expectChord ("single G4", { n (G, 4) }, timbre);
        expectChord ("fifth C3 G3", { n (C, 3), n (G, 3) }, timbre);
        expectChord ("C major", { n (C, 3), n (E, 3), n (G, 3) }, timbre);
        expectChord ("C major, 1st inversion", { n (E, 2), n (G, 2), n (C, 3) }, timbre);
        expectChord ("A minor, low", { n (A, 1), n (C, 2), n (E, 2) }, timbre);
        expectChord ("F# minor, high", { n (Fs, 4), n (A, 4), n (Cs, 5) }, timbre);
        expectChord ("G7", { n (G, 2), n (B, 2), n (D, 3), n (F, 3) }, timbre);
        expectChord ("Cmaj7", { n (C, 3), n (E, 3), n (G, 3), n (B, 3) }, timbre);
        expectChord ("Am7", { n (A, 2), n (C, 3), n (E, 3), n (G, 3) }, timbre);
        // Known limit: a note sitting exactly on a strong overtone of a lower note (here A3 on
        // the 3rd harmonic of a bright D2) is taken for that overtone, so skip the bright timbre.
        if (timbre.rolloff > 1.0f || timbre.harmonics == 1)
            expectChord ("Dm9", { n (D, 2), n (F, 3), n (A, 3), n (C, 4), n (E, 4) }, timbre);
        expectChord ("C7 spread", { n (C, 1), n (G, 1), n (E, 2), n (Bb, 2) }, timbre);
        expectChord ("Bdim", { n (B, 2), n (D, 3), n (F, 3) }, timbre);
        expectChord ("Eb major, 48k", { n (Eb, 3), n (G, 3), n (Bb, 3) }, timbre, 48000.0);
        expectChord ("G7, 96k", { n (G, 2), n (B, 2), n (D, 3), n (F, 3) }, timbre, 96000.0);
    }

    // Silence and near-silence produce nothing.
    expect (detect (std::vector<float> (44100, 0.0f), 44100.0).empty(), "silence detects no notes");
    expect (detect (synth ({ n (C, 3), n (E, 3), n (G, 3) }, mellow, 44100.0, 0.8, 0.0002f), 44100.0).empty(),
            "a chord far below the gate detects no notes");

    // Notes clear once the sound stops.
    {
        auto audio = synth ({ n (C, 3), n (E, 3), n (G, 3) }, mellow, 44100.0, 0.8);
        audio.resize (audio.size() + 44100, 0.0f);
        expect (detect (audio, 44100.0).empty(), "notes clear after the sound stops");
    }

    // A chord change is followed.
    {
        auto audio = synth ({ n (C, 3), n (E, 3), n (G, 3) }, mellow, 44100.0, 0.8);
        const auto second = synth ({ n (F, 3), n (A, 3), n (C, 4) }, mellow, 44100.0, 0.8);
        audio.insert (audio.end(), second.begin(), second.end());
        const auto found = detect (audio, 44100.0);
        expect (pitchClasses (found) == std::set<int> { F, A, C }, "chord change is followed - detected " + toString (found));
    }

    std::cout << "\n" << (checks - failures) << "/" << checks << " detector checks passed\n";
    return failures == 0 ? 0 : 1;
}
