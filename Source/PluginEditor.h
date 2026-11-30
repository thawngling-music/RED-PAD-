#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

namespace RedUI
{
    inline const juce::Colour red     { 0xffe4202b };
    inline const juce::Colour darkRed { 0xff9d111b };
    inline const juce::Colour paper   { 0xfff3f1ee };
    inline const juce::Colour line    { 0xffd8d4cf };
    inline const juce::Colour ink     { 0xff2b2b2b };
    inline const juce::Colour mute    { 0xff8a857f };
}

//==============================================================================
class RedLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RedLookAndFeel()
    {
        using namespace juce;
        setColour (Slider::textBoxTextColourId, RedUI::ink);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
        setColour (Label::textColourId, RedUI::ink);
        setColour (TextButton::buttonColourId, RedUI::red);
        setColour (TextButton::textColourOffId, Colours::white);
        setColour (ComboBox::backgroundColourId, Colours::white);
        setColour (ComboBox::textColourId, RedUI::ink);
        setColour (ComboBox::outlineColourId, RedUI::line);
        setColour (ComboBox::arrowColourId, RedUI::red);
        setColour (PopupMenu::backgroundColourId, Colours::white);
        setColour (PopupMenu::textColourId, RedUI::ink);
        setColour (PopupMenu::highlightedBackgroundColourId, RedUI::red);
        setColour (PopupMenu::highlightedTextColourId, Colours::white);
    }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float startA, float endA, juce::Slider&) override
    {
        using namespace juce;
        auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (3.f);
        const float R = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto c = bounds.getCentre();
        const float angle = startA + pos * (endA - startA);

        // scale ticks
        g.setColour (Colour (0xffa39e98));
        for (int i = 0; i < 11; ++i)
        {
            const float a = startA + (endA - startA) * (float) i / 10.f;
            const float s = std::sin (a), co = -std::cos (a);
            g.drawLine (c.x + s * (R - 3.5f), c.y + co * (R - 3.5f), c.x + s * R, c.y + co * R, 1.f);
        }

        // value ring
        const float ringR = R - 8.f;
        Path track, val;
        track.addCentredArc (c.x, c.y, ringR, ringR, 0.f, startA, endA, true);
        val.addCentredArc (c.x, c.y, ringR, ringR, 0.f, startA, angle, true);
        g.setColour (Colour (0xffe1ddd8));
        g.strokePath (track, PathStrokeType (3.f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (RedUI::red);
        g.strokePath (val, PathStrokeType (3.f, PathStrokeType::curved, PathStrokeType::rounded));

        // body
        const float sr = R - 15.f;     // skirt radius
        const float cr = sr - 4.f;     // cap radius

        Path body;
        body.addEllipse (c.x - sr, c.y - sr, sr * 2.f, sr * 2.f);
        DropShadow (Colours::black.withAlpha (0.32f), 7, { 0, 3 }).drawForPath (g, body);

        g.setGradientFill (ColourGradient (Colours::white, c.x, c.y - sr,
                                           Colour (0xffb9b4ad), c.x, c.y + sr, false));
        g.fillEllipse (c.x - sr, c.y - sr, sr * 2.f, sr * 2.f);
        g.setColour (Colour (0xffa49f98));
        g.drawEllipse (c.x - sr, c.y - sr, sr * 2.f, sr * 2.f, 0.8f);

        // knurled grip ridges (they turn with the knob)
        g.setColour (Colour (0xffa8a39c));
        for (int i = 0; i < 28; ++i)
        {
            const float a = angle + MathConstants<float>::twoPi * (float) i / 28.f;
            const float s = std::sin (a), co = -std::cos (a);
            g.drawLine (c.x + s * (sr - 2.8f), c.y + co * (sr - 2.8f),
                        c.x + s * (sr - 0.4f), c.y + co * (sr - 0.4f), 1.f);
        }

        // cap
        ColourGradient cap (Colours::white, c.x - cr * 0.3f, c.y - cr * 0.4f,
                            Colour (0xffc6c1ba), c.x + cr * 0.9f, c.y + cr * 0.9f, true);
        cap.addColour (0.55, Colour (0xffebe8e4));
        g.setGradientFill (cap);
        g.fillEllipse (c.x - cr, c.y - cr, cr * 2.f, cr * 2.f);
        g.setColour (Colour (0xffb9b4ae));
        g.drawEllipse (c.x - cr, c.y - cr, cr * 2.f, cr * 2.f, 0.6f);

        // top-left highlight
        Path hl;
        hl.addCentredArc (c.x, c.y, cr * 0.82f, cr * 0.82f, 0.f, -2.6f, -0.6f, true);
        g.setColour (Colours::white.withAlpha (0.95f));
        g.strokePath (hl, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));

        // red pointer
        Path p;
        p.addRoundedRectangle (-1.6f, -cr + 3.f, 3.2f, cr * 0.5f, 1.6f);
        g.setColour (RedUI::red);
        g.fillPath (p, AffineTransform::rotation (angle).translated (c));
    }
};

//==============================================================================
class Knob : public juce::Component
{
public:
    explicit Knob (const juce::String& title)
    {
        using namespace juce;
        label.setText (title.toUpperCase(), dontSendNotification);
        label.setJustificationType (Justification::centred);
        label.setFont (Font (FontOptions (11.f, Font::bold)));
        label.setColour (Label::textColourId, RedUI::mute);
        addAndMakeVisible (label);

        slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (Slider::TextBoxBelow, false, 74, 16);
        slider.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
        addAndMakeVisible (slider);
    }

    void attach (juce::AudioProcessorValueTreeState& s, const juce::String& id)
    {
        attachment.reset();
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    }

    void resized() override
    {
        auto b = getLocalBounds();
        label.setBounds (b.removeFromTop (14));
        slider.setBounds (b);
    }

    juce::Slider slider;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
class PadComponent : public juce::Component
{
public:
    explicit PadComponent (int i) : index (i) {}

    std::function<void (int, float)> onPress;
    std::function<void (int)> onContext;

    float brightness = 0.f;
    bool selected = false;
    juce::String padName;

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        auto b = getLocalBounds().toFloat().reduced (2.f);

        g.setColour (Colours::black.withAlpha (0.12f));
        g.fillRoundedRectangle (b.translated (0.f, 2.f), 12.f);

        g.setGradientFill (ColourGradient (Colours::white, b.getX(), b.getY(),
                                           Colour (0xffe9e6e2), b.getX(), b.getBottom(), false));
        g.fillRoundedRectangle (b, 12.f);

        g.setColour (RedUI::red.withAlpha (0.35f * brightness));
        g.fillRoundedRectangle (b, 12.f);

        g.setColour (selected ? RedUI::red : Colour (0xffcfcac4));
        g.drawRoundedRectangle (b.reduced (0.5f), 12.f, selected ? 2.5f : 1.2f);

        // LED
        auto led = Rectangle<float> (0.f, 0.f, 12.f, 12.f).withCentre ({ b.getRight() - 18.f, b.getY() + 18.f });
        if (brightness > 0.02f)
        {
            ColourGradient glow (RedUI::red.withAlpha (0.8f * brightness), led.getCentreX(), led.getCentreY(),
                                 RedUI::red.withAlpha (0.f), led.getCentreX() + 20.f, led.getCentreY(), true);
            g.setGradientFill (glow);
            g.fillEllipse (led.expanded (14.f));
        }
        g.setColour (Colour (0xff7a1b20).interpolatedWith (Colour (0xffff3b3b), brightness));
        g.fillEllipse (led);
        g.setColour (Colours::white.withAlpha (0.6f * brightness));
        g.fillEllipse (led.reduced (4.f).translated (-1.f, -1.f));

        // number + name
        auto inner = b.reduced (10.f);
        g.setColour (RedUI::ink);
        g.setFont (Font (FontOptions (13.f, Font::bold)));
        g.drawText (String (index + 1).paddedLeft ('0', 2), inner.removeFromTop (20.f).toNearestInt(),
                    Justification::centredLeft);

        g.setColour (padName.isEmpty() ? RedUI::mute.withAlpha (0.6f) : RedUI::ink);
        g.setFont (Font (FontOptions (11.f)));
        g.drawFittedText (padName.isEmpty() ? String ("EMPTY") : padName,
                          inner.removeFromBottom (18.f).toNearestInt(), Justification::centredLeft, 1);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (onContext) onContext (index);
            return;
        }
        const float vel = juce::jlimit (0.3f, 1.f, 0.35f + 0.65f * (e.position.y / (float) getHeight()));
        if (onPress) onPress (index, vel);
    }

    int index;
};

//==============================================================================
class WaveformComponent : public juce::Component
{
public:
    void clear()
    {
        top.clear(); bottom.clear(); title = {}; info = {}; progress = -1.f;
        repaint();
    }

    void setData (std::vector<float> t, std::vector<float> b, double seconds, double rate,
                  int channels, const juce::String& name)
    {
        top = std::move (t);
        bottom = std::move (b);
        title = name;
        info = juce::String (seconds, 2) + " s   |   " + juce::String (rate / 1000.0, 1) + " kHz   |   "
               + (channels > 1 ? "stereo" : "mono");
        progress = -1.f;
        repaint();
    }

    void setProgress (float p)
    {
        if (p != progress) { progress = p; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        auto b = getLocalBounds().toFloat();

        g.setColour (Colours::black.withAlpha (0.06f));
        g.fillRoundedRectangle (b.translated (0.f, 2.f), 14.f);
        g.setColour (Colours::white);
        g.fillRoundedRectangle (b, 14.f);
        g.setColour (RedUI::line);
        g.drawRoundedRectangle (b.reduced (0.5f), 14.f, 1.f);

        auto inner = b.reduced (14.f, 10.f);
        auto head = inner.removeFromTop (16.f);

        g.setColour (RedUI::red);
        g.fillRoundedRectangle (head.getX(), head.getY() + 1.f, 4.f, 13.f, 2.f);
        g.setColour (RedUI::ink);
        g.setFont (Font (FontOptions (12.f, Font::bold)));
        g.drawText (title.isEmpty() ? String ("WAVEFORM") : title.toUpperCase(),
                    head.withTrimmedLeft (12.f).toNearestInt(), Justification::centredLeft);
        g.setColour (RedUI::mute);
        g.setFont (Font (FontOptions (11.f)));
        g.drawText (info, head.toNearestInt(), Justification::centredRight);

        inner.removeFromTop (6.f);
        const auto area = inner;

        g.setColour (RedUI::line.withAlpha (0.8f));
        g.drawHorizontalLine ((int) area.getCentreY(), area.getX(), area.getRight());

        if (top.empty())
        {
            g.setColour (RedUI::mute);
            g.setFont (Font (FontOptions (12.f)));
            g.drawText ("Drop a sample here or press Load sample", area.toNearestInt(), Justification::centred);
            return;
        }

        const int n = (int) top.size();
        const float w = area.getWidth(), half = area.getHeight() * 0.5f, cy = area.getCentreY();
        const int cols = jmax (1, (int) (w / 3.f));

        for (int c = 0; c < cols; ++c)
        {
            const int i0 = c * n / cols;
            const int i1 = jmax (i0 + 1, (c + 1) * n / cols);
            float mx = 0.f, mn = 0.f;
            for (int i = i0; i < i1 && i < n; ++i)
            {
                mx = jmax (mx, top[(size_t) i]);
                mn = jmin (mn, bottom[(size_t) i]);
            }

            const bool played = progress >= 0.f && (float) c / (float) cols <= progress;
            g.setColour (progress < 0.f || played ? RedUI::red : RedUI::red.withAlpha (0.35f));
            g.fillRoundedRectangle (area.getX() + (float) c * 3.f, cy - mx * half, 2.f,
                                    jmax (1.5f, (mx - mn) * half), 1.f);
        }

        if (progress >= 0.f)
        {
            g.setColour (RedUI::ink);
            g.fillRect (area.getX() + progress * w, area.getY(), 1.5f, area.getHeight());
        }
    }

private:
    std::vector<float> top, bottom;
    juce::String title, info;
    float progress = -1.f;
};

//==============================================================================
class RedPadEditor : public juce::AudioProcessorEditor,
                     public juce::FileDragAndDropTarget,
                     private juce::Timer
{
public:
    explicit RedPadEditor (RedPadProcessor&);
    ~RedPadEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void selectPad (int index, bool force = false);
    void loadDialog (int pad);
    void loadFiles (const juce::Array<juce::File>& files, int startPad);
    void showPadMenu (int pad);
    bool refreshNames();
    void updateWaveform();

    RedPadProcessor& proc;
    RedLookAndFeel laf;

    std::vector<std::unique_ptr<PadComponent>> pads;
    WaveformComponent wave;

    Knob level { "Level" }, pan { "Pan" }, pitch { "Pitch" }, decay { "Decay" };
    Knob cutoff { "Cutoff" }, res { "Reso" };
    Knob eqLow { "Low" }, eqMid { "Mid" }, eqHigh { "High" }, master { "Master" };

    juce::ComboBox filterType;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> filterTypeAttach;

    juce::TextButton loadBtn { "LOAD SAMPLE" }, clearBtn { "CLEAR" },
                     saveKitBtn { "SAVE KIT" }, loadKitBtn { "LOAD KIT" };

    juce::Rectangle<int> cardA, cardB, cardC;
    int selectedPad = 0;
    int tick = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RedPadEditor)
};
