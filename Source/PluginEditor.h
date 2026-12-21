#pragma once

//==============================================================================
// PluginEditor.h — the Tempo Match window.
//
// Bare-minimum design (DEARIS, 2026-12-20): one fixed 460x240
// horizontal window. Green BPM ring on the left; right column holds
// the KEY readout inside a green-outlined pill (relative major/minor
// pair small below it, Antares-style), tiny status line, and
// system-blue pill SCAN. True BPM big in the ring, HALF small under it.
// button; ring-TM logo centred over KEY in the right column, inside
// the padding on the same axis as the readout. That's it —
// no mode toggle, no
// waveform, no drag-zone box, no also-close, no half/double-time, no
// vibe, no power button, no bottom title. Drag-and-drop still works
// anywhere on the window (green outline while hovering). ALL text is
// ALL CAPS. Follows the system appearance: dark mode is the graphite
// design; light mode swaps to the same layout on white (checked on
// open, then every ~2 seconds).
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

    // FileDragAndDropTarget (drop anywhere on the window)
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void timerCallback() override;   // appearance check + listening seconds
    void refreshFromResult();
    void updatePalette();            // dark/light -> active palette
    void applyPalette();             // label colours after a palette swap
    // Paint helpers (all drawn with Graphics — no image assets).
    void drawLogoMark (juce::Graphics&, juce::Rectangle<float> area);
    void drawRingDial (juce::Graphics&, juce::Rectangle<float> area, double bpm);

    TempoMatchAudioProcessor& processor;

    juce::Label bpmCaptionLabel;  // "BPM" inside the ring
    juce::Label bpmLabel;         // big true BPM inside the ring
    juce::Label halfLabel;        // "HALF 70" small under the ring
    juce::Label keyCaptionLabel;  // "KEY"
    juce::Label keyLabel;         // big primary key (or PLAY MORE OF THE BEAT)
    juce::Label relativeKeyLabel; // "/ G MAJOR" small under the pill
    juce::Label statusLabel;      // tiny hint / captured / analyzed line
    juce::TextButton scanButton { "SCAN" };

    bool lightMode = false;      // system appearance currently shown
    int themeCheckCounter = 0;   // timer ticks since last appearance check
    bool dragHovering = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoMatchAudioProcessorEditor)
};
