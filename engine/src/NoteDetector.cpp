#include "chordscope/NoteDetector.h"

#include <algorithm>
#include <cmath>

namespace chordscope
{
namespace
{

constexpr double pi = 3.14159265358979323846;
constexpr int numHarmonics = 12;
constexpr float minFreq = 35.0f;
constexpr float maxFreq = 6000.0f;
constexpr float peakFloor = 0.006f;            // peaks more than ~44 dB below the strongest are ignored
constexpr float toleranceRatio = 0.0234f;      // 40 cents either side of the expected partial
constexpr float fundamentalRatio = 0.15f;      // fundamental must be this strong relative to the note's partials
constexpr float absoluteSalienceFloor = 0.08f;

float noteFrequency (int note)
{
    return 440.0f * std::pow (2.0f, (float) (note - 69) / 12.0f);
}

int popcount8 (unsigned v)
{
    int n = 0;
    for (; v != 0; v >>= 1)
        n += (int) (v & 1u);
    return n;
}

} // namespace

void NoteDetector::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;

    // About 170-190 ms of audio: long enough to separate low notes, short enough to follow changes.
    fftSize = 8192;
    while ((double) fftSize < sampleRate * 0.17)
        fftSize *= 2;

    hopSize = fftSize / 4;

    ring.assign ((size_t) fftSize, 0.0f);
    re.assign ((size_t) fftSize, 0.0f);
    im.assign ((size_t) fftSize, 0.0f);
    mag.assign ((size_t) fftSize / 2, 0.0f);

    window.resize ((size_t) fftSize);
    for (int i = 0; i < fftSize; ++i)
        window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / fftSize));

    cosTable.resize ((size_t) fftSize / 2);
    sinTable.resize ((size_t) fftSize / 2);
    for (int i = 0; i < fftSize / 2; ++i)
    {
        cosTable[(size_t) i] = (float) std::cos (2.0 * pi * i / fftSize);
        sinTable[(size_t) i] = (float) -std::sin (2.0 * pi * i / fftSize);
    }

    int bits = 0;
    while ((1 << bits) < fftSize)
        ++bits;

    bitReverse.resize ((size_t) fftSize);
    for (int i = 0; i < fftSize; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if (i & (1 << b))
                r |= 1 << (bits - 1 - b);
        bitReverse[(size_t) i] = r;
    }

    reset();
}

void NoteDetector::reset()
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    writePos = 0;
    samplesSinceFrame = 0;
    samplesSeen = 0;
    frameNotes.clear();
    history.fill (0);
    active.fill (false);
}

void NoteDetector::process (const float* samples, int numSamples)
{
    if (fftSize == 0)
        return;

    for (int i = 0; i < numSamples; ++i)
    {
        ring[(size_t) writePos] = samples[i];
        writePos = (writePos + 1) % fftSize;
        samplesSeen = std::min (samplesSeen + 1, fftSize);

        if (++samplesSinceFrame >= hopSize)
        {
            samplesSinceFrame = 0;
            analyseFrame();
        }
    }
}

std::vector<int> NoteDetector::getNotes() const
{
    std::vector<int> notes;
    for (int n = 0; n < 128; ++n)
        if (active[(size_t) n])
            notes.push_back (n);
    return notes;
}

//==============================================================================

void NoteDetector::fft()
{
    const int n = fftSize;

    for (int i = 0; i < n; ++i)
    {
        const int j = bitReverse[(size_t) i];
        if (j > i)
        {
            std::swap (re[(size_t) i], re[(size_t) j]);
            std::swap (im[(size_t) i], im[(size_t) j]);
        }
    }

    for (int size = 2; size <= n; size *= 2)
    {
        const int half = size / 2;
        const int step = n / size;

        for (int start = 0; start < n; start += size)
        {
            for (int k = 0; k < half; ++k)
            {
                const float c = cosTable[(size_t) (k * step)];
                const float s = sinTable[(size_t) (k * step)];
                const size_t a = (size_t) (start + k);
                const size_t b = a + (size_t) half;
                const float tr = re[b] * c - im[b] * s;
                const float ti = re[b] * s + im[b] * c;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
            }
        }
    }
}

void NoteDetector::findPeaks()
{
    peaks.clear();

    const float binHz = (float) sampleRate / (float) fftSize;
    const int kMin = std::max (2, (int) std::ceil (minFreq / binHz));
    const int kMax = std::min (fftSize / 2 - 2, (int) std::floor (maxFreq / binHz));

    float maxMag = 0.0f;
    for (int k = kMin; k <= kMax; ++k)
    {
        const float m = std::sqrt (re[(size_t) k] * re[(size_t) k] + im[(size_t) k] * im[(size_t) k]);
        mag[(size_t) k] = m;
        maxMag = std::max (maxMag, m);
    }

    if (maxMag <= 0.0f)
        return;

    const float floorMag = maxMag * peakFloor;

    for (int k = kMin + 1; k < kMax; ++k)
    {
        const float m = mag[(size_t) k];
        if (m <= floorMag || m <= mag[(size_t) k - 1] || m < mag[(size_t) k + 1])
            continue;

        // Parabolic interpolation on log magnitude gives sub-bin frequency accuracy.
        const float a = std::log (mag[(size_t) k - 1] + 1.0e-12f);
        const float b = std::log (m);
        const float c = std::log (mag[(size_t) k + 1] + 1.0e-12f);
        const float denom = a - 2.0f * b + c;
        const float offset = denom < 0.0f ? std::clamp (0.5f * (a - c) / denom, -0.5f, 0.5f) : 0.0f;
        const float peakLog = b - 0.25f * (a - c) * offset;

        // Square-root compression lets quieter notes register next to louder ones.
        peaks.push_back ({ ((float) k + offset) * binHz, std::sqrt (std::exp (peakLog) / maxMag) });
    }
}

NoteDetector::NoteMatch NoteDetector::matchNote (int note) const
{
    NoteMatch match;
    match.peakIndex.fill (-1);

    const float f0 = noteFrequency (note);
    const float binHz = (float) sampleRate / (float) fftSize;
    float strongest = 0.0f;
    float sum = 0.0f;

    for (int h = 1; h <= numHarmonics; ++h)
    {
        const float target = f0 * (float) h;
        if (target > maxFreq)
            break;

        const float tolerance = std::max (target * toleranceRatio, 1.2f * binHz);

        auto it = std::lower_bound (peaks.begin(), peaks.end(), target - tolerance,
                                    [] (const Peak& p, float f) { return p.freq < f; });

        float bestScore = 0.0f;
        for (; it != peaks.end() && it->freq <= target + tolerance; ++it)
        {
            // Prefer peaks close to the exact partial, so neighbouring semitones do not tie.
            const float closeness = 1.0f - 0.5f * std::abs (it->freq - target) / tolerance;
            const float score = it->amp * closeness;

            if (score > bestScore)
            {
                bestScore = score;
                match.peakIndex[(size_t) h] = (int) (it - peaks.begin());
                match.amp[(size_t) h] = it->amp;
            }
        }

        strongest = std::max (strongest, match.amp[(size_t) h]);
        sum += bestScore * std::pow ((float) h, -0.6f);
    }

    // Without its own fundamental a candidate is just a subharmonic of a real note.
    if (match.amp[1] > 0.0f && match.amp[1] >= fundamentalRatio * strongest)
        match.salience = sum;

    return match;
}

void NoteDetector::cancel (const NoteMatch& match)
{
    // Remove the note's partials from the spectrum. Each harmonic is removed up to
    // the average level of the harmonics either side, so a partial that sticks out
    // (because another note shares it) keeps the excess.
    for (int h = 1; h <= numHarmonics; ++h)
    {
        const int index = match.peakIndex[(size_t) h];
        if (index < 0)
            continue;

        float removal = match.amp[(size_t) h];

        if (h > 1)
        {
            float neighbours = match.amp[(size_t) h - 1];
            if (h < numHarmonics)
                neighbours = 0.5f * (neighbours + match.amp[(size_t) h + 1]);

            // Always remove at least 30%, so timbres with weak even harmonics
            // do not leave their odd ones behind as phantom notes.
            removal = std::min (removal, std::max (neighbours, 0.3f * removal));
        }

        auto& amp = peaks[(size_t) index].amp;
        amp = std::max (0.0f, amp - removal);
    }
}

void NoteDetector::analyseFrame()
{
    frameNotes.clear();

    double energy = 0.0;
    for (int i = 0; i < fftSize; ++i)
    {
        const float sample = ring[(size_t) ((writePos + i) % fftSize)];
        energy += (double) sample * sample;
        re[(size_t) i] = sample * window[(size_t) i];
        im[(size_t) i] = 0.0f;
    }

    const float rms = (float) std::sqrt (energy / (double) std::max (1, samplesSeen));

    if (rms >= settings.gateRms)
    {
        fft();
        findPeaks();

        float firstSalience = 0.0f;

        while ((int) frameNotes.size() < settings.maxNotes)
        {
            NoteMatch best;
            int bestNote = -1;

            for (int note = settings.lowestNote; note <= settings.highestNote; ++note)
            {
                const auto match = matchNote (note);
                if (match.salience > best.salience)
                {
                    best = match;
                    bestNote = note;
                }
            }

            if (bestNote < 0 || best.salience < absoluteSalienceFloor)
                break;

            if (frameNotes.empty())
                firstSalience = best.salience;
            else if (best.salience < settings.relativeThreshold * firstSalience)
                break;

            frameNotes.push_back (bestNote);
            cancel (best);
        }

        std::sort (frameNotes.begin(), frameNotes.end());
    }

    updateHistory();
}

void NoteDetector::updateHistory()
{
    for (auto& h : history)
        h = (std::uint8_t) (h << 1);

    for (int note : frameNotes)
        history[(size_t) note] |= 1u;

    for (size_t n = 0; n < history.size(); ++n)
    {
        // Turn on after 3 of the last 4 frames; turn off after 3 frames of absence.
        if (! active[n])
            active[n] = popcount8 (history[n] & 0x0fu) >= 3;
        else
            active[n] = (history[n] & 0x07u) != 0;
    }
}

} // namespace chordscope
