#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <string>

static double fsRate = 48000.0;
static const double kPi = 3.14159265358979323846;

static void setKnob(DriftloomAudioProcessor& p, const char* id, float v01)
{
    p.apvts.getParameter(id)->setValueNotifyingHost(v01);
}

// Level parameters are in dB. Converts to the 0 to 1 position the host uses.
static void setDb(DriftloomAudioProcessor& p, const char* id, float db)
{
    auto* parameter = p.apvts.getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(db));
}

static std::unique_ptr<DriftloomAudioProcessor> fresh(double rate = fsRate, int seed = 12345)
{
    auto p = std::make_unique<DriftloomAudioProcessor>();
    p->setSeed(seed);
    p->setPlayConfigDetails(2, 2, rate, 512);
    p->prepareToPlay(rate, 512);
    return p;
}

struct Render { std::vector<float> l, r; };

// input(i) gives the sample at time i. perBlock, if set, runs before each block.
static Render run(DriftloomAudioProcessor& p, long totalSamples,
                  const std::function<float(long)>& input,
                  const std::function<void(long)>& perBlock = {})
{
    Render out;
    out.l.reserve(static_cast<size_t>(totalSamples));
    out.r.reserve(static_cast<size_t>(totalSamples));

    const int block = 512;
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

static float peakOf(const std::vector<float>& x, size_t from, size_t to)
{
    float m = 0;

    for (size_t i = from; i < to; ++i)
        m = std::max(m, std::abs(x[i]));

    return m;
}

static double toDb(double ratio) { return 20.0 * std::log10(std::max(ratio, 1.0e-12)); }

//==============================================================================
int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc > 1 && std::string(argv[1]) == "snapshot")
    {
        auto p = fresh();
        setKnob(*p, "WANDER", 0.25f);
        setKnob(*p, "MIX", 0.8f);
        run(*p, 9600, [](long i) { return 0.5f * static_cast<float>(std::sin(2 * kPi * 220.0 * i / fsRate)); });

        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
        auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);

        juce::File file(argc > 2 ? argv[2] : "/home/claude/driftloom_ui.png");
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

        for (const char* id : { "WANDER", "AGE", "DUST", "TREMOR", "ECHO", "PACE" })
            ok = ok && p->apvts.getParameter(id) != nullptr
                    && std::abs(p->apvts.getRawParameterValue(id)->load() - 0.5f) < 1e-6f;

        const bool mixOk = std::abs(p->apvts.getRawParameterValue("MIX")->load() - 1.0f) < 1e-6f;
        const bool inOk = std::abs(p->apvts.getRawParameterValue("INPUT")->load()) < 1e-6f;
        const bool outOk = std::abs(p->apvts.getRawParameterValue("OUTPUT")->load()) < 1e-6f;

        std::snprintf(text, sizeof text,
            "A. Six character controls default to 12 o'clock %d, MIX defaults to 100%% wet %d, INPUT and OUTPUT to 0 dB %d, %d parameters in total",
            ok, mixOk, inOk && outOk, p->getParameters().size());
        check(text, ok && mixOk && inOk && outOk && p->getParameters().size() == 9);
    }

    // B. Reported latency is the Wander base delay at each sample rate.
    {
        bool ok = true;
        int got[3] {};
        int index = 0;

        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            auto p = fresh(rate);
            got[index] = p->getLatencySamples();
            ok = ok && got[index] == static_cast<int>(std::lround(0.032 * rate))
                               + static_cast<int>(std::lround(0.0006 * rate));
            ++index;
        }

        std::snprintf(text, sizeof text,
            "B. Reported latency %d, %d, %d samples at 44.1, 48 and 96 kHz (want 1437, 1565, 3130: Wander 32 ms plus Tremor 0.6 ms)",
            got[0], got[1], got[2]);
        check(text, ok);
    }

    // C. MIX at 0% is the input, delayed by the latency, to better than -120 dB.
    {
        auto p = fresh();
        setKnob(*p, "MIX", 0.0f);
        setKnob(*p, "WANDER", 1.0f);

        std::mt19937 rng(1);
        std::uniform_real_distribution<float> dist(-0.3f, 0.3f);
        std::vector<float> in(static_cast<size_t>(5 * sec));

        for (auto& v : in)
            v = dist(rng);

        auto o = run(*p, 5 * sec, [&](long i) { return in[static_cast<size_t>(i)]; });

        const long latency = p->getLatencySamples();
        double err = 0, ref = 0;

        for (long i = sec; i < 5 * sec; ++i)
        {
            const double d = static_cast<double>(o.l[static_cast<size_t>(i)])
                           - static_cast<double>(in[static_cast<size_t>(i - latency)]);
            err += d * d;
            ref += static_cast<double>(in[static_cast<size_t>(i - latency)]) * in[static_cast<size_t>(i - latency)];
        }

        const double db = 10.0 * std::log10(std::max(err / ref, 1e-30));
        std::snprintf(text, sizeof text,
            "C. MIX 0%% against the input delayed by %ld samples: error %.1f dB (want below -120), WANDER at 5 o'clock", latency, db);
        check(text, db < -120.0);
    }

    // D. Centre settings: level of a 1 kHz sine and silence in, silence out.
    {
        auto p = fresh();
        const auto sine = [](long i) { return 0.125f * static_cast<float>(std::sin(2 * kPi * 1000.0 * i / fsRate)); };
        auto o = run(*p, 30 * sec, sine);

        const double inRms = 0.125 / std::sqrt(2.0);
        const double outRms = rmsOf(o.l, static_cast<size_t>(2 * sec), static_cast<size_t>(30 * sec));
        const double deltaDb = toDb(outRms / inRms);

        auto q = fresh();
        auto silent = run(*q, 10 * sec, nullptr);
        const float silentPeak = peakOf(silent.l, 0, silent.l.size());

        std::snprintf(text, sizeof text,
            "D. All controls at 12 o'clock, 1 kHz sine at -18 dBFS: level change %+.3f dB (want -0.2 to +1.0: the 45 ms reflection at -22 dB adds up to 0.7 dB on a steady tone), silence in gives peak %.1e out (want 0)",
            deltaDb, static_cast<double>(silentPeak));
        check(text, deltaDb > -0.2 && deltaDb < 1.0 && silentPeak == 0.0f);
    }

    // E. The five controls that are not built yet change nothing.
    {
        auto a = fresh();
        auto b = fresh();

        for (const char* id : { "PACE" })
            setKnob(*b, id, 0.5f);

        std::mt19937 rng(3);
        std::uniform_real_distribution<float> dist(-0.3f, 0.3f);
        std::vector<float> in(static_cast<size_t>(5 * sec));

        for (auto& v : in)
            v = dist(rng);

        const auto src = [&](long i) { return in[static_cast<size_t>(i)]; };
        auto oa = run(*a, 5 * sec, src);
        auto ob = run(*b, 5 * sec, src);

        check("E. PACE left at 12 o'clock leaves the output identical (nothing else changed)", oa.l == ob.l && oa.r == ob.r);

        // PACE changes the sound at either end, through Wander, Tremor and Echo.
        auto paceLo = fresh(), paceHi = fresh();
        setKnob(*paceLo, "PACE", 0.0f);
        setKnob(*paceHi, "PACE", 1.0f);
        const auto pL = run(*paceLo, 5 * sec, src);
        const auto pH = run(*paceHi, 5 * sec, src);
        check("E6. PACE at 7 o'clock and at 5 o'clock each change the output", pL.l != oa.l && pH.l != oa.l && pL.l != pH.l);

        // TREMOR, in contrast, must change the sound at either end.
        auto lo = fresh();
        auto hi = fresh();
        setKnob(*lo, "TREMOR", 0.0f);
        setKnob(*hi, "TREMOR", 1.0f);
        auto ol = run(*lo, 5 * sec, src);
        auto oh = run(*hi, 5 * sec, src);
        check("E2. TREMOR at 7 o'clock and at 5 o'clock each change the output", ol.l != oa.l && oh.l != oa.l && ol.l != oh.l);

        // DUST changes the sound at either end.
        auto dustLo = fresh(), dustHi = fresh();
        setKnob(*dustLo, "DUST", 0.0f);
        setKnob(*dustHi, "DUST", 1.0f);
        const auto dL = run(*dustLo, 5 * sec, src);
        const auto dH = run(*dustHi, 5 * sec, src);
        check("E5. DUST at 7 o'clock and at 5 o'clock each change the output", dL.l != oa.l && dH.l != oa.l && dL.l != dH.l);

        // ECHO changes the sound at either end.
        auto echoLo = fresh(), echoHi = fresh();
        setKnob(*echoLo, "ECHO", 0.0f);
        setKnob(*echoHi, "ECHO", 1.0f);
        const auto eL = run(*echoLo, 5 * sec, src);
        const auto eH = run(*echoHi, 5 * sec, src);
        check("E4. ECHO at 7 o'clock and at 5 o'clock each change the output", eL.l != oa.l && eH.l != oa.l && eL.l != eH.l);

        // AGE changes the sound, and in the intended direction: less top at 7 o'clock.
        const auto highEnergy = [](const std::vector<float>& x)
        {
            double s = 0;

            for (size_t i = static_cast<size_t>(sec); i + 1 < x.size(); ++i)
            {
                const double d = static_cast<double>(x[i + 1]) - x[i];
                s += d * d;
            }

            return s;
        };

        auto ageLo = fresh(), ageMid = fresh(), ageHi = fresh();
        setKnob(*ageLo, "AGE", 0.0f);
        setKnob(*ageHi, "AGE", 1.0f);
        const auto oL = run(*ageLo, 5 * sec, src);
        const auto oM = run(*ageMid, 5 * sec, src);
        const auto oH = run(*ageHi, 5 * sec, src);

        std::snprintf(text, sizeof text,
            "E3. AGE on noise, energy in the top of the spectrum against 12 o'clock: 7 o'clock %.1f dB (want below -3), 5 o'clock %+.1f dB (want above -1)",
            10.0 * std::log10(highEnergy(oL.l) / highEnergy(oM.l)), 10.0 * std::log10(highEnergy(oH.l) / highEnergy(oM.l)));
        check(text, highEnergy(oL.l) < 0.5 * highEnergy(oM.l) && highEnergy(oH.l) > 0.8 * highEnergy(oM.l));
    }

    // F. State: knobs and seed come back after save and load.
    {
        auto a = fresh(fsRate, 4242);
        setKnob(*a, "WANDER", 0.9f);
        setKnob(*a, "MIX", 0.4f);
        setDb(*a, "OUTPUT", -6.0f);

        juce::MemoryBlock block;
        a->getStateInformation(block);

        auto b = fresh(fsRate, 1);
        b->setStateInformation(block.getData(), static_cast<int>(block.getSize()));

        const bool knobs = std::abs(b->apvts.getRawParameterValue("WANDER")->load() - 0.9f) < 1e-4f
                        && std::abs(b->apvts.getRawParameterValue("MIX")->load() - 0.4f) < 1e-4f
                        && std::abs(b->apvts.getRawParameterValue("OUTPUT")->load() + 6.0f) < 1e-3f;

        std::snprintf(text, sizeof text,
            "F. State round trip: knobs restored %d, seed %d restored as %d", knobs, 4242, b->getSeed());
        check(text, knobs && b->getSeed() == 4242);
    }

    // G. Offline renders repeat exactly. Different seeds differ.
    {
        std::mt19937 rng(9);
        std::uniform_real_distribution<float> dist(-0.3f, 0.3f);
        std::vector<float> in(static_cast<size_t>(20 * sec));

        for (auto& v : in)
            v = dist(rng);

        const auto src = [&](long i) { return in[static_cast<size_t>(i)]; };

        const auto render = [&](int seed)
        {
            auto p = fresh(fsRate, seed);
            p->setNonRealtime(true);
            setKnob(*p, "WANDER", 1.0f);
            setKnob(*p, "TREMOR", 1.0f);
            setKnob(*p, "AGE", 0.1f);
            setKnob(*p, "ECHO", 0.85f);
            setKnob(*p, "DUST", 0.9f);
            setKnob(*p, "PACE", 0.85f);
            setKnob(*p, "MIX", 0.7f);
            return run(*p, 20 * sec, src);
        };

        const auto a = render(777), b = render(777), c = render(778);

        // The same instance rendering twice, with a realtime stretch between.
        auto p = fresh(fsRate, 777);
        setKnob(*p, "WANDER", 1.0f);
        setKnob(*p, "TREMOR", 1.0f);
        setKnob(*p, "AGE", 0.1f);
        setKnob(*p, "ECHO", 0.85f);
        setKnob(*p, "DUST", 0.9f);
        setKnob(*p, "PACE", 0.85f);
        setKnob(*p, "MIX", 0.7f);
        p->setNonRealtime(true);
        const auto first = run(*p, 20 * sec, src);
        p->setNonRealtime(false);
        run(*p, 3 * sec, src);
        p->setNonRealtime(true);
        const auto second = run(*p, 20 * sec, src);

        check("G. Offline render repeats bit for bit with the same seed, differs with another seed, and repeats on the same instance after a realtime stretch",
              a.l == b.l && a.l != c.l && first.l == second.l && first.l == a.l);
    }

    // H. Stability: full-scale noise at +12 dB, extremes and MIX sweeps, 60 s each.
    {
        bool finite = true;
        float worst = 0;
        std::mt19937 rng(5);
        std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

        for (float wander : { 0.0f, 0.5f, 1.0f })
        {
            auto p = fresh();
            setKnob(*p, "WANDER", wander);
            setKnob(*p, "TREMOR", 1.0f - wander);
            setKnob(*p, "AGE", wander);
            setKnob(*p, "ECHO", 1.0f);
            setKnob(*p, "DUST", wander < 0.5f ? 0.0f : 1.0f);
            setKnob(*p, "PACE", 1.0f - wander);
            setDb(*p, "INPUT", 12.0f);

            auto o = run(*p, 60 * sec, [&](long) { return dist(rng); },
                         [&](long start)
                         {
                             const float phase = static_cast<float>(start % (10 * sec)) / static_cast<float>(10 * sec);
                             setKnob(*p, "MIX", phase);
                         });

            for (size_t i = 0; i < o.l.size(); ++i)
            {
                finite = finite && std::isfinite(o.l[i]) && std::isfinite(o.r[i]);
                worst = std::max({ worst, std::abs(o.l[i]), std::abs(o.r[i]) });
            }
        }

        std::snprintf(text, sizeof text,
            "H. Full-scale noise at +12 dB, three WANDER, TREMOR and AGE positions, ECHO at 5 o'clock, DUST at 7 or 5 o'clock, PACE at the opposite end to WANDER, MIX sweeping, 3 x 60 s: all finite %d, peak %.4f (want at most 1.0)",
            finite, static_cast<double>(worst));
        check(text, finite && worst <= 1.0f);
    }

    // I. Sweeping WANDER or MIX while a sine plays makes no clicks.
    {
        const double w = 2 * kPi * 1000.0 / fsRate;
        const auto sine = [&](long i) { return 0.5f * static_cast<float>(std::sin(w * static_cast<double>(i))); };

        const auto maxStepRatio = [&](const char* id, float from, float to, float mixStart)
        {
            auto p = fresh();
            setKnob(*p, "MIX", mixStart);

            auto o = run(*p, 12 * sec, sine,
                         [&](long start)
                         {
                             const float t = std::min(1.0f, static_cast<float>(start) / static_cast<float>(10 * sec));
                             setKnob(*p, id, from + (to - from) * t);
                         });

            double m = 0;

            for (size_t i = static_cast<size_t>(sec); i + 1 < o.l.size(); ++i)
                m = std::max(m, static_cast<double>(std::abs(o.l[i + 1] - o.l[i])));

            return m / (0.5 * w);
        };

        const double wanderSweep = maxStepRatio("WANDER", 0.0f, 1.0f, 1.0f);
        const double tremorSweep = maxStepRatio("TREMOR", 0.0f, 1.0f, 1.0f);
        const double ageSweep = maxStepRatio("AGE", 0.0f, 1.0f, 1.0f);
        const double mixSweep = maxStepRatio("MIX", 0.0f, 1.0f, 0.0f);

        // The 12 o'clock Echo adds a reflection at -22 dB plus its feedback, which
        // raises a steady tone by up to 1.09x. The bounds include that.
        const double echoFactor = 1.09;

        std::snprintf(text, sizeof text,
            "I. Largest step against the ideal 1 kHz sine: WANDER sweep %.3fx (want under %.2fx), TREMOR sweep %.3fx (want under %.2fx), AGE sweep %.3fx (want under %.2fx), MIX sweep %.3fx (want under %.2fx). Bounds are 1.05, 1.4, 1.4 and 1.46 (an equal-power blend of two in-phase copies reaches 1.414x) times the centre Echo's 1.09x. A click would go well past these",
            wanderSweep, 1.05 * echoFactor, tremorSweep, 1.4 * echoFactor, ageSweep, 1.4 * echoFactor, mixSweep, 1.46 * echoFactor);
        check(text, wanderSweep < 1.05 * echoFactor && tremorSweep < 1.4 * echoFactor
                    && ageSweep < 1.4 * echoFactor && mixSweep < 1.46 * echoFactor);
    }

    // J. MIX at 50% follows the equal-power law. The wet path moves by up to a few
    //    milliseconds against the dry path, so the two are mostly uncorrelated, and the
    //    level should be the power average of the dry and wet levels. (The wet path is
    //    not at the same level as the dry path: Age at 12 o'clock rolls off the top.)
    //    A single sine is not a valid probe: the two paths drift in and out of phase and
    //    it cancels at times, which is the chorus-like character of a blend. That swing
    //    is printed as information.
    {
        std::mt19937 rng(21);
        std::uniform_real_distribution<float> dist(-0.3f, 0.3f);

        std::vector<float> in(static_cast<size_t>(30 * sec));

        for (auto& v : in)
            v = dist(rng);

        const auto noise = [&](long i) { return in[static_cast<size_t>(i)]; };

        const auto levelAt = [&](float mix)
        {
            auto p = fresh();
            setKnob(*p, "MIX", mix);
            const auto o = run(*p, 30 * sec, noise);
            return rmsOf(o.l, static_cast<size_t>(2 * sec), o.l.size());
        };

        const double dryLevel = levelAt(0.0f), wetLevel = levelAt(1.0f), halfLevel = levelAt(0.5f);
        const double predicted = std::sqrt(0.5 * (dryLevel * dryLevel + wetLevel * wetLevel));
        const double offDb = toDb(halfLevel / predicted);

        auto sineRun = fresh();
        setKnob(*sineRun, "MIX", 0.5f);
        auto s = run(*sineRun, 120 * sec, [](long i) { return 0.125f * static_cast<float>(std::sin(2 * kPi * 1000.0 * i / fsRate)); });

        double lo = 1e9, hi = 0;

        for (size_t start = static_cast<size_t>(2 * sec); start + 4800 <= s.l.size(); start += 4800)
        {
            const double r = rmsOf(s.l, start, start + 4800);
            lo = std::min(lo, r);
            hi = std::max(hi, r);
        }

        const double sineRef = 0.125 / std::sqrt(2.0);

        std::snprintf(text, sizeof text,
            "J. MIX 50%% on noise: %+.2f dB against the equal-power prediction from the dry level (%.3f) and wet level (%.3f) (want within 0.7 dB). Information: a 1 kHz sine swings between %+.1f dB and %+.1f dB over 120 s as the two paths drift in and out of phase",
            offDb, dryLevel, wetLevel, toDb(lo / sineRef), toDb(hi / sineRef));
        check(text, std::abs(offDb) < 0.7);
    }

    // L. ECHO at +80% of knob turn (the original 5 o'clock effect) through the whole plugin: an impulse is followed by a repeat about 700 ms later.
    {
        auto p = fresh();
        setKnob(*p, "ECHO", 0.9f);

        const long at = sec;
        const auto o = run(*p, 4 * sec, [&](long i) { return i == at ? 0.5f : 0.0f; });

        const long latency = p->getLatencySamples();

        // Direct pulse near at + latency. Repeat near at + latency + 0.7 s.
        const auto peakNear = [&](long centre, long half)
        {
            long best = centre;
            float value = 0;

            for (long i = centre - half; i <= centre + half; ++i)
            {
                if (std::abs(o.l[static_cast<size_t>(i)]) > value)
                {
                    value = std::abs(o.l[static_cast<size_t>(i)]);
                    best = i;
                }
            }

            return std::make_pair(best, value);
        };

        const auto direct = peakNear(at + latency, 200);
        const auto repeat = peakNear(at + latency + static_cast<long>(0.7 * fsRate), static_cast<long>(0.03 * fsRate));
        const double gapMs = static_cast<double>(repeat.first - direct.first) / fsRate * 1000.0;

        std::snprintf(text, sizeof text,
            "L. ECHO knob at +80% (parameter 0.9, where the effect reaches the original maximum), impulse through the whole plugin: repeat %.1f ms after the direct sound (want 700 within 5), size %.3f of the direct %.3f",
            gapMs, static_cast<double>(repeat.second), static_cast<double>(direct.second));
        check(text, std::abs(gapMs - 700.0) < 5.0 && repeat.second > 0.1f * direct.second);
    }

    // N. PACE through the whole plugin: the repeats of a 5 o'clock Echo come closer together at 5 o'clock.
    {
        const auto gapBetweenRepeats = [&](float pace)
        {
            auto p = fresh();
            setKnob(*p, "ECHO", 0.9f);
            setKnob(*p, "PACE", pace);

            const long at = 2 * sec;
            const auto o = run(*p, 7 * sec, [&](long i) { return i == at ? 0.2f : 0.0f; });
            const long latency = p->getLatencySamples();

            const auto peakNear = [&](double seconds)
            {
                const long centre = at + latency + static_cast<long>(seconds * fsRate);
                double best = 0;
                long bestAt = centre;

                for (long i = centre - static_cast<long>(0.04 * fsRate); i < centre + static_cast<long>(0.04 * fsRate); ++i)
                {
                    double v = 0;

                    for (long j = -12; j <= 12; ++j)
                        v += std::abs(o.l[static_cast<size_t>(i + j)]);

                    if (v > best)
                    {
                        best = v;
                        bestAt = i;
                    }
                }

                return static_cast<double>(bestAt) / fsRate;
            };

            return peakNear(1.4) - peakNear(0.7);
        };

        const double mid = gapBetweenRepeats(0.5f), fast = gapBetweenRepeats(1.0f), slow = gapBetweenRepeats(0.0f);

        std::snprintf(text, sizeof text,
            "N. Gap between the first two repeats of an Echo at +80%% turn: %.1f ms at PACE knob -100%%, %.1f ms at 0%%, %.1f ms at +100%% (want about 717, 700, 683: Wander also moves the repeats by a few ms)",
            slow * 1000.0, mid * 1000.0, fast * 1000.0);
        check(text, slow > mid + 0.006 && fast < mid - 0.006);
    }

    // M. DUST through the whole plugin. Silence stays silent at 12 o'clock, and near either end
    //    Dust plays with no signal at all.
    {
        const auto levelAt = [&](float dust, long seconds)
        {
            auto p = fresh();
            setKnob(*p, "DUST", dust);
            const auto o = run(*p, seconds * sec, nullptr);
            return std::make_pair(rmsOf(o.l, static_cast<size_t>(3 * sec), o.l.size()), peakOf(o.l, 0, o.l.size()));
        };

        const auto centre = levelAt(0.5f, 20);
        const auto five = levelAt(1.0f, 20);
        const auto seven = levelAt(0.0f, 20);

        std::snprintf(text, sizeof text,
            "M. DUST with no input: 12 o'clock peak %.1e (want exactly 0), knob +100%% %.1f dBFS RMS (want -46.9 within 1.5: the gate is fully open from 95%% of turn, and the end of the headroom is a little louder than the original -50), knob -100%% %.1f dBFS RMS with peak %.1f dBFS (want crackle: RMS above -70, peak under -22)",
            static_cast<double>(centre.second), toDb(five.first), toDb(seven.first), toDb(seven.second));
        check(text, centre.second == 0.0f && std::abs(toDb(five.first) + 46.9) < 1.5 && toDb(seven.first) > -70.0 && toDb(seven.second) < -22.0);
    }

    // O. The influence matrix through the whole plugin. With only one control moved, or all at 12 o'clock,
    //    there is nothing to borrow and the output is bit for bit the same with the matrix on or off.
    //    With a primary and its source both at 80% of turn, the eight wired relationships change the sound.
    //    The four that involve Pace are not wired yet, so they change nothing.
    {
        std::mt19937 rng(31);
        std::uniform_real_distribution<float> dist(-0.3f, 0.3f);
        std::vector<float> in(static_cast<size_t>(6 * sec));

        for (auto& v : in)
            v = dist(rng);

        const auto render = [&](std::initializer_list<std::pair<const char*, float>> settings, bool matrix)
        {
            auto p = fresh();
            p->setInfluenceEnabled(matrix);

            for (const auto& setting : settings)
                setKnob(*p, setting.first, setting.second);

            return run(*p, 6 * sec, [&](long i) { return in[static_cast<size_t>(i)]; });
        };

        const auto same = [&](std::initializer_list<std::pair<const char*, float>> settings)
        {
            const auto a = render(settings, true), b = render(settings, false);
            return a.l == b.l && a.r == b.r;
        };

        const float neg = 0.1f, pos = 0.9f;   // -80% and +80% of turn

        const bool centre = same({});
        const bool oneMoved = same({ { "WANDER", neg } }) && same({ { "TREMOR", pos } }) && same({ { "ECHO", pos } });

        struct Case { const char* name; const char* primary; float primarySide; const char* source; };
        const Case wired[] = {
            { "Wander negative from Tremor", "WANDER", neg, "TREMOR" },
            { "Wander positive from Age", "WANDER", pos, "AGE" },
            { "Age negative from Wander", "AGE", neg, "WANDER" },
            { "Age positive from Dust", "AGE", pos, "DUST" },
            { "Dust negative from Age", "DUST", neg, "AGE" },
            { "Tremor negative from Wander", "TREMOR", neg, "WANDER" },
            { "Tremor positive from Echo", "TREMOR", pos, "ECHO" },
            { "Echo negative from Tremor", "ECHO", neg, "TREMOR" } };

        const Case notWired[] = {
            { "Dust positive from Pace", "DUST", pos, "PACE" },
            { "Echo positive from Pace", "ECHO", pos, "PACE" },
            { "Pace negative from Echo", "PACE", neg, "ECHO" },
            { "Pace positive from Dust", "PACE", pos, "DUST" } };

        int changed = 0, unchanged = 0;
        std::string missed;

        for (const auto& c : wired)
        {
            const auto a = render({ { c.primary, c.primarySide }, { c.source, pos } }, true);
            const auto b = render({ { c.primary, c.primarySide }, { c.source, pos } }, false);

            if (a.l != b.l)
                ++changed;
            else
                missed += std::string(" ") + c.name + ";";
        }

        for (const auto& c : notWired)
        {
            const auto a = render({ { c.primary, c.primarySide }, { c.source, pos } }, true);
            const auto b = render({ { c.primary, c.primarySide }, { c.source, pos } }, false);

            if (a.l == b.l)
                ++unchanged;
        }

        std::snprintf(text, sizeof text,
            "O. Influence matrix: all controls at 12 o'clock identical on and off %d, one control moved identical %d. With both at 80%% of turn, %d of 8 wired relationships change the sound (want 8%s), and %d of 4 relationships involving Pace change nothing (want 4, they are not wired yet)",
            centre, oneMoved, changed, missed.c_str(), unchanged);
        check(text, centre && oneMoved && changed == 8 && unchanged == 4);
    }

    // K. CPU: 60 s of stereo at 48 kHz in 512-sample blocks.
    {
        auto p = fresh();
        setKnob(*p, "WANDER", 1.0f);
        std::mt19937 rng(2);
        std::uniform_real_distribution<float> dist(-0.3f, 0.3f);

        const auto start = std::chrono::steady_clock::now();
        run(*p, 60 * sec, [&](long) { return dist(rng); });
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

        std::snprintf(text, sizeof text,
            "K. CPU (information, includes the test's own noise generator and copying): 60 s of audio in %.2f s, %.2f%% of one core", seconds, seconds / 60.0 * 100.0);
        std::printf("%s\n", text);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
