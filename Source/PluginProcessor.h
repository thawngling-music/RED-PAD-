#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <memory>
#include <vector>

class RedPadProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numPads   = 16;
    static constexpr int firstNote = 36;   // MIDI note 36 (C1) = pad 1 ... note 51 = pad 16
    static constexpr int maxVoices = 32;

    struct Sample
    {
        juce::AudioBuffer<float> data;
        double rate = 44100.0;
        juce::File file;
    };

    RedPadProcessor();
    ~RedPadProcessor() override = default;

    // AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "RED PAD"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- Sampler / kit API (message thread) ----
    bool loadSample (int pad, const juce::File& file);
    void clearSample (int pad);
    juce::String getSampleName (int pad) const;
    std::shared_ptr<Sample> getSample (int pad) const;
    void triggerPad (int pad, float velocity);   // from UI
    bool saveKit (const juce::File& kitFile);
    bool loadKit (const juce::File& kitFile);
    void purgeTrash();

    static juce::String padParamId (int pad, const char* name)
    {
        return "p" + juce::String (pad) + "_" + name;
    }

    juce::AudioProcessorValueTreeState apvts;

    // UI reads these to light the pad LEDs (set from audio thread / UI)
    std::atomic<float> padFlash[numPads];
    std::atomic<float> padProgress[numPads];   // 0..1 playhead of the newest voice, -1 = idle

private:
    struct Voice
    {
        bool active = false;
        int pad = 0;
        std::shared_ptr<Sample> sample;
        double pos = 0.0, inc = 1.0;
        float gain = 0.f, panL = 1.f, panR = 1.f;
        float env = 1.f, envCoeff = 1.f;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void startVoice (int pad, float velocity);
    void renderVoices (juce::AudioBuffer<float>& buffer, int start, int num);
    void stopAll();
    void updateEq (bool force);

    juce::AudioFormatManager formatManager;

    mutable juce::SpinLock sampleLock;
    std::shared_ptr<Sample> samples[numPads];

    juce::CriticalSection trashLock;
    std::vector<std::shared_ptr<Sample>> trash;   // keeps old samples alive until the audio thread lets go

    Voice voices[maxVoices];
    int nextVoice = 0;

    std::atomic<float> uiTrigger[numPads];

    // cached parameter pointers
    std::atomic<float>* masterParam = nullptr;
    std::atomic<float>* cutoffParam = nullptr;
    std::atomic<float>* resParam    = nullptr;
    std::atomic<float>* ftypeParam  = nullptr;
    std::atomic<float>* eqLowParam  = nullptr;
    std::atomic<float>* eqMidParam  = nullptr;
    std::atomic<float>* eqHighParam = nullptr;
    std::atomic<float>* padLevel[numPads];
    std::atomic<float>* padPan[numPads];
    std::atomic<float>* padPitch[numPads];
    std::atomic<float>* padDecay[numPads];

    // FX
    using IIRFilter = juce::dsp::IIR::Filter<float>;
    using IIRCoeffs = juce::dsp::IIR::Coefficients<float>;
    juce::dsp::StateVariableTPTFilter<float> svf;
    juce::dsp::ProcessorDuplicator<IIRFilter, IIRCoeffs> eqLow, eqMid, eqHigh;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> cutoffSm;
    float lastLow = -999.f, lastMid = -999.f, lastHigh = -999.f;
    float lastMaster = 0.9f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RedPadProcessor)
};
