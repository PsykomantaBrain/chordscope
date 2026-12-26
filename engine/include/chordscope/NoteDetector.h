// Detects which notes are sounding in a mono audio stream.
// Pure C++17, no JUCE dependency. Not real-time safe (it allocates in prepare
// and is meant to be fed from a FIFO on a non-audio thread).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace chordscope
{

class NoteDetector
{
public:
    struct Settings
    {
        int lowestNote = 28;              // E1
        int highestNote = 96;             // C7
        int maxNotes = 8;
        float gateRms = 0.003f;           // about -50 dBFS; quieter input is treated as silence
        float relativeThreshold = 0.25f;  // a note must be this strong relative to the strongest
    };

    NoteDetector() = default;
    explicit NoteDetector (const Settings& s) : settings (s) {}

    /** Sets the sample rate and clears all state. */
    void prepare (double sampleRate);
    void reset();

    double getSampleRate() const { return sampleRate; }

    /** Feeds mono audio. Analysis runs internally every hop (about 45 ms). */
    void process (const float* samples, int numSamples);

    /** Notes that have been detected consistently over the last few frames, lowest first. */
    std::vector<int> getNotes() const;

    /** Notes found in the most recent frame alone, before smoothing. */
    const std::vector<int>& getLastFrameNotes() const { return frameNotes; }

private:
    struct Peak
    {
        float freq = 0;
        float amp = 0;    // compressed and normalised to the strongest peak
    };

    struct NoteMatch
    {
        float salience = 0;
        std::array<int, 13> peakIndex {};   // index into peaks per harmonic, -1 if none
        std::array<float, 13> amp {};
    };

    void analyseFrame();
    void findPeaks();
    NoteMatch matchNote (int note) const;
    void cancel (const NoteMatch& match);
    void updateHistory();
    void fft();

    Settings settings;
    double sampleRate = 0;
    int fftSize = 0;
    int hopSize = 0;

    std::vector<float> ring;
    int writePos = 0;
    int samplesSinceFrame = 0;
    int samplesSeen = 0;

    std::vector<float> window, re, im, mag, cosTable, sinTable;
    std::vector<int> bitReverse;
    std::vector<Peak> peaks;

    std::vector<int> frameNotes;
    std::array<std::uint8_t, 128> history {};   // one bit per recent frame
    std::array<bool, 128> active {};
};

} // namespace chordscope
