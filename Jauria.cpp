#include <juce_audio_utils/juce_audio_utils.h>

static const char* ids[]   = { "manada", "hambre", "ronquera", "desorden", "ancho", "mezcla", "salida" };
static const char* names[] = { "MANADA", "HAMBRE", "RONQUERA", "DESORDEN", "ANCHO", "MEZCLA", "SALIDA" };

class Jauria : public juce::AudioProcessor
{
public:
    static constexpr int voices = 5;
    std::atomic<float> awake[voices] {};
    juce::AudioProcessorValueTreeState params;

    Jauria()
        : AudioProcessor (BusesProperties()
              .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          params (*this, nullptr, "JAURIA", layout()) {}

    void prepareToPlay (double sampleRate, int) override
    {
        sr = sampleRate;
        line.assign ((size_t) (sr * 0.5), 0.0f);
        writePos = 0;
        env = 0.0f;
        for (int v = 0; v < voices; ++v) gain[v] = phase[v] = lfo[v] = low[v] = 0.0f;
    }
    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        auto out = l.getMainOutputChannelSet();
        return out == l.getMainInputChannelSet()
            && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;
        float p[7];
        for (int i = 0; i < 7; ++i) p[i] = params.getRawParameterValue (ids[i])->load();
        const int pack = juce::roundToInt (p[0]);
        const float hunger = p[1], rough = p[2], chaos = p[3], width = p[4], mix = p[5];
        const float output = juce::Decibels::decibelsToGain (p[6]);

        // Semitonos, atraso en segundos y lugar en el estereo de cada voz
        const float semis[voices]  = { 0.12f, -0.15f, -12.0f, 0.2f, 12.0f };
        const float delays[voices] = { 0.018f, 0.029f, 0.012f, 0.055f, 0.038f };
        const float pans[voices]   = { -0.7f, 0.7f, 0.0f, -1.0f, 1.0f };
        const float level[voices]  = { 0.8f, 0.8f, 0.7f, 0.6f, 0.3f };

        const bool stereo = buffer.getNumChannels() > 1;
        auto* left = buffer.getWritePointer (0);
        auto* right = stereo ? buffer.getWritePointer (1) : nullptr;
        const float window = 0.040f * (float) sr;
        const float attack = coeff (0.030f), release = coeff (0.250f);
        const float envUp = coeff (0.005f), envDown = coeff (0.120f);
        const int size = (int) line.size();

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float dryL = left[i], dryR = stereo ? right[i] : dryL;
            const float mono = 0.5f * (dryL + dryR);
            line[(size_t) writePos] = mono;

            env += (std::abs (mono) - env) * (std::abs (mono) > env ? envUp : envDown);
            const float db = juce::Decibels::gainToDecibels (env);

            float packL = 0.0f, packR = 0.0f;
            for (int v = 0; v < voices; ++v)
            {
                // Cuanta mas hambre, menos volumen hace falta para despertar
                const float threshold = -10.0f - 30.0f * hunger + 3.0f * (float) v;
                const float target = (v < pack && db > threshold) ? 1.0f : 0.0f;
                gain[v] += (target - gain[v]) * (target > gain[v] ? attack : release);

                lfo[v] += (0.3f + 0.17f * (float) v) / (float) sr;
                if (lfo[v] >= 1.0f) lfo[v] -= 1.0f;
                const float wobble = std::sin (juce::MathConstants<float>::twoPi * lfo[v]);
                const float ratio = std::exp2 ((semis[v] + 0.35f * chaos * wobble) / 12.0f);

                phase[v] += (1.0f - ratio) / window;
                phase[v] -= std::floor (phase[v]);
                const float base = delays[v] * (1.0f + 2.0f * chaos) * (float) sr;

                // Cambio de tono: dos cabezales que se cruzan
                float s = 0.0f;
                for (int head = 0; head < 2; ++head)
                {
                    float ph = phase[v] + 0.5f * (float) head;
                    ph -= std::floor (ph);
                    const float w = std::sin (juce::MathConstants<float>::pi * ph);
                    s += w * w * read ((float) writePos - base - ph * window);
                }

                // Ronquera: saturacion y menos agudos
                const float drive = 1.0f + 14.0f * rough * (v == 2 ? 1.5f : 1.0f);
                s = std::tanh (s * drive) / std::pow (drive, 0.5f);
                low[v] += (s - low[v]) * (1.0f - 0.6f * rough);
                s = low[v] * gain[v] * level[v];

                const float pan = pans[v] * width;
                packL += s * (1.0f - juce::jmax (0.0f, pan));
                packR += s * (1.0f + juce::jmin (0.0f, pan));
            }

            left[i] = (dryL + mix * 0.7f * packL) * output;
            if (stereo) right[i] = (dryR + mix * 0.7f * packR) * output;
            else        left[i] = (dryL + mix * 0.35f * (packL + packR)) * output;
            writePos = (writePos + 1) % size;
        }
        for (int v = 0; v < voices; ++v) awake[v].store (gain[v]);
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Jauria"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& data) override
    {
        if (auto xml = params.copyState().createXml()) copyXmlToBinary (*xml, data);
    }
    void setStateInformation (const void* data, int bytes) override
    {
        if (auto xml = getXmlFromBinary (data, bytes))
            params.replaceState (juce::ValueTree::fromXml (*xml));
    }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout p;
        const float lo[]  = { 1, 0, 0, 0, 0, 0, -24 };
        const float hi[]  = { 5, 1, 1, 1, 1, 1, 12 };
        const float def[] = { 4, 0.5f, 0.35f, 0.3f, 0.8f, 0.6f, 0 };
        for (int i = 0; i < 7; ++i)
            p.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { ids[i], 1 }, names[i],
                juce::NormalisableRange<float> (lo[i], hi[i], i == 0 ? 1.0f : 0.01f), def[i]));
        return p;
    }
    float coeff (float seconds) const { return 1.0f - std::exp (-1.0f / (seconds * (float) sr)); }
    float read (float pos) const
    {
        const int size = (int) line.size();
        while (pos < 0) pos += (float) size;
        const int a = (int) pos;
        const float f = pos - (float) a;
        return line[(size_t) (a % size)] * (1.0f - f) + line[(size_t) ((a + 1) % size)] * f;
    }

    std::vector<float> line;
    double sr = 44100.0;
    int writePos = 0;
    float env = 0, gain[voices] {}, phase[voices] {}, lfo[voices] {}, low[voices] {};
};

// ---------- Interfaz estilo fanzine ----------
static const juce::Colour ink (0xff111111), paper (0xffe9e5da), red (0xffd1261b);

struct Fanzine : juce::LookAndFeel_V4
{
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                           float from, float to, juce::Slider&) override
    {
        auto r = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (6);
        const float size = juce::jmin (r.getWidth(), r.getHeight());
        r = r.withSizeKeepingCentre (size, size);
        g.setColour (ink);
        g.fillEllipse (r);
        g.drawEllipse (r.expanded (4).translated (1.5f, -1.0f), 1.5f);
        juce::Path needle;
        needle.addRectangle (-3.5f, -size * 0.46f, 7.0f, size * 0.34f);
        g.setColour (paper);
        g.fillPath (needle, juce::AffineTransform::rotation (from + pos * (to - from))
                                .translated (r.getCentre()));
    }
};

class Editor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit Editor (Jauria& j) : AudioProcessorEditor (j), proc (j)
    {
        for (int i = 0; i < 7; ++i)
        {
            auto& k = knobs[i];
            k.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            k.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            k.setPopupDisplayEnabled (true, true, this);
            k.setLookAndFeel (&look);
            addAndMakeVisible (k);
            links[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.params, ids[i], k);
        }
        setSize (720, 460);
        startTimerHz (30);
    }
    ~Editor() override { for (auto& k : knobs) k.setLookAndFeel (nullptr); }

    void resized() override
    {
        for (int i = 0; i < 4; ++i) knobs[i].setBounds (30 + i * 170, 130, 150, 120);
        for (int i = 4; i < 7; ++i) knobs[i].setBounds (115 + (i - 4) * 170, 285, 150, 90);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (paper);
        juce::Random noise (7);   // grano de fotocopia
        g.setColour (ink.withAlpha (0.25f));
        for (int i = 0; i < 2600; ++i)
            g.fillRect (noise.nextInt (720), noise.nextInt (460), 1 + noise.nextInt (2), 1);

        // Titulo con letras recortadas
        const juce::String title = juce::String::fromUTF8 ("JAUR\xc3\x8d" "A");
        for (int i = 0; i < title.length(); ++i)
            strip (g, title.substring (i, i + 1), { 150 + i * 70, 24 + (i % 2) * 8, 62, 74 },
                   (i % 3 - 1) * 0.08f, 60.0f, i % 2 == 0);

        for (int i = 0; i < 7; ++i)
        {
            auto b = knobs[i].getBounds();
            strip (g, names[i], { b.getCentreX() - 55, b.getBottom() + 2, 110, 22 },
                   (i % 2 == 0 ? -0.04f : 0.035f), 17.0f, true);
        }

        for (int v = 0; v < Jauria::voices; ++v)   // ojos de cada perro
        {
            const float a = proc.awake[v].load();
            const float x = 190.0f + (float) v * 75.0f;
            g.setColour (ink);
            g.fillRoundedRectangle (x, 415, 46, 28, 6);
            g.setColour (red.withAlpha (0.15f + 0.85f * a));
            g.fillEllipse (x + 8, 424, 10, 4 + 6 * a);
            g.fillEllipse (x + 28, 424, 10, 4 + 6 * a);
        }
    }

private:
    static void strip (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area,
                       float angle, float height, bool dark)
    {
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (juce::AffineTransform::rotation (angle, (float) area.getCentreX(), (float) area.getCentreY()));
        g.setColour (dark ? ink : juce::Colours::white);
        g.fillRect (area);
        g.setColour (dark ? paper : ink);
        g.setFont (juce::Font (juce::FontOptions (height, juce::Font::bold)));
        g.drawText (text, area, juce::Justification::centred);
    }
    void timerCallback() override { repaint (0, 405, 720, 50); }

    Jauria& proc;
    Fanzine look;
    juce::Slider knobs[7];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> links[7];
};

juce::AudioProcessorEditor* Jauria::createEditor() { return new Editor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Jauria(); }
