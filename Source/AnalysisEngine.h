#pragma once

//==============================================================================
// AnalysisEngine.h
//
// The BPM + key detection math, ported 1:1 from the Python prototype
// (../../analyze_beat.py). Header-only so it's easy to read in one place.
//
// BPM:  spectral-flux onset envelope -> autocorrelation over 50-200 BPM,
//       weighted by a log-normal prior centered at 120 BPM, with parabolic
//       interpolation for sub-frame precision.
// Key:  spectral peaks -> tuning-corrected, bass-weighted, harmonic-
//       suppressed chroma vs Krumhansl-Schmuckler profiles (see estimateKey).
// Vibe: a rough guess from tempo band + major/minor (ported from
//       vibe_tag() in the prototype): a name, similar artists, and a
//       flow tip for how to rap/sing on it. An estimate, not a fact.
//
// Input is expected to be mono audio resampled to 22050 Hz, same as the
// prototype. Everything here runs on a background thread, never the
// audio thread.
//==============================================================================

#include <JuceHeader.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <vector>

namespace dearis
{

// One vibe read: what it is, who it sounds similar to, and how to flow on it.
struct VibeInfo
{
    juce::String name;       // e.g. "Dark Trap"
    juce::String similarTo;  // e.g. "Lil Baby, Future" (shown as SIMILAR TO ...)
    juce::String flowTip;    // how to rap/sing on it, not a beat description
};

struct AnalysisResult
{
    bool   valid = false;
    double bpm = 0.0;
    std::vector<double> bpmCandidates;          // bpm, bpm/2, bpm*2 (40-220)
    juce::String key;                           // e.g. "A minor"
    int rootNote = -1;                          // pitch class 0=C .. 11=B, -1 unknown
    bool isMinor = false;
    VibeInfo vibe;                              // name / similar artists / flow tip
    double keyScore = 0.0;                      // Pearson correlation, -1..1
    std::vector<std::pair<juce::String, double>> keyAlternates; // next best two
    double durationSeconds = 0.0;
    juce::String sourceName;                    // "Live capture" or a file name
};

class AnalysisEngine
{
public:
    static constexpr double analysisSampleRate = 22050.0;

    // samples: mono audio already resampled to analysisSampleRate.
    static AnalysisResult analyze (const std::vector<float>& samples,
                                   const juce::String& sourceName)
    {
        AnalysisResult result;
        result.sourceName = sourceName;
        result.durationSeconds = (double) samples.size() / analysisSampleRate;

        if (samples.size() < (size_t) analysisSampleRate)   // need at least ~1s
            return result;

        estimateBpm (samples, result);
        estimateKey (samples, result);
        result.valid = result.bpm > 0.0 && result.key.isNotEmpty();
        if (result.valid)
            result.vibe = vibeInfo (result.bpm, result.isMinor);
        return result;
    }

    // Rough vibe from tempo + mode, ported from vibe_tag() in
    // analyze_beat.py. A starting guess for producers, not a fact:
    // a bright beat at 140 minor will still read "Dark Trap" here.
    // The flow tip is about the vocal — how to rap/sing on it.
    static VibeInfo vibeInfo (double bpm, bool minor)
    {
        if (bpm >= 155.0)
            return { "Rage / Hyper Energy", "Playboi Carti, Yeat",
                     "Fast triplet bursts and shouted ad-libs. "
                     "Keep bars short and let the energy carry it." };
        if (bpm >= 125.0 && minor)
            return { "Dark Trap", "Lil Baby, Future",
                     "Ride it half-time with short, punchy bars. "
                     "Leave gaps for ad-libs and let the 808s talk between lines." };
        if (bpm >= 125.0)
            return { "Melodic Trap", "Gunna, Young Thug",
                     "Slide between notes with smooth melodic runs. "
                     "Stretch the ends of lines and float over the bounce." };
        if (bpm >= 95.0 && minor)
            return { "Moody Melodic", "Drake, PARTYNEXTDOOR",
                     "Half-sung and conversational. Sit in the pocket, "
                     "leave space, and let lines breathe before the next one." };
        if (bpm >= 95.0)
            return { "Bouncy Pop-Rap", "Jack Harlow, Drake",
                     "Stay right on the bounce with playful punchlines. "
                     "Crisp delivery, catchy repeats, no dragging behind the beat." };
        if (bpm >= 80.0 && minor)
            return { "Slow Emotional R&B", "Drake, The Weeknd",
                     "Stretch your lines out and sing through the pockets. "
                     "Long notes, soft runs, and room for the vocal to ache." };
        if (bpm >= 80.0)
            return { "Soulful Groove", "J. Cole, Kendrick Lamar",
                     "Tell the story clear and ride the pocket. "
                     "Internal rhymes, steady breath, every word lands." };
        if (bpm > 0.0 && minor)
            return { "Dark Slow Burn", "The Weeknd, Bryson Tiller",
                     "Sparse and close to the mic. Long pauses, "
                     "sung whispers, and hooks that smolder instead of shout." };
        if (bpm > 0.0)
            return { "Laid-Back Soul / Boom Bap", "Nas, Common",
                     "Lay back behind the beat with dense, relaxed bars. "
                     "Let the groove swing and keep the flow conversational." };
        return { "Open Vibe", "",
                 "Try a few flows on it and trust the one "
                 "your voice settles into first." };
    }
private:
    //==========================================================================
    // Shared STFT helper: runs a Hann-windowed FFT every `hop` samples and
    // calls `onFrame(magnitudes, numBins)` for each frame.
    template <typename Fn>
    static void stft (const std::vector<float>& samples, int fftOrder, int hop, Fn&& onFrame)
    {
        const int fftSize = 1 << fftOrder;
        juce::dsp::FFT fft (fftOrder);
        juce::dsp::WindowingFunction<float> window ((size_t) fftSize,
                                                    juce::dsp::WindowingFunction<float>::hann);
        std::vector<float> buffer ((size_t) fftSize * 2, 0.0f);

        for (size_t start = 0; start + (size_t) fftSize <= samples.size(); start += (size_t) hop)
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            std::copy (samples.begin() + (long) start,
                       samples.begin() + (long) start + fftSize,
                       buffer.begin());
            window.multiplyWithWindowingTable (buffer.data(), (size_t) fftSize);
            fft.performFrequencyOnlyForwardTransform (buffer.data());
            onFrame (buffer.data(), fftSize / 2 + 1);
        }
    }

    //==========================================================================
    static void estimateBpm (const std::vector<float>& samples, AnalysisResult& result)
    {
        constexpr int fftOrder = 11;        // 2048-point FFT, same as prototype
        constexpr int hop = 256;
        const double hopSeconds = hop / analysisSampleRate;

        // 1) Spectral-flux onset envelope: how much the spectrum grows
        //    frame to frame. Kicks/hats/snares show up as spikes.
        std::vector<float> flux;
        std::vector<float> prevMag;
        stft (samples, fftOrder, hop, [&] (const float* mag, int numBins)
        {
            if (! prevMag.empty())
            {
                double sum = 0.0;
                for (int i = 0; i < numBins; ++i)
                    sum += std::max (0.0f, mag[i] - prevMag[(size_t) i]);
                flux.push_back ((float) sum);
            }
            prevMag.assign (mag, mag + numBins);
        });

        if (flux.size() < 16)
            return;

        const double mean = std::accumulate (flux.begin(), flux.end(), 0.0) / (double) flux.size();
        for (auto& v : flux) v -= (float) mean;

        // 2) Autocorrelate over the lag range that means 50-200 BPM.
        //    A periodic beat lines up with itself at the beat period.
        const int minLag = (int) std::floor ((60.0 / 200.0) / hopSeconds);
        const int maxLag = (int) std::ceil  ((60.0 / 50.0)  / hopSeconds);

        double bestScore = -1.0e30;
        int bestLag = minLag;
        std::vector<double> corr ((size_t) maxLag + 2, 0.0);

        for (int lag = std::max (1, minLag - 1); lag <= maxLag + 1 && lag < (int) flux.size(); ++lag)
        {
            double sum = 0.0;
            for (size_t i = 0; i + (size_t) lag < flux.size(); ++i)
                sum += (double) flux[i] * (double) flux[i + (size_t) lag];
            corr[(size_t) lag] = sum;

            if (lag < minLag || lag > maxLag)
                continue;

            // Log-normal prior centered at 120 BPM: prefer "normal" tempos
            // when a half/double-time reading scores almost as well.
            const double bpm = 60.0 / (lag * hopSeconds);
            const double prior = std::exp (-0.5 * std::pow (std::log2 (bpm / 120.0) / 0.9, 2.0));
            const double score = sum * prior;

            if (score > bestScore)
            {
                bestScore = score;
                bestLag = lag;
            }
        }

        // 3) Parabolic interpolation around the peak for sub-frame precision.
        double lag = (double) bestLag;
        if (bestLag > 0 && bestLag + 1 < (int) corr.size())
        {
            const double a = corr[(size_t) bestLag - 1];
            const double b = corr[(size_t) bestLag];
            const double c = corr[(size_t) bestLag + 1];
            const double denom = a - 2.0 * b + c;
            if (denom != 0.0)
                lag = bestLag + 0.5 * (a - c) / denom;
        }

        result.bpm = 60.0 / (lag * hopSeconds);

        // Half/double-time candidates, same as the prototype.
        for (double cand : { result.bpm / 2.0, result.bpm, result.bpm * 2.0 })
            if (cand >= 40.0 && cand <= 220.0)
                result.bpmCandidates.push_back (std::round (cand * 10.0) / 10.0);
        std::sort (result.bpmCandidates.begin(), result.bpmCandidates.end());
        result.bpmCandidates.erase (std::unique (result.bpmCandidates.begin(),
                                                 result.bpmCandidates.end()),
                                    result.bpmCandidates.end());
    }

    //==========================================================================
    // Key v2 (2026-12-20): match Auto-Key style reads better than the
    // original all-bins chroma. Changes:
    //  1. Spectral peak picking (local maxima + parabolic interpolation)
    //     instead of folding every FFT bin, so broadband drums/noise and
    //     window sidelobes stop smearing the chroma.
    //  2. Tuning estimation: histogram of peak deviation from equal
    //     temperament (10-cent bins); chroma bins shift by that offset,
    //     so detuned samples (e.g. A=441) still land on the right notes.
    //  3. Harmonic suppression: a peak sitting on harmonic 2-6 of a
    //     stronger peak counts at 25% — overtones (which point at the
    //     fifth/third above the root) were pulling reads off-key.
    //  4. Bass weighting: peaks near 110 Hz count up to 3x, tapering
    //     with distance in octaves; 808/root notes define the key.
    //  5. sqrt(magnitude) compression + triangular pitch-class split.
    // Profiles: Krumhansl-Schmuckler kept — Temperley/Kostka-Payne and
    // a KS/Temperley blend were tested on synthetic progressions and
    // scored worse (pushed relative-major reads, buried the minor).
    // Note names use flats (Ab, Eb...) to match Auto-Key's spelling.
    static void estimateKey (const std::vector<float>& samples, AnalysisResult& result)
    {
        constexpr int fftOrder = 12;        // 4096-point FFT, same as prototype
        constexpr int hop = 1024;
        const int fftSize = 1 << fftOrder;

        struct Peak { double freq; double mag; };
        std::vector<std::vector<Peak>> frames;

        stft (samples, fftOrder, hop, [&] (const float* mag, int numBins)
        {
            double frameMax = 0.0;
            for (int bin = 0; bin < numBins; ++bin)
                frameMax = std::max (frameMax, (double) mag[bin]);
            const double threshold = frameMax * 0.02;

            std::vector<Peak> peaks;
            for (int bin = 2; bin < numBins - 2; ++bin)
            {
                const double freq = bin * analysisSampleRate / fftSize;
                if (freq < 40.0 || freq > 4000.0)
                    continue;
                const double m = mag[bin];
                if (m <= threshold || m < mag[bin - 1] || m < mag[bin + 1]
                    || m <= mag[bin - 2] || m <= mag[bin + 2])
                    continue;
                // Parabolic interpolation on log magnitude.
                const double a = std::log ((double) mag[bin - 1] + 1.0e-12);
                const double b = std::log (m + 1.0e-12);
                const double c = std::log ((double) mag[bin + 1] + 1.0e-12);
                const double denom = a - 2.0 * b + c;
                const double shift = denom != 0.0 ? 0.5 * (a - c) / denom : 0.0;
                peaks.push_back ({ (bin + shift) * analysisSampleRate / fftSize, m });
            }
            frames.push_back (std::move (peaks));
        });

        // Tuning offset in cents: weighted histogram of deviation from
        // the nearest semitone, smoothed, peak bin wins.
        std::array<double, 10> hist {};
        hist.fill (0.0);
        for (const auto& peaks : frames)
            for (const auto& pk : peaks)
            {
                if (pk.freq > 2000.0)
                    continue;
                const double midiFloat = 69.0 + 12.0 * std::log2 (pk.freq / 440.0);
                const double devCents = (midiFloat - std::round (midiFloat)) * 100.0;
                const int bin = std::min (9, (int) ((devCents + 50.0) / 10.0));
                hist[(size_t) bin] += std::sqrt (pk.mag);
            }
        int bestBin = 0;
        double bestHist = -1.0;
        for (int i = 0; i < 10; ++i)
        {
            const double smoothed = hist[(size_t) ((i + 9) % 10)] * 0.25
                                  + hist[(size_t) i] * 0.5
                                  + hist[(size_t) ((i + 1) % 10)] * 0.25;
            if (smoothed > bestHist) { bestHist = smoothed; bestBin = i; }
        }
        const double tuningCents = -45.0 + 10.0 * bestBin;
        const double tuningRef = 440.0 * std::pow (2.0, tuningCents / 1200.0);

        std::array<double, 12> chroma {};
        chroma.fill (0.0);

        for (const auto& peaks : frames)
        {
            for (const auto& pk : peaks)
            {
                // Harmonic suppression vs stronger fundamentals.
                double factor = 1.0;
                for (const auto& other : peaks)
                {
                    if (other.mag <= pk.mag || other.freq >= pk.freq)
                        continue;
                    const double ratio = pk.freq / other.freq;
                    const double harmonic = std::round (ratio);
                    if (harmonic >= 2.0 && harmonic <= 6.0
                        && std::abs (1200.0 * std::log2 (ratio / harmonic)) < 35.0)
                        factor = std::min (factor, 0.25);
                }

                const double bassWeight =
                    1.0 + 2.0 * std::exp (-0.5 * std::pow (std::log2 (pk.freq / 110.0) / 1.3, 2.0));
                const double weight = std::sqrt (pk.mag) * bassWeight * factor;

                const double midiFloat = 69.0 + 12.0 * std::log2 (pk.freq / tuningRef);
                const int lo = (int) std::floor (midiFloat);
                const double frac = midiFloat - lo;
                chroma[(size_t) ((lo % 12 + 12) % 12)]       += weight * (1.0 - frac);
                chroma[(size_t) (((lo + 1) % 12 + 12) % 12)] += weight * frac;
            }
        }

        const double total = std::accumulate (chroma.begin(), chroma.end(), 0.0);
        if (total <= 0.0)
            return;
        for (auto& v : chroma) v /= total;

        // Krumhansl-Schmuckler key profiles (how strongly each scale degree
        // tends to appear in major / minor keys).
        static constexpr std::array<double, 12> majorProfile =
            { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static constexpr std::array<double, 12> minorProfile =
            { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        static const char* noteNames[12] =
            { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };

        struct ScoredKey { double score; juce::String name; int root; bool minor; };
        std::vector<ScoredKey> scored;
        for (int root = 0; root < 12; ++root)
        {
            for (int mode = 0; mode < 2; ++mode)
            {
                const auto& profile = (mode == 0 ? majorProfile : minorProfile);
                std::array<double, 12> rotated {};
                for (int i = 0; i < 12; ++i)
                    rotated[(size_t) i] = profile[(size_t) ((i - root + 12) % 12)];

                scored.push_back ({ pearson (chroma, rotated),
                                    juce::String (noteNames[root])
                                        + (mode == 0 ? " major" : " minor"),
                                    root, mode == 1 });
            }
        }

        std::sort (scored.begin(), scored.end(),
                   [] (const auto& a, const auto& b) { return a.score > b.score; });

        result.key = scored[0].name;
        result.keyScore = scored[0].score;
        result.rootNote = scored[0].root;
        result.isMinor = scored[0].minor;
        for (size_t i = 1; i < std::min<size_t> (3, scored.size()); ++i)
            result.keyAlternates.emplace_back (scored[i].name, scored[i].score);
    }

    static double pearson (const std::array<double, 12>& a,
                           const std::array<double, 12>& b)
    {
        const double meanA = std::accumulate (a.begin(), a.end(), 0.0) / 12.0;
        const double meanB = std::accumulate (b.begin(), b.end(), 0.0) / 12.0;
        double num = 0.0, denA = 0.0, denB = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            num  += (a[(size_t) i] - meanA) * (b[(size_t) i] - meanB);
            denA += std::pow (a[(size_t) i] - meanA, 2.0);
            denB += std::pow (b[(size_t) i] - meanB, 2.0);
        }
        const double den = std::sqrt (denA * denB);
        return den > 0.0 ? num / den : 0.0;
    }
};

} // namespace dearis
