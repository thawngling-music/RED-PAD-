#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <algorithm>

using namespace juce;

//==============================================================================
AudioProcessorValueTreeState::ParameterLayout RedPadProcessor::createLayout()
{
    using P  = AudioParameterFloat;
    using NR = NormalisableRange<float>;
    using Fmt = std::function<String (float, int)>;

    std::vector<std::unique_ptr<RangedAudioParameter>> params;

    auto addF = [&] (const String& id, const String& name, NR range, float def, Fmt fmt)
    {
        params.push_back (std::make_unique<P> (ParameterID { id, 1 }, name, range, def,
                                               AudioParameterFloatAttributes().withStringFromValueFunction (fmt)));
    };

    Fmt pct = [] (float v, int) { return String (roundToInt (v * 100.f)) + "%"; };
    Fmt db  = [] (float v, int) { return String (v, 1) + " dB"; };
    Fmt hz  = [] (float v, int) { return v >= 1000.f ? String (v / 1000.f, 1) + " kHz" : String ((int) v) + " Hz"; };
    Fmt q   = [] (float v, int) { return String (v, 2); };
    Fmt st  = [] (float v, int) { return String (v > 0.005f ? "+" : "") + String (v, 1) + " st"; };
    Fmt pan = [] (float v, int)
    {
        if (v < -0.005f) return "L" + String (roundToInt (-v * 100.f));
        if (v >  0.005f) return "R" + String (roundToInt ( v * 100.f));
        return String ("C");
    };
    Fmt dec = [] (float v, int) { return v >= 9.9f ? String ("Full") : String (v, 2) + " s"; };

    addF ("master", "Master",      NR (0.f, 1.5f, 0.001f), 0.9f, pct);
    addF ("cutoff", "Filter Cutoff", NR (20.f, 20000.f, 0.f, 0.3f), 20000.f, hz);
    addF ("res",    "Filter Resonance", NR (0.5f, 10.f, 0.f, 0.5f), 0.707f, q);
    params.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "ftype", 1 }, "Filter Type",
                                                              StringArray { "LP", "HP", "BP" }, 0));
    addF ("eqLow",  "EQ Low",  NR (-12.f, 12.f, 0.1f), 0.f, db);
    addF ("eqMid",  "EQ Mid",  NR (-12.f, 12.f, 0.1f), 0.f, db);
    addF ("eqHigh", "EQ High", NR (-12.f, 12.f, 0.1f), 0.f, db);

    for (int i = 0; i < numPads; ++i)
    {
        const String n = "Pad " + String (i + 1) + " ";
        addF (padParamId (i, "level"), n + "Level", NR (0.f, 1.2f, 0.001f), 0.85f, pct);
        addF (padParamId (i, "pan"),   n + "Pan",   NR (-1.f, 1.f, 0.01f), 0.f, pan);
        addF (padParamId (i, "pitch"), n + "Pitch", NR (-12.f, 12.f, 0.01f), 0.f, st);
        addF (padParamId (i, "decay"), n + "Decay", NR (0.02f, 10.f, 0.f, 0.4f), 10.f, dec);
    }

    return { params.begin(), params.end() };
}

//==============================================================================
RedPadProcessor::RedPadProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createLayout())
{
    formatManager.registerBasicFormats();

    masterParam = apvts.getRawParameterValue ("master");
    cutoffParam = apvts.getRawParameterValue ("cutoff");
    resParam    = apvts.getRawParameterValue ("res");
    ftypeParam  = apvts.getRawParameterValue ("ftype");
    eqLowParam  = apvts.getRawParameterValue ("eqLow");
    eqMidParam  = apvts.getRawParameterValue ("eqMid");
    eqHighParam = apvts.getRawParameterValue ("eqHigh");

    for (int i = 0; i < numPads; ++i)
    {
        padLevel[i] = apvts.getRawParameterValue (padParamId (i, "level"));
        padPan[i]   = apvts.getRawParameterValue (padParamId (i, "pan"));
        padPitch[i] = apvts.getRawParameterValue (padParamId (i, "pitch"));
        padDecay[i] = apvts.getRawParameterValue (padParamId (i, "decay"));
        padFlash[i].store (0.f);
        padProgress[i].store (-1.f);
        uiTrigger[i].store (0.f);
    }
}

bool RedPadProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

void RedPadProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    dsp::ProcessSpec spec { sampleRate, (uint32) samplesPerBlock, 2 };
    svf.prepare (spec);   svf.reset();
    eqLow.prepare (spec); eqMid.prepare (spec); eqHigh.prepare (spec);
    eqLow.reset();        eqMid.reset();        eqHigh.reset();

    updateEq (true);

    cutoffSm.reset (sampleRate, 0.03);
    cutoffSm.setCurrentAndTargetValue (cutoffParam->load());
    lastMaster = masterParam->load();

    stopAll();
}

//==============================================================================
void RedPadProcessor::stopAll()
{
    for (auto& v : voices)
    {
        v.active = false;
        v.sample.reset();
    }
}

void RedPadProcessor::triggerPad (int pad, float velocity)
{
    if (pad < 0 || pad >= numPads) return;
    padFlash[pad].store (velocity);
    uiTrigger[pad].store (velocity);
}

void RedPadProcessor::startVoice (int pad, float vel)
{
    padFlash[pad].store (vel);   // LED lights even when the pad is empty

    std::shared_ptr<Sample> s;
    {
        SpinLock::ScopedTryLockType l (sampleLock);
        if (! l.isLocked()) return;
        s = samples[pad];
    }
    if (s == nullptr || s->data.getNumSamples() < 2) return;

    // find a free voice, otherwise steal round-robin
    int idx = -1;
    for (int i = 0; i < maxVoices; ++i)
        if (! voices[i].active) { idx = i; break; }
    if (idx < 0) { idx = nextVoice; nextVoice = (nextVoice + 1) % maxVoices; }

    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    const float pitch = padPitch[pad]->load();
    const float decay = padDecay[pad]->load();
    const float pan   = padPan[pad]->load();
    const float angle = (pan + 1.f) * MathConstants<float>::pi * 0.25f;

    auto& v   = voices[idx];
    v.sample  = std::move (s);
    v.pad     = pad;
    v.pos     = 0.0;
    v.inc     = (v.sample->rate / sr) * std::pow (2.0, pitch / 12.0);
    v.gain    = vel * padLevel[pad]->load();
    v.panL    = std::cos (angle) * 1.41421356f;
    v.panR    = std::sin (angle) * 1.41421356f;
    v.env     = 1.f;
    v.envCoeff = decay >= 9.9f ? 1.f : (float) std::pow (0.001, 1.0 / (decay * sr)); // -60 dB after 'decay' seconds
    v.active  = true;
}

void RedPadProcessor::renderVoices (AudioBuffer<float>& buf, int start, int num)
{
    if (num <= 0) return;

    auto* outL = buf.getWritePointer (0, start);
    auto* outR = buf.getWritePointer (1, start);

    for (auto& v : voices)
    {
        if (! v.active) continue;

        auto& d = v.sample->data;
        const int len = d.getNumSamples();
        auto* sL = d.getReadPointer (0);
        auto* sR = d.getNumChannels() > 1 ? d.getReadPointer (1) : sL;

        for (int n = 0; n < num; ++n)
        {
            const int i0 = (int) v.pos;
            if (i0 + 1 >= len) { v.active = false; v.sample.reset(); break; }

            const float f = (float) (v.pos - i0);
            const float l = sL[i0] + f * (sL[i0 + 1] - sL[i0]);
            const float r = sR[i0] + f * (sR[i0 + 1] - sR[i0]);
            const float g = v.gain * v.env;

            outL[n] += l * g * v.panL;
            outR[n] += r * g * v.panR;

            v.pos += v.inc;
            v.env *= v.envCoeff;

            if (v.env < 0.0003f) { v.active = false; v.sample.reset(); break; }
        }

        padProgress[v.pad].store (v.active ? (float) (v.pos / len) : -1.f);
    }
}

void RedPadProcessor::updateEq (bool force)
{
    const double sr = getSampleRate();
    if (sr <= 0.0) return;

    const float lo = eqLowParam->load(), mi = eqMidParam->load(), hi = eqHighParam->load();

    if (force || lo != lastLow)
    {
        *eqLow.state = *IIRCoeffs::makeLowShelf (sr, 120.f, 0.707f, Decibels::decibelsToGain (lo));
        lastLow = lo;
    }
    if (force || mi != lastMid)
    {
        *eqMid.state = *IIRCoeffs::makePeakFilter (sr, 1000.f, 0.8f, Decibels::decibelsToGain (mi));
        lastMid = mi;
    }
    if (force || hi != lastHigh)
    {
        *eqHigh.state = *IIRCoeffs::makeHighShelf (sr, 8000.f, 0.707f, Decibels::decibelsToGain (hi));
        lastHigh = hi;
    }
}

//==============================================================================
void RedPadProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    buffer.clear();

    // clicks on the on-screen pads
    for (int i = 0; i < numPads; ++i)
    {
        const float v = uiTrigger[i].exchange (0.f);
        if (v > 0.f) startVoice (i, v);
    }

    // sample-accurate MIDI
    int pos = 0;
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        const int t = jlimit (pos, n, metadata.samplePosition);

        renderVoices (buffer, pos, t - pos);
        pos = t;

        if (msg.isNoteOn())
        {
            const int pad = msg.getNoteNumber() - firstNote;
            if (pad >= 0 && pad < numPads)
                startVoice (pad, msg.getFloatVelocity());
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            stopAll();
        }
    }
    renderVoices (buffer, pos, n - pos);

    // ---- master filter ----
    const float sr = (float) getSampleRate();
    cutoffSm.setTargetValue (cutoffParam->load());
    const float cutoff = jlimit (20.f, sr * 0.45f, cutoffSm.skip (n));

    switch ((int) ftypeParam->load())
    {
        case 1:  svf.setType (dsp::StateVariableTPTFilterType::highpass); break;
        case 2:  svf.setType (dsp::StateVariableTPTFilterType::bandpass); break;
        default: svf.setType (dsp::StateVariableTPTFilterType::lowpass);  break;
    }
    svf.setCutoffFrequency (cutoff);
    svf.setResonance (resParam->load());

    updateEq (false);

    dsp::AudioBlock<float> block (buffer);
    dsp::ProcessContextReplacing<float> ctx (block);
    svf.process (ctx);
    eqLow.process (ctx);
    eqMid.process (ctx);
    eqHigh.process (ctx);

    // ---- master volume ----
    const float m = masterParam->load();
    buffer.applyGainRamp (0, n, lastMaster, m);
    lastMaster = m;
}

//==============================================================================
bool RedPadProcessor::loadSample (int pad, const File& file)
{
    if (pad < 0 || pad >= numPads || ! file.existsAsFile())
        return false;

    std::unique_ptr<AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples < 2)
        return false;

    if (reader->lengthInSamples > (juce::int64) (reader->sampleRate * 30.0))   // 30 s one-shot limit
        return false;

    auto s = std::make_shared<Sample>();
    s->rate = reader->sampleRate;
    s->file = file;

    const int ch  = reader->numChannels >= 2 ? 2 : 1;
    const int len = (int) reader->lengthInSamples;
    s->data.setSize (ch, len);
    reader->read (&s->data, 0, len, 0, true, ch > 1);

    std::shared_ptr<Sample> old;
    {
        SpinLock::ScopedLockType l (sampleLock);
        old = samples[pad];
        samples[pad] = s;
    }

    if (old != nullptr)
    {
        ScopedLock sl (trashLock);
        trash.push_back (std::move (old));
    }
    purgeTrash();
    return true;
}

void RedPadProcessor::clearSample (int pad)
{
    if (pad < 0 || pad >= numPads) return;

    std::shared_ptr<Sample> old;
    {
        SpinLock::ScopedLockType l (sampleLock);
        old = std::move (samples[pad]);
        samples[pad].reset();
    }
    if (old != nullptr)
    {
        ScopedLock sl (trashLock);
        trash.push_back (std::move (old));
    }
}

void RedPadProcessor::purgeTrash()
{
    ScopedLock sl (trashLock);
    trash.erase (std::remove_if (trash.begin(), trash.end(),
                                 [] (const std::shared_ptr<Sample>& p) { return p.use_count() == 1; }),
                 trash.end());
}

String RedPadProcessor::getSampleName (int pad) const
{
    if (pad < 0 || pad >= numPads) return {};
    SpinLock::ScopedLockType l (sampleLock);
    return samples[pad] != nullptr ? samples[pad]->file.getFileNameWithoutExtension() : String();
}

std::shared_ptr<RedPadProcessor::Sample> RedPadProcessor::getSample (int pad) const
{
    if (pad < 0 || pad >= numPads) return nullptr;
    SpinLock::ScopedLockType l (sampleLock);
    return samples[pad];
}

//==============================================================================
// Kit = <name>.redkit (XML) + "<name> Samples" folder with copies of the wav files
bool RedPadProcessor::saveKit (const File& kitFile)
{
    const auto dir = kitFile.getSiblingFile (kitFile.getFileNameWithoutExtension() + " Samples");
    if (! dir.createDirectory().wasOk())
        return false;

    XmlElement xml ("REDKIT");
    xml.setAttribute ("name", kitFile.getFileNameWithoutExtension());
    xml.setAttribute ("version", 1);
    xml.addChildElement (apvts.copyState().createXml().release());

    auto* list = xml.createNewChildElement ("SAMPLES");

    for (int i = 0; i < numPads; ++i)
    {
        std::shared_ptr<Sample> s;
        {
            SpinLock::ScopedLockType l (sampleLock);
            s = samples[i];
        }
        if (s == nullptr) continue;

        const File dest = (s->file.getParentDirectory() == dir)
                              ? s->file
                              : dir.getChildFile (String (i + 1).paddedLeft ('0', 2) + "_" + s->file.getFileName());

        if (s->file != dest && ! s->file.copyFileTo (dest))
            continue;

        auto* e = list->createNewChildElement ("PAD");
        e->setAttribute ("i", i);
        e->setAttribute ("file", dir.getFileName() + "/" + dest.getFileName());
    }

    return xml.writeTo (kitFile);
}

bool RedPadProcessor::loadKit (const File& kitFile)
{
    auto xml = parseXML (kitFile);
    if (xml == nullptr || ! xml->hasTagName ("REDKIT"))
        return false;

    if (auto* p = xml->getChildByName (apvts.state.getType().toString()))
        apvts.replaceState (ValueTree::fromXml (*p));

    for (int i = 0; i < numPads; ++i)
        clearSample (i);

    if (auto* list = xml->getChildByName ("SAMPLES"))
        for (auto* e : list->getChildIterator())
            if (e->hasTagName ("PAD"))
                loadSample (e->getIntAttribute ("i"),
                            kitFile.getParentDirectory().getChildFile (e->getStringAttribute ("file")));

    return true;
}

//==============================================================================
void RedPadProcessor::getStateInformation (MemoryBlock& destData)
{
    XmlElement xml ("REDPAD");
    xml.addChildElement (apvts.copyState().createXml().release());

    auto* list = xml.createNewChildElement ("SAMPLES");
    for (int i = 0; i < numPads; ++i)
    {
        SpinLock::ScopedLockType l (sampleLock);
        if (samples[i] == nullptr) continue;
        auto* e = list->createNewChildElement ("PAD");
        e->setAttribute ("i", i);
        e->setAttribute ("path", samples[i]->file.getFullPathName());
    }
    copyXmlToBinary (xml, destData);
}

void RedPadProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("REDPAD"))
        return;

    if (auto* p = xml->getChildByName (apvts.state.getType().toString()))
        apvts.replaceState (ValueTree::fromXml (*p));

    if (auto* list = xml->getChildByName ("SAMPLES"))
        for (auto* e : list->getChildIterator())
            if (e->hasTagName ("PAD"))
                loadSample (e->getIntAttribute ("i"), File (e->getStringAttribute ("path")));
}

//==============================================================================
AudioProcessorEditor* RedPadProcessor::createEditor()
{
    return new RedPadEditor (*this);
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RedPadProcessor();
}
