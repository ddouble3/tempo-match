#pragma once

//==============================================================================
// PluginEditor.h — the Tempo Match window.
//
// Final locked design (DEARIS, 2026-12-20): Apple-clean vertical layout,
// 300x560. Graphite gradient, green activity ring around the BPM, waveform
// bars, frosted key card with the vibe + similar artists + flow tip inside
// it, dashed drag-and-drop zone, system-blue pill SCAN button. ALL text is
// ALL CAPS. No piano strip, no phone frame.
//
// Header: power/bypass button top-left, title centered, small logo top-right.
// Listens to the processor for finished analyses.
//==============================================================================

#include <JuceHeader.h>
#include "PluginProcessor.h"

class TempoMatchAudioProcessorEditor
    : public juce::AudioProcessorEditor,
      public juce::ChangeListener,
      public juce::FileDragAndDropTarget,
      private juce::Timer
{
public:
    explicit TempoMatchAudioProcessorEditor (TempoMatchAudioProcessor&);
    ~TempoMatchAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // ChangeListener (analysis finished / started)
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    // FileDragAndDropTarget
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    // Circular power button (arc + vertical line, drawn with Graphics).
    struct PowerButton : public juce::Button
    {
        PowerButton() : juce::Button ("Power") {}
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        bool poweredOn = true;
    };

    void timerCallback() override;   // captured-seconds readout + bar animation
    void refreshFromResult();
    void applyPowerState();          // dim/disable everything when bypassed

    // Paint helpers (all drawn with Graphics — no image assets).
    void drawLogoMark (juce::Graphics&, juce::Rectangle<float> area);
    void drawRingDial (juce::Graphics&, juce::Rectangle<float> area, double bpm);
    void drawWaveformBars (juce::Graphics&, juce::Rectangle<float> area);

    TempoMatchAudioProcessor& processor;

    juce::Label titleLabel;
    juce::Label bpmCaptionLabel;  // "BPM" inside the ring
    juce::Label bpmLabel;         // big number inside the ring
    juce::Label bpmDetailLabel;   // half/double-time candidates
    juce::Label keyCaptionLabel;  // "KEY"
    juce::Label keyLabel;         // big key
    juce::Label keyDetailLabel;   // alternates with scores
    juce::Label vibeCaptionLabel; // "VIBE"
    juce::Label vibeLabel;        // vibe name, one line, green
    juce::Label similarLabel;     // "SIMILAR TO ..."
    juce::Label flowLabel;        // how to rap/sing on it
    juce::Label statusLabel;      // source / captured seconds / hints
    juce::TextButton scanButton { "SCAN" };
    PowerButton powerButton;
    bool lastPoweredOn = true;   // timer watches for host-automated changes

    bool dragHovering = false;
    float barPhase = 0.0f;        // waveform bar animation phase

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoMatchAudioProcessorEditor)
};
