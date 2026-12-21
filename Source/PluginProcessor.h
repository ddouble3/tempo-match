#pragma once

//==============================================================================
// PluginProcessor.h
//
// The "engine room" of the plugin. It:
//   * passes audio through untouched (this is an analyzer, not an effect),
//   * keeps a rolling ~30 second mono capture of whatever plays through it,
//   * runs BPM/key analysis on a background thread when asked (Scan button
//     or a dropped file), then tells the editor via ChangeBroadcaster.
//==============================================================================

#include <JuceHeader.h>
#include "AnalysisEngine.h"
#include <atomic>
#include <thread>
#include <vector>

class TempoMatchAudioProcessor : public juce::AudioProcessor,
                                         public juce::ChangeBroadcaster
{
public:
    TempoMatchAudioProcessor();
    ~TempoMatchAudioProcessor() override;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==========================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Power / bypass: host-automatable parameter (also the host bypass).
    // ON = capturing + analyzing. OFF = bypassed: no capture, no analysis,
    // audio still passes through untouched (it always does).
    juce::AudioParameterBool* getBypassParameter() const override { return powerParameter; }
    bool isPoweredOn() const { return powerParameter == nullptr || powerParameter->get(); }
    void setPoweredOn (bool on);
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    // Display mode: FULL (everything) or COMPACT (essentials). Persisted in
    // saved state; default FULL. Purely visual — analysis is identical.
    bool isCompactMode() const { return compactMode.load(); }
    void setCompactMode (bool compact) { compactMode.store (compact); }

    //==========================================================================
    // Called from the editor (message thread).
    void scanCapturedAudio();                       // analyze the rolling capture
    void analyzeFile (const juce::File& file);      // decode + analyze a file
    bool isAnalyzing() const { return analyzing.load(); }
    dearis::AnalysisResult getLastResult() const;   // thread-safe copy
    double getCapturedSeconds() const;

private:
    // Rolling mono capture (audio thread writes, message thread reads).
    static constexpr double maxCaptureSeconds = 30.0;
    std::vector<float> captureBuffer;
    std::atomic<size_t> captureWritePos { 0 };
    std::atomic<size_t> captureFilled { 0 };
    double hostSampleRate = 44100.0;
    juce::SpinLock captureLock;

    // Analysis state.
    std::atomic<bool> analyzing { false };
    std::thread analysisThread;
    mutable juce::CriticalSection resultLock;
    dearis::AnalysisResult lastResult;

    juce::AudioFormatManager formatManager;
    juce::AudioParameterBool* powerParameter = nullptr;  // owned by the processor
    std::atomic<bool> compactMode { false };             // display mode (default FULL)

    void runAnalysisAsync (std::vector<float> monoSamples,
                           double sourceSampleRate,
                           juce::String sourceName);
    static std::vector<float> resampleToAnalysisRate (const std::vector<float>& in,
                                                      double sourceSampleRate);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoMatchAudioProcessor)
};
