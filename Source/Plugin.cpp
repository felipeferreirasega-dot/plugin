#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

using APVTS = juce::AudioProcessorValueTreeState;
using Filter = juce::dsp::IIR::Filter<float>;
using Coef = juce::dsp::IIR::Coefficients<float>;

// Pitch shifter: duas leituras em uma linha de atraso, com crossfade
struct PitchShifter {
    std::vector<float> buf; int w = 0; float phase = 0, window = 2048;
    void prepare(double sr) { window = (float) (sr * 0.035); buf.assign((size_t) window + 4, 0.0f); w = 0; phase = 0; }
    float read(float d) const {
        float p = (float) w - d; const int n = (int) buf.size();
        while (p < 0) p += (float) n;
        int i = (int) p; float f = p - (float) i;
        return buf[(size_t) (i % n)] * (1 - f) + buf[(size_t) ((i + 1) % n)] * f;
    }
    float process(float x, float semi) {
        buf[(size_t) w] = x;
        float out = x;
        if (std::abs(semi) > 0.01f) {
            phase += (1.0f - std::pow(2.0f, semi / 12.0f)) / window;
            phase -= std::floor(phase);
            float p2 = std::fmod(phase + 0.5f, 1.0f);
            float g1 = std::sin(juce::MathConstants<float>::pi * phase);
            float g2 = std::sin(juce::MathConstants<float>::pi * p2);
            out = read(phase * window + 1) * g1 * g1 + read(p2 * window + 1) * g2 * g2;
        }
        w = (w + 1) % (int) buf.size();
        return out;
    }
};

static APVTS::ParameterLayout makeParams() {
    APVTS::ParameterLayout l;
    auto add = [&l](const char* id, const char* name, float lo, float hi, float def, float step) {
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name,
              juce::NormalisableRange<float>(lo, hi, step), def));
    };
    add("boost", "Boost", 0, 24, 6, 0.1f);
    add("gate", "Gate", -80, -20, -55, 0.5f);
    add("release", "Release", 10, 300, 60, 1);
    add("pitch", "Pitch", -12, 12, 0, 1);
    add("gain", "Gain", 0, 10, 7, 0.1f);
    add("bass", "Bass", 0, 10, 6, 0.1f);
    add("mid", "Mid", 0, 10, 4.5f, 0.1f);
    add("high", "High", 0, 10, 6, 0.1f);
    add("presence", "Presence", 0, 10, 6, 0.1f);
    add("master", "Master", 0, 10, 5, 0.1f);
    return l;
}

class Processor : public juce::AudioProcessor {
public:
    APVTS params { *this, nullptr, "state", makeParams() };
    Processor() : AudioProcessor(BusesProperties()
        .withInput("Input", juce::AudioChannelSet::stereo())
        .withOutput("Output", juce::AudioChannelSet::stereo())) {}

    float v(const char* id) const { return params.getRawParameterValue(id)->load(); }

    void prepareToPlay(double rate, int block) override {
        sr = rate; osr = rate * 8;
        os.initProcessing((size_t) block); os.reset();
        setLatencySamples((int) os.getLatencyInSamples());
        shifter.prepare(rate);
        for (auto* f : all()) f->reset();
        env = 0; gateGain = 0;
        tight.coefficients = Coef::makeHighPass(osr, 140.0f);
        bite.coefficients = Coef::makePeakFilter(osr, 900.0f, 0.7f, 2.0f);
        inter.coefficients = Coef::makeHighPass(osr, 90.0f);
        fizz.coefficients = Coef::makeLowPass(osr, 9000.0f);
        cabHP.coefficients = Coef::makeHighPass(rate, 75.0f);
        cabThump.coefficients = Coef::makePeakFilter(rate, 120.0f, 1.2f, 1.6f);
        cabBox.coefficients = Coef::makePeakFilter(rate, 420.0f, 1.0f, 0.55f);
        cabLP1.coefficients = Coef::makeLowPass(rate, 5200.0f, 0.9f);
        cabLP2.coefficients = Coef::makeLowPass(rate, 6500.0f);
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& b) const override {
        auto in = b.getMainInputChannelSet(), out = b.getMainOutputChannelSet();
        return (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo())
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        const int n = buffer.getNumSamples();
        if (n == 0) return;
        float* x = buffer.getWritePointer(0); // guitarra na entrada 1

        const float boost = juce::Decibels::decibelsToGain(v("boost"));
        const float thresh = juce::Decibels::decibelsToGain(v("gate"));
        const float rel = std::exp(-1.0f / (float) (sr * v("release") * 0.001));
        const float att = std::exp(-1.0f / (float) (sr * 0.001));
        const float semi = v("pitch");

        // Gate detectado no sinal limpo, antes do boost
        for (int i = 0; i < n; ++i) {
            env = std::max(std::abs(x[i]), env * 0.995f);
            float target = env > thresh ? 1.0f : 0.0f;
            float c = target > gateGain ? att : rel;
            gateGain = target + c * (gateGain - target);
            x[i] = shifter.process(x[i] * gateGain, semi) * boost;
        }

        auto tone = [this](const char* id, float range) { return juce::Decibels::decibelsToGain((v(id) - 5.0f) / 5.0f * range); };
        using A = juce::dsp::IIR::ArrayCoefficients<float>;
        *bassF.coefficients = A::makeLowShelf(sr, 130.0f, 0.7f, tone("bass", 12));
        *midF.coefficients = A::makePeakFilter(sr, 650.0f, 0.8f, tone("mid", 12));
        *highF.coefficients = A::makeHighShelf(sr, 2200.0f, 0.7f, tone("high", 10));
        *presF.coefficients = A::makePeakFilter(sr, 3800.0f, 0.9f, tone("presence", 9));

        const float drive = juce::Decibels::decibelsToGain(12.0f + v("gain") * 3.0f);
        float* chans[] = { x };
        juce::dsp::AudioBlock<float> mono(chans, 1, (size_t) n);
        auto up = os.processSamplesUp(mono);
        float* u = up.getChannelPointer(0);
        for (size_t i = 0; i < up.getNumSamples(); ++i) {
            float s = bite.processSample(tight.processSample(u[i]));
            s = std::tanh(s * drive + 0.15f) - std::tanh(0.15f); // estágio 1, assimétrico
            s = std::tanh(inter.processSample(s) * 8.0f);        // estágio 2
            u[i] = fizz.processSample(std::tanh(s * 2.0f));      // estágio 3
        }
        os.processSamplesDown(mono);

        const float master = std::pow(v("master") / 10.0f, 2.0f) * 0.9f;
        for (int i = 0; i < n; ++i) {
            float s = x[i];
            for (auto* f : { &bassF, &midF, &highF, &presF, &cabHP, &cabThump, &cabBox, &cabLP1, &cabLP2 })
                s = f->processSample(s);
            // gate de novo depois do ganho, para silêncio de verdade nas pausas
            x[i] = s * master;
        }
        // rampa final do gate
        if (env <= thresh && gateGain < 0.001f) buffer.clear(0, 0, n);
        for (int ch = 1; ch < buffer.getNumChannels(); ++ch) buffer.copyFrom(ch, 0, buffer, 0, 0, n);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Carnifice"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override {
        if (auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, d);
    }
    void setStateInformation(const void* d, int size) override {
        if (auto xml = getXmlFromBinary(d, size)) params.replaceState(juce::ValueTree::fromXml(*xml));
    }
private:
    double sr = 44100, osr = 352800;
    float env = 0, gateGain = 0;
    PitchShifter shifter;
    juce::dsp::Oversampling<float> os { 1, 3, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true };
    Filter tight, bite, inter, fizz, bassF, midF, highF, presF, cabHP, cabThump, cabBox, cabLP1, cabLP2;
    std::array<Filter*, 13> all() { return { &tight, &bite, &inter, &fizz, &bassF, &midF, &highF, &presF, &cabHP, &cabThump, &cabBox, &cabLP1, &cabLP2 }; }
};

const juce::Colour bone(0xffd8d2c4), blood(0xffa30f14), iron(0xff1a1918), pitchBlack(0xff080707);

struct Look : juce::LookAndFeel_V4 {
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos,
                          float a0, float a1, juce::Slider&) override {
        auto c = juce::Rectangle<int>(x, y, w, h).toFloat().getCentre();
        float r = (float) juce::jmin(w, h) * 0.42f, a = a0 + pos * (a1 - a0);
        juce::Path track, value, needle;
        track.addCentredArc(c.x, c.y, r, r, 0, a0, a1, true);
        value.addCentredArc(c.x, c.y, r, r, 0, a0, a, true);
        g.setColour(iron.brighter(0.2f)); g.strokePath(track, juce::PathStrokeType(3));
        g.setColour(blood); g.strokePath(value, juce::PathStrokeType(4));
        g.setColour(iron); g.fillEllipse(c.x - r * .75f, c.y - r * .75f, r * 1.5f, r * 1.5f);
        needle.addTriangle(-3.5f, 0, 3.5f, 0, 0, -r * .78f);
        g.setColour(bone); g.fillPath(needle, juce::AffineTransform::rotation(a).translated(c.x, c.y));
    }
};

class Editor : public juce::AudioProcessorEditor {
    struct Knob { juce::Slider s; juce::Label l; std::unique_ptr<APVTS::SliderAttachment> a; };
    Look look; std::array<Knob, 10> k;
public:
    explicit Editor(Processor& p) : AudioProcessorEditor(p) {
        const char* ids[] = { "boost","gate","release","pitch","gain","bass","mid","high","presence","master" };
        const char* names[] = { "BOOST","GATE","RELEASE","PITCH","GAIN","BASS","MID","HIGH","PRESENCE","MASTER" };
        for (size_t i = 0; i < k.size(); ++i) {
            auto& q = k[i];
            q.s.setSliderStyle(juce::Slider::RotaryVerticalDrag);
            q.s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
            q.s.setColour(juce::Slider::textBoxTextColourId, bone.withAlpha(0.7f));
            q.s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            q.s.setLookAndFeel(&look);
            q.l.setText(names[i], juce::dontSendNotification);
            q.l.setJustificationType(juce::Justification::centred);
            q.l.setColour(juce::Label::textColourId, bone);
            addAndMakeVisible(q.s); addAndMakeVisible(q.l);
            q.a = std::make_unique<APVTS::SliderAttachment>(p.params, ids[i], q.s);
        }
        setSize(760, 440);
    }
    ~Editor() override { for (auto& q : k) q.s.setLookAndFeel(nullptr); }
    void paint(juce::Graphics& g) override {
        g.fillAll(pitchBlack);
        juce::Random rnd(7); // textura de arranhões
        for (int i = 0; i < 90; ++i) {
            float x = rnd.nextFloat() * 760, y = rnd.nextFloat() * 440;
            g.setColour(bone.withAlpha(0.03f + rnd.nextFloat() * 0.05f));
            g.drawLine(x, y, x + rnd.nextFloat() * 30, y - rnd.nextFloat() * 60, 0.8f);
        }
        g.setColour(bone);
        g.setFont(juce::Font(juce::FontOptions("Impact", 46.0f, juce::Font::plain)).withExtraKerningFactor(0.18f));
        g.drawText("CARNIFICE", 0, 12, 760, 54, juce::Justification::centred);
        juce::Path slash; slash.addTriangle(150, 72, 610, 68, 380, 78);
        g.setColour(blood); g.fillPath(slash);
        g.setColour(iron.brighter(0.15f));
        g.drawRect(16, 92, 530, 150); g.drawRect(562, 92, 182, 150); g.drawRect(16, 258, 728, 166);
    }
    void resized() override {
        auto place = [this](int i, int x, int y, int w, int h) {
            k[(size_t) i].l.setBounds(x, y, w, 20);
            k[(size_t) i].s.setBounds(x, y + 20, w, h);
        };
        place(0, 60, 106, 120, 108);
        place(1, 270, 106, 120, 108); place(2, 400, 106, 120, 108);
        place(3, 593, 106, 120, 108);
        for (int i = 0; i < 6; ++i) place(4 + i, 24 + i * 119, 276, 116, 120);
    }
};

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
