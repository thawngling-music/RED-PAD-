#include "PluginEditor.h"

using namespace juce;

namespace
{
    const char* kAudioPattern = "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg";

    void drawCard (Graphics& g, Rectangle<int> r, const String& title)
    {
        auto f = r.toFloat();
        g.setColour (Colours::black.withAlpha (0.06f));
        g.fillRoundedRectangle (f.translated (0.f, 2.f), 14.f);
        g.setColour (Colours::white);
        g.fillRoundedRectangle (f, 14.f);
        g.setColour (RedUI::line);
        g.drawRoundedRectangle (f.reduced (0.5f), 14.f, 1.f);

        g.setColour (RedUI::red);
        g.fillRoundedRectangle (f.getX() + 14.f, f.getY() + 14.f, 4.f, 14.f, 2.f);

        g.setColour (RedUI::ink);
        g.setFont (Font (FontOptions (12.f, Font::bold)));
        g.drawText (title, r.getX() + 26, r.getY() + 10, r.getWidth() - 40, 22, Justification::centredLeft);
    }
}

//==============================================================================
RedPadEditor::RedPadEditor (RedPadProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&laf);
    setSize (980, 740);
    addAndMakeVisible (wave);

    // pads
    for (int i = 0; i < RedPadProcessor::numPads; ++i)
    {
        pads.push_back (std::make_unique<PadComponent> (i));
        auto& pc = *pads.back();

        pc.onPress = [this] (int idx, float vel)
        {
            selectPad (idx);
            proc.triggerPad (idx, vel);
        };
        pc.onContext = [this] (int idx) { showPadMenu (idx); };
        addAndMakeVisible (pc);
    }

    // knobs
    for (Knob* k : { &level, &pan, &pitch, &decay, &cutoff, &res, &eqLow, &eqMid, &eqHigh, &master })
        addAndMakeVisible (*k);

    cutoff.attach (proc.apvts, "cutoff");
    res.attach (proc.apvts, "res");
    eqLow.attach (proc.apvts, "eqLow");
    eqMid.attach (proc.apvts, "eqMid");
    eqHigh.attach (proc.apvts, "eqHigh");
    master.attach (proc.apvts, "master");

    filterType.addItemList ({ "LOW-PASS", "HIGH-PASS", "BAND-PASS" }, 1);
    addAndMakeVisible (filterType);
    filterTypeAttach = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "ftype", filterType);

    // buttons
    for (auto* b : { &loadBtn, &clearBtn, &saveKitBtn, &loadKitBtn })
        addAndMakeVisible (*b);

    clearBtn.setColour (TextButton::buttonColourId, RedUI::ink);
    for (auto* b : { &saveKitBtn, &loadKitBtn })
    {
        b->setColour (TextButton::buttonColourId, Colours::white);
        b->setColour (TextButton::textColourOffId, RedUI::red);
    }

    loadBtn.onClick = [this] { loadDialog (selectedPad); };
    clearBtn.onClick = [this] { proc.clearSample (selectedPad); refreshNames(); updateWaveform(); repaint(); };

    saveKitBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Save kit (samples are copied next to it)",
                                                 File::getSpecialLocation (File::userMusicDirectory)
                                                     .getChildFile ("RED PAD Kits").getChildFile ("My Kit.redkit"),
                                                 "*.redkit");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                              [safe = SafePointer<RedPadEditor> (this)] (const FileChooser& fc)
                              {
                                  if (safe == nullptr) return;
                                  auto f = fc.getResult();
                                  if (f == File()) return;
                                  f.getParentDirectory().createDirectory();
                                  safe->proc.saveKit (f.withFileExtension ("redkit"));
                              });
    };

    loadKitBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Load kit",
                                                 File::getSpecialLocation (File::userMusicDirectory)
                                                     .getChildFile ("RED PAD Kits"),
                                                 "*.redkit");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [safe = SafePointer<RedPadEditor> (this)] (const FileChooser& fc)
                              {
                                  if (safe == nullptr) return;
                                  auto f = fc.getResult();
                                  if (f == File()) return;
                                  if (safe->proc.loadKit (f))
                                  {
                                      safe->selectPad (safe->selectedPad, true);
                                      safe->refreshNames();
                                      safe->repaint();
                                  }
                              });
    };

    selectPad (0, true);
    refreshNames();
    startTimerHz (60);
}

RedPadEditor::~RedPadEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void RedPadEditor::selectPad (int i, bool force)
{
    if (i == selectedPad && ! force) return;
    selectedPad = i;

    for (int k = 0; k < (int) pads.size(); ++k)
    {
        pads[(size_t) k]->selected = (k == i);
        pads[(size_t) k]->repaint();
    }

    level.attach (proc.apvts, RedPadProcessor::padParamId (i, "level"));
    pan.attach   (proc.apvts, RedPadProcessor::padParamId (i, "pan"));
    pitch.attach (proc.apvts, RedPadProcessor::padParamId (i, "pitch"));
    decay.attach (proc.apvts, RedPadProcessor::padParamId (i, "decay"));
    updateWaveform();
    repaint();
}

bool RedPadEditor::refreshNames()
{
    bool changed = false;
    for (int i = 0; i < (int) pads.size(); ++i)
    {
        auto n = proc.getSampleName (i);
        if (n != pads[(size_t) i]->padName)
        {
            pads[(size_t) i]->padName = n;
            pads[(size_t) i]->repaint();
            changed = true;
        }
    }
    return changed;
}

void RedPadEditor::updateWaveform()
{
    auto s = proc.getSample (selectedPad);
    if (s == nullptr) { wave.clear(); return; }

    const int len = s->data.getNumSamples(), ch = s->data.getNumChannels(), N = 600;
    std::vector<float> top ((size_t) N, 0.f), bottom ((size_t) N, 0.f);
    float peak = 0.0001f;

    for (int i = 0; i < N; ++i)
    {
        const int a = (int) ((int64) i * len / N);
        const int b = jmax (a + 1, (int) ((int64) (i + 1) * len / N));
        float mx = 0.f, mn = 0.f;

        for (int c = 0; c < ch; ++c)
        {
            auto* p = s->data.getReadPointer (c);
            for (int k = a; k < b && k < len; ++k)
            {
                mx = jmax (mx, p[k]);
                mn = jmin (mn, p[k]);
            }
        }
        top[(size_t) i] = mx;
        bottom[(size_t) i] = mn;
        peak = jmax (peak, mx, -mn);
    }

    for (auto& v : top)    v = v / peak * 0.95f;
    for (auto& v : bottom) v = v / peak * 0.95f;

    wave.setData (std::move (top), std::move (bottom), (double) len / s->rate, s->rate, ch,
                  s->file.getFileNameWithoutExtension());
}

void RedPadEditor::timerCallback()
{
    wave.setProgress (proc.padProgress[selectedPad].load());

    for (int i = 0; i < (int) pads.size(); ++i)
    {
        auto& p = *pads[(size_t) i];
        const float f = proc.padFlash[i].exchange (0.f);
        float b = p.brightness;

        if (f > 0.f) b = 1.f;
        else         b *= 0.85f;
        if (b < 0.01f) b = 0.f;

        if (b != p.brightness)
        {
            p.brightness = b;
            p.repaint();
        }
    }

    ++tick;
    if (tick % 10 == 0 && refreshNames())
    {
        updateWaveform();
        repaint (cardA);
    }
    if (tick % 120 == 0)
        proc.purgeTrash();
}

//==============================================================================
void RedPadEditor::loadDialog (int pad)
{
    chooser = std::make_unique<FileChooser> ("Load drum one-shots (select several to fill consecutive pads)",
                                             File::getSpecialLocation (File::userMusicDirectory),
                                             kAudioPattern);

    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles
                              | FileBrowserComponent::canSelectMultipleItems,
                          [safe = SafePointer<RedPadEditor> (this), pad] (const FileChooser& fc)
                          {
                              if (safe != nullptr)
                                  safe->loadFiles (fc.getResults(), pad);
                          });
}

void RedPadEditor::loadFiles (const Array<File>& files, int startPad)
{
    int pad = startPad, loaded = 0;

    for (auto& f : files)
    {
        if (pad >= RedPadProcessor::numPads) break;
        if (proc.loadSample (pad, f)) { ++loaded; ++pad; }
    }

    if (loaded > 0)
    {
        selectPad (startPad);
        proc.triggerPad (startPad, 0.8f);   // audition
    }
    refreshNames();
    updateWaveform();
    repaint();
}

void RedPadEditor::showPadMenu (int pad)
{
    selectPad (pad);

    PopupMenu m;
    m.addItem (1, "Load sample...");
    m.addItem (2, "Clear pad", proc.getSampleName (pad).isNotEmpty());

    m.showMenuAsync (PopupMenu::Options(),
                     [safe = SafePointer<RedPadEditor> (this), pad] (int result)
                     {
                         if (safe == nullptr) return;
                         if (result == 1)
                             safe->loadDialog (pad);
                         else if (result == 2)
                         {
                             safe->proc.clearSample (pad);
                             safe->refreshNames();
                             safe->updateWaveform();
                             safe->repaint();
                         }
                     });
}

bool RedPadEditor::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files)
        if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg"))
            return true;
    return false;
}

void RedPadEditor::filesDropped (const StringArray& files, int x, int y)
{
    int target = selectedPad;
    for (int i = 0; i < (int) pads.size(); ++i)
        if (pads[(size_t) i]->getBounds().contains (x, y)) { target = i; break; }

    Array<File> list;
    for (auto& f : files)
        if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg"))
            list.add (File (f));

    loadFiles (list, target);
}

//==============================================================================
void RedPadEditor::paint (Graphics& g)
{
    g.fillAll (RedUI::paper);

    auto hdr = getLocalBounds().removeFromTop (64).toFloat();
    g.setGradientFill (ColourGradient (RedUI::red, 0.f, 0.f, RedUI::darkRed, 0.f, hdr.getBottom(), false));
    g.fillRect (hdr);

    g.setColour (Colours::white);
    g.setFont (Font (FontOptions (30.f, Font::bold)));
    g.drawText ("RED PAD", 24, 0, 200, 64, Justification::centredLeft);

    g.setColour (Colours::white.withAlpha (0.7f));
    g.setFont (Font (FontOptions (12.f)));
    g.drawText ("DRUM SAMPLER  |  16 PADS  |  MIDI C1-D#2", 190, 0, 360, 64, Justification::centredLeft);

    const String padTitle = "PAD " + String (selectedPad + 1).paddedLeft ('0', 2)
                            + "   " + proc.getSampleName (selectedPad);

    drawCard (g, cardA, padTitle);
    drawCard (g, cardB, "FILTER");
    drawCard (g, cardC, "EQ / OUTPUT");
}

void RedPadEditor::resized()
{
    auto r = getLocalBounds();

    auto hb = r.removeFromTop (64).reduced (24, 17);
    saveKitBtn.setBounds (hb.removeFromRight (104));
    hb.removeFromRight (8);
    loadKitBtn.setBounds (hb.removeFromRight (104));

    // pad grid: pad 1 bottom-left, like an MPC
    const int gap = 12, size = 120;
    wave.setBounds (24, 88, 516, 100);
    const Rectangle<int> grid (24, 200, 516, 516);
    for (int i = 0; i < (int) pads.size(); ++i)
    {
        const int row = i / 4, col = i % 4;
        pads[(size_t) i]->setBounds (grid.getX() + col * (size + gap),
                                     grid.getY() + (3 - row) * (size + gap), size, size);
    }

    // right column cards
    Rectangle<int> column (564, 88, 392, 628);
    cardA = column.removeFromTop (236);  column.removeFromTop (8);
    cardB = column.removeFromTop (180);  column.removeFromTop (8);
    cardC = column;

    // card A: pad knobs + buttons
    {
        auto a = cardA.reduced (12);
        a.removeFromTop (26);
        auto btnRow = a.removeFromBottom (30);
        const int w = a.getWidth() / 4;
        for (Knob* k : { &level, &pan, &pitch, &decay })
            k->setBounds (a.removeFromLeft (w));

        const int bw = (btnRow.getWidth() - 8) / 2;
        loadBtn.setBounds (btnRow.removeFromLeft (bw));
        btnRow.removeFromLeft (8);
        clearBtn.setBounds (btnRow);
    }

    // card B: filter
    {
        auto a = cardB.reduced (12);
        a.removeFromTop (26);
        const int w = a.getWidth() / 3;
        cutoff.setBounds (a.removeFromLeft (w));
        res.setBounds (a.removeFromLeft (w));
        filterType.setBounds (a.withSizeKeepingCentre (a.getWidth() - 12, 26));
    }

    // card C: EQ + master
    {
        auto a = cardC.reduced (12);
        a.removeFromTop (26);
        const int w = a.getWidth() / 4;
        for (Knob* k : { &eqLow, &eqMid, &eqHigh, &master })
            k->setBounds (a.removeFromLeft (w));
    }
}
