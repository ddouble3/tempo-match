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

    // Always on, one fixed size (DEARIS, 2026-12-20): no power/bypass,
    // no display modes. It always captures, SCAN and drag-and-drop
    // always work, audio passes through.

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

    void runAnalysisAsync (std::vector<float> monoSamples,
                           double sourceSampleRate,
                           juce::String sourceName);
    static std::vector<float> resampleToAnalysisRate (const std::vector<float>& in,
                                                      double sourceSampleRate);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoMatchAudioProcessor)
};
