#pragma once

//==============================================================================
// PluginProcessor.h
//
// The "engine room" of the plugin. It:
//   * passes audio through untouched (this is an analyzer, not an effect),
//   * captures NOTHING until SCAN is pressed (DEARIS, 2026-12-21):
//     SCAN starts listening, analyzes progressively every ~2s once
//     ~8s is captured, and stops when BPM+key are confident and
//     stable across two reads, when the music stops (~2s silence),
//     or at 30s max. SCAN again = fresh capture. Dropped files
//     analyze immediately.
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
    // no display modes. Audio passes through; capture only runs
    // while a scan is listening.

    //==========================================================================
    // Called from the editor (message thread).
    void startScan();                               // listen + progressive analyze
    void analyzeFile (const juce::File& file);      // decode + analyze a file
    bool isAnalyzing() const { return analyzing.load(); }   // file analysis
    bool isListening() const { return listening.load(); }   // scan capture running
    dearis::AnalysisResult getLastResult() const;   // thread-safe copy
    double getCapturedSeconds() const;
    double getListeningSeconds() const;             // elapsed scan time

private:
    // Mono capture, only while listening (audio thread writes).
    static constexpr double maxCaptureSeconds = 30.0;
    std::vector<float> captureBuffer;
    std::atomic<size_t> captureWritePos { 0 };
    std::atomic<size_t> captureFilled { 0 };
    double hostSampleRate = 44100.0;
    juce::SpinLock captureLock;

    // Scan state. scanGeneration invalidates older scan/file workers
    // when SCAN is pressed again or a file is dropped.
    std::atomic<bool> listening { false };
    std::atomic<bool> heardAudio { false };
    std::atomic<juce::int64> scanStartMs { 0 };
    std::atomic<juce::int64> lastAudioMs { 0 };
    std::atomic<int> scanGeneration { 0 };

    // Analysis state.
    std::atomic<bool> analyzing { false };
    std::vector<std::thread> workerThreads;
    mutable juce::CriticalSection resultLock;
    dearis::AnalysisResult lastResult;

    juce::AudioFormatManager formatManager;

    void runScanLoop (int generation);
    std::vector<float> snapshotCapture() const;
    void publishResult (const dearis::AnalysisResult& result);
    static std::vector<float> resampleToAnalysisRate (const std::vector<float>& in,
                                                      double sourceSampleRate);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoMatchAudioProcessor)
};
