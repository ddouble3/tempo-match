#if defined (__APPLE__)
 #include <CoreFoundation/CoreFoundation.h>
#endif

#include "PluginEditor.h"

//==============================================================================
// PALETTE — final locked Apple-clean look (DEARIS, 2026-12-20), in dark
// and light variants. The editor follows the system appearance (macOS
// dark/light mode, Windows app theme): DARK is the locked graphite design
// unchanged; LIGHT is the same layout on white. Layout never moves —
// only these colours swap, checked on open and every ~2 seconds.
struct Palette
{
    juce::Colour backgroundTop;
    juce::Colour backgroundBottom;
    juce::Colour panel;            // frosted card / segmented track
    juce::Colour panelBorder;      // frosted card edge
    juce::Colour divider;          // hairline inside the key card
    juce::Colour textPrimary;
    juce::Colour textSecondary;    // captions, alternates, hints
    juce::Colour accent;           // green: ring, bars, vibe, power
    juce::Colour accentDim;        // power button off, idle waveform bars
    juce::Colour ringTrack;        // unfilled part of the BPM ring
    juce::Colour logoTrack;        // unfilled part of the logo ring
    juce::Colour segmentSelected;  // raised segment in the mode pill
    juce::Colour scanBlue;         // system blue SCAN pill
    juce::Colour scanText;         // text on the SCAN pill
    juce::Colour dragBorder;       // dashed drag zone outline
    juce::Colour dragHover;        // drag-over outline
};

const Palette darkPalette
{
    juce::Colour (0xff2c2c2e),  // graphite gradient, top
    juce::Colour (0xff1c1c1e),  // graphite gradient, bottom
    juce::Colour (0x14ffffff),  // frosted card: white at ~8%
    juce::Colour (0x1affffff),  // frosted card edge: white at ~10%
    juce::Colour (0x1affffff),  // divider
    juce::Colour (0xffffffff),  // white readouts
    juce::Colour (0xff98989d),  // secondary text
    juce::Colour (0xff30d158),  // Apple green
    juce::Colour (0xff636366),  // dim grey
    juce::Colour (0xff636366).withAlpha (0.45f),  // ring track
    juce::Colour (0xff3a3a3c),  // logo track
    juce::Colour (0xff636366),  // selected segment
    juce::Colour (0xff0a84ff),  // system blue (dark)
    juce::Colour (0xffffffff),  // SCAN text
    juce::Colour (0xff48484a),  // drag border
    juce::Colour (0xff30d158)   // drag hover
};

const Palette lightPalette
{
    juce::Colour (0xffffffff),  // white gradient, top
    juce::Colour (0xfff2f2f7),  // system grey gradient, bottom
    juce::Colour (0x14787880),  // frosted card: grey at ~8%
    juce::Colour (0x14000000),  // frosted card edge: black at ~8%
    juce::Colour (0x14000000),  // divider
    juce::Colour (0xff1c1c1e),  // near-black readouts
    juce::Colour (0xff6e6e73),  // secondary text
    juce::Colour (0xff248a3d),  // darker green, still pops on white
    juce::Colour (0xffaeaeb2),  // dim grey
    juce::Colour (0xffe5e5ea),  // ring track
    juce::Colour (0xffe5e5ea),  // logo track
    juce::Colour (0xffffffff),  // selected segment (white, raised)
    juce::Colour (0xff007aff),  // system blue (light)
    juce::Colour (0xffffffff),  // SCAN text
    juce::Colour (0xffc7c7cc),  // drag border
    juce::Colour (0xff248a3d)   // drag hover
};

// The palette currently in use. Shared by every open editor instance —
// they all follow the same system appearance anyway.
Palette palette = darkPalette;

// Power OFF look (DEARIS, 2026-12-20, final correction): ONLY the BPM
// ring fill (and its glow) goes dull grey. Everything else keeps full
// colour — logo arc green, vibe green, waveform green, SCAN blue. The
// power button itself is grey when off; that's the indicator.
juce::Colour dullRingColour()
{
    return palette.accent.withSaturation (0.0f)
                         .interpolatedWith (palette.backgroundBottom, 0.25f);
}

// True when the OS is in light mode. macOS: the global AppleInterfaceStyle
// preference is "Dark" in dark mode and absent in light mode. Windows: the
// AppsUseLightTheme registry value (1 = light, 0 = dark). Anything else
// defaults to the locked dark design.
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

// Pill-shaped SCAN button: system-blue fill, bold spaced-out caps text.
struct ScanButtonLookAndFeel : public juce::LookAndFeel_V4
{
    void drawButtonBackground (juce::Graphics& g, juce::Button& button,
                               const juce::Colour&, bool highlighted, bool down) override
    {
        auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
        const float radius = bounds.getHeight() * 0.5f;

        // SCAN stays blue even when disabled/bypassed (DEARIS) — only
        // the BPM ring dulls when off.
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
// FULL window is 300x560, COMPACT is 220x400. Header in both: left-side
// stacked column (logo, power — both 28px, aligned left, nothing on
// the right) with the COMPACT | FULL segmented pill beside it. Title +
// subtitle sit small and centered at the very bottom, below SCAN.
struct Layout
{
    juce::Rectangle<int> header, power, logo, title, subtitle, segmented,
                         ring, bpmCaption, bpm, bpmDetail,
                         waveform, keyCard, keyCaption, key, keyDetail, divider,
                         vibeCaption, vibe, similar, flow, dragZone, status, scan;
};

Layout computeLayout (juce::Rectangle<int> bounds, bool compact)
{
    Layout l;
    auto area = bounds.reduced (compact ? 14 : 18, 14);

    // Left stacked column, top to bottom: logo, power — both 28px,
    // 4px gap (60px total), aligned to the left edge. Nothing on the right.
    // The stack runs beside the title block and alongside the top of the
    // ring; the ring is centred, so its left edge stays clear of the column
    // in both modes (FULL ring starts 66px in, COMPACT 44px in).
    l.header = area.withHeight (60);
    l.logo   = { area.getX(), area.getY(),      28, 28 };
    l.power  = { area.getX(), area.getY() + 32, 28, 28 };

    // Segmented pill beside the column, centred in the width remaining
    // right of it. (Title + subtitle live at the very bottom now.)
    auto titleBlock = area.withTrimmedLeft (36);
    titleBlock.removeFromTop (compact ? 6 : 8);
    l.segmented = titleBlock.removeFromTop (compact ? 26 : 28)
                      .withSizeKeepingCentre (compact ? 150 : 184,
                                              compact ? 26 : 28);
    area.removeFromTop (compact ? 38 : 44);

    const int ringSize = compact ? 104 : 132;
    l.ring = area.removeFromTop (ringSize).withSizeKeepingCentre (ringSize, ringSize);
    // BPM caption + number sit inside the ring.
    auto ringInner = l.ring.reduced (compact ? 18 : 22);
    l.bpmCaption = ringInner.removeFromTop (compact ? 26 : 34)
                            .withTrimmedTop (compact ? 13 : 20);
    l.bpm        = ringInner.removeFromTop (compact ? 42 : 54);
    l.bpmDetail  = area.removeFromTop (compact ? 15 : 16);

    if (compact)
    {
        // Essentials only: key + also-close alternate, status, SCAN. No
        // waveform, vibe, similar-to, flow tip, or drag zone (drops still
        // work anywhere on the window). The also-close line takes the
        // vibe name's exact slot (l.vibe) in COMPACT.
        area.removeFromTop (18);
        l.keyCaption  = area.removeFromTop (13);
        l.key         = area.removeFromTop (30);
        l.vibeCaption = area.removeFromTop (12);
        l.vibe        = area.removeFromTop (19);
        area.removeFromTop (12);
        l.status = area.removeFromTop (15);
        area.removeFromTop (6);
        l.scan   = area.removeFromTop (48);
        // Title + subtitle, small and centred at the very bottom.
        area.removeFromTop (16);
        l.title    = area.removeFromTop (16);
        l.subtitle = area.removeFromTop (10);
        return l;
    }

    area.removeFromTop (6);
    l.waveform = area.removeFromTop (28).reduced (10, 1);
    l.keyCard  = area.removeFromTop (160);
    auto cardInner = l.keyCard.reduced (14, 8);
    l.keyCaption  = cardInner.removeFromTop (14);
    l.key         = cardInner.removeFromTop (34);
    l.keyDetail   = cardInner.removeFromTop (15);
    l.divider     = cardInner.removeFromTop (8).withTrimmedTop (3);
    l.vibeCaption = cardInner.removeFromTop (13);
    l.vibe        = cardInner.removeFromTop (20);
    l.similar     = cardInner.removeFromTop (15);
    l.flow        = cardInner.removeFromTop (25);
    area.removeFromTop (8);
    l.dragZone = area.removeFromTop (42);
    l.status   = l.dragZone.reduced (8, 2);
    area.removeFromTop (8);
    l.scan = area.removeFromTop (44);
    // Title + subtitle, small and centred at the very bottom.
    area.removeFromTop (18);
    l.title    = area.removeFromTop (16);
    l.subtitle = area.removeFromTop (10);
    return l;
}
} // namespace

//==============================================================================
void TempoMatchAudioProcessorEditor::PowerButton::paintButton (
    juce::Graphics& g, bool highlighted, bool down)
{
    // TV-remote style power symbol: broken ring with a vertical line.
    // Green when ON, grey when OFF.
    auto bounds = getLocalBounds().toFloat().reduced (2.0f);
    auto colour = poweredOn ? palette.accent : palette.accentDim;
    if (down)            colour = colour.darker (0.2f);
    else if (highlighted) colour = colour.brighter (0.15f);

    g.setColour (colour.withAlpha (0.15f));
    g.fillEllipse (bounds);
    g.setColour (colour);
    g.drawEllipse (bounds.reduced (0.75f), 1.5f);

    const auto centre = bounds.getCentre();
    const float radius = bounds.getWidth() * 0.30f;
    const float thickness = 2.4f;

    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                       -juce::MathConstants<float>::halfPi + 0.65f,
                       -juce::MathConstants<float>::halfPi
                           + juce::MathConstants<float>::twoPi - 0.65f,
                       true);
    g.setColour (colour);
    g.strokePath (arc, juce::PathStrokeType (thickness,
                                             juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));
    g.drawLine (centre.x, centre.y - radius - 2.0f,
                centre.x, centre.y - radius * 0.25f, thickness);
}

//==============================================================================
void TempoMatchAudioProcessorEditor::ModeSelector::paint (juce::Graphics& g)
{
    // Apple segmented control: frosted pill track, raised segment for the
    // active mode, caps labels.
    auto bounds = getLocalBounds().toFloat();
    const float radius = bounds.getHeight() * 0.5f;

    g.setColour (palette.panel);
    g.fillRoundedRectangle (bounds, radius);
    g.setColour (palette.panelBorder);
    g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);

    auto segment = bounds.reduced (2.0f);
    segment.setWidth (segment.getWidth() * 0.5f);
    if (! compact)
        segment.translate (segment.getWidth(), 0.0f);
    g.setColour (palette.segmentSelected);
    g.fillRoundedRectangle (segment, segment.getHeight() * 0.5f);

    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    auto half = getLocalBounds().withWidth (getWidth() / 2);
    g.setColour (compact ? palette.textPrimary : palette.textSecondary);
    g.drawText (caps ("Compact"), half, juce::Justification::centred, false);
    g.setColour (compact ? palette.textSecondary : palette.textPrimary);
    g.drawText (caps ("Full"), half.translated (getWidth() / 2, 0),
                juce::Justification::centred, false);
}

void TempoMatchAudioProcessorEditor::ModeSelector::mouseDown (
    const juce::MouseEvent& event)
{
    const bool wantCompact = event.x < getWidth() / 2;
    if (wantCompact != compact && onChange != nullptr)
        onChange (wantCompact);
}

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

    setupLabel (titleLabel,       13.0f, true,  palette.textPrimary);
    setupLabel (subtitleLabel,     8.0f, true,  palette.textSecondary);
    setupLabel (bpmCaptionLabel,  11.0f, true,  palette.textSecondary);
    setupLabel (bpmLabel,         52.0f, true,  palette.textPrimary);
    setupLabel (bpmDetailLabel,   12.0f, false, palette.textSecondary);
    setupLabel (keyCaptionLabel,  11.0f, true,  palette.textSecondary);
    setupLabel (keyLabel,         30.0f, true,  palette.textPrimary);
    setupLabel (keyDetailLabel,   11.0f, false, palette.textSecondary);
    setupLabel (vibeCaptionLabel, 10.0f, true,  palette.textSecondary);
    setupLabel (vibeLabel,        15.0f, true,  palette.accent);
    setupLabel (similarLabel,     11.0f, false, palette.textSecondary);
    setupLabel (flowLabel,        10.0f, false, palette.textSecondary);
    setupLabel (statusLabel,      12.0f, false, palette.textSecondary);
    vibeLabel.setMinimumHorizontalScale (0.75f);    // vibe name stays on one line
    similarLabel.setMinimumHorizontalScale (0.75f); // ...and so does SIMILAR TO

    titleLabel.setText (caps ("Tempo Match"), juce::dontSendNotification);
    subtitleLabel.setText (caps ("BPM + Key Finder"), juce::dontSendNotification);
    bpmCaptionLabel.setText (caps ("BPM"), juce::dontSendNotification);
    bpmLabel.setText ("--", juce::dontSendNotification);
    keyCaptionLabel.setText (caps ("Key"), juce::dontSendNotification);
    keyLabel.setText ("--", juce::dontSendNotification);
    vibeCaptionLabel.setText (caps ("Vibe"), juce::dontSendNotification);
    statusLabel.setText (caps ("Drag a beat here, or play it and hit SCAN"),
                         juce::dontSendNotification);

    scanButton.setLookAndFeel (&scanLookAndFeel);
    scanButton.onClick = [this] { processor.scanCapturedAudio(); };
    addAndMakeVisible (scanButton);

    powerButton.setTooltip (caps ("Power / bypass"));
    powerButton.onClick = [this]
    {
        processor.setPoweredOn (! processor.isPoweredOn());
        applyPowerState();
        repaint();
    };
    addAndMakeVisible (powerButton);
    lastPoweredOn = processor.isPoweredOn();

    modeSelector.compact = processor.isCompactMode();
    modeSelector.onChange = [this] (bool compact) { applyMode (compact); };
    addAndMakeVisible (modeSelector);

    processor.addChangeListener (this);
    startTimerHz (12);   // captured-seconds readout + waveform bar animation
    refreshFromResult();
    applyPowerState();
    applyMode (processor.isCompactMode());   // sets visibility + window size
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
    // picks dark/light. Power does NOT change the palette — when off,
    // only the BPM ring fill dulls (see drawRingDial). Called on power
    // toggle (repaint) and on system appearance change.
    palette = lightMode ? lightPalette : darkPalette;
    applyPalette();
}

void TempoMatchAudioProcessorEditor::applyPalette()
{
    // Re-apply label colours from the current palette after a light/dark
    // swap. Everything drawn in paint() reads the palette
    // directly, so a repaint covers the rest. Layout is untouched.
    for (auto* label : { &titleLabel, &bpmLabel, &keyLabel })
        label->setColour (juce::Label::textColourId, palette.textPrimary);
    for (auto* label : { &subtitleLabel, &bpmCaptionLabel, &bpmDetailLabel,
                         &keyCaptionLabel, &keyDetailLabel, &vibeCaptionLabel,
                         &similarLabel, &flowLabel, &statusLabel })
        label->setColour (juce::Label::textColourId, palette.textSecondary);
    vibeLabel.setColour (juce::Label::textColourId,
                         isCompact() ? palette.textSecondary : palette.accent);

    powerButton.repaint();
    modeSelector.repaint();
    scanButton.repaint();
    repaint();
}

//==============================================================================
void TempoMatchAudioProcessorEditor::applyMode (bool compact)
{
    modeSelector.compact = compact;
    processor.setCompactMode (compact);
    modeSelector.repaint();

    // Half-time always shows. FULL shows the vibe; COMPACT swaps the vibe
    // name line for the also-close alternate key (grey, same slot), so the
    // VIBE caption is FULL-only. vibeLabel carries whichever line applies.
    vibeCaptionLabel.setVisible (! compact);
    vibeLabel.setVisible (true);
    vibeLabel.setColour (juce::Label::textColourId,
                         compact ? palette.textSecondary : palette.accent);
    bpmDetailLabel.setVisible (true);
    keyDetailLabel.setVisible (! compact);
    similarLabel.setVisible (! compact);
    flowLabel.setVisible (! compact);

    bpmLabel.setFont (juce::Font (juce::FontOptions (compact ? 42.0f : 52.0f,
                                                     juce::Font::bold)));
    keyLabel.setFont (juce::Font (juce::FontOptions (compact ? 27.0f : 30.0f,
                                                     juce::Font::bold)));

    refreshFromResult();   // swap vibe name <-> also-close line for the mode
    setSize (compact ? 220 : 300, compact ? 400 : 560);
    repaint();
}

//==============================================================================
void TempoMatchAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    const auto layout = computeLayout (bounds, isCompact());
    const auto result = processor.getLastResult();

    // Graphite gradient background with a soft green glow behind the ring.
    juce::ColourGradient background (palette.backgroundTop,    bounds.getTopLeft().toFloat(),
                                     palette.backgroundBottom, bounds.getBottomLeft().toFloat(),
                                     false);
    g.setGradientFill (background);
    g.fillAll();

    const bool poweredOn = processor.isPoweredOn();
    const auto ringColour = poweredOn ? palette.accent : dullRingColour();
    const auto ringCentre = layout.ring.getCentre().toFloat();
    juce::ColourGradient glow (ringColour.withAlpha (0.14f), ringCentre,
                               ringColour.withAlpha (0.0f),
                               ringCentre.translated (0.0f, (float) layout.ring.getHeight() * 0.75f),
                               true);
    g.setGradientFill (glow);
    g.fillEllipse (layout.ring.expanded (42).toFloat());

    drawLogoMark (g, layout.logo.toFloat());
    // Ring arc stays drawn when bypassed, dull grey instead of green —
    // the only element that loses colour when off.
    drawRingDial (g, layout.ring.toFloat(), result.valid ? result.bpm : 0.0);

    if (isCompact())
    {
        // No drag zone in COMPACT, but drops work anywhere: green outline
        // around the whole window while hovering.
        if (dragHovering && poweredOn)
        {
            g.setColour (palette.dragHover);
            g.drawRoundedRectangle (bounds.toFloat().reduced (3.0f), 20.0f, 2.0f);
        }
        return;
    }

    drawWaveformBars (g, layout.waveform.toFloat());

    // Frosted key + vibe card.
    g.setColour (palette.panel);
    g.fillRoundedRectangle (layout.keyCard.toFloat(), 18.0f);
    g.setColour (palette.panelBorder);
    g.drawRoundedRectangle (layout.keyCard.toFloat().reduced (0.5f), 18.0f, 1.0f);
    g.setColour (palette.divider);
    g.fillRect (layout.divider.withHeight (1));

    // Drag-and-drop zone (dashed outline; solid green while hovering).
    auto dragRect = layout.dragZone.toFloat().reduced (0.5f);
    if (dragHovering && poweredOn)
    {
        g.setColour (palette.dragHover);
        g.drawRoundedRectangle (dragRect, 18.0f, 2.0f);
    }
    else
    {
        juce::Path outline;
        outline.addRoundedRectangle (dragRect, 18.0f);
        juce::Path dashed;
        const float dashLengths[] = { 6.0f, 5.0f };
        juce::PathStrokeType (1.2f).createDashedStroke (dashed, outline,
                                                        dashLengths, 2);
        g.setColour (palette.dragBorder);
        g.fillPath (dashed);
    }
}

void TempoMatchAudioProcessorEditor::drawLogoMark (juce::Graphics& g,
                                                   juce::Rectangle<float> area)
{
    // Original ring TM logo, top of the left column (DEARIS): grey track
    // ring, green arc, TM letters — same mark as
    // assets/tempo-match-logo.svg. Arc stays green even when bypassed.
    const float alpha = 1.0f;
    const float thickness = 3.5f;
    auto ring = area.reduced (thickness * 0.5f + 0.5f);

    g.setColour (palette.logoTrack.withAlpha (alpha));
    g.drawEllipse (ring, thickness);

    juce::Path arc;
    arc.addCentredArc (ring.getCentreX(), ring.getCentreY(),
                       ring.getWidth() * 0.5f, ring.getHeight() * 0.5f,
                       0.0f,
                       -juce::MathConstants<float>::halfPi,
                       -juce::MathConstants<float>::halfPi
                           + 0.72f * juce::MathConstants<float>::twoPi,
                       true);
    g.setColour (palette.accent.withAlpha (alpha));
    g.strokePath (arc, juce::PathStrokeType (thickness,
                                             juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    g.setColour (palette.textPrimary.withAlpha (alpha));
    g.setFont (juce::Font (juce::FontOptions (9.0f, juce::Font::bold)));
    g.drawText (caps ("TM"), area, juce::Justification::centred, false);
}

void TempoMatchAudioProcessorEditor::drawRingDial (juce::Graphics& g,
                                                   juce::Rectangle<float> area,
                                                   double bpm)
{
    const float thickness = area.getWidth() < 120.0f ? 10.0f : 13.0f;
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

        const auto arcColour = processor.isPoweredOn() ? palette.accent
                                                        : dullRingColour();
        for (int pass = 0; pass < 3; ++pass)
        {
            g.setColour (arcColour.withAlpha (pass == 2 ? 1.0f : 0.18f));
            g.strokePath (arc, juce::PathStrokeType (thickness + (2 - pass) * 7.0f,
                                                     juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
        }
    }
}

void TempoMatchAudioProcessorEditor::drawWaveformBars (juce::Graphics& g,
                                                       juce::Rectangle<float> area)
{
    // Decorative bars that breathe while audio is captured / analyzing.
    const bool active = processor.isPoweredOn()
                        && (processor.isAnalyzing()
                            || processor.getCapturedSeconds() > 1.0);
    constexpr int numBars = 27;
    const float slot = area.getWidth() / (float) numBars;
    const float barWidth = slot * 0.45f;

    for (int i = 0; i < numBars; ++i)
    {
        const float wave = 0.5f + 0.5f * std::sin (barPhase + (float) i * 0.55f)
                                        * std::sin ((float) i * 1.7f);
        const float height = area.getHeight() * (active ? 0.25f + 0.75f * wave
                                                         : 0.18f + 0.30f * wave);
        auto bar = juce::Rectangle<float> (area.getX() + slot * (float) i
                                               + (slot - barWidth) * 0.5f,
                                           area.getCentreY() - height * 0.5f,
                                           barWidth, height);
        g.setColour ((i % 3 == 0 ? palette.accent : palette.accentDim)
                         .withAlpha (active ? 0.95f : 0.55f));
        g.fillRoundedRectangle (bar, barWidth * 0.5f);
    }
}

void TempoMatchAudioProcessorEditor::resized()
{
    const auto layout = computeLayout (getLocalBounds(), isCompact());
    titleLabel.setBounds       (layout.title);
    subtitleLabel.setBounds    (layout.subtitle);
    modeSelector.setBounds     (layout.segmented);

    bpmCaptionLabel.setBounds  (layout.bpmCaption);
    bpmLabel.setBounds         (layout.bpm);
    bpmDetailLabel.setBounds   (layout.bpmDetail);
    keyCaptionLabel.setBounds  (layout.keyCaption);
    keyLabel.setBounds         (layout.key);
    keyDetailLabel.setBounds   (layout.keyDetail);
    vibeCaptionLabel.setBounds (layout.vibeCaption);
    vibeLabel.setBounds        (layout.vibe);
    similarLabel.setBounds     (layout.similar);
    flowLabel.setBounds        (layout.flow);
    statusLabel.setBounds      (layout.status);
    scanButton.setBounds       (layout.scan);
    powerButton.setBounds      (layout.power);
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
    // (checked every ~2s; the timer runs at 12Hz).
    if (++themeCheckCounter >= 24)
    {
        themeCheckCounter = 0;
        const bool nowLight = systemPrefersLightMode();
        if (nowLight != lightMode)
        {
            lightMode = nowLight;
            updatePalette();
        }
    }

    barPhase += 0.35f;
    if (! isCompact())
        repaint (computeLayout (getLocalBounds(), false).waveform.expanded (2));

    if (processor.isPoweredOn() != lastPoweredOn)   // host automated the bypass
    {
        applyPowerState();
        repaint();
    }

    if (! processor.isPoweredOn())
    {
        statusLabel.setText (caps ("Bypassed"), juce::dontSendNotification);
        return;
    }

    if (! processor.isAnalyzing() && ! processor.getLastResult().valid)
    {
        const double secs = processor.getCapturedSeconds();
        statusLabel.setText (caps (
            secs > 1.0
                ? "Captured " + juce::String (secs, 0) + "s - drag a beat here, or hit SCAN"
                : "Drag a beat here, or play it and hit SCAN"),
            juce::dontSendNotification);
    }
}

void TempoMatchAudioProcessorEditor::applyPowerState()
{
    const bool on = processor.isPoweredOn();
    lastPoweredOn = on;
    powerButton.poweredOn = on;

    // OFF = only the BPM ring fill goes dull grey; everything else
    // keeps full colour (power button itself grey = the indicator).
    // Instant in both modes/appearances.
    updatePalette();

    if (! on)
    {
        scanButton.setEnabled (false);
        scanButton.setButtonText (caps ("Scan"));
        statusLabel.setText (caps ("Bypassed"), juce::dontSendNotification);
    }
    else
    {
        refreshFromResult();
    }
}

void TempoMatchAudioProcessorEditor::refreshFromResult()
{
    const bool busy = processor.isAnalyzing();
    scanButton.setEnabled (! busy && processor.isPoweredOn());
    scanButton.setButtonText (caps (busy ? "Analyzing..." : "Scan"));

    const auto result = processor.getLastResult();
    if (! result.valid)
        return;

    bpmLabel.setText (juce::String (juce::roundToInt (result.bpm)),
                      juce::dontSendNotification);

    juce::StringArray candidates;
    for (double c : result.bpmCandidates)
        candidates.add (juce::String (c, 1));
    bpmDetailLabel.setText (caps ("Half / double-time: "
                                  + candidates.joinIntoString ("  -  ")),
                            juce::dontSendNotification);

    keyLabel.setText (caps (result.key), juce::dontSendNotification);

    juce::StringArray alternates;
    for (const auto& [name, score] : result.keyAlternates)
        alternates.add (name + " (" + juce::String (score, 2) + ")");
    keyDetailLabel.setText (caps (alternates.isEmpty() ? ""
                                : "Also close: " + alternates.joinIntoString ("  -  ")),
                            juce::dontSendNotification);

    // FULL: green vibe name. COMPACT: grey also-close alternate key in the
    // same slot (first alternate only, no score).
    vibeLabel.setColour (juce::Label::textColourId,
                         isCompact() ? palette.textSecondary : palette.accent);
    vibeLabel.setText (caps (isCompact()
                                 ? (result.keyAlternates.empty()
                                        ? juce::String()
                                        : "Also close: "
                                              + result.keyAlternates.front().first)
                                 : result.vibe.name),
                       juce::dontSendNotification);
    similarLabel.setText (caps (result.vibe.similarTo.isEmpty()
                                    ? ""
                                    : "Similar to " + result.vibe.similarTo),
                          juce::dontSendNotification);
    flowLabel.setText (caps (result.vibe.flowTip), juce::dontSendNotification);

    statusLabel.setText (caps (result.sourceName + "  -  "
                               + juce::String (result.durationSeconds, 0)
                               + "s analyzed"),
                         juce::dontSendNotification);
}

//==============================================================================
// Drag-and-drop: wav / mp3 / aiff / m4a / flac / ogg
bool TempoMatchAudioProcessorEditor::isInterestedInFileDrag (
    const juce::StringArray& files)
{
    if (! processor.isPoweredOn())
        return false;   // bypassed: drops do nothing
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
