#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
TempoMatchAudioProcessor::TempoMatchAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formatManager.registerBasicFormats();   // wav, aiff, mp3, m4a (where supported), flac, ogg

    // Power/bypass, default ON. Registered as the host bypass parameter too,
    // so Logic's own bypass and our power button are the same switch.
    powerParameter = new juce::AudioParameterBool (
        juce::ParameterID { "power", 1 }, "Power", true);
    addParameter (powerParameter);
}

void TempoMatchAudioProcessor::setPoweredOn (bool on)
{
    if (powerParameter != nullptr)
        powerParameter->setValueNotifyingHost (on ? 1.0f : 0.0f);
    sendChangeMessage();
}

void TempoMatchAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>&,
                                                     juce::MidiBuffer&)
{
    // Bypassed: do nothing at all. The buffer goes out exactly as it came in,
    // and nothing is captured while the power is off.
}

TempoMatchAudioProcessor::~TempoMatchAudioProcessor()
{
    if (analysisThread.joinable())
        analysisThread.join();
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

    if (! isPoweredOn())
        return;   // bypassed: pass-through only, no capture

    // Pass-through: we never touch the audio. We only listen.
    // Mix down to mono and write into the rolling capture ring.
    // tryEnter so the audio thread never blocks waiting on the UI.
    const juce::SpinLock::ScopedTryLockType lock (captureLock);
    if (! lock.isLocked() || captureBuffer.empty())
        return;

    const int numChannels = buffer.getNumChannels();
    const int numSamples  = buffer.getNumSamples();
    size_t pos = captureWritePos.load();

    for (int i = 0; i < numSamples; ++i)
    {
        float mono = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            mono += buffer.getSample (ch, i);
        captureBuffer[pos] = mono / (float) juce::jmax (1, numChannels);
        pos = (pos + 1) % captureBuffer.size();
    }

    captureWritePos.store (pos);
    captureFilled.store (juce::jmin (captureBuffer.size(),
                                     captureFilled.load() + (size_t) numSamples));
}

//==============================================================================
double TempoMatchAudioProcessor::getCapturedSeconds() const
{
    return hostSampleRate > 0.0
               ? (double) captureFilled.load() / hostSampleRate
               : 0.0;
}

dearis::AnalysisResult TempoMatchAudioProcessor::getLastResult() const
{
    const juce::ScopedLock lock (resultLock);
    return lastResult;
}

void TempoMatchAudioProcessor::scanCapturedAudio()
{
    if (! isPoweredOn() || analyzing.load())
        return;

    // Copy the ring out in chronological order.
    std::vector<float> snapshot;
    {
        const juce::SpinLock::ScopedLockType lock (captureLock);
        const size_t filled = captureFilled.load();
        if (filled == 0 || captureBuffer.empty())
            return;
        snapshot.resize (filled);
        const size_t start = (captureWritePos.load() + captureBuffer.size() - filled)
                             % captureBuffer.size();
        for (size_t i = 0; i < filled; ++i)
            snapshot[i] = captureBuffer[(start + i) % captureBuffer.size()];
    }

    runAnalysisAsync (std::move (snapshot), hostSampleRate, "Live capture");
}

void TempoMatchAudioProcessor::analyzeFile (const juce::File& file)
{
    if (! isPoweredOn() || analyzing.load())
        return;

    // Decode on the background thread too — files can be big.
    analyzing.store (true);
    sendChangeMessage();

    if (analysisThread.joinable())
        analysisThread.join();

    analysisThread = std::thread ([this, file]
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

        {
            const juce::ScopedLock lock (resultLock);
            lastResult = result;
        }
        analyzing.store (false);
        juce::MessageManager::callAsync ([this] { sendChangeMessage(); });
    });
}

void TempoMatchAudioProcessor::runAnalysisAsync (std::vector<float> monoSamples,
                                                         double sourceSampleRate,
                                                         juce::String sourceName)
{
    analyzing.store (true);
    sendChangeMessage();

    if (analysisThread.joinable())
        analysisThread.join();

    analysisThread = std::thread ([this,
                                   samples = std::move (monoSamples),
                                   sourceSampleRate, sourceName]
    {
        auto resampled = resampleToAnalysisRate (samples, sourceSampleRate);
        auto result = dearis::AnalysisEngine::analyze (resampled, sourceName);

        {
            const juce::ScopedLock lock (resultLock);
            lastResult = result;
        }
        analyzing.store (false);
        juce::MessageManager::callAsync ([this] { sendChangeMessage(); });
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
    stream.writeBool (isPoweredOn());
    stream.writeBool (isCompactMode());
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
    if (stream.getNumBytesRemaining() > 0)   // power state (newer builds; default ON)
        setPoweredOn (stream.readBool());
    if (stream.getNumBytesRemaining() > 0)   // display mode (newer builds; default FULL)
        setCompactMode (stream.readBool());
    // (Any trailing bytes from older builds are ignored.)
    result.valid = result.bpm > 0.0 && result.key.isNotEmpty();
    // Older state has no similar/flow (or an old-style vibe string):
    // recompute the whole vibe from tempo + mode so the readout is current.
    if (result.valid && result.vibe.flowTip.isEmpty())
        result.vibe = dearis::AnalysisEngine::vibeInfo (result.bpm,
                                                        result.key.endsWith ("minor"));

    const juce::ScopedLock lock (resultLock);
    lastResult = result;
}

//==============================================================================
// This creates new instances of the plugin (required by every format).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TempoMatchAudioProcessor();
}
