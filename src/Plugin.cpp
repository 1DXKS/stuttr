#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"
using APVTS = juce::AudioProcessorValueTreeState;

static APVTS::ParameterLayout layout() {
    APVTS::ParameterLayout l;
    auto b = [&](juce::String id, bool d) { l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{ id, 1 }, id, d)); };
    auto c = [&](const char* id, juce::StringArray items, int d) { l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{ id, 1 }, id, items, d)); };
    auto f = [&](const char* id, float lo, float hi, float d, float skew = 1.0f) {
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{ id, 1 }, id, juce::NormalisableRange<float>(lo, hi, 0.1f, skew), d)); };
    b("stutter", false); b("latch", false);
    c("division", { "1/2","1/4","1/8","1/16","1/32" }, 2); c("feel", { "Straight","Triplet","Dotted" }, 0);
    c("mode", { "Chop","Buffer","Glitch" }, 0);
    f("gate", 0, 100, 60); f("smooth", 0, 50, 3); f("repeat", 0, 100, 100); f("mix", 0, 100, 100);
    f("lowcut", 20, 2000, 20, 0.35f); f("highcut", 500, 20000, 20000, 0.35f);
    for (int i = 1; i <= 16; ++i) b("step" + juce::String(i), true);
    return l;
}

class Stuttr : public juce::AudioProcessor {
public:
    Stuttr() : AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo())
                                               .withOutput("Out", juce::AudioChannelSet::stereo())) {
        for (int i = 0; i < 16; ++i) stepValue[i] = state.getRawParameterValue("step" + juce::String(i + 1));
    }
    APVTS state{ *this, nullptr, "STUTTR", layout() };
    std::atomic<int> playStep{ 0 };
    float value(juce::StringRef id) { return state.getRawParameterValue(id)->load(); }
    void set(const juce::String& id, float v) {
        auto* p = state.getParameter(id);
        p->beginChangeGesture(); p->setValueNotifyingHost(p->convertTo0to1(v)); p->endChangeGesture();
    }
    void prepareToPlay(double sr, int) override { engine.prepare(sr); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& x) const override {
        auto out = x.getMainOutputChannelSet();
        return x.getMainInputChannelSet() == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }
    void processBlock(juce::AudioBuffer<float>& io, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals nd;
        double bpm = 120.0, ppq = -1.0;
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition()) {
                bpm = pos->getBpm().orFallback(120.0);
                if (pos->getIsPlaying()) ppq = juce::jmax(0.0, pos->getPpqPosition().orFallback(-1.0));
            }
        Settings s{ value("stutter") > .5f, int(value("division")), int(value("feel")), int(value("mode")),
                    value("gate") / 100, value("smooth"), value("repeat") / 100, value("mix") / 100,
                    value("lowcut"), value("highcut"), 0 };
        for (int i = 0; i < 16; ++i) if (stepValue[i]->load() > .5f) s.steps |= 1u << i;
        playStep = engine.process(io, s, bpm, ppq);
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "STUTTR"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& d) override { if (auto x = state.copyState().createXml()) copyXmlToBinary(*x, d); }
    void setStateInformation(const void* d, int n) override {
        if (auto x = getXmlFromBinary(d, n)) if (x->hasTagName("STUTTR")) {
            state.replaceState(juce::ValueTree::fromXml(*x));
            if (value("latch") < .5f) set("stutter", 0); // nunca abrir un proyecto cortando
        }
    }
private:
    StutterEngine engine;
    std::atomic<float>* stepValue[16]{};
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer {
    static constexpr int numKnobs = 6;
public:
    explicit Editor(Stuttr& pr) : AudioProcessorEditor(pr), p(pr) {
        auto& lf = getLookAndFeel();
        const juce::Colour accent(0xff39e6b4);
        lf.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff262a31));
        lf.setColour(juce::TextButton::buttonOnColourId, accent);
        lf.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
        lf.setColour(juce::Slider::rotarySliderFillColourId, accent);
        lf.setColour(juce::Slider::thumbColourId, juce::Colours::white);

        add(big, "STUTTER", 20, 50, 250, 150);
        big.onStateChange = [this] {
            const bool down = big.isDown();
            if (down == wasDown) return;
            wasDown = down;
            if (p.value("latch") > .5f) { if (down) p.set("stutter", p.value("stutter") > .5f ? 0.f : 1.f); }
            else p.set("stutter", down ? 1.f : 0.f);
        };
        add(latch, "LATCH", 20, 210, 250, 30); latch.setClickingTogglesState(true);
        latchAtt = std::make_unique<APVTS::ButtonAttachment>(p.state, "latch", latch);
        latch.onClick = [this] { p.set("stutter", 0); };

        const char* dn[] = { "1/2","1/4","1/8","1/16","1/32","T","D" };
        for (int i = 0; i < 7; ++i) {
            add(divs[i], dn[i], 290 + i * 66, 50, 62, 34);
            divs[i].onClick = [this, i] {
                if (i < 5) p.set("division", float(i));
                else p.set("feel", int(p.value("feel")) == i - 4 ? 0.f : float(i - 4));
            };
        }
        const char* mn[] = { "CHOP / GATE","BUFFER REPEAT","GLITCH / REVERSE" };
        for (int i = 0; i < 3; ++i) {
            add(modes[i], mn[i], 290 + i * 154, 94, 150, 34);
            modes[i].onClick = [this, i] { p.set("mode", float(i)); };
        }
        for (int i = 0; i < 16; ++i) {
            add(steps[i], juce::String(i + 1), 20 + i * 46, 255, 43, 44);
            steps[i].setClickingTogglesState(true);
            stepAtt[i] = std::make_unique<APVTS::ButtonAttachment>(p.state, "step" + juce::String(i + 1), steps[i]);
        }
        const char* ids[] = { "gate","smooth","repeat","mix","lowcut","highcut" };
        for (int i = 0; i < numKnobs; ++i) {
            auto& k = knobs[i];
            k.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 80, 18);
            addAndMakeVisible(k); k.setBounds(20 + i * 122, 330, 112, 100);
            knobAtt[i] = std::make_unique<APVTS::SliderAttachment>(p.state, ids[i], k);
        }
        const char* pn[] = { "Pre-Drop Cut","1/16 Build","Reverse Cut" };
        for (int i = 0; i < 3; ++i) {
            add(presets[i], pn[i], 290 + i * 154, 170, 150, 34);
            presets[i].onClick = [this, i] { preset(i); };
        }
        setSize(770, 445); startTimerHz(30);
    }
    ~Editor() override { if (p.value("latch") < .5f) p.set("stutter", 0); }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff15171b));
        g.setColour(juce::Colours::white); g.setFont(26.0f);
        g.drawText("STUTTR", 20, 10, 200, 30, juce::Justification::left);
        g.setFont(13.0f);
        g.drawText("PRESETS", 290, 148, 200, 18, juce::Justification::left);
        const char* n[] = { "GATE %","SMOOTH ms","REPEAT %","MIX %","LOW CUT Hz","HIGH CUT Hz" };
        for (int i = 0; i < numKnobs; ++i) g.drawText(n[i], 20 + i * 122, 310, 112, 18, juce::Justification::centred);
        g.setColour(juce::Colour(0xff39e6b4));
        g.fillRect(20 + p.playStep.load() * 46, 302, 43, 4);
    }
private:
    void add(juce::TextButton& b, const juce::String& t, int x, int y, int w, int h) {
        b.setButtonText(t); b.setBounds(x, y, w, h); addAndMakeVisible(b);
    }
    void preset(int i) { // division, mode, gate, smooth, repeat
        const float v[3][5] = { { 1, 0, 50, 8, 100 }, { 3, 1, 70, 3, 100 }, { 2, 2, 90, 5, 100 } };
        const char* id[] = { "division","mode","gate","smooth","repeat" };
        for (int k = 0; k < 5; ++k) p.set(id[k], v[i][k]);
        p.set("feel", 0); p.set("mix", 100);
        for (int k = 0; k < 16; ++k) p.set("step" + juce::String(k + 1), i == 0 && (k & 1) ? 0.f : 1.f);
    }
    void timerCallback() override {
        for (int i = 0; i < 5; ++i) divs[i].setToggleState(int(p.value("division")) == i, juce::dontSendNotification);
        for (int i = 5; i < 7; ++i) divs[i].setToggleState(int(p.value("feel")) == i - 4, juce::dontSendNotification);
        for (int i = 0; i < 3; ++i) modes[i].setToggleState(int(p.value("mode")) == i, juce::dontSendNotification);
        big.setToggleState(p.value("stutter") > .5f, juce::dontSendNotification);
        repaint(0, 300, getWidth(), 8);
    }
    Stuttr& p; bool wasDown = false;
    juce::TextButton big, latch, divs[7], modes[3], steps[16], presets[3];
    juce::Slider knobs[numKnobs];
    std::unique_ptr<APVTS::ButtonAttachment> latchAtt, stepAtt[16];
    std::unique_ptr<APVTS::SliderAttachment> knobAtt[numKnobs];
};
juce::AudioProcessorEditor* Stuttr::createEditor() { return new Editor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Stuttr(); }
