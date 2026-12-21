#if defined (__APPLE__)
 #include <CoreFoundation/CoreFoundation.h>
#endif

#include "PluginEditor.h"

//==============================================================================
// PALETTE — Apple-clean look (DEARIS, 2026-12-20), dark and light
// variants. The editor follows the system appearance (macOS dark/light
// mode, Windows app theme): DARK is the graphite design; LIGHT is the
// same layout on white. Layout never moves — only these colours swap,
// checked on open and every ~2 seconds.
struct Palette
{
    juce::Colour backgroundTop;
    juce::Colour backgroundBottom;
    juce::Colour textPrimary;
    juce::Colour textSecondary;    // captions, status hints
    juce::Colour accent;           // green: ring, logo arc, drag hover
    juce::Colour ringTrack;        // unfilled part of the BPM ring
    juce::Colour logoTrack;        // unfilled part of the logo ring
    juce::Colour scanBlue;         // system blue SCAN pill
    juce::Colour scanText;         // text on the SCAN pill
};

const Palette darkPalette
{
    juce::Colour (0xff2c2c2e),  // graphite gradient, top
    juce::Colour (0xff1c1c1e),  // graphite gradient, bottom
    juce::Colour (0xffffffff),  // white readouts
    juce::Colour (0xff98989d),  // secondary text
    juce::Colour (0xff30d158),  // Apple green
    juce::Colour (0xff636366).withAlpha (0.45f),  // ring track
    juce::Colour (0xff3a3a3c),  // logo track
    juce::Colour (0xff0a84ff),  // system blue (dark)
    juce::Colour (0xffffffff)   // SCAN text
};

const Palette lightPalette
{
    juce::Colour (0xffffffff),  // white gradient, top
    juce::Colour (0xfff2f2f7),  // system grey gradient, bottom
    juce::Colour (0xff1c1c1e),  // near-black readouts
    juce::Colour (0xff6e6e73),  // secondary text
    juce::Colour (0xff248a3d),  // darker green, still pops on white
    juce::Colour (0xffe5e5ea),  // ring track
    juce::Colour (0xffe5e5ea),  // logo track
    juce::Colour (0xff007aff),  // system blue (light)
    juce::Colour (0xffffffff)   // SCAN text
};

// The palette currently in use. Shared by every open editor instance —
// they all follow the same system appearance anyway.
Palette palette = darkPalette;

// True when the OS is in light mode. macOS: the global AppleInterfaceStyle
// preference is "Dark" in dark mode and absent in light mode. Windows: the
// AppsUseLightTheme registry value (1 = light, 0 = dark). Anything else
// defaults to the dark design.
bool systemPrefersLightMode()
{
   #if JUCE_MAC
    CFPreferencesAppSynchronize (kCFPreferencesAnyApplication);
    if (auto value = CFPreferencesCopyValue (CFSTR ("AppleInterfaceStyle"),
                                             kCFPreferencesAnyApplication,
                                             kCFPreferencesCurrentUser,
                                             kCFPreferencesAnyHost))
    {
        const bool isDark = CFGetTypeID (value) == CFStringGetTypeID()
                            && CFStringCompare ((CFStringRef) value,
                                                CFSTR ("Dark"), 0)
                                   == kCFCompareEqualTo;
        CFRelease (value);
        return ! isDark;
    }
    return true;   // key absent = light mode (or pre-dark-mode macOS)
   #elif JUCE_WINDOWS
    return juce::WindowsRegistry::getValue (
               "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\"
               "CurrentVersion\\Themes\\Personalize\\AppsUseLightTheme")
               .trim() == "1";
   #else
    return false;
   #endif
}

namespace
{
// DEARIS's rule: ALL text ALL CAPS, no exceptions. Everything shown in the
// window goes through here at display time so nothing slips through.
juce::String caps (const juce::String& text)
{
    return text.toUpperCase();
}

// Pill-shaped SCAN button: system-blue fill, bold caps text.
struct ScanButtonLookAndFeel : public juce::LookAndFeel_V4
{
    void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                               const juce::Colour&, bool highlighted, bool down) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
        const float radius = bounds.getHeight() * 0.5f;

        // SCAN stays blue even while analyzing (DEARIS).
        auto fill = palette.scanBlue;
        if (down)
            fill = fill.darker (0.15f);
        else if (highlighted)
            fill = fill.brighter (0.12f);

        juce::ColourGradient gradient (fill.brighter (0.10f), bounds.getTopLeft(),
                                       fill.darker (0.08f),  bounds.getBottomLeft(),
                                       false);
        g.setGradientFill (gradient);
        g.fillRoundedRectangle (bounds, radius);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& button,
                         bool, bool) override
    {
        g.setColour (palette.scanText);
        g.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        g.drawText (caps (button.getButtonText()), button.getLocalBounds(),
                    juce::Justification::centred, false);
    }
};

ScanButtonLookAndFeel scanLookAndFeel;

// Layout rectangles shared by paint() and resized() so they never drift.
// Single fixed 460x240 horizontal window: BPM ring left, right column
// with logo centred over KEY / tiny status / SCAN — the logo sits on
// the same centre axis as the key readout and SCAN pill, inside the
// padding, so it reads as part of the plugin (DEARIS: not floating
// detached in the corner).
// Math is exact — inner area is 424x204 (18px padding all round):
// width  424 = 190 (ring column) + 16 (gap) + 218 (right column)
// height 204 = 28 (logo) + 6 + 46 (key pill) + 4 + 13 (key caption)
//              + 2 + 18 (relative key) + 8 + 15 (status) + 14 + 50 (SCAN)
// Left: 150 ring + 6 + 18 HALF line, centred as a group in 204.
struct Layout
{
    juce::Rectangle<int> logo, ring, bpmCaption, bpm, half,
                         keyCaption, key, relativeKey, status, scan;
};

Layout computeLayout (juce::Rectangle<int> bounds)
{
    Layout l;
    auto area = bounds.reduced (18, 18);

    // Left: BPM ring + HALF line under it, centred as a group.
    auto leftColumn = area.removeFromLeft (190);
    constexpr int ringSize = 150;
    const int groupTop = leftColumn.getY() + (leftColumn.getHeight() - (ringSize + 6 + 18)) / 2;
    l.ring = { leftColumn.getCentreX() - ringSize / 2, groupTop, ringSize, ringSize };
    l.half = { leftColumn.getX(), groupTop + ringSize + 6, leftColumn.getWidth(), 18 };
    // BPM caption + number sit inside the ring.
    auto ringInner = l.ring.reduced (22);
    l.bpmCaption = ringInner.removeFromTop (40).withTrimmedTop (22);
    l.bpm        = ringInner.removeFromTop (58);

    area.removeFromLeft (16);

    // Right column: logo centred over the key pill (same axis as
    // key/status/SCAN), then KEY caption below the pill, status, SCAN.
    auto logoRow = area.removeFromTop (28);
    l.logo = logoRow.withSizeKeepingCentre (28, 28);
    area.removeFromTop (6);
    l.key         = area.removeFromTop (46);
    area.removeFromTop (4);
    l.keyCaption  = area.removeFromTop (13);
    area.removeFromTop (2);
    l.relativeKey = area.removeFromTop (18);
    area.removeFromTop (8);
    l.status      = area.removeFromTop (15);
    area.removeFromTop (14);
    l.scan       = area.removeFromTop (50);
    return l;
}
} // namespace

//==============================================================================
TempoMatchAudioProcessorEditor::TempoMatchAudioProcessorEditor (
    TempoMatchAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    // Follow the system appearance from the moment the window opens.
    lightMode = systemPrefersLightMode();
    palette = lightMode ? lightPalette : darkPalette;

    auto setupLabel = [this] (juce::Label& label, float fontSize, bool bold,
                              juce::Colour colour)
    {
        label.setFont (juce::Font (juce::FontOptions (fontSize,
                                                      bold ? juce::Font::bold
                                                           : juce::Font::plain)));
        label.setJustificationType (juce::Justification::centred);
        label.setColour (juce::Label::textColourId, colour);
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    };

    setupLabel (bpmCaptionLabel, 11.0f, true,  palette.textSecondary);
    setupLabel (bpmLabel,        52.0f, true,  palette.textPrimary);
    setupLabel (halfLabel,       12.0f, true,  palette.textSecondary);
    setupLabel (keyCaptionLabel, 11.0f, true,  palette.textSecondary);
    setupLabel (keyLabel,        34.0f, true,  palette.textPrimary);
    setupLabel (relativeKeyLabel, 16.0f, true, palette.textSecondary);
    setupLabel (statusLabel,     11.0f, false, palette.textSecondary);
    keyLabel.setMinimumHorizontalScale (0.6f);     // low-confidence prompt fits
    statusLabel.setMinimumHorizontalScale (0.7f);  // long filenames stay one line

    bpmCaptionLabel.setText (caps ("BPM"), juce::dontSendNotification);
    bpmLabel.setText ("--", juce::dontSendNotification);
    keyCaptionLabel.setText (caps ("Key"), juce::dontSendNotification);
    keyLabel.setText ("--", juce::dontSendNotification);
    statusLabel.setText (caps ("Play the beat, then hit SCAN"),
                         juce::dontSendNotification);

    scanButton.setLookAndFeel (&scanLookAndFeel);
    scanButton.onClick = [this] { processor.startScan(); };
    addAndMakeVisible (scanButton);

    processor.addChangeListener (this);
    startTimerHz (10);  // listening seconds + appearance check
    refreshFromResult();
    setSize (460, 240);
}

TempoMatchAudioProcessorEditor::~TempoMatchAudioProcessorEditor()
{
    scanButton.setLookAndFeel (nullptr);
    processor.removeChangeListener (this);
}

//==============================================================================
void TempoMatchAudioProcessorEditor::updatePalette()
{
    // Single place that decides the active palette: system appearance
    // picks dark/light. Called on system appearance change.
    palette = lightMode ? lightPalette : darkPalette;
    applyPalette();
}

void TempoMatchAudioProcessorEditor::applyPalette()
{
    // Re-apply label colours from the current palette after a light/dark
    // swap. Everything drawn in paint() reads the palette directly, so a
    // repaint covers the rest. Layout is untouched.
    for (auto* label : { &bpmLabel, &keyLabel })
        label->setColour (juce::Label::textColourId, palette.textPrimary);
    for (auto* label : { &bpmCaptionLabel, &halfLabel, &keyCaptionLabel,
                         &relativeKeyLabel, &statusLabel })
        label->setColour (juce::Label::textColourId, palette.textSecondary);

    scanButton.repaint();
    repaint();
}

//==============================================================================
void TempoMatchAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    const auto layout = computeLayout (bounds);
    const auto result = processor.getLastResult();

    // Graphite gradient background with a soft green glow behind the ring.
    juce::ColourGradient background (palette.backgroundTop,    bounds.getTopLeft().toFloat(),
                                     palette.backgroundBottom, bounds.getBottomLeft().toFloat(),
                                     false);
    g.setGradientFill (background);
    g.fillAll();

    const auto ringCentre = layout.ring.getCentre().toFloat();
    juce::ColourGradient glow (palette.accent.withAlpha (0.14f), ringCentre,
                               palette.accent.withAlpha (0.0f),
                               ringCentre.translated (0.0f, (float) layout.ring.getHeight() * 0.75f),
                               true);
    g.setGradientFill (glow);
    g.fillEllipse (layout.ring.expanded (42).toFloat());

    drawLogoMark (g, layout.logo.toFloat());
    drawRingDial (g, layout.ring.toFloat(), result.valid ? result.bpm : 0.0);

    // Key style #3 (DEARIS): readout inside a green-outlined pill,
    // same width as the SCAN pill below so the column lines up.
    // palette.accent is already the darker green in light mode.
    {
        auto pill = layout.key.toFloat().reduced (1.0f);
        g.setColour (palette.accent);
        g.drawRoundedRectangle (pill, pill.getHeight() * 0.5f, 2.0f);
    }

    // No drag-zone box: drops work anywhere on the window, so hovering
    // outlines the whole window in green.
    if (dragHovering)
    {
        g.setColour (palette.accent);
        g.drawRoundedRectangle (bounds.toFloat().reduced (3.0f), 20.0f, 2.0f);
    }
}

void TempoMatchAudioProcessorEditor::drawLogoMark (juce::Graphics& g,
                                                   juce::Rectangle<float> area)
{
    // Original ring TM logo, centred over KEY (DEARIS): grey track ring, green
    // arc, TM letters — same mark as assets/tempo-match-logo.svg.
    const float thickness = 3.5f;
    auto ring = area.reduced (thickness * 0.5f + 0.5f);

    g.setColour (palette.logoTrack);
    g.drawEllipse (ring, thickness);

    juce::Path arc;
    arc.addCentredArc (ring.getCentreX(), ring.getCentreY(),
                       ring.getWidth() * 0.5f, ring.getHeight() * 0.5f,
                       0.0f,
                       -juce::MathConstants<float>::halfPi,
                       -juce::MathConstants<float>::halfPi
                           + 0.72f * juce::MathConstants<float>::twoPi,
                       true);
    g.setColour (palette.accent);
    g.strokePath (arc, juce::PathStrokeType (thickness,
                                             juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    g.setColour (palette.textPrimary);
    g.setFont (juce::Font (juce::FontOptions (9.0f, juce::Font::bold)));
    g.drawText (caps ("TM"), area, juce::Justification::centred, false);
}

void TempoMatchAudioProcessorEditor::drawRingDial (juce::Graphics& g,
                                                   juce::Rectangle<float> area,
                                                   double bpm)
{
    const float thickness = 14.0f;
    auto ring = area.reduced (thickness * 0.5f + 2.0f);

    // Track.
    g.setColour (palette.ringTrack);
    g.drawEllipse (ring, thickness);

    // Filled arc: how far the tempo sits in the 50-200 BPM search range,
    // starting at the top and sweeping clockwise. Soft glow passes first.
    if (bpm > 0.0)
    {
        const float fraction = juce::jlimit (0.0f, 1.0f,
                                             (float) ((bpm - 50.0) / 150.0));
        juce::Path arc;
        arc.addCentredArc (ring.getCentreX(), ring.getCentreY(),
                           ring.getWidth() * 0.5f, ring.getHeight() * 0.5f,
                           0.0f,
                           -juce::MathConstants<float>::halfPi,
                           -juce::MathConstants<float>::halfPi
                               + fraction * juce::MathConstants<float>::twoPi,
                           true);

        for (int pass = 0; pass < 3; ++pass)
        {
            g.setColour (palette.accent.withAlpha (pass == 2 ? 1.0f : 0.18f));
            g.strokePath (arc, juce::PathStrokeType (thickness + (2 - pass) * 7.0f,
                                                     juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
        }
    }
}

void TempoMatchAudioProcessorEditor::resized()
{
    const auto layout = computeLayout (getLocalBounds());
    bpmCaptionLabel.setBounds (layout.bpmCaption);
    bpmLabel.setBounds        (layout.bpm);
    halfLabel.setBounds       (layout.half);
    keyCaptionLabel.setBounds (layout.keyCaption);
    keyLabel.setBounds        (layout.key);
    relativeKeyLabel.setBounds (layout.relativeKey);
    statusLabel.setBounds     (layout.status);
    scanButton.setBounds      (layout.scan);
}

//==============================================================================
void TempoMatchAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshFromResult();
    repaint();
}

void TempoMatchAudioProcessorEditor::timerCallback()
{
    // Follow system light/dark switches while the window is open
    // (checked every ~2s; the timer runs at 2Hz).
    if (++themeCheckCounter >= 20)   // 10Hz timer -> every ~2s
    {
        themeCheckCounter = 0;
        const bool nowLight = systemPrefersLightMode();
        if (nowLight != lightMode)
        {
            lightMode = nowLight;
            updatePalette();
        }
    }

    if (processor.isListening())
        statusLabel.setText (caps ("Listening... "
                                   + juce::String (processor.getListeningSeconds(), 0)
                                   + "s"),
                             juce::dontSendNotification);
}

void TempoMatchAudioProcessorEditor::refreshFromResult()
{
    const bool listening = processor.isListening();
    const bool fileBusy = processor.isAnalyzing();
    // SCAN always works: pressing it (again) starts a fresh listen.
    scanButton.setEnabled (true);
    scanButton.setButtonText (caps (listening ? "Scan again"
                                    : fileBusy ? "Analyzing..." : "Scan"));

    const auto result = processor.getLastResult();
    if (! result.valid)
    {
        bpmLabel.setText ("--", juce::dontSendNotification);
        halfLabel.setText ("", juce::dontSendNotification);
        keyLabel.setText ("--", juce::dontSendNotification);
        relativeKeyLabel.setText ("", juce::dontSendNotification);
        if (! listening && ! fileBusy)
            statusLabel.setText (caps ("Play the beat, then hit SCAN"),
                                 juce::dontSendNotification);
        return;
    }

    // True BPM big, half-time small under the ring.
    bpmLabel.setText (juce::String (juce::roundToInt (result.bpm)),
                      juce::dontSendNotification);
    halfLabel.setText (caps ("Half "
                             + juce::String (juce::roundToInt (result.bpm / 2.0))),
                       juce::dontSendNotification);

    // Very low key confidence: don't present a guess as fact — ask for
    // more audio instead. BPM still shows. The prompt sits in the same
    // pill at a smaller size so it fits on one line.
    const bool keyUnsure = result.keyScore < 0.45;
    keyLabel.setFont (juce::Font (juce::FontOptions (keyUnsure ? 18.0f : 34.0f,
                                                     juce::Font::bold)));
    keyLabel.setText (caps (keyUnsure ? "Play more of the beat" : result.key),
                      juce::dontSendNotification);
    // Both keys, Antares-style: primary in the pill, relative small under.
    relativeKeyLabel.setText (caps (keyUnsure || result.relativeKey.isEmpty()
                                       ? juce::String()
                                       : "/ " + result.relativeKey),
                              juce::dontSendNotification);

    if (! listening)
        statusLabel.setText (caps (result.sourceName + "  -  "
                                   + juce::String (result.durationSeconds, 0)
                                   + "s analyzed"),
                             juce::dontSendNotification);
}

//==============================================================================
// Drag-and-drop anywhere on the window: wav / mp3 / aiff / m4a / flac / ogg
bool TempoMatchAudioProcessorEditor::isInterestedInFileDrag (
    const juce::StringArray& files)
{
    for (const auto& path : files)
    {
        const auto ext = juce::File (path).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".mp3" || ext == ".aiff" || ext == ".aif"
            || ext == ".m4a" || ext == ".flac" || ext == ".ogg")
            return true;
    }
    return false;
}

void TempoMatchAudioProcessorEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    dragHovering = true;
    repaint();
}

void TempoMatchAudioProcessorEditor::fileDragExit (const juce::StringArray&)
{
    dragHovering = false;
    repaint();
}

void TempoMatchAudioProcessorEditor::filesDropped (const juce::StringArray& files,
                                                   int, int)
{
    dragHovering = false;
    repaint();
    if (! files.isEmpty())
        processor.analyzeFile (juce::File (files[0]));
}
