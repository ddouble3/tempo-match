#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
TempoMatchAudioProcessor::TempoMatchAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formatManager.registerBasicFormats();   // wav, aiff, mp3, m4a (where supported), flac, ogg
}

TempoMatchAudioProcessor::~TempoMatchAudioProcessor()
{
    ++scanGeneration;   // invalidate any running scan/file worker
    listening.store (false);
    for (auto& t : workerThreads)
        if (t.joinable())
            t.join();
}

//==============================================================================
void TempoMatchAudioProcessor::prepareToPlay (double sampleRate, int)
{
    hostSampleRate = sampleRate;
    const juce::SpinLock::ScopedLockType lock (captureLock);
    captureBuffer.assign ((size_t) (maxCaptureSeconds * sampleRate), 0.0f);
    captureWritePos.store (0);
    captureFilled.store (0);
}

void TempoMatchAudioProcessor::releaseResources() {}

bool TempoMatchAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& mainOut = layouts.getMainOutputChannelSet();
    return mainOut == juce::AudioChannelSet::mono()
        || mainOut == juce::AudioChannelSet::stereo();
}

void TempoMatchAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                                     juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // Pass-through: we never touch the audio. And we capture NOTHING
    // until SCAN is pressed (DEARIS, 2026-12-21) — capture only runs
    // while a scan is listening.
    if (! listening.load())
        return;

    const juce::SpinLock::ScopedTryLockType lock (captureLock);
    if (! lock.isLocked() || captureBuffer.empty())
        return;

    const int numChannels = buffer.getNumChannels();
    const int numSamples  = buffer.getNumSamples();
    size_t pos = captureWritePos.load();
    float peak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float mono = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            mono += buffer.getSample (ch, i);
        mono /= (float) juce::jmax (1, numChannels);
        peak = juce::jmax (peak, std::abs (mono));
        captureBuffer[pos] = mono;
        pos = (pos + 1) % captureBuffer.size();
    }

    captureWritePos.store (pos);
    captureFilled.store (juce::jmin (captureBuffer.size(),
                                     captureFilled.load() + (size_t) numSamples));

    // Silence tracking for scan auto-stop: anything above ~-54 dB
    // counts as music still playing.
    if (peak > 0.002f)
    {
        heardAudio.store (true);
        lastAudioMs.store (juce::Time::currentTimeMillis());
    }
}

//==============================================================================
double TempoMatchAudioProcessor::getCapturedSeconds() const
{
    return hostSampleRate > 0.0
               ? (double) captureFilled.load() / hostSampleRate
               : 0.0;
}

double TempoMatchAudioProcessor::getListeningSeconds() const
{
    if (! listening.load())
        return getCapturedSeconds();
    return (double) (juce::Time::currentTimeMillis() - scanStartMs.load()) / 1000.0;
}

dearis::AnalysisResult TempoMatchAudioProcessor::getLastResult() const
{
    const juce::ScopedLock lock (resultLock);
    return lastResult;
}

void TempoMatchAudioProcessor::publishResult (const dearis::AnalysisResult& result)
{
    {
        const juce::ScopedLock lock (resultLock);
        lastResult = result;
    }
    juce::MessageManager::callAsync ([this] { sendChangeMessage(); });
}

std::vector<float> TempoMatchAudioProcessor::snapshotCapture() const
{
    std::vector<float> snapshot;
    const juce::SpinLock::ScopedLockType lock (captureLock);
    const size_t filled = captureFilled.load();
    if (filled == 0 || captureBuffer.empty())
        return snapshot;
    snapshot.resize (filled);
    const size_t start = (captureWritePos.load() + captureBuffer.size() - filled)
                         % captureBuffer.size();
    for (size_t i = 0; i < filled; ++i)
        snapshot[i] = captureBuffer[(start + i) % captureBuffer.size()];
    return snapshot;
}

//==============================================================================
// SCAN (DEARIS, 2026-12-21): start listening fresh, analyze
// progressively, stop when confident+stable / music stops / 30s.
// Pressing SCAN again restarts from zero (generation bump makes any
// older worker discard its result).
void TempoMatchAudioProcessor::startScan()
{
    const int generation = ++scanGeneration;
    analyzing.store (false);

    {
        const juce::SpinLock::ScopedLockType lock (captureLock);
        captureWritePos.store (0);
        captureFilled.store (0);
    }
    heardAudio.store (false);
    const auto now = juce::Time::currentTimeMillis();
    scanStartMs.store (now);
    lastAudioMs.store (now);
    listening.store (true);

    publishResult (dearis::AnalysisResult {});   // fresh readout
    workerThreads.emplace_back ([this, generation] { runScanLoop (generation); });
}

void TempoMatchAudioProcessor::runScanLoop (int generation)
{
    constexpr double firstReadSeconds = 8.0;    // enough bars to trust a read
    constexpr double readEverySeconds = 2.0;
    constexpr double maxListenSeconds = 30.0;
    constexpr double silenceStopSeconds = 2.0;
    constexpr double minFinalSeconds = 3.0;     // shortest usable final read
    // Confident = key correlation and chosen-tempo score both solid.
    // Stable = two consecutive confident reads agree (BPM within 2,
    // same primary key). On DEARIS's 140 E-minor guitar loop the
    // 8s and 10s reads both land 140.1 / E minor (keyScore ~0.8-0.89),
    // so a scan stops at ~10s there.
    constexpr double confidentKeyScore = 0.55;
    constexpr double confidentBpmScore = 0.70;

    dearis::AnalysisResult previous;
    bool havePrevious = false;
    int stableReads = 0;
    double nextReadAt = firstReadSeconds;

    auto analyzeSnapshot = [this] ()
    {
        auto snapshot = snapshotCapture();
        auto resampled = resampleToAnalysisRate (snapshot, hostSampleRate);
        return dearis::AnalysisEngine::analyze (resampled, "Live capture");
    };

    while (generation == scanGeneration.load())
    {
        const auto now = juce::Time::currentTimeMillis();
        const double elapsed = (double) (now - scanStartMs.load()) / 1000.0;
        const bool musicStopped = heardAudio.load()
            && (double) (now - lastAudioMs.load()) / 1000.0 >= silenceStopSeconds;

        if (elapsed >= maxListenSeconds || musicStopped)
        {
            // Final read on whatever was captured (if usable).
            if (getCapturedSeconds() >= minFinalSeconds)
            {
                auto result = analyzeSnapshot();
                if (generation == scanGeneration.load() && result.valid)
                    publishResult (result);
            }
            break;
        }

        if (elapsed >= nextReadAt)
        {
            auto result = analyzeSnapshot();
            if (generation != scanGeneration.load())
                return;
            if (result.valid)
                publishResult (result);   // progressive readout while listening

            const bool confident = result.valid
                && result.keyScore >= confidentKeyScore
                && result.bpmScore >= confidentBpmScore;
            if (confident && havePrevious
                && std::abs (result.bpm - previous.bpm) <= 2.0
                && result.key == previous.key)
            {
                if (++stableReads >= 2)
                    break;   // found it
            }
            else
            {
                stableReads = confident ? 1 : 0;
            }
            previous = result;
            havePrevious = confident;
            nextReadAt = elapsed + readEverySeconds;
        }

        std::this_thread::sleep_for (std::chrono::milliseconds (100));
    }

    if (generation == scanGeneration.load())
    {
        listening.store (false);
        juce::MessageManager::callAsync ([this] { sendChangeMessage(); });
    }
}

void TempoMatchAudioProcessor::analyzeFile (const juce::File& file)
{
    // A dropped file analyzes immediately and cancels any scan.
    const int generation = ++scanGeneration;
    listening.store (false);
    analyzing.store (true);
    sendChangeMessage();

    workerThreads.emplace_back ([this, file, generation]
    {
        std::vector<float> mono;
        double fileSampleRate = 0.0;

        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (
                formatManager.createReaderFor (file)))
        {
            fileSampleRate = reader->sampleRate;
            const auto numSamples = (int) juce::jmin<juce::int64> (
                reader->lengthInSamples,
                (juce::int64) (120.0 * reader->sampleRate));   // first 2 minutes is plenty
            juce::AudioBuffer<float> buf ((int) reader->numChannels, numSamples);
            reader->read (&buf, 0, numSamples, 0, true, true);

            mono.resize ((size_t) numSamples, 0.0f);
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                for (int i = 0; i < numSamples; ++i)
                    mono[(size_t) i] += buf.getSample (ch, i)
                                        / (float) juce::jmax (1, buf.getNumChannels());
        }

        auto resampled = resampleToAnalysisRate (mono, fileSampleRate);
        auto result = dearis::AnalysisEngine::analyze (resampled, file.getFileName());

        if (generation == scanGeneration.load())
        {
            analyzing.store (false);
            publishResult (result);
        }
    });
}

// The prototype analyzes at 22050 Hz, so everything gets resampled to match.
std::vector<float> TempoMatchAudioProcessor::resampleToAnalysisRate (
    const std::vector<float>& in, double sourceSampleRate)
{
    if (in.empty() || sourceSampleRate <= 0.0)
        return {};
    if (std::abs (sourceSampleRate - dearis::AnalysisEngine::analysisSampleRate) < 1.0)
        return in;

    const double ratio = sourceSampleRate / dearis::AnalysisEngine::analysisSampleRate;
    std::vector<float> out ((size_t) ((double) in.size() / ratio));
    juce::LagrangeInterpolator interpolator;
    interpolator.process (ratio, in.data(), out.data(), (int) out.size());
    return out;
}

//==============================================================================
juce::AudioProcessorEditor* TempoMatchAudioProcessor::createEditor()
{
    return new TempoMatchAudioProcessorEditor (*this);
}

// Save/restore the last result so reopening the plugin keeps the readout.
void TempoMatchAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const auto result = getLastResult();
    juce::MemoryOutputStream stream (destData, true);
    stream.writeDouble (result.bpm);
    stream.writeString (result.key);
    stream.writeString (result.sourceName);
    stream.writeString (result.vibe.name);
    stream.writeInt (result.rootNote);
    stream.writeBool (result.isMinor);
    stream.writeString (result.vibe.similarTo);
    stream.writeString (result.vibe.flowTip);
    stream.writeBool (true);    // reserved (legacy power slot; always on now)
    stream.writeBool (false);   // reserved (legacy display-mode slot; one size now)
    stream.writeString (result.relativeKey);
    stream.writeDouble (result.keyScore);
    stream.writeDouble (result.bpmScore);
    stream.writeDouble (result.durationSeconds);
}

void TempoMatchAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::MemoryInputStream stream (data, (size_t) sizeInBytes, false);
    dearis::AnalysisResult result;
    result.bpm = stream.readDouble();
    result.key = stream.readString();
    result.sourceName = stream.readString();
    if (stream.getNumBytesRemaining() > 0)   // state saved by older builds ends here
    {
        result.vibe.name = stream.readString();
        result.rootNote = stream.readInt();
        result.isMinor = stream.readBool();
    }
    if (stream.getNumBytesRemaining() > 0)   // similar artists + flow tip (newer builds)
    {
        result.vibe.similarTo = stream.readString();
        result.vibe.flowTip = stream.readString();
    }
    if (stream.getNumBytesRemaining() > 0)   // legacy power slot (ignored; always on)
        stream.readBool();
    if (stream.getNumBytesRemaining() > 0)   // legacy display-mode slot (ignored; one size)
        stream.readBool();
    if (stream.getNumBytesRemaining() > 0)   // relative key + scores (2026-12-21)
    {
        result.relativeKey = stream.readString();
        result.keyScore = stream.readDouble();
        result.bpmScore = stream.readDouble();
        result.durationSeconds = stream.readDouble();
    }
    result.valid = result.bpm > 0.0 && result.key.isNotEmpty();
    // Older state: recompute vibe + relative key so the readout is current.
    if (result.valid && result.vibe.flowTip.isEmpty())
        result.vibe = dearis::AnalysisEngine::vibeInfo (result.bpm,
                                                        result.key.endsWith ("minor"));
    if (result.valid && result.relativeKey.isEmpty() && result.rootNote >= 0)
    {
        static const char* noteNames[12] =
            { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
        const int relRoot = result.isMinor ? (result.rootNote + 3) % 12
                                           : (result.rootNote + 9) % 12;
        result.relativeKey = juce::String (noteNames[relRoot])
                             + (result.isMinor ? " major" : " minor");
        if (result.keyScore == 0.0)
            result.keyScore = 1.0;   // restored readout: don't nag PLAY MORE
    }

    const juce::ScopedLock lock (resultLock);
    lastResult = result;
}

//==============================================================================
// This creates new instances of the plugin (required by every format).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TempoMatchAudioProcessor();
}
