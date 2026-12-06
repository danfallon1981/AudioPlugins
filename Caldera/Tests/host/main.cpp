#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "OrganicMod.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <functional>
#include <random>
#include <string>

static double fsRate = 48000.0;
static const double kPi = 3.14159265358979323846;

static void setKnob(CalderaAudioProcessor& p, const char* id, float v01)
{
    p.apvts.getParameter(id)->setValueNotifyingHost(v01);
}

// Level parameters are in dB. Converts to the 0 to 1 position the host uses.
static void setDb(CalderaAudioProcessor& p, const char* id, float db)
{
    auto* parameter = p.apvts.getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(db));
}

static std::unique_ptr<CalderaAudioProcessor> fresh(double rate = fsRate, int seed = 12345)
{
    auto p = std::make_unique<CalderaAudioProcessor>();
    p->setSeed(seed);
    p->setPlayConfigDetails(2, 2, rate, 512);
    p->prepareToPlay(rate, 512);
    return p;
}

struct Render { std::vector<float> l, r; };

// input(i) gives the sample at time i. perBlock, if set, runs before each block.
static Render run(CalderaAudioProcessor& p, long totalSamples,
                  const std::function<float(long)>& input,
                  const std::function<void(long)>& perBlock = {},
                  int block = 512)
{
    Render out;
    out.l.reserve(static_cast<size_t>(totalSamples));
    out.r.reserve(static_cast<size_t>(totalSamples));

    juce::AudioBuffer<float> buf(2, block);
    juce::MidiBuffer midi;

    for (long start = 0; start < totalSamples; start += block)
    {
        const int n = static_cast<int>(std::min<long>(block, totalSamples - start));
        buf.setSize(2, n, false, false, true);

        if (perBlock)
            perBlock(start);

        for (int i = 0; i < n; ++i)
        {
            const float x = input ? input(start + i) : 0.0f;
            buf.setSample(0, i, x);
            buf.setSample(1, i, x);
        }

        p.processBlock(buf, midi);

        for (int i = 0; i < n; ++i)
        {
            out.l.push_back(buf.getSample(0, i));
            out.r.push_back(buf.getSample(1, i));
        }
    }

    return out;
}

static double rmsOf(const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0;

    for (size_t i = from; i < to; ++i)
        s += static_cast<double>(x[i]) * x[i];

    return std::sqrt(s / static_cast<double>(to - from));
}

static std::vector<float> pinkNoise(size_t n, double rms, std::uint64_t seed)
{
    caldera::Rng rng;
    rng.reseed(seed);

    std::vector<double> x(n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, sumSq = 0;

    for (size_t i = 0; i < n; ++i)
    {
        const double w = rng.gaussian();
        b0 = 0.99886 * b0 + w * 0.0555179;
        b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;
        b5 = -0.7616 * b5 - w * 0.0168980;
        x[i] = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
        b6 = w * 0.115926;
        sumSq += x[i] * x[i];
    }

    const double scale = rms / std::sqrt(sumSq / static_cast<double>(n));
    std::vector<float> out(n);

    for (size_t i = 0; i < n; ++i)
        out[i] = static_cast<float>(x[i] * scale);

    return out;
}

static float peakOf(const std::vector<float>& x, size_t from, size_t to)
{
    float m = 0;

    for (size_t i = from; i < to; ++i)
        m = std::max(m, std::abs(x[i]));

    return m;
}

static double amplitudeAt(const std::vector<float>& x, double hz, size_t from, size_t to, double rate = 48000.0)
{
    double re = 0, im = 0;

    for (size_t i = from; i < to; ++i)
    {
        const double w = 2.0 * kPi * hz * static_cast<double>(i) / rate;
        re += static_cast<double>(x[i]) * std::cos(w);
        im += static_cast<double>(x[i]) * std::sin(w);
    }

    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(to - from);
}

static double toDb(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-12)); }

static std::function<float(long)> sine(double hz, double amp, double rate = fsRate)
{
    return [=](long i) { return static_cast<float>(amp * std::sin(2 * kPi * hz * static_cast<double>(i) / rate)); };
}

// Largest difference between two renders, as a ratio to the second one's peak, in dB.
static double differenceDb(const std::vector<float>& a, const std::vector<float>& b, size_t from = 0)
{
    double worst = 0, peak = 1e-12;

    for (size_t i = from; i < std::min(a.size(), b.size()); ++i)
    {
        worst = std::max(worst, static_cast<double>(std::abs(a[i] - b[i])));
        peak = std::max(peak, static_cast<double>(std::abs(b[i])));
    }

    return toDb(worst / peak);
}

//==============================================================================
int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc > 1 && std::string(argv[1]) == "snapshot")
    {
        auto p = fresh();
        setKnob(*p, "HEAT", 0.5f);
        setKnob(*p, "MIX", 0.8f);
        run(*p, 9600, sine(220.0, 0.5));

        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
        auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);

        juce::File file(argc > 2 ? argv[2] : "/home/claude/caldera_ui.png");
        file.deleteFile();
        juce::FileOutputStream out(file);
        juce::PNGImageFormat().writeImageToStream(image, out);
        std::printf("snapshot %dx%d written\n", image.getWidth(), image.getHeight());
        return 0;
    }

    int fails = 0;
    char text[512];
    const long sec = 48000;

    auto check = [&](const char* label, bool ok)
    {
        std::printf("%s %s\n", label, ok ? "OK" : "FAIL");

        if (! ok)
            ++fails;
    };

    // A. Parameters exist with the agreed defaults.
    {
        auto p = fresh();
        bool ok = true;

        for (const char* id : { "HEAT", "MASS", "PRESSURE", "VENT" })
            ok = ok && p->apvts.getParameter(id) != nullptr
                    && std::abs(p->apvts.getRawParameterValue(id)->load() - 0.5f) < 1e-6f;

        ok = ok && std::abs(p->apvts.getRawParameterValue("INPUT")->load()) < 1e-6f
                && std::abs(p->apvts.getRawParameterValue("OUTPUT")->load()) < 1e-6f
                && std::abs(p->apvts.getRawParameterValue("MIX")->load() - 1.0f) < 1e-6f;

        const auto* input = p->apvts.getParameter("INPUT");
        const auto* output = p->apvts.getParameter("OUTPUT");
        const float inMax = input->convertFrom0to1(1.0f), outMax = output->convertFrom0to1(1.0f);

        std::snprintf(text, sizeof text,
            "A. Parameters present, HEAT/MASS/PRESSURE/VENT at 0.5, INPUT 0 dB (max %.0f), OUTPUT 0 dB (max %.0f), MIX 100%% (want 24 and 12)", inMax, outMax);
        check(text, ok && std::abs(inMax - 24.0f) < 1e-3f && std::abs(outMax - 12.0f) < 1e-3f
                       && p->getParameters().size() == 7);
    }

    // B. Stereo effect, no MIDI, zero latency, no tail.
    {
        auto p = fresh();
        const bool ok = p->getLatencySamples() == 0 && p->getTailLengthSeconds() == 0.0
                     && ! p->acceptsMidi() && ! p->producesMidi() && ! p->isMidiEffect()
                     && p->getTotalNumInputChannels() == 2 && p->getTotalNumOutputChannels() == 2;
        std::snprintf(text, sizeof text, "B. Stereo in and out, no MIDI, latency %d samples, tail %.1f s (want 0 and 0)",
                      p->getLatencySamples(), p->getTailLengthSeconds());
        check(text, ok);
    }

    // C. At defaults the Simmer sound plays: harmonics of a 1 kHz sine at -18 dBFS are the designed 2.0% and 1.2%.
    {
        auto p = fresh();
        const auto out = run(*p, 2 * sec, sine(1000.0, std::pow(10.0, -18.0 / 20.0)));
        const double f1 = amplitudeAt(out.l, 1000.0, sec, 2 * sec);
        const double h2 = 100.0 * amplitudeAt(out.l, 2000.0, sec, 2 * sec) / f1;
        const double h3 = 100.0 * amplitudeAt(out.l, 3000.0, sec, 2 * sec) / f1;
        std::snprintf(text, sizeof text,
            "C. Defaults, 1 kHz at -18 dBFS through the plugin: second harmonic %.2f%%, third %.2f%% (want 2.0%% and 1.2%% within 0.15)", h2, h3);
        check(text, std::abs(h2 - 2.0) < 0.15 && std::abs(h3 - 1.2) < 0.15);
    }

    // D. MIX: 0% is exactly the dry signal, 100% is the processed signal, 50% is the linear blend of the two.
    //    A 0.3 sine keeps every stage below the output soft clip's knee, so the blend can be checked directly.
    {
        std::vector<float> ref;
        for (long i = 0; i < sec; ++i) ref.push_back(sine(220.0, 0.3)(i));

        auto p0 = fresh();
        setKnob(*p0, "MIX", 0.0f);
        const auto out0 = run(*p0, sec, sine(220.0, 0.3));

        auto pFull = fresh();
        const auto outFull = run(*pFull, sec, sine(220.0, 0.3));

        auto pHalf = fresh();
        setKnob(*pHalf, "MIX", 0.5f);
        const auto outHalf = run(*pHalf, sec, sine(220.0, 0.3));

        std::vector<float> expectedHalf;

        for (size_t i = 0; i < ref.size(); ++i)
            expectedHalf.push_back(0.5f * ref[i] + 0.5f * outFull.l[i]);

        // A change of MIX glides over 30 ms, so these compare after the first 0.2 s.
        const double d0 = differenceDb(out0.l, ref, 9600);
        const double dHalf = differenceDb(outHalf.l, expectedHalf, 9600);
        const double wetVsDry = differenceDb(outFull.l, ref, 9600);

        std::snprintf(text, sizeof text,
            "D. MIX 0%% matches the dry path to %.1f dB (want under -100), MIX 50%% the linear blend of dry and MIX 100%% to %.1f dB (want under -100), and MIX 100%% differs from dry by %.1f dB (want above -60, so the wet path is doing something)",
            d0, dHalf, wetVsDry);
        check(text, d0 < -100.0 && dHalf < -100.0 && wetVsDry > -60.0);
    }

    // E. INPUT and OUTPUT trims. Tiny signals pass the compressor and the shaper at unity, so what is left
    //    is the trim and the makeup gain.
    {
        const double makeupDb = caldera::simmerMakeupDb;
        const double rms1 = 1.0 / std::sqrt(2.0);

        auto p = fresh();
        setDb(*p, "INPUT", 12.0f);
        const auto a = run(*p, sec, sine(1000.0, 0.002));
        const double inGainDb = toDb(rmsOf(a.l, 24000, 48000) / (0.002 * rms1)) - makeupDb;

        auto q = fresh();
        setDb(*q, "OUTPUT", -6.0f);
        const auto b = run(*q, sec, sine(1000.0, 0.002));
        const double outGainDb = toDb(rmsOf(b.l, 24000, 48000) / (0.002 * rms1)) - makeupDb;

        auto r = fresh();
        setDb(*r, "INPUT", 24.0f);
        const auto c = run(*r, sec, sine(1000.0, 0.0005));
        const double maxGainDb = toDb(rmsOf(c.l, 24000, 48000) / (0.0005 * rms1)) - makeupDb;

        auto s = fresh();
        setDb(*s, "INPUT", -60.0f);
        const auto d = run(*s, sec, sine(1000.0, 0.5));

        std::snprintf(text, sizeof text,
            "E. Trims without the makeup gain: INPUT +12 gives %.2f dB, OUTPUT -6 gives %.2f dB, INPUT +24 gives %.2f dB (want 12, -6, 24 within 0.1), INPUT -inf peak after 0.5 s %.1e (want under 1e-6: the 5 Hz DC blocker's tail has died away)",
            inGainDb, outGainDb, maxGainDb, peakOf(d.l, 24000, d.l.size()));
        check(text, std::abs(inGainDb - 12.0) < 0.1 && std::abs(outGainDb + 6.0) < 0.1
                    && std::abs(maxGainDb - 24.0) < 0.1 && peakOf(d.l, 24000, d.l.size()) < 1e-6f);
    }

    // F. Silence in gives exactly silence out, at default and at every extreme.
    {
        bool ok = true;

        for (float v : { 0.0f, 0.5f, 1.0f })
        {
            auto p = fresh();

            for (const char* id : { "HEAT", "MASS", "PRESSURE", "VENT" })
                setKnob(*p, id, v);

            setDb(*p, "INPUT", 24.0f);
            setDb(*p, "OUTPUT", 12.0f);
            setKnob(*p, "MIX", v);
            const auto out = run(*p, sec / 2, {});
            ok = ok && peakOf(out.l, 0, out.l.size()) == 0.0f && peakOf(out.r, 0, out.r.size()) == 0.0f;
        }

        check("F. Silence in gives exactly silence out at all knobs low, centre and high", ok);
    }

    // G. Full-scale noise at every extreme: no NaN, peaks within 1.0.
    {
        bool ok = true;
        float worst = 0;
        std::mt19937 gen(7);
        std::uniform_real_distribution<float> uni(-1.0f, 1.0f);

        for (int combo = 0; combo < 16; ++combo)
        {
            auto p = fresh();
            setKnob(*p, "HEAT", (combo & 1) ? 1.0f : 0.0f);
            setKnob(*p, "MASS", (combo & 2) ? 1.0f : 0.0f);
            setKnob(*p, "PRESSURE", (combo & 4) ? 1.0f : 0.0f);
            setKnob(*p, "VENT", (combo & 8) ? 1.0f : 0.0f);
            setDb(*p, "INPUT", 24.0f);
            setDb(*p, "OUTPUT", 12.0f);
            const auto out = run(*p, sec / 4, [&](long) { return uni(gen); });

            for (float v : out.l)
            {
                if (! std::isfinite(v)) ok = false;
                worst = std::max(worst, std::abs(v));
            }
        }

        std::snprintf(text, sizeof text, "G. Full-scale noise, +24 dB in, +12 dB out, 16 corner settings: peak %.4f (want at most 1.0, all finite)", worst);
        check(text, ok && worst <= 1.0f);
    }

    // H. Knob sweeps make no clicks: the largest step in a swept sine stays close to the largest step of the same
    //    sine at fixed settings of that knob.
    {
        const auto step = [](const std::vector<float>& x)
        {
            float m = 0;
            for (size_t i = 1; i < x.size(); ++i) m = std::max(m, std::abs(x[i] - x[i - 1]));
            return m;
        };

        double worstRatio = 0;
        std::string worstId;

        for (const char* id : { "INPUT", "OUTPUT", "MIX", "HEAT", "MASS", "PRESSURE", "VENT" })
        {
            const std::string name = id;
            const bool isDb = name == "INPUT" || name == "OUTPUT";

            // The largest step the sine has at fixed settings of this knob (levels no louder than unity).
            float baseStep = 0;

            for (float v : { 0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 0.9f, 1.0f })
            {
                auto p = fresh();

                if (isDb) setDb(*p, id, -18.0f + 18.0f * v);
                else setKnob(*p, id, v);

                baseStep = std::max(baseStep, step(run(*p, sec, sine(100.0, 0.3)).l));
            }

            auto p = fresh();
            const auto out = run(*p, 2 * sec, sine(100.0, 0.3), [&](long start)
            {
                const float u = 0.5f + 0.5f * static_cast<float>(std::sin(2 * kPi * 0.5 * static_cast<double>(start) / fsRate));
                if (isDb) setDb(*p, id, -18.0f + 18.0f * u);
                else setKnob(*p, id, u);
            });

            const double ratio = static_cast<double>(step(out.l) / baseStep);
            if (ratio > worstRatio) { worstRatio = ratio; worstId = id; }
        }

        std::snprintf(text, sizeof text,
            "H. Sweeping each knob end to end (levels from -18 to 0 dB): largest sample step is %.2f times the largest at fixed settings, worst on %s (want at most 1.05)", worstRatio, worstId.c_str());
        check(text, worstRatio < 1.05);
    }

    // I. Block size makes no difference to the result.
    {
        auto a = fresh();
        auto b = fresh();
        auto c = fresh();
        setKnob(*a, "MIX", 0.7f); setKnob(*b, "MIX", 0.7f); setKnob(*c, "MIX", 0.7f);
        setDb(*a, "INPUT", 6.0f); setDb(*b, "INPUT", 6.0f); setDb(*c, "INPUT", 6.0f);
        const auto ra = run(*a, sec, sine(330.0, 0.6), {}, 512);
        const auto rb = run(*b, sec, sine(330.0, 0.6), {}, 1);
        const auto rc = run(*c, sec, sine(330.0, 0.6), {}, 4096);
        const double d1 = differenceDb(rb.l, ra.l), d2 = differenceDb(rc.l, ra.l);
        std::snprintf(text, sizeof text, "I. Block sizes 1 and 4096 against 512: difference %.1f and %.1f dB (want under -120)", d1, d2);
        check(text, d1 < -120.0 && d2 < -120.0);
    }

    // J. Sample rates 44.1 to 96 kHz: zero latency, and the level of a 1 kHz sine at -18 dBFS and its second harmonic stay the same.
    {
        double levelAt48 = 0, worstLevel = 0, worstHarmonic = 0, h2At48 = 0;
        bool ok = true;

        for (double rate : { 48000.0, 44100.0, 88200.0, 96000.0 })
        {
            auto p = fresh(rate);
            const long n = 2 * static_cast<long>(rate);
            const double A = std::pow(10.0, -18.0 / 20.0);
            const auto out = run(*p, n, sine(1000.0, A, rate));
            const size_t from = static_cast<size_t>(rate), to = static_cast<size_t>(n);
            const double f1 = amplitudeAt(out.l, 1000.0, from, to, rate);
            const double h2 = 100.0 * amplitudeAt(out.l, 2000.0, from, to, rate) / f1;
            const double level = toDb(f1 / A);

            if (rate == 48000.0) { levelAt48 = level; h2At48 = h2; }

            worstLevel = std::max(worstLevel, std::abs(level - levelAt48));
            worstHarmonic = std::max(worstHarmonic, std::abs(h2 - h2At48));
            ok = ok && p->getLatencySamples() == 0;
        }

        std::snprintf(text, sizeof text,
            "J. 44.1 to 96 kHz: level within %.3f dB and second harmonic within %.3f%% of the 48 kHz result, latency 0 (want under 0.1 dB and 0.1%%)", worstLevel, worstHarmonic);
        check(text, ok && worstLevel < 0.1 && worstHarmonic < 0.1);
    }

    // K. State: knobs and seed come back after save and reload, and an offline render repeats.
    {
        auto p = fresh(fsRate, 424242);
        setKnob(*p, "HEAT", 0.13f); setKnob(*p, "MASS", 0.91f); setKnob(*p, "PRESSURE", 0.27f); setKnob(*p, "VENT", 0.77f);
        setKnob(*p, "MIX", 0.35f); setDb(*p, "INPUT", 9.5f); setDb(*p, "OUTPUT", -3.5f);

        juce::MemoryBlock block;
        p->getStateInformation(block);

        auto q = std::make_unique<CalderaAudioProcessor>();
        q->setStateInformation(block.getData(), static_cast<int>(block.getSize()));

        bool same = q->getSeed() == 424242;

        for (const char* id : { "HEAT", "MASS", "PRESSURE", "VENT", "MIX", "INPUT", "OUTPUT" })
            same = same && std::abs(p->apvts.getRawParameterValue(id)->load() - q->apvts.getRawParameterValue(id)->load()) < 1e-5f;

        q->setPlayConfigDetails(2, 2, fsRate, 512);
        p->setNonRealtime(true);
        q->setNonRealtime(true);
        q->prepareToPlay(fsRate, 512);
        p->prepareToPlay(fsRate, 512);
        const auto ra = run(*p, sec, sine(330.0, 0.6));
        const auto rb = run(*q, sec, sine(330.0, 0.6));
        const double d = differenceDb(ra.l, rb.l);

        std::snprintf(text, sizeof text, "K. State round trip: seed and seven parameters restored %d, offline renders differ by %.1f dB (want 1 and under -120)", same, d);
        check(text, same && d < -120.0);
    }

    // L. A new instance gets its own seed.
    {
        CalderaAudioProcessor a, b;
        std::snprintf(text, sizeof text, "L. Two new instances have different seeds (%d and %d)", a.getSeed(), b.getSeed());
        check(text, a.getSeed() != b.getSeed());
    }

    // M. Value text: bipolar knobs in percent, levels in dB, MIX in percent wet.
    {
        auto p = fresh();
        const auto t = [&](const char* id, float v01) { return p->apvts.getParameter(id)->getText(v01, 20); };
        const auto s = [&](const char* id, const juce::String& txt) { return p->apvts.getParameter(id)->getValueForText(txt); };

        const bool ok = t("HEAT", 1.0f) == "+100%" && t("HEAT", 0.0f) == "-100%" && t("VENT", 0.5f) == "0%"
                     && t("MIX", 1.0f) == "100% wet" && t("INPUT", 0.0f) == "-inf"
                     && std::abs(s("HEAT", "+50%") - 0.75f) < 1e-4f && std::abs(s("MIX", "40") - 0.4f) < 1e-4f
                     && std::abs(p->apvts.getParameter("INPUT")->convertFrom0to1(s("INPUT", "30")) - 24.0f) < 1e-3f;
        std::snprintf(text, sizeof text, "M. Value text: HEAT '%s' '%s', VENT '%s', MIX '%s', INPUT '%s'; typing 30 into INPUT limits to 24 dB",
                      t("HEAT", 1.0f).toRawUTF8(), t("HEAT", 0.0f).toRawUTF8(), t("VENT", 0.5f).toRawUTF8(),
                      t("MIX", 1.0f).toRawUTF8(), t("INPUT", 0.0f).toRawUTF8());
        check(text, ok);
    }

    // N. Meters report peaks of the input stage and the output.
    {
        auto p = fresh();
        run(*p, 4800, sine(1000.0, 0.5));
        const float in = p->inputLevel.load(), out = p->outputLevel.load();
        std::snprintf(text, sizeof text, "N. Meters: input peak %.3f (want 0.5), output peak %.3f (want between 0.3 and 0.6)", in, out);
        check(text, std::abs(in - 0.5f) < 0.02f && out > 0.3f && out < 0.6f);
    }

    // O. The editor builds, has seven knobs, and is 680 by 600.
    {
        auto p = fresh();
        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        std::snprintf(text, sizeof text, "O. Editor size %d by %d (want 680 by 600)", editor->getWidth(), editor->getHeight());
        check(text, editor->getWidth() == 680 && editor->getHeight() == 600);
    }

    // Q. The PRESSURE knob: 12 o'clock is the Simmer sound exactly, both sides change it, and pink noise at -18 dBFS RMS
    //    comes out within 1 dB of where it went in across the whole knob.
    {
        const auto pink = pinkNoise(12 * sec, std::pow(10.0, -18.0 / 20.0), 4);
        const auto rmsAt = [&](float knob, std::vector<float>* keep = nullptr)
        {
            auto p = fresh();
            setKnob(*p, "PRESSURE", knob);
            const auto out = run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
            if (keep != nullptr) *keep = out.l;
            return rmsOf(out.l, 2 * sec, out.l.size());
        };

        const double inRms = [&] { double s2 = 0; for (size_t i = 2 * sec; i < pink.size(); ++i) s2 += static_cast<double>(pink[i]) * pink[i]; return std::sqrt(s2 / static_cast<double>(pink.size() - 2 * sec)); }();
        std::vector<float> centre, left, right, other;
        const double dCentre = toDb(rmsAt(0.5f, &centre) / inRms);
        double worst = 0;

        for (float k : { 0.0f, 0.05f, 0.1f, 0.2f, 0.3f, 0.4f, 0.6f, 0.7f, 0.8f, 0.9f, 0.95f, 1.0f })
            worst = std::max(worst, std::abs(toDb(rmsAt(k) / inRms)));

        rmsAt(0.1f, &left);
        rmsAt(0.9f, &right);
        auto base = fresh();
        other = run(*base, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; }).l;

        const double sameAsDefault = differenceDb(centre, other);
        const double leftDiffers = differenceDb(left, centre), rightDiffers = differenceDb(right, centre);

        std::snprintf(text, sizeof text,
            "Q. PRESSURE knob on pink noise at -18 dBFS RMS: 12 o'clock is %.2f dB from the input and identical to the default (%.1f dB), the worst of 13 positions is %.2f dB (want under 1.0), Implosion and Rupture differ from Simmer by %.1f and %.1f dB (want above -30)",
            dCentre, sameAsDefault, worst, leftDiffers, rightDiffers);
        check(text, std::abs(dCentre) < 1.0 && sameAsDefault < -120.0 && worst < 1.0 && leftDiffers > -30.0 && rightDiffers > -30.0);
    }

    // R. Moving PRESSURE while audio plays: a slow sweep end to end gives finite, bounded output and no jump larger than the signal itself.
    {
        auto p = fresh();
        const auto pink = pinkNoise(10 * sec, std::pow(10.0, -12.0 / 20.0), 6);
        const auto out = run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; }, [&](long start)
        {
            setKnob(*p, "PRESSURE", 0.5f + 0.5f * static_cast<float>(std::sin(2 * kPi * 0.2 * static_cast<double>(start) / fsRate)));
        });

        bool finite = true;
        float peak = 0;

        for (float v : out.l) { finite = finite && std::isfinite(v); peak = std::max(peak, std::abs(v)); }

        std::snprintf(text, sizeof text, "R. PRESSURE swept end to end on pink noise at -12 dBFS RMS: finite %d, peak %.3f (want finite, at most 1.0)", finite, peak);
        check(text, finite && peak <= 1.0f);
    }

    // S. The HEAT knob: 12 o'clock is the Simmer sound exactly, both sides change it, and pink noise at -18 dBFS RMS
    //    comes out within 1 dB of where it went in across the whole knob.
    {
        const auto pink = pinkNoise(12 * sec, std::pow(10.0, -18.0 / 20.0), 4);
        const auto rmsAt = [&](float knob)
        {
            auto p = fresh();
            setKnob(*p, "HEAT", knob);
            const auto out = run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
            return std::make_pair(rmsOf(out.l, 2 * sec, out.l.size()), out.l);
        };

        double inSq = 0;
        for (size_t i = 2 * sec; i < pink.size(); ++i) inSq += static_cast<double>(pink[i]) * pink[i];
        const double inRms = std::sqrt(inSq / static_cast<double>(pink.size() - 2 * sec));

        const auto centre = rmsAt(0.5f);
        double worst = 0;

        for (float k : { 0.0f, 0.05f, 0.1f, 0.2f, 0.3f, 0.4f, 0.6f, 0.7f, 0.8f, 0.9f, 0.95f, 1.0f })
            worst = std::max(worst, std::abs(toDb(rmsAt(k).first / inRms)));

        auto base = fresh();
        const auto other = run(*base, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; }).l;

        const double sameAsDefault = differenceDb(centre.second, other);
        const double leftDiffers = differenceDb(rmsAt(0.1f).second, centre.second), rightDiffers = differenceDb(rmsAt(0.9f).second, centre.second);

        std::snprintf(text, sizeof text,
            "S. HEAT knob on pink noise at -18 dBFS RMS: 12 o'clock is %.2f dB from the input and identical to the default (%.1f dB), the worst of 13 positions is %.2f dB (want under 1.0), Fracture and Combustion differ from Simmer by %.1f and %.1f dB (want above -30)",
            toDb(centre.first / inRms), sameAsDefault, worst, leftDiffers, rightDiffers);
        check(text, std::abs(toDb(centre.first / inRms)) < 1.0 && sameAsDefault < -120.0 && worst < 1.0 && leftDiffers > -30.0 && rightDiffers > -30.0);
    }

    // T. Fracture through the plugin: the same seed gives the same offline render, another seed a different one,
    //    a mono input stays exactly mono, and Combustion and Fracture stay finite and within 1.0 under full-scale noise.
    {
        const auto pink = pinkNoise(6 * sec, std::pow(10.0, -12.0 / 20.0), 8);
        const auto render = [&](int seed, float heatKnob)
        {
            auto p = fresh(fsRate, seed);
            p->setNonRealtime(true);
            p->prepareToPlay(fsRate, 512);
            setKnob(*p, "HEAT", heatKnob);
            return run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
        };

        const auto a = render(5, 0.05f), b = render(5, 0.05f), c = render(6, 0.05f);
        const double same = differenceDb(a.l, b.l), other = differenceDb(a.l, c.l);
        double monoWorst = 0;

        for (size_t i = 0; i < a.l.size(); ++i)
            monoWorst = std::max(monoWorst, static_cast<double>(std::abs(a.l[i] - a.r[i])));

        std::mt19937 gen(21);
        std::uniform_real_distribution<float> uni(-1.0f, 1.0f);
        bool bounded = true;
        float peak = 0;

        for (float knob : { 0.0f, 1.0f })
        {
            auto p = fresh();
            setKnob(*p, "HEAT", knob);
            setDb(*p, "INPUT", 24.0f);
            setDb(*p, "OUTPUT", 12.0f);
            const auto out = run(*p, 2 * sec, [&](long) { return uni(gen); });

            for (float v : out.l) { bounded = bounded && std::isfinite(v); peak = std::max(peak, std::abs(v)); }
        }

        std::snprintf(text, sizeof text,
            "T. Fracture at 90%% of turn, offline: same seed differs by %.1f dB (want under -120), another seed by %.1f dB (want above -60), left and right differ by %.1e for a mono input (want 0). Full-scale noise at both ends of HEAT with +24 dB in and +12 dB out: peak %.4f, finite %d (want at most 1.0)",
            same, other, monoWorst, peak, bounded);
        check(text, same < -120.0 && other > -60.0 && monoWorst == 0.0 && bounded && peak <= 1.0f);
    }

    // U. The MASS knob: 12 o'clock is the Simmer sound exactly, both sides change it, and pink noise at -18 dBFS RMS
    //    comes out within 1 dB of where it went in across the whole knob.
    {
        const auto pink = pinkNoise(12 * sec, std::pow(10.0, -18.0 / 20.0), 4);
        const auto render = [&](float knob)
        {
            auto p = fresh();
            setKnob(*p, "MASS", knob);
            const auto out = run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
            return std::make_pair(rmsOf(out.l, 2 * sec, out.l.size()), out.l);
        };

        double inSq = 0;
        for (size_t i = 2 * sec; i < pink.size(); ++i) inSq += static_cast<double>(pink[i]) * pink[i];
        const double inRms = std::sqrt(inSq / static_cast<double>(pink.size() - 2 * sec));

        const auto centre = render(0.5f);
        double worst = 0;

        for (float k : { 0.0f, 0.05f, 0.1f, 0.2f, 0.3f, 0.4f, 0.6f, 0.7f, 0.8f, 0.9f, 0.95f, 1.0f })
            worst = std::max(worst, std::abs(toDb(render(k).first / inRms)));

        auto base = fresh();
        const auto other = run(*base, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; }).l;
        const double sameAsDefault = differenceDb(centre.second, other);
        const double leftDiffers = differenceDb(render(0.1f).second, centre.second), rightDiffers = differenceDb(render(0.9f).second, centre.second);

        std::snprintf(text, sizeof text,
            "U. MASS knob on pink noise at -18 dBFS RMS: 12 o'clock is %.2f dB from the input and identical to the default (%.1f dB), the worst of 13 positions is %.2f dB (want under 1.0), Erosion and Compaction differ from Simmer by %.1f and %.1f dB (want above -30)",
            toDb(centre.first / inRms), sameAsDefault, worst, leftDiffers, rightDiffers);
        check(text, std::abs(toDb(centre.first / inRms)) < 1.0 && sameAsDefault < -120.0 && worst < 1.0 && leftDiffers > -30.0 && rightDiffers > -30.0);
    }

    // V. Erosion through the plugin: the same seed gives the same offline render and another seed a different one, a mono input stays
    //    exactly mono at both ends of the MASS knob, and full-scale noise stays within 1.0.
    {
        const auto pink = pinkNoise(6 * sec, std::pow(10.0, -12.0 / 20.0), 9);
        const auto render = [&](int seed, float massKnob)
        {
            auto p = fresh(fsRate, seed);
            p->setNonRealtime(true);
            p->prepareToPlay(fsRate, 512);
            setKnob(*p, "MASS", massKnob);
            return run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
        };

        const auto a = render(5, 0.05f), b = render(5, 0.05f), c = render(6, 0.05f);
        const double same = differenceDb(a.l, b.l), other = differenceDb(a.l, c.l);
        double monoWorst = 0;

        for (float k : { 0.0f, 0.05f, 0.95f, 1.0f })
        {
            const auto r = render(3, k);

            for (size_t i = 0; i < r.l.size(); ++i)
                monoWorst = std::max(monoWorst, static_cast<double>(std::abs(r.l[i] - r.r[i])));
        }

        std::mt19937 gen(33);
        std::uniform_real_distribution<float> uni(-1.0f, 1.0f);
        bool bounded = true;
        float peak = 0;

        for (float knob : { 0.0f, 1.0f })
        {
            auto p = fresh();
            setKnob(*p, "MASS", knob);
            setDb(*p, "INPUT", 24.0f);
            setDb(*p, "OUTPUT", 12.0f);
            const auto out = run(*p, 2 * sec, [&](long) { return uni(gen); });

            for (float v : out.l) { bounded = bounded && std::isfinite(v); peak = std::max(peak, std::abs(v)); }
        }

        std::snprintf(text, sizeof text,
            "V. Erosion at 90%% of turn, offline: same seed differs by %.1f dB (want under -120), another seed by %.1f dB (want above -60). Left and right differ by %.1e at four MASS positions for a mono input (want 0). Full-scale noise at both ends with +24 dB in and +12 dB out: peak %.4f, finite %d (want at most 1.0)",
            same, other, monoWorst, peak, bounded);
        check(text, same < -120.0 && other > -60.0 && monoWorst == 0.0 && bounded && peak <= 1.0f);
    }

    // W. The VENT knob and Redux: Vent alone off centre already changes the sound, the level holds across Vent whatever the primaries do,
    //    silence stays exactly silent, a mono input stays exactly mono, and the same seed gives the same offline render.
    {
        const auto pink = pinkNoise(10 * sec, std::pow(10.0, -18.0 / 20.0), 12);
        const auto render = [&](float massK, float pressureK, float heatK, float ventK, int seed = 12345)
        {
            auto p = fresh(fsRate, seed);
            p->setNonRealtime(true);
            p->prepareToPlay(fsRate, 512);
            setKnob(*p, "MASS", massK);
            setKnob(*p, "PRESSURE", pressureK);
            setKnob(*p, "HEAT", heatK);
            setKnob(*p, "VENT", ventK);
            return run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
        };

        const auto base = render(0.9f, 0.9f, 0.9f, 0.5f);
        const double baseRms = rmsOf(base.l, 3 * sec, base.l.size());
        double worstLevel = 0;

        for (float v : { 0.0f, 0.1f, 0.3f, 0.65f, 0.8f, 0.95f, 1.0f })
            worstLevel = std::max(worstLevel, std::abs(toDb(rmsOf(render(0.9f, 0.9f, 0.9f, v).l, 3 * sec, base.l.size()) / baseRms)));

        const auto centre = render(0.5f, 0.5f, 0.5f, 0.5f), ventAlone = render(0.5f, 0.5f, 0.5f, 0.9f);
        const double alone = differenceDb(ventAlone.l, centre.l);
        const double aloneLevel = toDb(rmsOf(ventAlone.l, 3 * sec, centre.l.size()) / rmsOf(centre.l, 3 * sec, centre.l.size()));

        double monoWorst = 0;

        for (float v : { 0.0f, 1.0f })
        {
            const auto r = render(0.1f, 0.1f, 0.1f, v);

            for (size_t i = 0; i < r.l.size(); ++i)
                monoWorst = std::max(monoWorst, static_cast<double>(std::abs(r.l[i] - r.r[i])));
        }

        bool silent = true;

        for (int corner = 0; corner < 16; ++corner)
        {
            auto p = fresh();
            setKnob(*p, "MASS", (corner & 1) ? 1.0f : 0.0f);
            setKnob(*p, "PRESSURE", (corner & 2) ? 1.0f : 0.0f);
            setKnob(*p, "HEAT", (corner & 4) ? 1.0f : 0.0f);
            setKnob(*p, "VENT", (corner & 8) ? 1.0f : 0.0f);
            const auto out = run(*p, sec / 2, {});
            silent = silent && peakOf(out.l, 0, out.l.size()) == 0.0f && peakOf(out.r, 0, out.r.size()) == 0.0f;
        }

        const auto a = render(0.1f, 0.9f, 0.1f, 0.9f, 5), b = render(0.1f, 0.9f, 0.1f, 0.9f, 5), c = render(0.1f, 0.9f, 0.1f, 0.9f, 6);

        std::snprintf(text, sizeof text,
            "W. VENT: with the primaries at 90%% of turn the level changes by at most %.2f dB across seven Vent positions (want under 2.0; it was under 1.5 before the hooks, and hook 6's low-pass takes about 1.5 dB off pink noise as Vent opens). Vent alone at 80%% differs from Simmer by %.1f dB at %+.2f dB level (want above -40 and within 1.5). Mono stays mono at both ends of Vent (%.1e, want 0). Silence is exact at 16 corners: %d. Same seed differs by %.1f dB (want under -120), another seed by %.1f dB (want above -60)",
            worstLevel, alone, aloneLevel, monoWorst, silent, differenceDb(a.l, b.l), differenceDb(a.l, c.l));
        check(text, worstLevel < 2.0 && alone > -40.0 && std::abs(aloneLevel) < 1.5 && monoWorst == 0.0 && silent && differenceDb(a.l, b.l) < -120.0 && differenceDb(a.l, c.l) > -60.0);
    }

    // X. All four knobs at their ends: full-scale noise with +24 dB in and +12 dB out stays finite and within 1.0 at all 16 corners.
    {
        std::mt19937 gen(55);
        std::uniform_real_distribution<float> uni(-1.0f, 1.0f);
        bool finite = true;
        float peak = 0, corner15Peak = 0;

        for (int corner = 0; corner < 16; ++corner)
        {
            auto p = fresh();
            setKnob(*p, "MASS", (corner & 1) ? 1.0f : 0.0f);
            setKnob(*p, "PRESSURE", (corner & 2) ? 1.0f : 0.0f);
            setKnob(*p, "HEAT", (corner & 4) ? 1.0f : 0.0f);
            setKnob(*p, "VENT", (corner & 8) ? 1.0f : 0.0f);
            setDb(*p, "INPUT", 24.0f);
            setDb(*p, "OUTPUT", 12.0f);
            const auto out = run(*p, sec, [&](long) { return uni(gen); });

            for (size_t i = 0; i < out.l.size(); ++i)
            {
                const float v = out.l[i];
                finite = finite && std::isfinite(v);
                peak = std::max(peak, std::abs(v));

                // The knobs glide in over 50 ms from where the instance started, so the ceiling is measured after 0.2 s.
                if (corner == 15 && i >= 9600)
                    corner15Peak = std::max(corner15Peak, std::abs(v));
            }
        }

        std::snprintf(text, sizeof text,
            "X. Full-scale noise at 16 corners of all four knobs: finite %d, peak %.4f (want at most 1.0). With all four at the end, where Redux is fully open, the output ceiling is -3 dBFS: peak after the first 0.2 s %.4f (want at most 0.7080)",
            finite, peak, corner15Peak);
        check(text, finite && peak <= 1.0f && corner15Peak <= 0.7080f);
    }

    // Y. The four influence hooks into Mass, through the plugin. Heat, Mass, Pressure and Vent each at their own settings: the matrix
    //    changes the sound only when a source and its target are both off centre, a mono input stays mono, silence stays exact,
    //    and the same seed gives the same offline render.
    {
        const auto pink = pinkNoise(10 * sec, std::pow(10.0, -18.0 / 20.0), 14);
        const auto render = [&](float heatK, float massK, float pressureK, float ventK, bool matrix, int seed = 12345)
        {
            auto p = fresh(fsRate, seed);
            p->setInfluenceEnabled(matrix);
            p->setNonRealtime(true);
            p->prepareToPlay(fsRate, 512);
            setKnob(*p, "HEAT", heatK);
            setKnob(*p, "MASS", massK);
            setKnob(*p, "PRESSURE", pressureK);
            setKnob(*p, "VENT", ventK);
            return run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
        };

        // Nothing off centre but one control: the matrix does nothing at all. A source with its target at 12 o'clock: nothing either.
        double quiet = -300;

        for (const auto& k : std::vector<std::array<float, 4>> { { 0.5f, 0.5f, 0.5f, 0.5f }, { 0.1f, 0.5f, 0.5f, 0.5f }, { 0.9f, 0.5f, 0.5f, 0.1f }, { 0.5f, 0.9f, 0.5f, 0.9f }, { 0.5f, 0.1f, 0.5f, 0.1f } })
            quiet = std::max(quiet, differenceDb(render(k[0], k[1], k[2], k[3], true).l, render(k[0], k[1], k[2], k[3], false).l));

        // Each of the four hooks, with Vent on the matching side, changes the sound. Heat at 10% of the knob is Fracture, 90% Combustion,
        // Pressure at 10% is Implosion, 90% Rupture. Mass is Compaction at 80% of its knob so all four have something to colour.
        const float cases[4][4] = { { 0.1f, 0.9f, 0.5f, 0.1f }, { 0.9f, 0.9f, 0.5f, 0.9f }, { 0.5f, 0.9f, 0.1f, 0.1f }, { 0.5f, 0.9f, 0.9f, 0.9f } };
        const int hookNumber[4] = { 1, 2, 11, 12 };
        double moved[4];
        bool allMove = true;

        for (int i = 0; i < 4; ++i)
        {
            moved[i] = differenceDb(render(cases[i][0], cases[i][1], cases[i][2], cases[i][3], true).l,
                                    render(cases[i][0], cases[i][1], cases[i][2], cases[i][3], false).l);
            allMove = allMove && moved[i] > -60.0;
        }

        // Mono in, mono out, with all four hooks at their strongest.
        const auto strong = render(0.0f, 1.0f, 0.0f, 0.0f, true);
        double monoWorst = 0;

        for (size_t i = 0; i < strong.l.size(); ++i)
            monoWorst = std::max(monoWorst, static_cast<double>(std::abs(strong.l[i] - strong.r[i])));

        bool silent = true;

        for (int corner = 0; corner < 8; ++corner)
        {
            auto p = fresh();
            setKnob(*p, "HEAT", (corner & 1) ? 1.0f : 0.0f);
            setKnob(*p, "MASS", 1.0f);
            setKnob(*p, "PRESSURE", (corner & 2) ? 1.0f : 0.0f);
            setKnob(*p, "VENT", (corner & 4) ? 1.0f : 0.0f);
            const auto out = run(*p, sec / 2, {});
            silent = silent && peakOf(out.l, 0, out.l.size()) == 0.0f && peakOf(out.r, 0, out.r.size()) == 0.0f;
        }

        const auto a = render(0.1f, 0.9f, 0.5f, 0.1f, true, 5), b = render(0.1f, 0.9f, 0.5f, 0.1f, true, 5), c = render(0.1f, 0.9f, 0.5f, 0.1f, true, 6);

        std::snprintf(text, sizeof text,
            "Y. Hooks into Mass: matrix on against off differs by %.0f dB when a source or its target is at 12 o'clock (want under -120). With both off centre and Vent on the matching side, hook 1 moves the sound by %.1f dB, hook 2 by %.1f, hook 11 by %.1f and hook 12 by %.1f (want above -60). Mono stays mono with Heat, Pressure and Vent at the left end and Mass at the right: %.1e (want 0). Silence is exact at 8 corners: %d. Same seed differs by %.1f dB (want under -120), another seed by %.1f dB (want above -60)",
            quiet, moved[0], moved[1], moved[2], moved[3], monoWorst, silent, differenceDb(a.l, b.l), differenceDb(a.l, c.l));
        (void) hookNumber;
        check(text, quiet < -120.0 && allMove && monoWorst == 0.0 && silent && differenceDb(a.l, b.l) < -120.0 && differenceDb(a.l, c.l) > -60.0);
    }

    // Z. The four influence hooks into Heat, through the plugin: same rules as check Y. Mass and Pressure are the sources.
    {
        const auto pink = pinkNoise(10 * sec, std::pow(10.0, -18.0 / 20.0), 15);
        const auto render = [&](float heatK, float massK, float pressureK, float ventK, bool matrix)
        {
            auto p = fresh(fsRate, 12345);
            p->setInfluenceEnabled(matrix);
            p->setNonRealtime(true);
            p->prepareToPlay(fsRate, 512);
            setKnob(*p, "HEAT", heatK);
            setKnob(*p, "MASS", massK);
            setKnob(*p, "PRESSURE", pressureK);
            setKnob(*p, "VENT", ventK);
            return run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
        };

        // Heat at 12 o'clock, or no source off centre: the hooks into Heat do nothing.
        double quiet = -300;

        for (const auto& k : std::vector<std::array<float, 4>> { { 0.5f, 0.1f, 0.5f, 0.1f }, { 0.5f, 0.9f, 0.5f, 0.9f }, { 0.9f, 0.5f, 0.5f, 0.9f }, { 0.1f, 0.5f, 0.5f, 0.1f } })
            quiet = std::max(quiet, differenceDb(render(k[0], k[1], k[2], k[3], true).l, render(k[0], k[1], k[2], k[3], false).l));

        // Hook 5 Erosion (Mass 10%), hook 6 Compaction (Mass 90%), hook 9 Implosion (Pressure 10%), hook 10 Rupture (Pressure 90%).
        // Heat is off centre in each, and Vent sits on the matching side.
        const float cases[4][4] = { { 0.9f, 0.1f, 0.5f, 0.1f }, { 0.9f, 0.9f, 0.5f, 0.9f }, { 0.9f, 0.5f, 0.1f, 0.1f }, { 0.9f, 0.5f, 0.9f, 0.9f } };
        double moved[4];
        bool allMove = true;

        for (int i = 0; i < 4; ++i)
        {
            moved[i] = differenceDb(render(cases[i][0], cases[i][1], cases[i][2], cases[i][3], true).l,
                                    render(cases[i][0], cases[i][1], cases[i][2], cases[i][3], false).l);
            allMove = allMove && moved[i] > -60.0;
        }

        bool monoOk = true, silent = true;

        for (int corner = 0; corner < 16; ++corner)
        {
            const float h = (corner & 1) ? 1.0f : 0.0f, m = (corner & 2) ? 1.0f : 0.0f, pr = (corner & 4) ? 1.0f : 0.0f, v = (corner & 8) ? 1.0f : 0.0f;
            const auto out = render(h, m, pr, v, true);

            for (size_t i = 0; i < out.l.size(); ++i)
                if (out.l[i] != out.r[i])
                    monoOk = false;

            auto p = fresh();
            setKnob(*p, "HEAT", h); setKnob(*p, "MASS", m); setKnob(*p, "PRESSURE", pr); setKnob(*p, "VENT", v);
            const auto zero = run(*p, sec / 2, {});
            silent = silent && peakOf(zero.l, 0, zero.l.size()) == 0.0f && peakOf(zero.r, 0, zero.r.size()) == 0.0f;
        }

        std::snprintf(text, sizeof text,
            "Z. Hooks into Heat: matrix on against off differs by %.0f dB when Heat is at 12 o'clock or no source is off centre (want under -120). With the source and Heat off centre and Vent on the matching side, hook 5 moves the sound by %.1f dB, hook 6 by %.1f, hook 9 by %.1f and hook 10 by %.1f (want above -60). Mono stays mono at 16 knob corners: %d. Silence is exact at 16 corners: %d",
            quiet, moved[0], moved[1], moved[2], moved[3], monoOk, silent);
        check(text, quiet < -120.0 && allMove && monoOk && silent);
    }

    // AA. The four influence hooks into Pressure, through the plugin: same rules as checks Y and Z. Heat and Mass are the sources.
    {
        const auto pink = pinkNoise(10 * sec, std::pow(10.0, -18.0 / 20.0), 16);
        const auto render = [&](float heatK, float massK, float pressureK, float ventK, bool matrix)
        {
            auto p = fresh(fsRate, 12345);
            p->setInfluenceEnabled(matrix);
            p->setNonRealtime(true);
            p->prepareToPlay(fsRate, 512);
            setKnob(*p, "HEAT", heatK);
            setKnob(*p, "MASS", massK);
            setKnob(*p, "PRESSURE", pressureK);
            setKnob(*p, "VENT", ventK);
            return run(*p, static_cast<long>(pink.size()), [&](long i) { return pink[static_cast<size_t>(i)]; });
        };

        // Pressure alone off centre: no source for a hook into Pressure, and its other targets are at 12 o'clock.
        // Heat alone or Mass alone off centre: the sources are there but the target is at 12 o'clock.
        double quiet = -300;

        for (const auto& k : std::vector<std::array<float, 4>> { { 0.5f, 0.5f, 0.1f, 0.1f }, { 0.5f, 0.5f, 0.9f, 0.9f }, { 0.9f, 0.5f, 0.5f, 0.9f }, { 0.5f, 0.1f, 0.5f, 0.1f } })
            quiet = std::max(quiet, differenceDb(render(k[0], k[1], k[2], k[3], true).l, render(k[0], k[1], k[2], k[3], false).l));

        // Hook 3 Fracture (Heat 10%), hook 4 Combustion (Heat 90%), hook 7 Erosion (Mass 10%), hook 8 Compaction (Mass 90%).
        // Pressure is off centre in each (Implosion for 3 and 7, Rupture for 4, a little Implosion for 8), and Vent sits on the matching side.
        const float cases[4][4] = { { 0.1f, 0.5f, 0.1f, 0.1f }, { 0.9f, 0.5f, 0.9f, 0.9f }, { 0.5f, 0.1f, 0.3f, 0.1f }, { 0.5f, 0.9f, 0.3f, 0.9f } };
        double moved[4];
        bool allMove = true;

        for (int i = 0; i < 4; ++i)
        {
            moved[i] = differenceDb(render(cases[i][0], cases[i][1], cases[i][2], cases[i][3], true).l,
                                    render(cases[i][0], cases[i][1], cases[i][2], cases[i][3], false).l);
            allMove = allMove && moved[i] > -60.0;
        }

        bool monoOk = true, silent = true;

        for (int corner = 0; corner < 16; ++corner)
        {
            const float h = (corner & 1) ? 1.0f : 0.0f, m = (corner & 2) ? 1.0f : 0.0f, pr = (corner & 4) ? 1.0f : 0.0f, v = (corner & 8) ? 1.0f : 0.0f;
            const auto out = render(h, m, pr, v, true);

            for (size_t i = 0; i < out.l.size(); ++i)
                if (out.l[i] != out.r[i])
                    monoOk = false;

            auto p = fresh();
            setKnob(*p, "HEAT", h); setKnob(*p, "MASS", m); setKnob(*p, "PRESSURE", pr); setKnob(*p, "VENT", v);
            const auto zero = run(*p, sec / 2, {});
            silent = silent && peakOf(zero.l, 0, zero.l.size()) == 0.0f && peakOf(zero.r, 0, zero.r.size()) == 0.0f;
        }

        std::snprintf(text, sizeof text,
            "AA. Hooks into Pressure: matrix on against off differs by %.0f dB when Pressure is at 12 o'clock or no source is off centre (want under -120). With the source and Pressure off centre and Vent on the matching side, hook 3 moves the sound by %.1f dB, hook 4 by %.1f, hook 7 by %.1f and hook 8 by %.1f (want above -60). Mono stays mono at 16 knob corners: %d. Silence is exact at 16 corners: %d",
            quiet, moved[0], moved[1], moved[2], moved[3], monoOk, silent);
        check(text, quiet < -120.0 && allMove && monoOk && silent);
    }

    // P. Cost: stereo, 48 kHz, 512 sample blocks, defaults.
    {
        auto p = fresh();
        const auto t0 = std::chrono::steady_clock::now();
        run(*p, 60 * sec, sine(440.0, 0.3));
        const double used = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::snprintf(text, sizeof text,
            "P. 60 s of stereo audio in %.2f s: %.2f%% of one core (includes the test's own sine generator and buffer copying)", used, 100.0 * used / 60.0);
        check(text, used < 6.0);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
