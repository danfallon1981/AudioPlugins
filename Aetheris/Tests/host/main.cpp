// Runs the real AetherisAudioProcessor. "AetherisHost" runs the checks, "AetherisHost snapshot out.png" draws the window.
#include <JuceHeader.h>
#include <complex>
#include <ctime>
#include "PluginProcessor.h"
#include "PluginEditor.h"

static int fails = 0;
static void check(bool ok, const juce::String& name) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", name.toRawUTF8()); if (! ok) ++fails; }

using Proc = AetherisAudioProcessor;
static void set(Proc& p, const char* id, float realValue)
{
    auto* q = p.apvts.getParameter(id);
    q->setValueNotifyingHost(q->convertTo0to1(realValue));
}

static juce::AudioBuffer<float> noise(int n, float amp, int seed = 11)
{
    juce::Random r(seed);
    juce::AudioBuffer<float> b(2, n);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i) b.setSample(c, i, amp * (2.0f * r.nextFloat() - 1.0f));
    return b;
}

static juce::AudioBuffer<float> run(Proc& p, juce::AudioBuffer<float> b, int block, std::function<void(int)> before = {})
{
    juce::MidiBuffer midi;
    for (int pos = 0; pos < b.getNumSamples(); pos += block)
    {
        if (before) before(pos);
        const int n = std::min(block, b.getNumSamples() - pos);
        juce::AudioBuffer<float> view(b.getArrayOfWritePointers(), 2, pos, n);
        p.processBlock(view, midi);
    }
    return b;
}

static float maxDiff(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    float d = 0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.getNumSamples(); ++i) d = std::max(d, std::abs(a.getSample(c, i) - b.getSample(c, i)));
    return d;
}

static std::unique_ptr<Proc> make(double sr = 48000.0, float distance = 0.5f, float mix = 1.0f, float flow = 0.5f)
{
    auto p = std::make_unique<Proc>();
    set(*p, "DISTANCE", distance); set(*p, "MIX", mix); set(*p, "FLOW", flow);
    p->setSeed(1234);
    p->setRateAndBufferSizeDetails(sr, 4096);
    p->prepareToPlay(sr, 4096);
    return p;
}

// How far a setting takes the sound from 12 o'clock: mean change in third-octave band levels, frame by frame,
// with overall level matched. The source is plucked saw notes with noise ticks.
static std::vector<std::vector<double>> bands(const juce::AudioBuffer<float>& b)
{
    constexpr int N = 4096;
    std::vector<std::vector<double>> frames;
    double total = 0;
    for (int start = 48000 * 4; start + N <= b.getNumSamples(); start += N)
    {
        std::vector<std::complex<double>> x(N);
        for (int i = 0; i < N; ++i)
            x[(size_t) i] = 0.5 * (b.getSample(0, start + i) + b.getSample(1, start + i)) * (0.5 - 0.5 * std::cos(2 * juce::MathConstants<double>::pi * i / N));
        for (int i = 1, j = 0; i < N; ++i)
        {
            int bit = N >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(x[(size_t) i], x[(size_t) j]);
        }
        for (int len = 2; len <= N; len <<= 1)
        {
            const auto w = std::polar(1.0, -2 * juce::MathConstants<double>::pi / len);
            for (int i = 0; i < N; i += len)
            {
                std::complex<double> t(1, 0);
                for (int j = 0; j < len / 2; ++j, t *= w)
                {
                    const auto u = x[(size_t) (i + j)], v = x[(size_t) (i + j + len / 2)] * t;
                    x[(size_t) (i + j)] = u + v; x[(size_t) (i + j + len / 2)] = u - v;
                }
            }
        }
        std::vector<double> f;
        for (double lo = 80; lo < 14000; lo *= std::pow(2.0, 1.0 / 3.0))
        {
            double e = 1e-9;
            for (int k = (int) (lo * N / 48000); k <= (int) (lo * std::pow(2.0, 1.0 / 3.0) * N / 48000); ++k) e += std::norm(x[(size_t) k]);
            f.push_back(e); total += e;
        }
        frames.push_back(f);
    }
    for (auto& f : frames) for (auto& v : f) v = 10 * std::log10(v / (total / frames.size()) + 1e-6);
    return frames;
}

static void definition()
{
    juce::AudioBuffer<float> in(2, 48000 * 16);
    juce::Random r(8);
    const double notes[4] = { 220.0, 330.0, 262.0, 392.0 };
    for (int i = 0; i < in.getNumSamples(); ++i)
    {
        const int t = i % 24000;
        const double hz = notes[(i / 24000) % 4], saw = 2 * std::fmod(t * hz / 48000.0, 1.0) - 1;
        const float v = (float) (0.25 * saw * std::exp(-t / 7000.0) + (t < 400 ? 0.2 * (2 * r.nextFloat() - 1) : 0.0));
        in.setSample(0, i, v); in.setSample(1, i, v);
    }
    const auto centre = bands(run(*make(), in, 512));
    for (const char* id : { "DISTANCE", "FLOW", "GLOW", "BODY", "EDGE" })
    {
        std::printf("  %-8s", id);
        for (float knob : { 0.1f, 0.9f })
        {
            auto p = make(); set(*p, id, knob);
            const auto got = bands(run(*p, in, 512));
            double d = 0; int n = 0;
            for (size_t f = 0; f < got.size(); ++f)
                for (size_t k = 0; k < got[f].size(); ++k)
                    if (centre[f][k] > -30) { d += std::abs(got[f][k] - centre[f][k]); ++n; }
            std::printf("   %s %.2f dB", knob < 0.5f ? "7 o'clock" : "5 o'clock", d / n);
        }
        std::printf("\n");
    }
    std::printf("  LUMINANCE");
    for (float amount : { 0.5f, 1.0f })
    {
        auto p = make(); set(*p, "LUMINANCE", amount);
        const auto got = bands(run(*p, in, 512));
        double d = 0; int n = 0;
        for (size_t f = 0; f < got.size(); ++f)
            for (size_t k = 0; k < got[f].size(); ++k)
                if (centre[f][k] > -30) { d += std::abs(got[f][k] - centre[f][k]); ++n; }
        std::printf("   %d%% %.2f dB", (int) (amount * 100), d / n);
    }
    std::printf("\n");
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc > 1 && juce::String(argv[1]) == "definition") { definition(); return 0; }

    if (argc > 2 && juce::String(argv[1]) == "morph")
    {
        // The dial at eighths of a turn, side by side, to check the shapes in between.
        auto p = make();
        std::unique_ptr<juce::AudioProcessorEditor> e(p->createEditor());
        PhaseDial* dial = nullptr;
        for (auto* child : e->getChildren())
            if (auto* d = dynamic_cast<PhaseDial*>(child)) dial = d;
        juce::Image strip(juce::Image::ARGB, 130 * 4, 130 * 2, true);
        juce::Graphics g(strip);
        g.fillAll(juce::Colour(0xff16181d));
        for (int i = 0; i < 8; ++i)
        {
            dial->turn((float) i / 8.0f + 0.001f - dial->getValue(), true);
            juce::MessageManager::getInstance();
            juce::Image one(juce::Image::ARGB, 130, 130, true);
            juce::Graphics og(one);
            dial->paint(og);
            g.drawImageAt(one, 130 * (i % 4), 130 * (i / 4));
        }
        juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]));
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat().writeImageToStream(strip, stream);
        return 0;
    }

    if (argc > 2 && juce::String(argv[1]) == "snapshot")
    {
        auto p = make();
        std::unique_ptr<juce::AudioProcessorEditor> e(p->createEditor());
        auto image = e->createComponentSnapshot(e->getLocalBounds(), true, 1.0f);
        juce::File out(juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]));
        out.deleteFile();
        juce::FileOutputStream stream(out);
        juce::PNGImageFormat().writeImageToStream(image, stream);
        std::printf("%d x %d\n", image.getWidth(), image.getHeight());
        return 0;
    }

    {
        Proc p;
        check(p.apvts.getRawParameterValue("DISTANCE")->load() == 0.5f && p.apvts.getRawParameterValue("FLOW")->load() == 0.5f
              && p.apvts.getRawParameterValue("TIDE")->load() == 0.5f
              && p.apvts.getRawParameterValue("GLOW")->load() == 0.5f && p.apvts.getRawParameterValue("BODY")->load() == 0.5f
              && p.apvts.getRawParameterValue("EDGE")->load() == 0.5f
              && p.apvts.getRawParameterValue("LUMINANCE")->load() == 0.0f
              && p.apvts.getRawParameterValue("FRAGMENTS")->load() == 0.0f
              && p.apvts.getRawParameterValue("PHASE")->load() == 0.25f
              && p.apvts.getRawParameterValue("MIX")->load() == 1.0f, "defaults: FLOW and DISTANCE 12 o'clock, MIX 100%");
        check(p.getLatencySamples() == 0, "latency 0");
    }
    {
        auto p = make();
        auto out = run(*p, juce::AudioBuffer<float>(noise(48000, 0.0f)), 512);
        check(out.getMagnitude(0, 48000) == 0.0f, "silence in, exact silence out");
    }
    {
        auto p = make(48000, 0.5f, 0.0f, 1.0f);
        const auto in = noise(48000, 0.5f);
        check(maxDiff(in, run(*p, in, 512)) == 0.0f, "MIX 0% returns the input exactly, FLOW at maximum");
    }

    std::printf("FLOW on noise, DISTANCE 12: level against input, and mono sum against stereo, dB\n");
    for (float mix : { 0.5f, 1.0f })
        for (float flow : { 0.1f, 0.5f, 0.9f, 1.0f })
        {
            auto p = make(48000, 0.5f, mix, flow);
            auto in = noise(48000 * 20, 0.15f);
            in.copyFrom(1, 0, in, 0, 0, in.getNumSamples());      // a mono source
            const auto out = run(*p, in, 512);
            const int from = 48000 * 2, n = 48000 * 18;
            double stereo = 0, mono = 0;
            for (int i = from; i < from + n; ++i)
            {
                const double l = out.getSample(0, i), r = out.getSample(1, i);
                stereo += 0.5 * (l * l + r * r);
                mono += 0.25 * (l + r) * (l + r);
            }
            std::printf("  MIX %3d%%  FLOW knob %.1f: level %+.2f  mono sum %+.2f\n", (int) (mix * 100), flow,
                        juce::Decibels::gainToDecibels(out.getRMSLevel(0, from, n) / in.getRMSLevel(0, from, n)),
                        10.0 * std::log10(mono / stereo));
            if (mix == 1.0f && flow == 0.5f) check(10.0 * std::log10(mono / stereo) > -4.0, "first load loses under 4 dB in mono");
        }
    {
        aetheris::Movement m;
        m.prepare(48000);
        for (double knob : { 0.1, 0.5, 0.9, 1.0 })
        {
            m.reset(99, knob);
            aetheris::Rng r(4);
            double in2 = 0, out2 = 0;
            for (int i = 0; i < 48000 * 120; ++i)
            {
                const float x = (float) (0.2 * (2 * r.uniform() - 1));
                float a, b;
                m.process(x, x, a, b);
                in2 += x * x; out2 += a * a;
            }
            const double cents = 1200.0 * std::log2(1.0 + m.slopeSeen());
            std::printf("  FLOW knob %.1f: movement layer %.1f dB against source, largest pitch shift %.1f cents\n",
                        knob, 10 * std::log10(out2 / in2), cents);
            check(cents <= 25.0, "chorus within 25 cents");
        }
    }
    {
        auto in = juce::AudioBuffer<float>(2, 48000 * 8);
        for (int i = 0; i < in.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c) in.setSample(c, i, 0.2f * std::sin(juce::MathConstants<float>::twoPi * 110.0f * (float) i / 48000.0f));
        auto p = make(48000, 0.5f, 1.0f, 0.0f);
        auto out = run(*p, in, 512, [&](int pos) { set(*p, "FLOW", (float) std::abs(std::fmod(pos / 96000.0, 2.0) - 1.0)); });
        float step = 0;
        for (int i = 1; i < out.getNumSamples(); ++i) step = std::max(step, std::abs(out.getSample(0, i) - out.getSample(0, i - 1)));
        check(step < 0.03f, "FLOW sweep, largest sample step " + juce::String(step, 4));
    }
    {
        const auto in = noise(96000, 0.3f);
        const auto ref = run(*make(48000, 0.8f, 1.0f, 0.85f), in, 512);
        for (int block : { 1, 7, 4096 })
            check(maxDiff(ref, run(*make(48000, 0.8f, 1.0f, 0.85f), in, block)) == 0.0f, "block size " + juce::String(block) + " matches 512 bit for bit");
    }
    {
        auto a = make(48000, 0.7f, 1.0f, 0.8f);
        juce::MemoryBlock state;
        a->getStateInformation(state);
        const auto in = noise(96000, 0.3f);
        a->setNonRealtime(true);
        const auto first = run(*a, in, 512);
        Proc b;
        b.setStateInformation(state.getData(), (int) state.getSize());
        b.setNonRealtime(true);
        b.prepareToPlay(48000, 512);
        check(b.getSeed() == 1234 && maxDiff(first, run(b, in, 512)) == 0.0f, "save, reload, offline render repeats");
    }
    {
        // Sweep the knob end to end on a quiet low sine. A click would show as a large sample step.
        auto in = juce::AudioBuffer<float>(2, 48000 * 8);
        for (int i = 0; i < in.getNumSamples(); ++i)
            for (int c = 0; c < 2; ++c) in.setSample(c, i, 0.2f * std::sin(juce::MathConstants<float>::twoPi * 110.0f * (float) i / 48000.0f));
        auto p = make(48000, 0.0f);
        auto out = run(*p, in, 512, [&](int pos) { set(*p, "DISTANCE", (float) std::abs(std::fmod(pos / 96000.0, 2.0) - 1.0)); });
        float step = 0;
        for (int i = 1; i < out.getNumSamples(); ++i) step = std::max(step, std::abs(out.getSample(0, i) - out.getSample(0, i - 1)));
        check(step < 0.03f, "DISTANCE sweep, largest sample step " + juce::String(step, 4) + " (input's own is 0.0029)");
    }
    for (double sr : { 44100.0, 96000.0, 192000.0 })
    {
        auto p = make(sr, 1.0f, 1.0f, 1.0f);
        auto out = run(*p, noise((int) sr * 10, 1.0f), 512);
        check(std::isfinite(out.getRMSLevel(0, 0, out.getNumSamples())) && out.getMagnitude(0, out.getNumSamples()) <= 1.0f,
              juce::String(sr / 1000.0, 1) + " kHz, maximum settings, full-scale noise stays within 1.0");
    }
    {
        // The tide run 40 times faster, so several whole cycles pass inside the test.
        auto fast = [](float tideKnob) { auto p = make(48000, 0.6f, 1.0f, 0.6f); set(*p, "TIDE", tideKnob); p->setTideTimeScale(40.0); return p; };
        const auto in = noise(48000 * 20, 0.15f);
        const auto ref = run(*fast(1.0f), in, 512);
        check(maxDiff(ref, run(*fast(1.0f), in, 7)) == 0.0f, "TIDE at maximum, block size 7 matches 512 bit for bit");
        check(maxDiff(ref, run(*fast(0.0f), in, 512)) > 0.01f, "TIDE changes the sound");
        auto quiet = fast(1.0f);
        check(run(*quiet, noise(48000 * 10, 0.0f), 512).getMagnitude(0, 48000 * 10) == 0.0f, "silence stays silent with the tide running");
    }
    for (float mix : { 0.25f, 0.5f })
    {
        auto p = make(48000, 0.9f, mix, 0.0f);      // FLOW left: no phaser, so nothing but the source arrives at once
        const auto in = noise(96, 0.3f);
        check(maxDiff(in, run(*p, in, 32)) < 1.0e-6f, "MIX " + juce::String((int) (mix * 100)) + "%: source at unity");
    }
    {
        const auto in = noise(96000, 0.15f);
        auto lit = []() { auto p = make(); set(*p, "LUMINANCE", 1.0f); return p; };
        const auto ref = run(*lit(), in, 512);
        check(maxDiff(ref, run(*make(), in, 512)) > 0.005f, "LUMINANCE changes the sound");
        check(maxDiff(ref, run(*lit(), in, 7)) == 0.0f, "LUMINANCE: block size 7 matches 512 bit for bit");
        check(run(*lit(), noise(48000, 0.0f), 512).getMagnitude(0, 48000) == 0.0f, "LUMINANCE: silence stays silent");
    }
    {
        const auto in = noise(48000 * 20, 0.15f);
        auto broken = []() { auto p = make(); set(*p, "FRAGMENTS", 1.0f); return p; };
        const auto ref = run(*broken(), in, 512);
        check(maxDiff(ref, run(*make(), in, 512)) > 0.005f, "FRAGMENTS changes the sound");
        check(maxDiff(ref, run(*broken(), in, 7)) == 0.0f, "FRAGMENTS: block size 7 matches 512 bit for bit");
        check(run(*broken(), noise(48000 * 5, 0.0f), 512).getMagnitude(0, 48000 * 5) == 0.0f, "FRAGMENTS: silence stays silent");
    }
    {
        const auto in = noise(96000, 0.15f);
        auto turned = [](float dial) { auto p = make(48000, 0.5f, 1.0f, 0.8f); set(*p, "PHASE", dial); return p; };
        const auto home = run(*turned(0.25f), in, 512);
        for (float dial : { 0.0f, 0.5f, 0.75f })
            check(maxDiff(home, run(*turned(dial), in, 512)) > 0.005f, "PHASE " + juce::String(dial, 2) + " differs from the left half");
        check(maxDiff(run(*turned(0.0f), in, 512), run(*turned(1.0f), in, 512)) == 0.0f, "PHASE has no ends: a full turn is where it started");
        check(maxDiff(run(*turned(0.6f), in, 512), run(*turned(0.6f), in, 7)) == 0.0f, "PHASE: block size 7 matches 512 bit for bit");

        auto p = turned(0.9f);
        auto sine = juce::AudioBuffer<float>(2, 96000);
        for (int i = 0; i < 96000; ++i)
            for (int c = 0; c < 2; ++c) sine.setSample(c, i, 0.2f * std::sin(juce::MathConstants<float>::twoPi * 110.0f * (float) i / 48000.0f));
        auto out = run(*p, sine, 512, [&](int pos) { if (pos >= 48000) set(*p, "PHASE", 0.1f); });
        float step = 0;
        for (int i = 4801; i < 96000; ++i) step = std::max(step, std::abs(out.getSample(0, i) - out.getSample(0, i - 1)));
        check(step < 0.03f, "PHASE jumping across the top, largest sample step " + juce::String(step, 4));

        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        for (auto* child : editor->getChildren())
            if (auto* dial = dynamic_cast<PhaseDial*>(child))
            {
                set(*p, "PHASE", 0.9f);
                juce::MessageManager::getInstance();
                const float before = p->apvts.getRawParameterValue("PHASE")->load();
                dial->turn(0.2f, true);
                const float after = p->apvts.getRawParameterValue("PHASE")->load();
                check(std::abs(after - std::fmod(before + 0.2f, 1.0f)) < 0.2001f && after < 0.5f,
                      "turning the dial past the top carries on: " + juce::String(before, 2) + " to " + juce::String(after, 2));
            }
    }
    for (const char* id : { "GLOW", "BODY", "EDGE" })
    {
        const auto in = noise(96000, 0.15f);
        const auto centre = run(*make(), in, 512);
        for (float knob : { 0.0f, 1.0f })
        {
            auto p = make(); set(*p, id, knob);
            const float d = maxDiff(centre, run(*p, in, 512));
            check(d > 0.005f, juce::String(id) + " at " + juce::String(knob, 0) + " changes the sound, largest difference " + juce::String(d, 3));
        }
        auto p = make();
        auto out = run(*p, in, 512, [&](int pos) { set(*p, id, (float) ((pos / 24000) % 2)); });
        check(out.getMagnitude(0, 96000) <= 1.0f, juce::String(id) + " jumping end to end stays within 1.0");
    }
    {
        auto make4 = []() { auto p = make(48000, 0.8f, 1.0f, 0.7f); set(*p, "GLOW", 0.95f); set(*p, "BODY", 0.2f); set(*p, "EDGE", 0.9f); return p; };
        const auto in = noise(96000, 0.3f);
        const auto ref = run(*make4(), in, 512);
        check(maxDiff(ref, run(*make4(), in, 7)) == 0.0f, "GLOW, BODY, EDGE: block size 7 matches 512 bit for bit");
    }
    {
        auto p = make(48000, 1.0f, 1.0f, 1.0f);
        set(*p, "FRAGMENTS", 1.0f); set(*p, "LUMINANCE", 1.0f); set(*p, "TIDE", 1.0f); set(*p, "GLOW", 1.0f); set(*p, "BODY", 1.0f); set(*p, "EDGE", 1.0f);
        const auto in = noise(48000 * 30, 0.3f);
        auto t = std::clock(); run(*p, in, 512);
        const double loud = double(std::clock() - t) / CLOCKS_PER_SEC;
        juce::AudioBuffer<float> quiet(2, 48000 * 60); quiet.clear();
        run(*p, quiet, 512);
        quiet.clear();
        t = std::clock(); run(*p, quiet, 512);
        const double silent = double(std::clock() - t) / CLOCKS_PER_SEC / 2.0;
        std::printf("CPU at 48 kHz: %.2f%% of one core; %.2f%% on silence after a long tail\n", loud / 30 * 100, silent / 30 * 100);
        check(silent < loud * 1.5, "no denormal cost");
    }
    std::printf("FAILS: %d\n", fails);
    return fails ? 1 : 0;
}
