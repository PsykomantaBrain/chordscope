#include "chordscope/ChordEngine.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>

namespace chordscope
{
namespace
{

//==============================================================================
// Small helpers

int mod12 (int v) { return ((v % 12) + 12) % 12; }

int popcount12 (unsigned m)
{
    int n = 0;
    for (int i = 0; i < 12; ++i)
        n += (m >> i) & 1u;
    return n;
}

/** Rotates a pitch-class mask so that `root` lands on bit 0. */
unsigned relativeTo (unsigned mask, int root)
{
    unsigned out = 0;
    for (int i = 0; i < 12; ++i)
        if (mask & (1u << mod12 (root + i)))
            out |= 1u << i;
    return out;
}

//==============================================================================
// Note spelling

constexpr int letterPc[7] = { 0, 2, 4, 5, 7, 9, 11 };
constexpr char letterChar[7] = { 'C', 'D', 'E', 'F', 'G', 'A', 'B' };

struct Spelled
{
    int letter = 0;   // 0 = C ... 6 = B
    int acc = 0;      // -1 flat, +1 sharp
};

std::string toString (Spelled s)
{
    std::string out (1, letterChar[s.letter]);
    for (int i = 0; i < s.acc; ++i)  out += '#';
    for (int i = 0; i < -s.acc; ++i) out += 'b';
    return out;
}

const Spelled sharpTable[12]   = { {0,0},{0,1},{1,0},{1,1},{2,0},{3,0},{3,1},{4,0},{4,1},{5,0},{5,1},{6,0} };
const Spelled flatTable[12]    = { {0,0},{1,-1},{1,0},{2,-1},{2,0},{3,0},{4,-1},{4,0},{5,-1},{5,0},{6,-1},{6,0} };
// Used when there is no key: the most commonly seen name for each black key.
const Spelled neutralTable[12] = { {0,0},{0,1},{1,0},{2,-1},{2,0},{3,0},{3,1},{4,0},{5,-1},{5,0},{6,-1},{6,0} };

// Conventional tonic names: Db major rather than C# major, C# minor rather than Db minor.
const Spelled majorTonic[12] = { {0,0},{1,-1},{1,0},{2,-1},{2,0},{3,0},{3,1},{4,0},{5,-1},{5,0},{6,-1},{6,0} };
const Spelled minorTonic[12] = { {0,0},{0,1},{1,0},{2,-1},{2,0},{3,0},{3,1},{4,0},{4,1},{5,0},{6,-1},{6,0} };

/** Spells a pitch class on a given letter; falls back to a plain name rather
    than producing double sharps or flats. */
Spelled spellOnLetter (int pc, int letter)
{
    const int acc = mod12 (pc - letterPc[letter] + 6) - 6;
    if (std::abs (acc) > 1)
        return acc < 0 ? flatTable[pc] : sharpTable[pc];
    return { letter, acc };
}

/** Where a semitone offset from the tonic sits in the key: which scale degree
    (0..6) and whether it is lowered or raised relative to the key's own scale. */
struct DegreeInfo
{
    int degree = 0;
    int alt = 0;
};

// Chromatic notes in major read as bII, bIII, #IV, bVI, bVII.
const DegreeInfo majorDegrees[12] = { {0,0},{1,-1},{1,0},{2,-1},{2,0},{3,0},{3,1},{4,0},{5,-1},{5,0},{6,-1},{6,0} };
// Minor is measured against natural minor, so III, VI and VII carry no accidental
// and the raised 3rd, 6th and 7th read as sharps.
const DegreeInfo minorDegrees[12] = { {0,0},{1,-1},{1,0},{2,0},{2,1},{3,0},{3,1},{4,0},{5,0},{5,1},{6,0},{6,1} };

constexpr unsigned majorScaleMask        = 0b101010110101; // 0 2 4 5 7 9 11
constexpr unsigned naturalMinorScaleMask = 0b010110101101; // 0 2 3 5 7 8 10
constexpr unsigned minorScaleMask        = naturalMinorScaleMask | (1u << 11); // plus the leading tone

DegreeInfo degreeInKey (int pc, const KeyContext& key)
{
    const int s = mod12 (pc - key.tonic);
    return key.mode == Mode::Major ? majorDegrees[s] : minorDegrees[s];
}

Spelled tonicSpelling (const KeyContext& key)
{
    return key.mode == Mode::Major ? majorTonic[mod12 (key.tonic)] : minorTonic[mod12 (key.tonic)];
}

Spelled spellInKey (int pc, const std::optional<KeyContext>& key)
{
    pc = mod12 (pc);
    if (! key)
        return neutralTable[pc];

    const auto info = degreeInKey (pc, *key);
    return spellOnLetter (pc, (tonicSpelling (*key).letter + info.degree) % 7);
}

//==============================================================================
// Chord dictionary

struct Tone
{
    int semis = 0;          // above the root, 0..11
    int degreeNumber = 1;   // 1..13, decides which letter the tone is spelled on
    std::string label;      // "b7", "#11"
    bool optional = false;  // may be left out of a voicing
};

struct Template
{
    std::string name;       // suffix after the root: "", "m7", "7#9"
    std::vector<Tone> tones;
    float complexity = 0;   // small penalty so plainer names win ties
    unsigned mask = 0;
    unsigned optionalMask = 0;
    bool dominant = false;        // major 3rd + minor 7th
    bool minorQuality = false;    // lower-case Roman numeral
    bool rootlessAllowed = false;
    std::string romanSuffix;
};

int baseSemitones (int degreeNumber)
{
    switch (degreeNumber)
    {
        case 1:  return 0;
        case 2:  case 9:  return 2;
        case 3:  return 4;
        case 4:  case 11: return 5;
        case 5:  return 7;
        case 6:  case 13: return 9;
        case 7:  return 11;
        default: return 0;
    }
}

std::string romanSuffixFor (const std::string& name)
{
    if (name == "m7b5")      return "\xC3\xB8" "7";          // half-diminished
    if (name == "dim7")      return "\xC2\xB0" "7";
    if (name == "dim")       return "\xC2\xB0";
    if (name == "dim(maj7)") return "\xC2\xB0(maj7)";
    if (name == "aug")       return "+";
    if (name.rfind ("maj", 0) == 0) return name;
    if (! name.empty() && name[0] == 'm') return name.substr (1);   // case carries "minor"
    return name;
}

/** Builds a template from a formula such as "1 3 (5) b7 9". Parentheses mark
    tones a voicing may leave out. */
Template makeTemplate (const std::string& name, const std::string& formula, float complexity)
{
    Template t;
    t.name = name;
    t.complexity = complexity;

    std::istringstream in (formula);
    std::string token;
    bool hasThird = false, hasSixthOrSeventh = false;

    while (in >> token)
    {
        Tone tone;
        if (token.front() == '(')
        {
            tone.optional = true;
            token = token.substr (1, token.size() - 2);
        }

        tone.label = token;
        int acc = 0;
        size_t i = 0;
        for (; i < token.size() && (token[i] == 'b' || token[i] == '#'); ++i)
            acc += token[i] == '#' ? 1 : -1;

        tone.degreeNumber = std::stoi (token.substr (i));
        tone.semis = mod12 (baseSemitones (tone.degreeNumber) + acc);

        t.mask |= 1u << tone.semis;
        if (tone.optional)
            t.optionalMask |= 1u << tone.semis;

        hasThird |= tone.degreeNumber == 3;
        hasSixthOrSeventh |= tone.degreeNumber == 6 || tone.degreeNumber == 7;
        t.tones.push_back (tone);
    }

    const bool major3 = (t.mask & (1u << 4)) != 0;
    const bool minor3 = (t.mask & (1u << 3)) != 0 && ! major3;
    t.dominant = major3 && (t.mask & (1u << 10)) != 0;
    t.minorQuality = minor3;
    t.rootlessAllowed = t.tones.size() >= 4 && hasThird && hasSixthOrSeventh;
    t.romanSuffix = romanSuffixFor (name);
    return t;
}

const std::vector<Template>& dictionary()
{
    static const std::vector<Template> dict = {
        // Triads and dyads
        makeTemplate ("",          "1 3 (5)",               0.0f),
        makeTemplate ("m",         "1 b3 (5)",              0.0f),
        makeTemplate ("dim",       "1 b3 b5",               1.0f),
        makeTemplate ("aug",       "1 3 #5",                2.0f),
        makeTemplate ("sus2",      "1 2 5",                 3.0f),
        makeTemplate ("sus4",      "1 4 5",                 3.0f),
        makeTemplate ("5",         "1 5",                   2.0f),
        // Sixths
        makeTemplate ("6",         "1 3 (5) 6",             3.0f),
        makeTemplate ("m6",        "1 b3 (5) 6",            3.0f),
        makeTemplate ("6/9",       "1 3 (5) 6 9",           5.0f),
        makeTemplate ("m6/9",      "1 b3 (5) 6 9",          5.0f),
        // Sevenths
        makeTemplate ("maj7",      "1 3 (5) 7",             1.0f),
        makeTemplate ("7",         "1 3 (5) b7",            1.0f),
        makeTemplate ("m7",        "1 b3 (5) b7",           1.0f),
        makeTemplate ("m(maj7)",   "1 b3 (5) 7",            3.0f),
        makeTemplate ("m7b5",      "1 b3 b5 b7",            2.0f),
        makeTemplate ("dim7",      "1 b3 b5 bb7",           2.0f),
        makeTemplate ("dim(maj7)", "1 b3 b5 7",             6.0f),
        makeTemplate ("7sus4",     "1 4 (5) b7",            3.0f),
        makeTemplate ("7sus2",     "1 2 (5) b7",            5.0f),
        makeTemplate ("maj7#5",    "1 3 #5 7",              5.0f),
        makeTemplate ("7#5",       "1 3 #5 b7",             4.0f),
        makeTemplate ("7b5",       "1 3 b5 b7",             4.0f),
        // Added tones
        makeTemplate ("add9",      "1 3 (5) 9",             3.0f),
        makeTemplate ("m(add9)",   "1 b3 (5) 9",            3.0f),
        makeTemplate ("add11",     "1 3 5 11",              6.0f),
        makeTemplate ("m(add11)",  "1 b3 5 11",             5.0f),
        // Ninths
        makeTemplate ("maj9",      "1 3 (5) 7 9",           2.0f),
        makeTemplate ("9",         "1 3 (5) b7 9",          2.0f),
        makeTemplate ("m9",        "1 b3 (5) b7 9",         2.0f),
        makeTemplate ("m(maj9)",   "1 b3 (5) 7 9",          4.0f),
        makeTemplate ("9sus4",     "1 4 (5) b7 9",          4.0f),
        makeTemplate ("7b9",       "1 3 (5) b7 b9",         4.0f),
        makeTemplate ("7#9",       "1 3 (5) b7 #9",         4.0f),
        // Elevenths
        makeTemplate ("11",        "1 3 (5) b7 (9) 11",     6.0f),
        makeTemplate ("m11",       "1 b3 (5) b7 (9) 11",    3.0f),
        makeTemplate ("maj7#11",   "1 3 (5) 7 #11",         4.0f),
        makeTemplate ("maj9#11",   "1 3 (5) 7 9 #11",       4.0f),
        makeTemplate ("7#11",      "1 3 (5) b7 #11",        4.0f),
        makeTemplate ("9#11",      "1 3 (5) b7 9 #11",      4.0f),
        // Thirteenths
        makeTemplate ("13",        "1 3 (5) b7 (9) 13",     3.0f),
        makeTemplate ("maj13",     "1 3 (5) 7 (9) 13",      3.0f),
        makeTemplate ("m13",       "1 b3 (5) b7 (9) 13",    4.0f),
        makeTemplate ("13#11",     "1 3 (5) b7 (9) #11 13", 6.0f),
        // Altered dominants
        makeTemplate ("7b13",      "1 3 5 b7 b13",          5.0f),
        makeTemplate ("7#5b9",     "1 3 #5 b7 b9",          6.0f),
        makeTemplate ("7#5#9",     "1 3 #5 b7 #9",          6.0f),
        makeTemplate ("7b9#11",    "1 3 (5) b7 b9 #11",     6.0f),
        makeTemplate ("13b9",      "1 3 (5) b7 b9 13",      6.0f),
    };
    return dict;
}

//==============================================================================
// Scoring constants. Readings start at 100 and lose or gain points.

constexpr float baseScore            = 100.0f;
constexpr float omittedFifthPenalty  = 4.0f;    // normal in 7th chords and up
constexpr float bareTriadNo5Penalty  = 14.0f;   // a third on its own is a weak triad
constexpr float omittedOtherPenalty  = 1.0f;    // e.g. a 13th chord without its 9th
constexpr float rootlessPenalty      = 22.0f;
constexpr float foreignBassPenalty   = 10.0f;
constexpr float extraTonePenalty     = 15.0f;

constexpr float keyRootDiatonic      = 4.0f;
constexpr float keyRootChromatic     = -3.0f;
constexpr float keyAllDiatonic       = 6.0f;
constexpr float keyPerChromaticTone  = -2.5f;
constexpr float keyTonicBonus        = 6.0f;
constexpr float keyDominantBonus     = 4.0f;
constexpr float keySubdominantBonus  = 3.0f;
constexpr float keyOtherDegreeBonus  = 1.0f;
constexpr float secondaryDominantBonus = 3.0f;

const char* const romanNumerals[7] = { "I", "II", "III", "IV", "V", "VI", "VII" };
const char* const romanNumeralsLower[7] = { "i", "ii", "iii", "iv", "v", "vi", "vii" };
const char* const extraToneLabels[12] = { "1", "b9", "9", "#9", "3", "11", "#11", "5", "b13", "13", "b7", "7" };
const char* const intervalNames[12] = { "unison", "minor 2nd", "major 2nd", "minor 3rd", "major 3rd", "perfect 4th",
                                        "tritone", "perfect 5th", "minor 6th", "major 6th", "minor 7th", "major 7th" };

std::string numeralFor (int pc, const KeyContext& key, bool lowerCase)
{
    const auto info = degreeInKey (pc, key);
    std::string out = info.alt < 0 ? "b" : info.alt > 0 ? "#" : "";
    out += lowerCase ? romanNumeralsLower[info.degree] : romanNumerals[info.degree];
    return out;
}

/** Whether the diatonic triad on a scale degree is minor or diminished. */
bool diatonicTriadIsMinor (int pc, const KeyContext& key)
{
    const unsigned scale = key.mode == Mode::Major ? majorScaleMask : naturalMinorScaleMask;
    const int third = mod12 (pc - key.tonic + 3);
    return (scale & (1u << third)) != 0;
}

struct KeyAssessment
{
    float score = 0;
    std::string roman;
};

KeyAssessment assessInKey (const Template& t, int root, unsigned soundingMask, const KeyContext& key)
{
    KeyAssessment out;
    const unsigned scale = key.mode == Mode::Major ? majorScaleMask : minorScaleMask;
    const unsigned relToTonic = relativeTo (soundingMask | (1u << root), key.tonic);
    const int rootStep = mod12 (root - key.tonic);
    const bool rootDiatonic = (scale & (1u << rootStep)) != 0;
    const int chromaticTones = popcount12 (relToTonic & ~scale);

    out.score += rootDiatonic ? keyRootDiatonic : keyRootChromatic;
    out.score += chromaticTones == 0 ? keyAllDiatonic
                                     : std::max (-8.0f, keyPerChromaticTone * (float) chromaticTones);

    if (rootStep == 0)       out.score += keyTonicBonus;
    else if (rootStep == 7)  out.score += keyDominantBonus;
    else if (rootStep == 5)  out.score += keySubdominantBonus;
    else if (rootDiatonic)   out.score += keyOtherDegreeBonus;

    // A dominant-type chord with a chromatic tone, a fifth above a scale degree
    // other than the tonic, is heard as a secondary dominant: V7/ii and so on.
    const int target = mod12 (root + 5);
    const unsigned naturalScale = key.mode == Mode::Major ? majorScaleMask : naturalMinorScaleMask;
    const bool targetDiatonic = (naturalScale & (1u << mod12 (target - key.tonic))) != 0;

    if (t.dominant && chromaticTones > 0 && targetDiatonic && target != mod12 (key.tonic))
    {
        out.score += secondaryDominantBonus;
        out.roman = "V" + t.romanSuffix + "/" + numeralFor (target, key, diatonicTriadIsMinor (target, key));
    }
    else
    {
        out.roman = numeralFor (root, key, t.minorQuality) + t.romanSuffix;
    }

    return out;
}

ChordTone makeTone (int root, Spelled rootSpelling, const Tone& tone)
{
    const int pc = mod12 (root + tone.semis);
    const int letter = (rootSpelling.letter + (tone.degreeNumber - 1)) % 7;
    return { pc, toString (spellOnLetter (pc, letter)), tone.label };
}

std::string join (const std::vector<std::string>& parts)
{
    std::string out;
    for (const auto& p : parts)
    {
        if (! out.empty()) out += ", ";
        out += p;
    }
    return out;
}

const Tone* findTone (const Template& t, int semis)
{
    for (const auto& tone : t.tones)
        if (tone.semis == semis)
            return &tone;
    return nullptr;
}

//==============================================================================
// Reading builders

/** Tries to read the sounding notes as template `t` built on `root`, allowing
    the template's optional tones (and, for rootless voicings, the root) to be absent. */
std::optional<ChordReading> readAs (const Template& t, int root, unsigned sounding, int bass,
                                    const std::optional<KeyContext>& key, const AnalysisOptions& options)
{
    const unsigned rel = relativeTo (sounding, root);

    if ((rel & ~t.mask) != 0)
        return std::nullopt;                       // a sounding note the chord does not contain

    const unsigned missing = t.mask & ~rel;
    const bool rootMissing = (missing & 1u) != 0;

    if ((missing & ~(t.optionalMask | 1u)) != 0)
        return std::nullopt;                       // an essential tone is absent

    const int soundingCount = popcount12 (rel);

    if (rootMissing && ! (options.includeRootless && t.rootlessAllowed && soundingCount >= 3))
        return std::nullopt;

    if (soundingCount < 2)
        return std::nullopt;

    ChordReading r;
    r.root = root;
    r.bass = bass;
    r.rootless = rootMissing;
    r.score = baseScore - t.complexity;

    const Spelled rootSpelling = spellInKey (root, key);
    std::vector<std::string> details;
    std::string suffix = t.name;

    // Inversion
    const int bassRel = mod12 (bass - root);
    const Tone* bassTone = findTone (t, bassRel);
    std::string bassName = bassTone != nullptr ? makeTone (root, rootSpelling, *bassTone).name
                                               : toString (spellInKey (bass, key));

    if (rootMissing)
    {
        r.score -= rootlessPenalty;
        details.push_back ("rootless");
        details.push_back (bassName + " in bass");
    }
    else if (bassRel == 0)
    {
        details.push_back ("root position");
    }
    else if (bassTone != nullptr)
    {
        switch (bassTone->degreeNumber)
        {
            case 3:          r.score -= 6.0f;  details.push_back ("1st inversion"); break;
            case 5:          r.score -= 7.0f;  details.push_back ("2nd inversion"); break;
            case 6: case 7:  r.score -= 9.0f;  details.push_back ("3rd inversion"); break;
            default:         r.score -= 12.0f; details.push_back (bassTone->label + " in bass"); break;
        }
    }

    // Omitted tones
    for (const auto& tone : t.tones)
    {
        if (tone.semis == 0 || (missing & (1u << tone.semis)) == 0)
            continue;

        if (tone.degreeNumber == 5)
        {
            if (t.tones.size() <= 3)
            {
                r.score -= bareTriadNo5Penalty;
                suffix += "(no5)";
            }
            else
            {
                r.score -= omittedFifthPenalty;
                details.push_back ("no 5th");
            }
        }
        else
        {
            r.score -= omittedOtherPenalty;
            details.push_back ("no " + tone.label);
        }
    }

    for (const auto& tone : t.tones)
        if ((rel & (1u << tone.semis)) != 0)
            r.tones.push_back (makeTone (root, rootSpelling, tone));

    r.name = toString (rootSpelling) + suffix;
    if (rootMissing)
        r.name += " (no root)";
    else if (bassRel != 0)
        r.name += "/" + bassName;

    if (key)
    {
        const auto assessment = assessInKey (t, root, sounding, *key);
        r.score += assessment.score;
        r.roman = assessment.roman;
    }

    r.detail = join (details);
    return r;
}

/** Reads the notes above the bass as a plain chord sitting on a bass note that
    is not part of it: C/D, Em/C and so on. */
std::optional<ChordReading> readOverForeignBass (const Template& t, int root, unsigned sounding, int bass,
                                                 const std::optional<KeyContext>& key)
{
    if (t.tones.size() < 3 || t.tones.size() > 4)
        return std::nullopt;

    const unsigned upper = sounding & ~(1u << bass);
    if (relativeTo (upper, root) != t.mask)
        return std::nullopt;

    ChordReading r;
    r.root = root;
    r.bass = bass;
    r.slashOverForeignBass = true;
    r.score = baseScore - t.complexity - foreignBassPenalty;

    const Spelled rootSpelling = spellInKey (root, key);
    const std::string bassName = toString (spellInKey (bass, key));

    for (const auto& tone : t.tones)
        r.tones.push_back (makeTone (root, rootSpelling, tone));
    r.tones.insert (r.tones.begin(), ChordTone { bass, bassName, "bass" });

    r.name = toString (rootSpelling) + t.name + "/" + bassName;
    r.detail = "over " + bassName + " bass";

    if (key)
    {
        const auto assessment = assessInKey (t, root, sounding, *key);
        r.score += assessment.score;
        r.roman = assessment.roman;
    }

    return r;
}

/** Last resort for note sets no dictionary chord explains: a basic chord plus
    named extra tones. */
std::optional<ChordReading> readWithExtras (const Template& t, int root, unsigned sounding, int bass,
                                            const std::optional<KeyContext>& key)
{
    if (t.tones.size() < 3 || t.tones.size() > 4)
        return std::nullopt;

    const unsigned rel = relativeTo (sounding, root);
    if ((t.mask & ~rel) != 0)
        return std::nullopt;

    const unsigned extra = rel & ~t.mask;
    const int extraCount = popcount12 (extra);
    if (extraCount == 0 || extraCount > 2)
        return std::nullopt;

    ChordReading r;
    r.root = root;
    r.bass = bass;
    r.score = baseScore - t.complexity - extraTonePenalty * (float) extraCount;

    const Spelled rootSpelling = spellInKey (root, key);
    for (const auto& tone : t.tones)
        r.tones.push_back (makeTone (root, rootSpelling, tone));

    std::string adds;
    for (int i = 1; i < 12; ++i)
    {
        if ((extra & (1u << i)) == 0)
            continue;

        const int pc = mod12 (root + i);
        if (! adds.empty()) adds += ",";
        adds += extraToneLabels[i];
        r.tones.push_back ({ pc, toString (spellInKey (pc, key)), extraToneLabels[i] });
    }

    r.name = toString (rootSpelling) + t.name + "(add " + adds + ")";

    const int bassRel = mod12 (bass - root);
    if (bassRel != 0)
    {
        r.score -= 14.0f;
        r.name += "/" + toString (spellInKey (bass, key));
        r.detail = "inverted";
    }
    else
    {
        r.detail = "root position";
    }

    if (key)
    {
        const auto assessment = assessInKey (t, root, sounding, *key);
        r.score += assessment.score;
        r.roman = assessment.roman;
    }

    return r;
}

} // namespace

//==============================================================================

std::vector<ChordReading> analyzePitchClasses (unsigned mask, int bass,
                                               const std::optional<KeyContext>& keyIn,
                                               const AnalysisOptions& options)
{
    mask &= 0xfffu;
    bass = mod12 (bass);

    std::optional<KeyContext> key = keyIn;
    if (key)
        key->tonic = mod12 (key->tonic);

    const int count = popcount12 (mask);
    if (count < 2 || (mask & (1u << bass)) == 0)
        return {};

    // Best reading per name, so the same chord reached two ways is listed once.
    std::map<std::string, ChordReading> best;
    const auto offer = [&best] (std::optional<ChordReading> r)
    {
        if (! r)
            return;

        auto it = best.find (r->name);
        if (it == best.end())
            best.emplace (r->name, std::move (*r));
        else if (r->score > it->second.score)
            it->second = std::move (*r);
    };

    const auto& dict = dictionary();

    for (int root = 0; root < 12; ++root)
        for (const auto& t : dict)
            offer (readAs (t, root, mask, bass, key, options));

    if (count >= 4)
        for (int root = 0; root < 12; ++root)
            if (root != bass && (mask & (1u << root)) != 0)
                for (const auto& t : dict)
                    offer (readOverForeignBass (t, root, mask, bass, key));

    if (best.empty() && count >= 3)
        for (int root = 0; root < 12; ++root)
            if ((mask & (1u << root)) != 0)
                for (const auto& t : dict)
                    offer (readWithExtras (t, root, mask, bass, key));

    if (count == 2)
    {
        // Two notes rarely pin down a chord, so always offer the plain interval too.
        const unsigned rel = relativeTo (mask, bass) & ~1u;
        int semis = 1;
        while ((rel & (1u << semis)) == 0)
            ++semis;

        ChordReading r;
        r.root = r.bass = bass;
        // Rank it just under the best chord reading so it is never cut as noise.
        r.score = 70.0f;
        for (const auto& entry : best)
            r.score = std::max (r.score, entry.second.score - 8.0f);

        const int upper = mod12 (bass + semis);
        const std::string low = toString (spellInKey (bass, key));
        const std::string high = toString (spellInKey (upper, key));
        r.name = low + " + " + high;
        r.detail = intervalNames[semis];
        r.tones = { { bass, low, "1" }, { upper, high, extraToneLabels[semis] } };
        offer (r);
    }

    std::vector<ChordReading> sorted;
    sorted.reserve (best.size());
    for (auto& entry : best)
        sorted.push_back (std::move (entry.second));

    std::stable_sort (sorted.begin(), sorted.end(),
                      [] (const ChordReading& a, const ChordReading& b) { return a.score > b.score; });

    std::vector<ChordReading> out;
    int rootlessCount = 0;
    const float cutoff = sorted.empty() ? 0.0f : sorted.front().score - options.maxScoreGap;

    for (auto& r : sorted)
    {
        if ((int) out.size() >= options.maxReadings || r.score < cutoff)
            break;

        if (r.rootless && ++rootlessCount > options.maxRootlessReadings)
            continue;

        out.push_back (std::move (r));
    }

    return out;
}

std::vector<ChordReading> analyze (const std::vector<int>& midiNotes,
                                   const std::optional<KeyContext>& key,
                                   const AnalysisOptions& options)
{
    unsigned mask = 0;
    int lowest = 128;

    for (int note : midiNotes)
    {
        if (note < 0 || note > 127)
            continue;

        mask |= 1u << (note % 12);
        lowest = std::min (lowest, note);
    }

    if (lowest > 127)
        return {};

    return analyzePitchClasses (mask, lowest % 12, key, options);
}

std::string pitchClassName (int pitchClass, const std::optional<KeyContext>& key)
{
    return toString (spellInKey (pitchClass, key));
}

std::string midiNoteName (int midiNote, const std::optional<KeyContext>& key, int middleCOctave)
{
    const int octave = midiNote / 12 - 5 + middleCOctave;
    return pitchClassName (midiNote % 12, key) + std::to_string (octave);
}

std::string keyName (const KeyContext& key)
{
    return toString (tonicSpelling (key)) + (key.mode == Mode::Major ? " major" : " minor");
}

} // namespace chordscope
