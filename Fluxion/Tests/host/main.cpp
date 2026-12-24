#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "HostClock.h"
#include <chrono>
#include <cstdio>
#include <functional>
#include <random>
#include <string>

static double fsRate = 48000.0;
static const double kPi = 3.14159265358979323846;

static void setKnob(FluxionAudioProcessor& p, const char* id, float v01)
{
    p.apvts.getParameter(id)->setValueNotifyingHost(v01);
}

// Level parameters are in dB. Converts to the 0 to 1 position the host uses.
static void setDb(FluxionAudioProcessor& p, const char* id, float db)
{
    auto* parameter = p.apvts.getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(db));
}

static void setSync(FluxionAudioProcessor& p, bool sync)
{
    p.apvts.getParameter("SYNC_MS")->setValueNotifyingHost(sync ? 1.0f : 0.0f);
}

static std::unique_ptr<FluxionAudioProcessor> fresh(double rate = fsRate, int seed = 12345)
{
    auto p = std::make_unique<FluxionAudioProcessor>();
    p->setSeed(seed);
    p->setPlayConfigDetails(2, 2, rate, 512);
    p->prepareToPlay(rate, 512);
    return p;
}

// A host that reports a tempo, a time signature and a position.
struct TestPlayHead : public juce::AudioPlayHead
{
    double bpm = 120.0;
    int numerator = 4, denominator = 4;
    double ppq = 0.0;
    bool playing = true;

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm(bpm);
        info.setTimeSignature(TimeSignature { numerator, denominator });
        info.setPpqPosition(ppq);
        info.setIsPlaying(playing);
        return info;
    }
};

struct Render { std::vector<float> l, r; };

// input(i) gives the sample at time i. perBlock, if set, runs before each block.
static Render run(FluxionAudioProcessor& p, long totalSamples,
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

static double toDb(double x) { return 20.0 * std::log10(std::max(x, 1.0e-12)); }

static std::function<float(long)> sine(double freq, double amplitude, double rate = fsRate)
{
    return [=](long i) { return static_cast<float>(amplitude * std::sin(2.0 * kPi * freq * static_cast<double>(i) / rate)); };
}

// White noise from a fixed seed, so every run sees the same signal.
static std::function<float(long)> noise(double amplitude, unsigned seed)
{
    auto data = std::make_shared<std::vector<float>>();
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

    return [=](long i) mutable
    {
        const size_t index = static_cast<size_t>(i);

        while (data->size() <= index)
            data->push_back(static_cast<float>(amplitude) * dist(rng));

        return (*data)[index];
    };
}

// Plays silence, then an impulse of 0.5, and returns the first sample after the impulse that carries sound
// (the onset of the first echo), relative to the impulse, and the loudest sample. The delay must be shorter
// than maxSeconds. The central band-pass spreads the echo over a few samples, so the onset is what marks time.
struct Echo { long position = -1; float size = 0.0f; };

static Echo firstEcho(FluxionAudioProcessor& p, double maxSeconds, double rate = fsRate)
{
    const long lead = static_cast<long>(0.4 * rate);
    const long total = lead + static_cast<long>((maxSeconds + 0.2) * rate);
    const auto r = run(p, total, [lead](long i) { return i == lead ? 0.5f : 0.0f; });

    Echo e;

    for (long i = lead + 100; i < total; ++i)
    {
        const float x = std::abs(r.l[static_cast<size_t>(i)]);

        if (e.position < 0 && x > 1.0e-6f)
            e.position = i - lead;

        e.size = std::max(e.size, x);
    }

    return e;
}

//==============================================================================
int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc > 1 && std::string(argv[1]) == "snapshot")
    {
        auto p = fresh();
        setKnob(*p, "MIX", 0.5f);
        run(*p, 9600, sine(220.0, 0.5));

        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
        auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);

        juce::File file(argc > 2 ? argv[2] : "/home/claude/fluxion_ui.png");
        file.deleteFile();
        juce::FileOutputStream out(file);
        juce::PNGImageFormat().writeImageToStream(image, out);
        std::printf("snapshot %dx%d written\n", image.getWidth(), image.getHeight());
        return 0;
    }

    if (argc > 1 && std::string(argv[1]) == "soak")
    {
        // A long run with everything moving at once. Usage: FluxionHost soak [seconds per sample rate] [seed]
        const double seconds = argc > 2 ? std::atof(argv[2]) : 120.0;
        const unsigned seed = argc > 3 ? static_cast<unsigned>(std::atoi(argv[3])) : 1u;
        bool allOk = true;

        static const char* const knobs[] = { "GRID", "ORBIT", "COMPLEXITY", "PRESENCE", "ENERGY", "GATE", "CHARACTER", "DIFFUSE", "WANDER",
                                             "MIX", "INPUT", "OUTPUT", "LOOP_VOL", "LOOP_FB", "HOLD_LEN", "HOLD_VOL" };
        static const char* const switches[] = { "SYNC_MS", "LOOP_ARM", "HOLD", "LOOP_SRC", "LOOP_MIXBYP", "HOLD_MIXBYP" };

        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            std::mt19937 rng(seed + static_cast<unsigned>(rate));
            auto uniform = [&] { return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng); };

            auto p = fresh(rate);
            TestPlayHead host;
            p->setPlayHead(&host);

            juce::AudioBuffer<float> buf(2, 4096);
            juce::MidiBuffer midi;

            const long total = static_cast<long>(seconds * rate);
            long done = 0;
            double ppq = 0.0, phase = 0.0, frequency = 440.0, amplitude = 0.3, dcSum = 0.0, dcWindowStart = 0.0;
            long dcCount = 0, nanCount = 0, overCount = 0;
            double peak = 0.0, worstDc = 0.0, worstStep = 0.0;
            int inputMode = 0;
            long nextInputChange = 0, nextParameterChange = 0;
            float previous = 0.0f;
            const auto started = std::chrono::steady_clock::now();

            while (done < total)
            {
                // Random block sizes, including 1 and odd ones.
                const int block = (rng() % 4 == 0) ? 1 + static_cast<int>(rng() % 64) : 1 + static_cast<int>(rng() % 2048);
                const int n = static_cast<int>(std::min<long>(block, total - done));

                if (done >= nextParameterChange)
                {
                    // A few parameters jump, one sweeps by being set repeatedly over the next blocks.
                    const int changes = 1 + static_cast<int>(rng() % 4);

                    for (int c = 0; c < changes; ++c)
                    {
                        if (rng() % 3 == 0)
                            setKnob(*p, switches[rng() % 6], (rng() & 1) ? 1.0f : 0.0f);
                        else
                            setKnob(*p, knobs[rng() % 16], uniform());
                    }

                    if (rng() % 6 == 0) setKnob(*p, "LOOP_CLEAR", 1.0f); else setKnob(*p, "LOOP_CLEAR", 0.0f);
                    if (rng() % 4 == 0) setKnob(*p, "HOLD_SRC", static_cast<float>(rng() % 3) / 2.0f);

                    nextParameterChange = done + static_cast<long>(rate * (0.05 + 0.4 * uniform()));
                }

                if (done >= nextInputChange)
                {
                    inputMode = static_cast<int>(rng() % 7);
                    frequency = 30.0 * std::pow(400.0, static_cast<double>(uniform()));
                    amplitude = 0.05 + 0.95 * static_cast<double>(uniform());
                    nextInputChange = done + static_cast<long>(rate * (0.2 + 1.5 * uniform()));
                }

                // The host: tempo, signature, position, stops and jumps.
                if (rng() % 30 == 0) host.bpm = 20.0 * std::pow(15.0, static_cast<double>(uniform()));
                if (rng() % 40 == 0) { host.numerator = 1 + static_cast<int>(rng() % 12); host.denominator = 1 << (1 + rng() % 4); }
                if (rng() % 60 == 0) host.playing = (rng() % 4) != 0;
                if (rng() % 90 == 0) ppq = static_cast<double>(rng() % 8000) / 10.0;
                host.ppq = ppq;
                ppq += static_cast<double>(n) / rate * host.bpm / 60.0;

                buf.setSize(2, n, false, false, true);

                for (int i = 0; i < n; ++i)
                {
                    float x = 0.0f;

                    switch (inputMode)
                    {
                        case 0: x = 0.0f; break;
                        case 1: x = static_cast<float>(amplitude * (uniform() * 2.0f - 1.0f)); break;
                        case 2: x = static_cast<float>(amplitude * std::sin(phase)); break;
                        case 3: x = (done + i) % 4800 == 0 ? static_cast<float>(amplitude) : 0.0f; break;                 // clicks
                        case 4: x = static_cast<float>(0.5 + 0.3 * amplitude * (uniform() * 2.0f - 1.0f)); break;          // DC and noise
                        case 5: x = std::sin(phase) >= 0.0 ? static_cast<float>(amplitude) : -static_cast<float>(amplitude); break;   // square
                        default: x = static_cast<float>(1.0 * (uniform() * 2.0f - 1.0f)); break;                           // full scale
                    }

                    phase += 2.0 * kPi * frequency / rate;
                    buf.setSample(0, i, x);
                    buf.setSample(1, i, inputMode == 1 || inputMode == 6 ? static_cast<float>(amplitude * (uniform() * 2.0f - 1.0f)) : x);
                }

                p->processBlock(buf, midi);

                for (int i = 0; i < n; ++i)
                    for (int c = 0; c < 2; ++c)
                    {
                        const float y = buf.getSample(c, i);

                        if (! std::isfinite(y)) { ++nanCount; continue; }
                        if (std::abs(y) > 1.0001f) ++overCount;

                        peak = std::max(peak, static_cast<double>(std::abs(y)));

                        if (c == 0)
                        {
                            worstStep = std::max(worstStep, static_cast<double>(std::abs(y - previous)));
                            previous = y;
                            dcSum += y;
                            ++dcCount;
                        }
                    }

                done += n;

                // The slow average over every 5 s must stay near zero: nothing may build up.
                if (static_cast<double>(done) - dcWindowStart >= 5.0 * rate)
                {
                    worstDc = std::max(worstDc, std::abs(dcSum / static_cast<double>(std::max<long>(1, dcCount))));
                    dcSum = 0.0;
                    dcCount = 0;
                    dcWindowStart = static_cast<double>(done);
                }
            }

            // Everything off, the input silent, feedback up: the output must die away.
            setKnob(*p, "LOOP_CLEAR", 1.0f);
            setKnob(*p, "HOLD", 0.0f);
            setKnob(*p, "LOOP_ARM", 0.0f);
            setKnob(*p, "ENERGY", 1.0f);
            setKnob(*p, "COMPLEXITY", 0.5f);
            setKnob(*p, "GATE", 0.5f);
            setKnob(*p, "GRID", 0.5f);
            setKnob(*p, "SYNC_MS", 1.0f);
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "WANDER", 0.5f);
            host.playing = true;
            host.bpm = 120.0;

            double tailPeak = 0.0;

            for (long n = 0; n < static_cast<long>(100 * rate); n += 512)
            {
                host.ppq = static_cast<double>(n) / rate * 2.0;
                buf.setSize(2, 512, false, false, true);
                buf.clear();
                p->processBlock(buf, midi);

                if (n > static_cast<long>(80 * rate))
                    for (int i = 0; i < 512; ++i)
                        tailPeak = std::max(tailPeak, static_cast<double>(std::abs(buf.getSample(0, i))));

                if (n == 512) setKnob(*p, "LOOP_CLEAR", 0.0f);
            }

            const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            const bool ok = nanCount == 0 && overCount == 0 && worstDc < 0.2 && tailPeak < 1.0e-3;

            std::printf("soak %6.0f Hz, %.0f s: non-finite %ld, over 1.0: %ld, peak %.4f, worst 5 s average %.4f, largest step %.3f, tail after 80 s of silence %.1e, %.1f s to run (%.2f%% of one core) %s\n",
                        rate, seconds, nanCount, overCount, peak, worstDc, worstStep, tailPeak, elapsed, elapsed / (seconds + 100.0) * 100.0, ok ? "OK" : "FAIL");

            allOk = allOk && ok;
        }

        std::printf("\nSOAK: %s\n", allOk ? "PASSED" : "FAILED");
        return allOk ? 0 : 1;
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
        auto value = [&](const char* id) { return p->apvts.getRawParameterValue(id)->load(); };

        const bool ok = value("GRID") == 0.5f && value("ORBIT") == 0.5f && value("COMPLEXITY") == 0.5f
                     && value("PRESENCE") == 0.5f && value("CHARACTER") == 0.5f
                     && value("GATE") == 0.5f && value("WANDER") == 0.5f && value("DIFFUSE") == 0.5f
                     && value("LOOP_ARM") == 0.0f && value("LOOP_CLEAR") == 0.0f && value("LOOP_SRC") == 0.0f
                     && value("LOOP_VOL") == 0.0f && value("LOOP_FB") == 0.0f
                     && value("HOLD") == 0.0f && value("HOLD_SRC") == 0.0f && value("HOLD_LEN") == 1.0f && value("HOLD_VOL") == 0.0f
                     && value("LOOP_MIXBYP") == 0.0f && value("HOLD_MIXBYP") == 0.0f
                     && value("ENERGY") == 0.5f && value("SYNC_MS") == 1.0f
                     && std::abs(value("MIX") - 0.35f) < 1.0e-6f && value("INPUT") == 0.0f && value("OUTPUT") == 0.0f
                     && p->apvts.getParameter("PULL") == nullptr;

        check("A. parameters and defaults: all nine main knobs centred, Loop and Hold idle, both in the mix, Sync, MIX 35%, trims 0 dB", ok);
    }

    // B. Stereo only, zero latency, no MIDI, tail reported.
    {
        auto p = fresh();
        juce::AudioProcessor::BusesLayout mono;
        mono.inputBuses.add(juce::AudioChannelSet::mono());
        mono.outputBuses.add(juce::AudioChannelSet::mono());

        juce::AudioProcessor::BusesLayout stereo;
        stereo.inputBuses.add(juce::AudioChannelSet::stereo());
        stereo.outputBuses.add(juce::AudioChannelSet::stereo());

        const bool ok = p->isBusesLayoutSupported(stereo) && ! p->isBusesLayoutSupported(mono)
                     && p->getLatencySamples() == 0 && ! p->acceptsMidi() && p->getTailLengthSeconds() == 20.0;

        check("B. stereo only, latency 0, no MIDI, 20 s tail", ok);
    }

    // C. Silence in gives exactly silence out, at every Energy.
    {
        bool ok = true;

        for (const float energy : { 0.0f, 0.5f, 1.0f })
        {
            auto p = fresh();
            setKnob(*p, "ENERGY", energy);
            setKnob(*p, "MIX", 1.0f);
            const auto r = run(*p, 3 * sec, nullptr);

            for (size_t i = 0; i < r.l.size(); ++i)
                ok = ok && r.l[i] == 0.0f && r.r[i] == 0.0f;
        }

        check("C. silence in, silence out (Energy left, centre, right)", ok);
    }

    // D. The first echo at the default 1/4 lands at 500 ms (24000 samples) at 0.5, with no host tempo.
    {
        auto p = fresh();
        setKnob(*p, "MIX", 1.0f);
        const Echo e = firstEcho(*p, 0.6);

        std::snprintf(text, sizeof text, "D. no host, 1/4 at 120 BPM: first echo begins at %ld samples, loudest %.4f (want 24000, sound)", e.position, e.size);
        check(text, e.position == 24000 && e.size > 0.05f);
    }

    // E. MIX 0% gives the input back exactly.
    {
        auto p = fresh();
        setKnob(*p, "MIX", 0.0f);
        const auto in = noise(0.5, 5);
        const auto r = run(*p, 4 * sec, in);

        // The MIX knob is moved after prepareToPlay, so it glides from 35% to 0% over 30 ms. Compare after that.
        double worst = 0.0;

        for (size_t i = static_cast<size_t>(sec / 5); i < r.l.size(); ++i)
            worst = std::max(worst, static_cast<double>(std::abs(r.l[i] - in(static_cast<long>(i)))));

        std::snprintf(text, sizeof text, "E. MIX 0%% equals the input, worst error %.2e (%.0f dB)", worst, toDb(worst / 0.5));
        check(text, worst < 1.0e-9);
    }

    // F. MIX 50% keeps broadband level within 0.7 dB of the input (equal power, uncorrelated wet).
    {
        auto p = fresh();
        setKnob(*p, "MIX", 0.5f);
        setKnob(*p, "ENERGY", 0.0f);                // light feedback, so the wet path has about the input's power
        const auto in = noise(0.3, 9);
        const auto r = run(*p, 8 * sec, in);

        std::vector<float> input;

        for (long i = 0; i < 8 * sec; ++i)
            input.push_back(in(i));

        const double inRms = rmsOf(input, 2 * sec, 8 * sec);
        const double outRms = rmsOf(r.l, 2 * sec, 8 * sec);
        const double diff = toDb(outRms / inRms);

        // The wet path is the input through a broad band-pass (Q 0.3 at 12 o'clock), so white noise loses about
        // 7 dB there and a 50/50 blend loses about 2.3 dB. The law itself is checked in delay_test (check 10).
        std::snprintf(text, sizeof text, "F. MIX 50%% on white noise: level change %+.2f dB (the wet path is band-limited; want between -3.5 and +0.7)", diff);
        check(text, diff > -3.5 && diff < 0.7);
    }

    // G. Sync and MS: MS ignores the host tempo; the Grid ends are 8000 ms and 31.25 ms in both modes at 120 BPM.
    {
        bool ok = true;
        long found[4] {};

        // MS at noon with a 90 BPM host is still 500 ms.
        {
            auto p = fresh();
            TestPlayHead host; host.bpm = 90.0;
            p->setPlayHead(&host);
            setSync(*p, false);
            setKnob(*p, "MIX", 1.0f);
            found[0] = firstEcho(*p, 0.6).position;
        }
        // MS right end: 31.25 ms = 1500 samples.
        {
            auto p = fresh();
            setSync(*p, false);
            setKnob(*p, "GRID", 1.0f);
            setKnob(*p, "MIX", 1.0f);
            found[1] = firstEcho(*p, 0.1).position;
        }
        // MS left end: 8000 ms = 384000 samples.
        {
            auto p = fresh();
            setSync(*p, false);
            setKnob(*p, "GRID", 0.0f);
            setKnob(*p, "MIX", 1.0f);
            found[2] = firstEcho(*p, 8.1).position;
        }
        // Sync right end at 120 BPM: 1/64 = 31.25 ms = 1500 samples.
        {
            auto p = fresh();
            setKnob(*p, "GRID", 1.0f);
            setKnob(*p, "MIX", 1.0f);
            found[3] = firstEcho(*p, 0.1).position;
        }

        ok = found[0] == 24000 && found[1] == 1500 && found[2] == 384000 && found[3] == 1500;
        std::snprintf(text, sizeof text, "G. MS: noon %ld (24000, tempo ignored), right %ld (1500), left %ld (384000); Sync 1/64 %ld (1500)",
                      found[0], found[1], found[2], found[3]);
        check(text, ok);
    }

    // H. All seventeen Grid positions at 120 BPM land on the sample.
    {
        const double expectedMs[17] = { 8000, 6000, 4000, 3000, 2000, 1500, 1000, 750, 500,
                                        375, 250, 187.5, 125, 93.75, 62.5, 46.875, 31.25 };
        bool ok = true;
        std::string log;

        for (int i = 0; i < 17; ++i)
        {
            auto p = fresh();
            setKnob(*p, "GRID", static_cast<float>(i) / 16.0f);
            setKnob(*p, "MIX", 1.0f);
            const long want = std::lround(expectedMs[i] * 48.0);
            const Echo e = firstEcho(*p, expectedMs[i] / 1000.0 + 0.1);
            ok = ok && e.position == want;

            if (e.position != want)
                log += "[" + std::to_string(i) + ": " + std::to_string(e.position) + " want " + std::to_string(want) + "] ";
        }

        std::snprintf(text, sizeof text, "H. seventeen Grid positions at 120 BPM, each on the sample%s%s", ok ? "" : ": ", log.c_str());
        check(text, ok);
    }

    // I. A host at 90 BPM in 3/4: 1/4 is 32000 samples, and 1 bar is 3 beats, 96000 samples.
    {
        long quarter = 0, bar = 0;

        {
            auto p = fresh();
            TestPlayHead host; host.bpm = 90.0; host.numerator = 3; host.denominator = 4;
            p->setPlayHead(&host);
            setKnob(*p, "MIX", 1.0f);
            quarter = firstEcho(*p, 0.8).position;
        }
        {
            auto p = fresh();
            TestPlayHead host; host.bpm = 90.0; host.numerator = 3; host.denominator = 4;
            p->setPlayHead(&host);
            setKnob(*p, "GRID", 0.25f);              // position 4 of 17: 1 bar
            setKnob(*p, "MIX", 1.0f);
            bar = firstEcho(*p, 2.1).position;
        }

        std::snprintf(text, sizeof text, "I. host 90 BPM, 3/4: 1/4 at %ld (32000), 1 bar at %ld (96000)", quarter, bar);
        check(text, quarter == 32000 && bar == 96000);
    }

    // J. Full-scale noise, highest Energy, three Grid settings: finite, never above 1.0, and the tail dies away.
    {
        bool ok = true;
        double worstPeak = 0.0, worstTail = 0.0;

        for (const float grid : { 0.5f, 0.75f, 1.0f })
        {
            auto p = fresh();
            setKnob(*p, "ENERGY", 1.0f);
            setKnob(*p, "COMPLEXITY", grid == 0.5f ? 1.0f : 0.5f);     // every chain on for the slowest case
            setKnob(*p, "CHARACTER", grid == 0.5f ? 0.0f : (grid == 0.75f ? 1.0f : 0.5f));   // ping-pong, analogue, clean
            setKnob(*p, "WANDER", grid == 0.5f ? 1.0f : (grid == 0.75f ? 0.0f : 1.0f));       // timing, timbre, timing
            setKnob(*p, "DIFFUSE", grid == 0.5f ? 0.0f : (grid == 0.75f ? 1.0f : 0.0f));      // left, right, left
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "GRID", grid);
            setDb(*p, "INPUT", 12.0f);

            const auto r = run(*p, 20 * sec, noise(1.0, 21));

            for (const float x : r.l)
            {
                ok = ok && std::isfinite(x);
                worstPeak = std::max(worstPeak, static_cast<double>(std::abs(x)));
            }

            // Then 60 s of silence. 1/4 at 0.92 takes longer, so only the shorter two must be quiet.
            const auto tail = run(*p, 60 * sec, nullptr);

            double last = 0.0;

            for (size_t i = 50 * sec; i < tail.l.size(); ++i)
                last = std::max(last, static_cast<double>(std::abs(tail.l[i])));

            if (grid > 0.6f)
                worstTail = std::max(worstTail, last);

            ok = ok && last < 0.1;
        }

        ok = ok && worstPeak <= 1.0 && worstTail < 1.0e-4;
        std::snprintf(text, sizeof text, "J. full-scale noise at Energy max, +12 dB in: peak %.3f, tail after 50 s %.1e", worstPeak, worstTail);
        check(text, ok);
    }

    // K. Sweeping GRID, ENERGY and MIX across the whole range makes no clicks.
    {
        auto p = fresh();
        setKnob(*p, "MIX", 0.5f);
        const double amplitude = 0.5;
        const double steady = amplitude * 2.0 * kPi * 1000.0 / fsRate;

        const auto r = run(*p, 30 * sec, sine(1000.0, amplitude), [&](long start)
        {
            const float t = static_cast<float>(start) / static_cast<float>(30 * sec);
            setKnob(*p, "GRID", t);
            setKnob(*p, "ENERGY", 1.0f - t);
            setKnob(*p, "ORBIT", t);
            setKnob(*p, "COMPLEXITY", 0.5f + 0.5f * std::sin(t * 12.0f));
            setKnob(*p, "PRESENCE", 0.5f + 0.5f * std::sin(t * 30.0f));
            setKnob(*p, "CHARACTER", 0.5f + 0.5f * std::sin(t * 17.0f));
            setKnob(*p, "GATE", 0.5f + 0.5f * std::sin(t * 23.0f));
            setKnob(*p, "WANDER", 0.5f + 0.5f * std::sin(t * 9.0f));
            setKnob(*p, "DIFFUSE", 0.5f + 0.5f * std::sin(t * 13.0f));
            setKnob(*p, "MIX", 0.5f + 0.5f * std::sin(t * 20.0f));
        });

        double worst = 0.0;

        for (size_t i = 1; i < r.l.size(); ++i)
            worst = std::max(worst, static_cast<double>(std::abs(r.l[i] - r.l[i - 1])));

        std::snprintf(text, sizeof text, "K. 30 s sweep of all nine main knobs and MIX: largest step %.4f (a full-scale 1 kHz sine's is %.4f)", worst, steady * 2.0);
        check(text, worst < 0.55);
    }

    // L. The result does not depend on the block size.
    {
        const auto in = noise(0.6, 33);
        auto make = [&](int block)
        {
            auto p = fresh();
            setKnob(*p, "ENERGY", 0.8f);
            setKnob(*p, "GRID", 0.625f);
            setKnob(*p, "ORBIT", 0.3f);
            setKnob(*p, "COMPLEXITY", 0.9f);
            setKnob(*p, "PRESENCE", 0.3f);
            setKnob(*p, "CHARACTER", 0.8f);
            setKnob(*p, "WANDER", 0.9f);
            setKnob(*p, "DIFFUSE", 0.15f);
            setKnob(*p, "MIX", 0.6f);
            return run(*p, 5 * sec, in, {}, block);
        };

        const auto a = make(64), b = make(512), c = make(333);
        double worst = 0.0;

        for (size_t i = 0; i < a.l.size(); ++i)
            worst = std::max({ worst, static_cast<double>(std::abs(a.l[i] - b.l[i])), static_cast<double>(std::abs(a.l[i] - c.l[i])) });

        std::snprintf(text, sizeof text, "L. block sizes 64, 512 and 333 agree: worst difference %.2e", worst);
        check(text, worst < 1.0e-6);

        // With the gate on, the cycle is re-read from the host position at each block. An edge that falls exactly
        // on a sample is nudged by a billionth of a cycle so it lands the same way for every block size.
        auto gated = [&](int block)
        {
            auto p = fresh();
            setKnob(*p, "GRID", 0.625f);
            setKnob(*p, "GATE", 0.0f);
            setKnob(*p, "MIX", 0.6f);
            return run(*p, 5 * sec, in, {}, block);
        };

        const auto g1 = gated(64), g2 = gated(512);
        long apart = 0;
        double biggest = 0.0;

        for (size_t i = 0; i < g1.l.size(); ++i)
        {
            const double d = std::abs(g1.l[i] - g2.l[i]);
            biggest = std::max(biggest, d);

            if (d > 1.0e-6)
                ++apart;
        }

        std::snprintf(text, sizeof text, "L2. with the square gate on, block sizes 64 and 512 agree: %ld of %zu samples differ, largest %.4f", apart, g1.l.size(), biggest);
        check(text, apart == 0);
    }

    // M. Sample rates 44.1, 48 and 96 kHz: the 1/4 echo is at half a second.
    {
        bool ok = true;
        std::string log;

        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            auto p = fresh(rate);
            setKnob(*p, "MIX", 1.0f);
            const Echo e = firstEcho(*p, 0.6, rate);
            ok = ok && e.position == std::lround(0.5 * rate);
            log += std::to_string(e.position) + " ";
        }

        std::snprintf(text, sizeof text, "M. sample rates 44.1, 48, 96 kHz: echo at %s", log.c_str());
        check(text, ok);
    }

    // N. State round trip, and an offline render repeats exactly.
    {
        auto a = fresh();
        setKnob(*a, "GRID", 0.25f);
        setKnob(*a, "ENERGY", 0.8f);
        setKnob(*a, "ORBIT", 0.2f);
        setKnob(*a, "COMPLEXITY", 0.9f);
        setKnob(*a, "PRESENCE", 0.1f);
        setKnob(*a, "CHARACTER", 0.8f);
        setKnob(*a, "GATE", 0.2f);
        setKnob(*a, "WANDER", 0.9f);
        setKnob(*a, "DIFFUSE", 0.8f);
        setKnob(*a, "LOOP_FB", 0.4f);
        setKnob(*a, "HOLD_LEN", 0.3f);
        setDb(*a, "HOLD_VOL", -4.0f);
        setKnob(*a, "LOOP_MIXBYP", 1.0f);
        setKnob(*a, "HOLD_MIXBYP", 1.0f);
        setDb(*a, "LOOP_VOL", -3.0f);
        setKnob(*a, "MIX", 0.6f);
        setSync(*a, false);
        setDb(*a, "INPUT", -6.0f);
        setDb(*a, "OUTPUT", 3.0f);
        a->setSeed(777);

        juce::MemoryBlock block;
        a->getStateInformation(block);

        auto b = std::make_unique<FluxionAudioProcessor>();
        b->setStateInformation(block.getData(), static_cast<int>(block.getSize()));
        b->setPlayConfigDetails(2, 2, fsRate, 512);
        b->prepareToPlay(fsRate, 512);

        bool ok = b->getSeed() == 777;

        for (const char* id : { "GRID", "ORBIT", "COMPLEXITY", "PRESENCE", "CHARACTER", "GATE", "WANDER", "DIFFUSE", "LOOP_FB", "LOOP_VOL", "HOLD_LEN", "HOLD_VOL", "LOOP_MIXBYP", "HOLD_MIXBYP", "ENERGY", "MIX", "SYNC_MS", "INPUT", "OUTPUT" })
            ok = ok && std::abs(a->apvts.getRawParameterValue(id)->load() - b->apvts.getRawParameterValue(id)->load()) < 1.0e-6f;

        // Dirty a's delay in real time, then render offline from both: the same result.
        run(*a, 2 * sec, noise(0.5, 4));
        a->setNonRealtime(true);
        b->setNonRealtime(true);

        const auto in = noise(0.4, 6);
        const auto ra = run(*a, 3 * sec, in);
        const auto rb = run(*b, 3 * sec, in);

        double worst = 0.0;

        for (size_t i = 0; i < ra.l.size(); ++i)
            worst = std::max(worst, static_cast<double>(std::abs(ra.l[i] - rb.l[i])));

        ok = ok && worst == 0.0;
        std::snprintf(text, sizeof text, "N. state round trip, and offline renders match exactly (worst %.1e)", worst);
        check(text, ok);
    }

    // O. A new instance gets its own seed.
    {
        FluxionAudioProcessor a, b;
        std::snprintf(text, sizeof text, "O. new instances have different seeds (%d, %d)", a.getSeed(), b.getSeed());
        check(text, a.getSeed() != b.getSeed());
    }

    // P. Value text.
    {
        auto p = fresh();
        auto textOf = [&](const char* id, float v01) { return p->apvts.getParameter(id)->getText(v01, 20); };
        bool ok = true;

        // Sync is on.
        ok = ok && textOf("GRID", 0.5f) == "1/4" && textOf("GRID", 0.0f) == "4 bars" && textOf("GRID", 1.0f) == "1/64"
                && textOf("GRID", 0.625f) == "1/8" && textOf("GRID", 0.25f) == "1 bar"
                && textOf("GRID", 0.5625f) == "1/8d" && textOf("GRID", 0.4375f) == "1/4d";

        setSync(*p, false);

        const juce::String noon = textOf("GRID", 0.5f), left = textOf("GRID", 0.0f), right = textOf("GRID", 1.0f);
        ok = ok && noon == "500 ms" && left == "8.00 s" && right.startsWith("31");

        const float typed = p->apvts.getParameter("GRID")->getValueForText("250 ms");
        ok = ok && std::abs(typed - 0.625f) < 0.002f;

        setSync(*p, true);
        const float typedDivision = p->apvts.getParameter("GRID")->getValueForText("1/16");
        const float typedDotted = p->apvts.getParameter("GRID")->getValueForText("1/8d");
        ok = ok && std::abs(typedDivision - 0.75f) < 0.002f && std::abs(typedDotted - 0.5625f) < 0.002f;

        ok = ok && textOf("ORBIT", 0.5f) == "1.00 kHz" && textOf("ORBIT", 0.0f) == "250 Hz" && textOf("ORBIT", 1.0f) == "4.00 kHz"
                && textOf("COMPLEXITY", 0.5f) == "0%" && textOf("COMPLEXITY", 1.0f) == "+100%"
                && textOf("DIFFUSE", 1.0f) == "+100%" && textOf("DIFFUSE", 0.25f) == "-50%" && textOf("GATE", 1.0f) == "+100%" && textOf("WANDER", 0.0f) == "-100%" && textOf("PRESENCE", 0.0f) == "-100%" && textOf("CHARACTER", 0.75f) == "+50%"
                && std::abs(p->apvts.getParameter("ORBIT")->getValueForText("500 Hz") - 0.25f) < 0.002f
                && textOf("ENERGY", 0.5f) == "0%" && textOf("ENERGY", 1.0f) == "+100%" && textOf("ENERGY", 0.0f) == "-100%"
                && textOf("MIX", 0.35f) == "35% wet";

        ok = ok && textOf("LOOP_FB", 0.5f) == "50%" && textOf("LOOP_SRC", 0.0f) == "Pre" && textOf("LOOP_SRC", 1.0f) == "Post"
                && textOf("LOOP_ARM", 1.0f) == "On" && textOf("HOLD", 1.0f) == "On"
                && textOf("HOLD_SRC", 0.0f) == "Pre" && textOf("HOLD_SRC", 0.5f) == "Post" && textOf("HOLD_SRC", 1.0f) == "Loop"
                && textOf("HOLD_LEN", 1.0f) == "100%" && textOf("LOOP_MIXBYP", 0.0f) == "In mix" && textOf("HOLD_MIXBYP", 1.0f) == "Bypass";

        auto* loopVolume = p->apvts.getParameter("LOOP_VOL");
        ok = ok && loopVolume->getText(loopVolume->convertTo0to1(0.0f), 20) == "0.0 dB" && loopVolume->getText(loopVolume->convertTo0to1(-60.0f), 20) == "-inf";

        auto* holdVolume = p->apvts.getParameter("HOLD_VOL");
        ok = ok && holdVolume->getText(holdVolume->convertTo0to1(0.0f), 20) == "0.0 dB" && holdVolume->getText(holdVolume->convertTo0to1(-60.0f), 20) == "-inf";

        auto* input = p->apvts.getParameter("INPUT");
        ok = ok && input->getText(input->convertTo0to1(-60.0f), 20) == "-inf" && input->getText(input->convertTo0to1(0.0f), 20) == "0.0 dB";

        std::snprintf(text, sizeof text, "P. value text: GRID 1/4, 4 bars, 1/64; MS %s, %s, %s; ENERGY, MIX, INPUT", noon.toRawUTF8(), left.toRawUTF8(), right.toRawUTF8());
        check(text, ok);
    }

    // Q. The meters read the input and the output.
    {
        auto p = fresh();
        setKnob(*p, "MIX", 0.0f);
        run(*p, sec, sine(440.0, 0.5));

        std::snprintf(text, sizeof text, "Q. meters: in %.3f, out %.3f (want about 0.5)", p->inputLevel.load(), p->outputLevel.load());
        check(text, std::abs(p->inputLevel.load() - 0.5f) < 0.01f && std::abs(p->outputLevel.load() - 0.5f) < 0.01f);
    }

    // R. The editor opens at the right size, and the switch follows the parameter.
    {
        auto p = fresh();
        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        const int w = editor->getWidth(), h = editor->getHeight();

        setSync(*p, false);
        run(*p, 4800, nullptr);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(120);

        std::snprintf(text, sizeof text, "R. editor %d x %d (want 900 x 644), Sync flag follows the switch: %s", w, h, p->syncDisplay.load() ? "no" : "yes");
        check(text, w == 900 && h == 644 && ! p->syncDisplay.load());
    }

    // S. A tempo change while playing moves the delay smoothly: no click, and it lands on the new time.
    {
        auto p = fresh();
        TestPlayHead host;
        p->setPlayHead(&host);
        setKnob(*p, "MIX", 0.5f);
        setKnob(*p, "ENERGY", 0.0f);

        const double amplitude = 0.5;
        const auto r = run(*p, 20 * sec, sine(1000.0, amplitude), [&](long start)
        {
            host.bpm = start < 5 * sec ? 120.0 : 100.0;
        });

        double worst = 0.0;

        for (size_t i = 1; i < r.l.size(); ++i)
            worst = std::max(worst, static_cast<double>(std::abs(r.l[i] - r.l[i - 1])));

        // After the glide, the delay is 600 ms (28800 samples): find it with an impulse in a second run.
        auto q = fresh();
        TestPlayHead slow; slow.bpm = 100.0;
        q->setPlayHead(&slow);
        setKnob(*q, "MIX", 1.0f);
        const Echo e = firstEcho(*q, 0.8);

        std::snprintf(text, sizeof text, "S. tempo change 120 to 100 BPM: largest step %.4f; 1/4 at 100 BPM lands at %ld (28800)", worst, e.position);
        check(text, worst < 0.25 && e.position == 28800);
    }

    // U. Complexity through the plugin: one echo at 12 o'clock, five at the right end, and the order of bands
    //    reverses on the left. 1/4 at 120 BPM is 500 ms, so the chains sit at 125, 250, 500, 1000 and 2000 ms.
    {
        auto windowEnergy = [](const Render& r, long from, long length)
        {
            double e = 0.0;

            for (long n = 0; n < length; ++n)
                e += static_cast<double>(r.l[static_cast<size_t>(from + n)]) * r.l[static_cast<size_t>(from + n)];

            return e;
        };

        auto goertzel = [](const Render& r, long from, long length, double hz)
        {
            double re = 0.0, im = 0.0;

            for (long n = 0; n < length; ++n)
            {
                const double phase = 2.0 * kPi * hz * static_cast<double>(n) / fsRate;
                re += r.l[static_cast<size_t>(from + n)] * std::cos(phase);
                im -= r.l[static_cast<size_t>(from + n)] * std::sin(phase);
            }

            return re * re + im * im;
        };

        auto render = [&](float complexity, float orbit)
        {
            auto p = fresh();
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "ENERGY", 0.0f);
            setKnob(*p, "ENERGY", 0.0f);
            setKnob(*p, "COMPLEXITY", complexity);
            setKnob(*p, "ORBIT", orbit);
            const long lead = static_cast<long>(0.4 * fsRate);
            return std::make_pair(lead, run(*p, lead + 3 * sec, [lead](long i) { return i == lead ? 0.5f : 0.0f; }));
        };

        const long at[5] = { 6000, 12000, 24000, 48000, 96000 };       // samples after the impulse

        const auto centre = render(0.5f, 0.5f);
        const auto right = render(1.0f, 0.5f);
        const auto left = render(0.0f, 0.5f);

        int sounding[3] {};
        std::string centrePattern;
        auto count = [&](const std::pair<long, Render>& r, int slot)
        {
            for (int w = 0; w < 5; ++w)
            {
                const bool on = windowEnergy(r.second, r.first + at[w], 4000) > 1.0e-6;
                sounding[slot] += on ? 1 : 0;

                if (slot == 0)
                    centrePattern += on ? "1" : "0";
            }
        };

        count(centre, 0);
        count(right, 1);
        count(left, 2);

        const long fast = right.first + at[0], slow = right.first + at[4];
        const double rightFastHigh = 10.0 * std::log10(goertzel(right.second, fast, 4096, 4000.0) / goertzel(right.second, fast, 4096, 250.0));
        const double rightSlowHigh = 10.0 * std::log10(goertzel(right.second, slow, 4096, 4000.0) / goertzel(right.second, slow, 4096, 250.0));
        const double leftFastHigh = 10.0 * std::log10(goertzel(left.second, left.first + at[0], 4096, 4000.0) / goertzel(left.second, left.first + at[0], 4096, 250.0));

        // Orbit moves the central band.
        const auto orbitLow = render(0.5f, 0.0f);
        const auto orbitHigh = render(0.5f, 1.0f);
        auto tilt = [&](const std::pair<long, Render>& r)
        {
            const long from = r.first + at[2];
            return 10.0 * std::log10(goertzel(r.second, from, 4096, 4000.0) / goertzel(r.second, from, 4096, 250.0));
        };

        const double tiltLow = tilt(orbitLow), tiltHigh = tilt(orbitHigh);

        // ENERGY at the left end still feeds back at 0.10, so the centre has its echo at 500 ms and the first
        // repeat at 1000 ms, and nothing at 125, 250 or 2000 ms.
        const bool ok = centrePattern == "00110" && sounding[1] == 5 && sounding[2] == 5
                     && rightFastHigh > 15.0 && rightSlowHigh < -15.0 && leftFastHigh < -15.0
                     && tiltHigh - tiltLow > 20.0;

        std::snprintf(text, sizeof text,
            "U. echo windows at 125, 250, 500, 1000, 2000 ms: centre %s, right end %d of 5, left end %d of 5; 4 kHz vs 250 Hz right fast %+.0f slow %+.0f, left fast %+.0f dB; Orbit tilt %+.0f to %+.0f dB",
            centrePattern.c_str(), sounding[1], sounding[2], rightFastHigh, rightSlowHigh, leftFastHigh, tiltLow, tiltHigh);
        check(text, ok);
    }

    // V. Crossing 12 o'clock on Complexity while playing makes no click.
    {
        auto p = fresh();
        setKnob(*p, "MIX", 0.5f);
        setKnob(*p, "ENERGY", 0.5f);

        const double amplitude = 0.5;

        const auto r = run(*p, 20 * sec, sine(1000.0, amplitude), [&](long start)
        {
            const float t = static_cast<float>(start) / static_cast<float>(20 * sec);
            setKnob(*p, "COMPLEXITY", 0.5f + 0.5f * std::sin(t * 40.0f));       // crosses 12 o'clock about 13 times
        });

        double worst = 0.0;

        for (size_t i = 1; i < r.l.size(); ++i)
            worst = std::max(worst, static_cast<double>(std::abs(r.l[i] - r.l[i - 1])));

        std::snprintf(text, sizeof text, "V. Complexity swung across 12 o'clock 13 times in 20 s: largest step %.4f", worst);
        check(text, worst < 0.35);
    }

    // W. Presence through the plugin: with every chain on, the added chains move against the central one by
    //    +9 dB at the right end and -12 dB at the left end.
    {
        auto addedAgainstCentral = [&](float presence)
        {
            auto p = fresh();
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "ENERGY", 0.0f);
            setKnob(*p, "COMPLEXITY", 1.0f);
            setKnob(*p, "PRESENCE", presence);

            const long lead = static_cast<long>(0.4 * fsRate);
            const auto r = run(*p, lead + 3 * sec, [lead](long i) { return i == lead ? 0.5f : 0.0f; });

            auto energyAt = [&](long from)
            {
                double e = 0.0;

                for (long n = 0; n < 6000; ++n)
                    e += static_cast<double>(r.l[static_cast<size_t>(lead + from + n)]) * r.l[static_cast<size_t>(lead + from + n)];

                return e;
            };

            return 10.0 * std::log10(energyAt(6000) / energyAt(24000));         // 125 ms (tertiary) against 500 ms (central)
        };

        const double centre = addedAgainstCentral(0.5f), right = addedAgainstCentral(1.0f), left = addedAgainstCentral(0.0f);

        std::snprintf(text, sizeof text, "W. Presence: added against central %+.1f dB at centre; right end %+.1f (want +9); left end %+.1f (want -12)",
                      centre, right - centre, left - centre);
        check(text, std::abs((right - centre) - 9.0) < 1.0 && std::abs((left - centre) + 12.0) < 1.0);
    }

    // X. Character through the plugin. Left: the repeats ping-pong. Right: the repeats get darker.
    {
        auto render = [&](float character)
        {
            auto p = fresh();
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "ENERGY", 0.7f);
            setKnob(*p, "GRID", 0.375f);                // position 6 of 17
            setKnob(*p, "CHARACTER", character);
            const long lead = static_cast<long>(0.4 * fsRate);
            return std::make_pair(lead, run(*p, lead + 4 * sec, [lead](long i) { return i == lead ? 0.5f : 0.0f; }));
        };

        // Grid position 6 (knob 0.375) is 1/2 note: 1000 ms at 120 BPM, 48000 samples. Repeats at 1 s, 2 s, 3 s.
        auto energyOf = [](const std::vector<float>& x, long from, long length)
        {
            double e = 0.0;

            for (long n = 0; n < length; ++n)
                e += static_cast<double>(x[static_cast<size_t>(from + n)]) * x[static_cast<size_t>(from + n)];

            return e;
        };

        auto share = [](const std::vector<float>& x, long from, long length, double hz)
        {
            double re = 0.0, im = 0.0, total = 0.0;

            for (long n = 0; n < length; ++n)
            {
                const double v = x[static_cast<size_t>(from + n)];
                const double phase = 2.0 * kPi * hz * static_cast<double>(n) / fsRate;
                re += v * std::cos(phase);
                im -= v * std::sin(phase);
                total += v * v;
            }

            return (re * re + im * im) / std::max(1.0e-30, total);
        };

        const auto pong = render(0.0f);
        const auto clean = render(0.5f);
        const auto dark = render(1.0f);

        const long d = 48000, w = 6000;
        const double l1 = energyOf(pong.second.l, pong.first + d, w), r1 = energyOf(pong.second.r, pong.first + d, w);
        const double l2 = energyOf(pong.second.l, pong.first + 2 * d, w), r2 = energyOf(pong.second.r, pong.first + 2 * d, w);
        const double cl1 = energyOf(clean.second.l, clean.first + d, w), cr1 = energyOf(clean.second.r, clean.first + d, w);

        const bool alternates = l1 > 1.0e-6 && r1 == 0.0 && r2 > 1.0e-8 && l2 < 0.01 * r2;
        const bool cleanBoth = cl1 > 1.0e-6 && cr1 > 1.0e-6;

        const double topClean = 10.0 * std::log10(share(clean.second.l, clean.first + 3 * d, w, 6000.0) / share(clean.second.l, clean.first + d, w, 6000.0));
        const double topDark = 10.0 * std::log10(share(dark.second.l, dark.first + 3 * d, w, 6000.0) / share(dark.second.l, dark.first + d, w, 6000.0));

        std::snprintf(text, sizeof text,
            "X. Character left: repeat 1 L %.1e R %.1e, repeat 2 L %.1e R %.1e; centre has both sides; right end loses top %+.1f dB against %+.1f at centre",
            l1, r1, l2, r2, topDark, topClean);
        check(text, alternates && cleanBoth && topDark < topClean - 2.0);
    }

    // Y. Gate through the plugin, locked to the host position. Grid 1/8 at 120 BPM is a 250 ms cycle.
    {
        auto levels = [&](float gateKnob)
        {
            auto p = fresh();
            TestPlayHead host;
            p->setPlayHead(&host);
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "ENERGY", 0.0f);
            setKnob(*p, "GRID", 0.625f);                // position 10 of 17: 1/8
            setKnob(*p, "GATE", gateKnob);

            const long total = 6 * sec;
            const auto r = run(*p, total, sine(1000.0, 0.5), [&](long start) { host.ppq = static_cast<double>(start) / fsRate * 2.0; });

            // Power in 24 bins of the cycle (12000 samples), over cycles 8 to 20. The loudest bin against the quietest.
            constexpr int bins = 24;
            double power[bins] {};
            long counts[bins] {};

            for (long n = 8 * 12000; n < 20 * 12000; ++n)
            {
                const int bin = static_cast<int>(std::fmod(static_cast<double>(n), 12000.0) / 12000.0 * bins);
                const double v = r.l[static_cast<size_t>(n)];
                power[bin] += v * v;
                ++counts[bin];
            }

            double loudest = 0.0, quietest = 1.0e30;

            for (int i = 0; i < bins; ++i)
            {
                const double rms = std::sqrt(power[i] / static_cast<double>(counts[i]));
                loudest = std::max(loudest, rms);
                quietest = std::min(quietest, rms);
            }

            return std::make_pair(loudest, quietest);
        };

        const auto centre = levels(0.5f), square = levels(0.0f), sineShape = levels(1.0f);

        const double centreDiff = toDb(centre.first / centre.second);
        const double squareDiff = toDb(square.first / std::max(1.0e-9, square.second));
        const double sineDiff = toDb(sineShape.first / std::max(1.0e-9, sineShape.second));

        std::snprintf(text, sizeof text, "Y. Gate, loudest against quietest part of the cycle: centre %+.2f dB; square (left end) %+.1f dB; sine (right end) %+.1f dB", centreDiff, squareDiff, sineDiff);
        check(text, std::abs(centreDiff) < 0.3 && squareDiff > 40.0 && sineDiff > 15.0);
    }

    // Z. Wander through the plugin: the dry signal is never touched, the left end does not move the timing,
    //    and the right end changes the sound.
    {
        // Dry untouched.
        auto p = fresh();
        setKnob(*p, "MIX", 0.0f);
        setKnob(*p, "WANDER", 1.0f);
        setKnob(*p, "ENERGY", 1.0f);
        const auto in = noise(0.5, 61);
        const auto r = run(*p, 5 * sec, in);
        double worst = 0.0;

        for (size_t i = static_cast<size_t>(sec / 5); i < r.l.size(); ++i)
            worst = std::max(worst, static_cast<double>(std::abs(r.l[i] - in(static_cast<long>(i)))));

        // Left end: the first echo is still exactly on time.
        auto q = fresh();
        setKnob(*q, "MIX", 1.0f);
        setKnob(*q, "WANDER", 0.0f);
        const Echo leftEnd = firstEcho(*q, 0.6);

        // Right end: after 30 s the output differs from the centre.
        auto render = [&](float wander)
        {
            auto w = fresh();
            setKnob(*w, "MIX", 1.0f);
            setKnob(*w, "ENERGY", 0.7f);
            setKnob(*w, "WANDER", wander);
            return run(*w, 40 * sec, noise(0.3, 62));
        };

        const auto centreRender = render(0.5f), rightRender = render(1.0f);
        double diff = 0.0, ref = 0.0;

        for (size_t i = 30 * sec; i < 40 * sec; ++i)
        {
            const double a = centreRender.l[i], b = rightRender.l[i];
            diff += (a - b) * (a - b);
            ref += a * a;
        }

        const double change = toDb(std::sqrt(diff / ref));

        std::snprintf(text, sizeof text, "Z. Wander: dry bit-exact (error %.1e); left end first echo at %ld (24000); right end differs from centre by %.1f dB after 30 s",
                      worst, leftEnd.position, change);
        check(text, worst == 0.0 && leftEnd.position == 24000 && change > -25.0);
    }

    // AA. Diffuse through the plugin: the first echo stays on time and unchanged, later repeats are softer and
    //     spread, and the repeats stay on the Grid. 1/2 note at 120 BPM is 1000 ms.
    {
        auto render = [&](float diffuse)
        {
            auto p = fresh();
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "ENERGY", 0.8f);
            setKnob(*p, "GRID", 0.375f);                // position 6 of 17: 1/2
            setKnob(*p, "DIFFUSE", diffuse);
            const long lead = static_cast<long>(0.4 * fsRate);
            const auto r = run(*p, lead + 4 * sec, [lead](long i) { return (i >= lead && i < lead + 4) ? 0.4f : 0.0f; });
            return std::make_pair(lead, r);
        };

        auto peakAt = [](const Render& r, long from, long length)
        {
            double peak = 0.0;

            for (long n = 0; n < length; ++n)
                peak = std::max(peak, static_cast<double>(std::abs(r.l[static_cast<size_t>(from + n)])));

            return peak;
        };

        auto centroid = [](const Render& r, long from, long length)
        {
            double total = 0.0, weighted = 0.0;

            for (long n = 0; n < length; ++n)
            {
                const double e = static_cast<double>(r.l[static_cast<size_t>(from + n)]) * r.l[static_cast<size_t>(from + n)];
                total += e;
                weighted += e * static_cast<double>(n);
            }

            return weighted / std::max(1.0e-30, total) - static_cast<double>(length) * 0.0;
        };

        const auto centre = render(0.5f), left = render(0.0f), right = render(1.0f);
        const long d = 48000, window = 3000;

        // Peak of the first echo (1 s) and the third repeat (3 s).
        const double c1 = peakAt(centre.second, centre.first + d - 500, window), l1 = peakAt(left.second, left.first + d - 500, window), r1 = peakAt(right.second, right.first + d - 500, window);
        const double c3 = peakAt(centre.second, centre.first + 3 * d - 500, window), l3 = peakAt(left.second, left.first + 3 * d - 500, window), r3 = peakAt(right.second, right.first + 3 * d - 500, window);

        // Where the third repeat's energy sits, in samples from 3 s.
        const double cc = centroid(centre.second, centre.first + 3 * d - 800, 4000) - 800.0;
        const double lc = centroid(left.second, left.first + 3 * d - 800, 4000) - 800.0;
        const double rc = centroid(right.second, right.first + 3 * d - 800, 4000) - 800.0;
        const double worstShiftMs = std::max(std::abs(lc - cc), std::abs(rc - cc)) / fsRate * 1000.0;

        const bool ok = std::abs(l1 / c1 - 1.0) < 0.01 && std::abs(r1 / c1 - 1.0) < 0.01
                     && r3 < 0.85 * c3 && l3 < 0.98 * c3 && worstShiftMs < 2.0;

        std::snprintf(text, sizeof text,
            "AA. Diffuse: first echo %.3f / %.3f / %.3f (left, centre, right); third repeat peak %.4f / %.4f / %.4f; third repeat centre moves %.2f ms at most",
            l1, c1, r1, l3, c3, r3, worstShiftMs);
        check(text, ok);
    }

    // BB to FF. The Loop through the plugin. A loop render and a render without it use the same input and settings,
    // so the difference between them is exactly the Loop's contribution.
    {
        struct LoopRun { Render withLoop, without; };

        // 120 BPM, Grid 1/4: a boundary every 24000 samples. ON in the block starting at 4608 (the next boundary is at
        // 24000), OFF in the block starting at 57344 (the next boundary is at 72000). So the loop is 48000 samples
        // long, taken from the input at 24000, and it plays from 72000.
        auto render = [&](bool loopOn, bool sync, bool post, float diffuse, std::function<void(FluxionAudioProcessor&, long)> extra)
        {
            auto p = fresh();
            TestPlayHead host;

            if (sync)
                p->setPlayHead(&host);

            setSync(*p, sync);
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "DIFFUSE", diffuse);
            setKnob(*p, "LOOP_SRC", post ? 1.0f : 0.0f);

            const auto in = noise(0.15, 90);

            return run(*p, 5 * sec, [&](long i) { return i < 3 * sec ? in(i) : 0.0f; }, [&](long start)
            {
                host.ppq = static_cast<double>(start) / fsRate * 2.0;

                if (loopOn && start == 4608)
                    setKnob(*p, "LOOP_ARM", 1.0f);

                if (loopOn && start == 57344)
                    setKnob(*p, "LOOP_ARM", 0.0f);

                if (extra)
                    extra(*p, start);
            });
        };

        const auto in = noise(0.15, 90);

        auto contribution = [&](const Render& a, const Render& b, size_t i) { return static_cast<double>(a.l[i]) - static_cast<double>(b.l[i]); };

        auto analyse = [&](const char* name, bool sync, bool post, bool strict)
        {
            const auto withLoop = render(true, sync, post, 0.5f, {});
            const auto without = render(false, sync, post, 0.5f, {});

            double before = 0.0;

            for (size_t i = 0; i < 72000; ++i)
                before = std::max(before, std::abs(contribution(withLoop, without, i)));

            long onset = -1;

            for (size_t i = 0; i < withLoop.l.size(); ++i)
                if (std::abs(contribution(withLoop, without, i)) > 1.0e-6)
                {
                    onset = static_cast<long>(i);
                    break;
                }

            // Pre: the loop is the input from 24000 to 72000, repeating every 48000 samples.
            double worstFirst = 0.0, worstSecond = 0.0, worstRepeat = 0.0;

            for (long n = 0; n < 48000; ++n)
            {
                const double a = contribution(withLoop, without, static_cast<size_t>(72000 + n));
                const double b = contribution(withLoop, without, static_cast<size_t>(120000 + n));
                const double c = contribution(withLoop, without, static_cast<size_t>(168000 + n));

                if (strict)
                    worstFirst = std::max(worstFirst, std::abs(a - static_cast<double>(in(24000 + n))));

                worstSecond = std::max(worstSecond, std::abs(a - b));
                worstRepeat = std::max(worstRepeat, std::abs(b - c));
            }

            std::snprintf(text, sizeof text, "%s: silent until the stop boundary (largest %.1e), first sample at %ld (want 72000), matches the input within %.1e, repeats within %.1e",
                          name, before, onset, worstFirst, std::max(worstSecond, worstRepeat));

            const bool ok = before < 1.0e-6 && onset == 72000 && (! strict || worstFirst < 2.0e-5) && worstSecond < 2.0e-5 && worstRepeat < 2.0e-5;
            check(text, ok);
        };

        analyse("BB. Loop, Sync, Pre", true, false, true);
        analyse("CC. Loop, MS mode (free-running clock), Pre", false, false, true);

        // DD. Post records the delay's output, not the input: the loop is different from Pre but starts at the same sample.
        {
            const auto post = render(true, true, true, 0.5f, {});
            const auto base = render(false, true, true, 0.5f, {});
            const auto pre = render(true, true, false, 0.5f, {});
            const auto preBase = render(false, true, false, 0.5f, {});

            long onset = -1;
            double difference = 0.0, energy = 0.0;

            for (size_t i = 0; i < post.l.size(); ++i)
                if (std::abs(contribution(post, base, i)) > 1.0e-6) { onset = static_cast<long>(i); break; }

            for (long n = 0; n < 48000; ++n)
            {
                const double a = contribution(post, base, static_cast<size_t>(72000 + n)), b = contribution(pre, preBase, static_cast<size_t>(72000 + n));
                difference += (a - b) * (a - b);
                energy += a * a;
            }

            std::snprintf(text, sizeof text, "DD. Loop Post: starts at %ld (want 72000), differs from Pre by %.1f dB of its own level", onset, 10.0 * std::log10(difference / std::max(1.0e-30, energy)));
            check(text, onset == 72000 && energy > 1.0 && difference > 0.1 * energy);
        }

        // EE. Diffuse and Loop feedback work on the playback: with Diffuse to the right the loop is softer than at centre.
        {
            const auto soft = render(true, true, false, 1.0f, {});
            const auto softBase = render(false, true, false, 1.0f, {});
            const auto flat = render(true, true, false, 0.5f, {});
            const auto flatBase = render(false, true, false, 0.5f, {});

            auto top = [&](const Render& a, const Render& b)
            {
                // Energy of the first difference (a high-pass by differencing), against total energy.
                double diff = 0.0, total = 0.0;

                for (long n = 1; n < 48000; ++n)
                {
                    const double x = contribution(a, b, static_cast<size_t>(72000 + n)), y = contribution(a, b, static_cast<size_t>(72000 + n - 1));
                    diff += (x - y) * (x - y);
                    total += x * x;
                }

                return diff / std::max(1.0e-30, total);
            };

            const double softTop = top(soft, softBase), flatTop = top(flat, flatBase);

            long onset = -1;

            for (size_t i = 0; i < soft.l.size(); ++i)
                if (std::abs(contribution(soft, softBase, i)) > 1.0e-6) { onset = static_cast<long>(i); break; }

            std::snprintf(text, sizeof text, "EE. Loop with Diffuse to the right: still starts at %ld, top share %.3f against %.3f at centre", onset, softTop, flatTop);
            check(text, onset == 72000 && softTop < 0.7 * flatTop);
        }

        // FF. CLEAR: the loop fades over 20 ms and is gone. The buttons spring back when the timer runs.
        {
            auto withClear = render(true, true, false, 0.5f, [](FluxionAudioProcessor& p, long start)
            {
                if (start == 8 * 512 * 20)         // 4.27 s
                    setKnob(p, "LOOP_CLEAR", 1.0f);
            });
            const auto base = render(false, true, false, 0.5f, {});

            const long at = 8 * 512 * 20;
            double before = 0.0, after = 0.0;

            for (long n = at - 2000; n < at; ++n) before += std::abs(contribution(withClear, base, static_cast<size_t>(n)));
            for (long n = at + 1500; n < at + 6000; ++n) after = std::max(after, std::abs(contribution(withClear, base, static_cast<size_t>(n))));

            // The input has stopped at 3 s, so the loop is the only difference.
            std::snprintf(text, sizeof text, "FF. CLEAR: loop level before %.2f, silent from 30 ms after (%.1e)", before, after);
            check(text, before > 10.0 && after < 1.0e-6);
        }

        // GG. The four bar limit ends the capture by itself, and the ON button falls back once the timer has run.
        {
            auto p = fresh();
            TestPlayHead host;
            p->setPlayHead(&host);
            setKnob(*p, "MIX", 1.0f);

            run(*p, 25 * sec, noise(0.1, 7), [&](long start)
            {
                host.ppq = static_cast<double>(start) / fsRate * 2.0;

                if (start == 4608)
                    setKnob(*p, "LOOP_ARM", 1.0f);
            });

            // 4 bars at 120 BPM is 8 s: the capture starts at 0.5 s and ends at 8.5 s, so by 25 s it is playing.
            const bool playing = static_cast<fluxion::LoopEngine::State>(p->loopState.load()) == fluxion::LoopEngine::State::Playback;
            const bool stillOn = p->apvts.getRawParameterValue("LOOP_ARM")->load() > 0.5f;

            juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
            const bool fellBack = p->apvts.getRawParameterValue("LOOP_ARM")->load() < 0.5f;

            std::snprintf(text, sizeof text, "GG. four bar limit: playing %s; ON still lit before the timer %s, back off after it %s",
                          playing ? "yes" : "no", stillOn ? "yes" : "no", fellBack ? "yes" : "no");
            check(text, playing && stillOn && fellBack);
        }

        // HH. ON in playback records a replacement. 5 s of render: first loop 0.5 s to 1.5 s, replacement 2.0 s to 3.0 s.
        {
            auto p = fresh();
            TestPlayHead host;
            p->setPlayHead(&host);
            setKnob(*p, "MIX", 1.0f);
            setKnob(*p, "ENERGY", 0.0f);

            auto state = [&] { return static_cast<fluxion::LoopEngine::State>(p->loopState.load()); };
            std::vector<fluxion::LoopEngine::State> seen;

            run(*p, 6 * sec, noise(0.1, 8), [&](long start)
            {
                host.ppq = static_cast<double>(start) / fsRate * 2.0;

                if (start == 4608)  setKnob(*p, "LOOP_ARM", 1.0f);      // boundary 0.5 s
                if (start == 57344) setKnob(*p, "LOOP_ARM", 0.0f);      // boundary 1.5 s
                if (start == 80384) setKnob(*p, "LOOP_ARM", 1.0f);      // replacement: boundary 2.0 s (96000)
                if (start == 129536) setKnob(*p, "LOOP_ARM", 0.0f);     // boundary 3.0 s (144000)

                if (seen.empty() || seen.back() != state())
                    seen.push_back(state());
            });

            using S = fluxion::LoopEngine::State;
            const bool ok = seen.size() >= 8 && seen[1] == S::StartScheduled && seen[2] == S::Recording && seen[3] == S::StopScheduled
                         && seen[4] == S::Playback && seen[5] == S::StartScheduled && seen[6] == S::Recording && seen.back() == S::Playback;

            std::snprintf(text, sizeof text, "HH. ON in playback: %zu state changes, replaced by a second capture and playing again", seen.size());
            check(text, ok);
        }
    }

    // II to LL. MIX BYPASS and the Hold, through the plugin. Renders with and without the layer share an input and
    // settings, so the difference between them is exactly that layer.
    {
        const long total = 5 * sec;

        // Loop: ON in the block at 4608, OFF in the block at 57344: a 48000 sample loop from the input at 24000,
        // playing from 72000 (120 BPM, Grid 1/4). Hold: pressed in the block at 48128 (94 x 512), released at 100352.
        auto render = [&](bool useLoop, bool useHold, float mix, bool loopBypass, bool holdBypass, int holdSource, bool sync)
        {
            auto p = fresh();
            TestPlayHead host;

            if (sync)
                p->setPlayHead(&host);

            setSync(*p, sync);
            setKnob(*p, "MIX", mix);
            setKnob(*p, "LOOP_MIXBYP", loopBypass ? 1.0f : 0.0f);
            setKnob(*p, "HOLD_MIXBYP", holdBypass ? 1.0f : 0.0f);
            setKnob(*p, "HOLD_SRC", static_cast<float>(holdSource) / 2.0f);

            const auto in = noise(0.1, 91);

            return run(*p, total, in, [&](long start)
            {
                host.ppq = static_cast<double>(start) / fsRate * 2.0;

                if (useLoop && start == 4608)   setKnob(*p, "LOOP_ARM", 1.0f);
                if (useLoop && start == 57344)  setKnob(*p, "LOOP_ARM", 0.0f);
                if (useHold && start == 48128)  setKnob(*p, "HOLD", 1.0f);
                if (useHold && start == 100352) setKnob(*p, "HOLD", 0.0f);
            });
        };

        const auto in = noise(0.1, 91);
        auto diffOf = [](const Render& a, const Render& b, long i) { return static_cast<double>(a.l[static_cast<size_t>(i)]) - static_cast<double>(b.l[static_cast<size_t>(i)]); };

        // II. The Loop in the mix fades with MIX; with its switch on it plays at MIX 0%.
        {
            const auto inMix = render(true, false, 0.0f, false, false, 0, true);
            const auto bypass = render(true, false, 0.0f, true, false, 0, true);

            double inMixError = 0.0, bypassError = 0.0;
            long onset = -1;

            // (MIX is set after prepare, so it glides to 0% over its first 30 ms: look from 0.1 s on.)
            for (long i = 4800; i < total; ++i)
            {
                inMixError = std::max(inMixError, std::abs(static_cast<double>(inMix.l[static_cast<size_t>(i)]) - in(i)));

                if (onset < 0 && i > 20000 && std::abs(static_cast<double>(bypass.l[static_cast<size_t>(i)]) - in(i)) > 1.0e-6)
                    onset = i;
            }

            // The bypassed loop is added to the dry signal: output = input + loop (the input at 24000 onwards).
            for (long n = 0; n < 48000; ++n)
                bypassError = std::max(bypassError, std::abs(static_cast<double>(bypass.l[static_cast<size_t>(72000 + n)]) - in(72000 + n) - in(24000 + n)));

            std::snprintf(text, sizeof text, "II. Loop at MIX 0%%: in the mix it is silent (output = input, error %.1e); bypassing, it starts at %ld (want 72000) and adds the loop (error %.1e)",
                          inMixError, onset, bypassError);
            check(text, inMixError < 1.0e-6 && onset == 72000 && bypassError < 2.0e-5);
        }

        // JJ. Hold, retroactive: pressed at 48128 it repeats the audio from 24128 to 48128, from the press, exactly,
        //     and again every 24000 samples. Released at 100352 it fades over 50 ms and is gone.
        auto holdChecks = [&](const char* name, bool sync)
        {
            const auto withHold = render(false, true, 1.0f, false, false, 0, sync);
            const auto without = render(false, false, 1.0f, false, false, 0, sync);

            double before = 0.0, first = 0.0, second = 0.0, after = 0.0;
            long onset = -1;

            for (long i = 0; i < 48128; ++i)
                before = std::max(before, std::abs(diffOf(withHold, without, i)));

            for (long i = 40000; i < total && onset < 0; ++i)
                if (std::abs(diffOf(withHold, without, i)) > 1.0e-6)
                    onset = i;

            // The seam crossfade takes the last 10% (2400 samples) of each repeat, and the fade-in the first 96.
            for (long k = 200; k < 24000 - 2400 - 1; ++k)
            {
                first = std::max(first, std::abs(diffOf(withHold, without, 48128 + k) - in(48128 - 24000 + k)));
                second = std::max(second, std::abs(diffOf(withHold, without, 48128 + 24000 + k) - in(48128 - 24000 + k)));
            }

            for (long i = 100352 + 2600; i < total; ++i)
                after = std::max(after, std::abs(diffOf(withHold, without, i)));

            std::snprintf(text, sizeof text, "%s: silent before the press (%.1e), sound at %ld (want 48128), the last 24000 samples before the press repeat exactly (error %.1e, again %.1e), silent after the release fade (%.1e)",
                          name, before, onset, first, second, after);
            check(text, before < 1.0e-6 && onset >= 48128 && onset < 48128 + 120 && first < 2.0e-5 && second < 2.0e-5 && after < 1.0e-6);
        };

        holdChecks("JJ. Hold, Sync", true);
        holdChecks("KK. Hold, MS mode", false);

        // LL. Hold's mix switch: at MIX 0% a Hold in the mix is silent, a bypassing Hold adds to the input.
        {
            const auto inMix = render(false, true, 0.0f, false, false, 0, true);
            const auto bypass = render(false, true, 0.0f, false, true, 0, true);

            double silent = 0.0, added = 0.0;

            for (long i = 4800; i < total; ++i)
                silent = std::max(silent, std::abs(static_cast<double>(inMix.l[static_cast<size_t>(i)]) - in(i)));

            for (long k = 200; k < 24000 - 2400 - 1; ++k)
                added = std::max(added, std::abs(static_cast<double>(bypass.l[static_cast<size_t>(48128 + k)]) - in(48128 + k) - in(48128 - 24000 + k)));

            std::snprintf(text, sizeof text, "LL. Hold at MIX 0%%: in the mix it is silent (error %.1e); bypassing, it adds the held audio (error %.1e)", silent, added);
            check(text, silent < 1.0e-6 && added < 2.0e-5);
        }

        // MM. Hold's source: Post records the delay's output, so the repeat is not the input.
        {
            const auto post = render(false, true, 1.0f, false, false, 1, true);
            const auto postBase = render(false, false, 1.0f, false, false, 1, true);
            const auto pre = render(false, true, 1.0f, false, false, 0, true);
            const auto preBase = render(false, false, 1.0f, false, false, 0, true);

            double difference = 0.0, energy = 0.0;

            for (long k = 200; k < 20000; ++k)
            {
                const double a = diffOf(post, postBase, 48128 + k), b = diffOf(pre, preBase, 48128 + k);
                difference += (a - b) * (a - b);
                energy += a * a;
            }

            std::snprintf(text, sizeof text, "MM. Hold source: Post differs from Pre by %.1f dB of its own level", 10.0 * std::log10(difference / std::max(1.0e-30, energy)));
            check(text, energy > 1.0 && difference > 0.1 * energy);
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // Stage 6: integration. Every parameter, every layer, extreme settings and host behaviour.

    // The continuous parameters and the buttons, by ID.
    static const char* const continuous[] = { "GRID", "ORBIT", "COMPLEXITY", "PRESENCE", "ENERGY", "GATE", "CHARACTER", "DIFFUSE", "WANDER",
                                              "MIX", "INPUT", "OUTPUT", "LOOP_VOL", "LOOP_FB", "HOLD_LEN", "HOLD_VOL" };

    // NN. Every parameter swept end to end while the Loop plays and the Hold repeats: no click, nothing non-finite.
    {
        double worstOverall = 0.0;
        std::string worstName;
        bool ok = true;

        for (const char* id : continuous)
        {
            auto p = fresh();
            setKnob(*p, "MIX", 0.5f);
            setKnob(*p, "ENERGY", 0.7f);

            const double amplitude = 0.2;
            const double sweepSeconds = 4.0;

            const auto r = run(*p, 10 * sec, sine(1000.0, amplitude), [&](long start)
            {
                if (start == 4608)   setKnob(*p, "LOOP_ARM", 1.0f);
                if (start == 57344)  setKnob(*p, "LOOP_ARM", 0.0f);
                if (start == 134144) setKnob(*p, "HOLD", 1.0f);

                const double t = static_cast<double>(start) / fsRate - 4.0;

                if (t >= 0.0 && t <= sweepSeconds)
                    setKnob(*p, id, static_cast<float>(t / sweepSeconds));
            });

            double worst = 0.0;

            for (size_t i = 1; i < r.l.size(); ++i)
            {
                ok = ok && std::isfinite(r.l[i]) && std::abs(r.l[i]) <= 1.0f;

                if (i > static_cast<size_t>(4 * sec))
                    worst = std::max(worst, static_cast<double>(std::abs(r.l[i] - r.l[i - 1])));
            }

            if (worst > worstOverall) { worstOverall = worst; worstName = id; }

            ok = ok && worst < 0.5;
        }

        std::snprintf(text, sizeof text, "NN. 16 parameters swept end to end with every layer playing: finite, within 1.0, largest step %.3f (%s) against a limit of 0.5", worstOverall, worstName.c_str());
        check(text, ok);
    }

    // OO. The switches thrown at random, every block, for 20 s: nothing breaks and nothing clicks.
    {
        auto p = fresh();
        setKnob(*p, "MIX", 0.5f);
        setKnob(*p, "ENERGY", 0.8f);
        setKnob(*p, "COMPLEXITY", 0.9f);
        std::mt19937 rng(5);

        const auto r = run(*p, 20 * sec, sine(500.0, 0.2), [&](long)
        {
            for (const char* id : { "SYNC_MS", "LOOP_SRC", "LOOP_MIXBYP", "HOLD_MIXBYP", "LOOP_ARM", "HOLD" })
                if (rng() % 7 == 0)
                    setKnob(*p, id, (rng() & 1) ? 1.0f : 0.0f);

            if (rng() % 11 == 0) setKnob(*p, "LOOP_CLEAR", 1.0f);
            if (rng() % 5 == 0) setKnob(*p, "HOLD_SRC", static_cast<float>(rng() % 3) / 2.0f);
            if (rng() % 3 == 0) setKnob(*p, "LOOP_CLEAR", 0.0f);
        });

        bool ok = true;
        double worst = 0.0;

        for (size_t i = 1; i < r.l.size(); ++i)
        {
            ok = ok && std::isfinite(r.l[i]) && std::abs(r.l[i]) <= 1.0f;
            worst = std::max(worst, static_cast<double>(std::abs(r.l[i] - r.l[i - 1])));
        }

        // A layer starting or stopping at a boundary can step by the size of the signal. A constant 0.2 sine does not exceed 1.
        std::snprintf(text, sizeof text, "OO. every switch thrown at random every block for 20 s: finite, within 1.0, largest step %.3f", worst);
        check(text, ok && worst < 1.0);
    }

    // PP. Extreme tempos: 20 and 300 BPM at every Grid position, all five chains, high feedback, Loop and Hold in use.
    {
        bool ok = true;
        double peak = 0.0;

        for (const double bpm : { 20.0, 300.0 })
            for (int g = 0; g < 17; ++g)
            {
                auto p = fresh();
                TestPlayHead host;
                host.bpm = bpm;
                p->setPlayHead(&host);
                setKnob(*p, "GRID", static_cast<float>(g) / 16.0f);
                setKnob(*p, "COMPLEXITY", g % 2 ? 1.0f : 0.0f);
                setKnob(*p, "ENERGY", 1.0f);
                setKnob(*p, "MIX", 0.7f);

                const auto r = run(*p, 4 * sec, noise(0.3, 10 + g), [&](long start)
                {
                    host.ppq = static_cast<double>(start) / fsRate * bpm / 60.0;

                    if (start == 4608) setKnob(*p, "LOOP_ARM", 1.0f);
                    if (start == 100352) setKnob(*p, "HOLD", 1.0f);
                });

                for (size_t i = 0; i < r.l.size(); ++i)
                {
                    ok = ok && std::isfinite(r.l[i]) && std::isfinite(r.r[i]);
                    peak = std::max({ peak, static_cast<double>(std::abs(r.l[i])), static_cast<double>(std::abs(r.r[i])) });
                }
            }

        std::snprintf(text, sizeof text, "PP. 20 and 300 BPM at all 17 Grid positions with every layer: finite, peak %.3f", peak);
        check(text, ok && peak <= 1.0);
    }

    // QQ. Block sizes of 1, 7 and 4096, and an empty buffer, all give the same result as 512.
    {
        const auto in = noise(0.3, 71);
        auto make = [&](int block)
        {
            auto p = fresh();
            setKnob(*p, "ENERGY", 0.8f);
            setKnob(*p, "GRID", 0.6f);
            setKnob(*p, "ORBIT", 0.3f);
            setKnob(*p, "COMPLEXITY", 0.9f);
            setKnob(*p, "PRESENCE", 0.3f);
            setKnob(*p, "CHARACTER", 0.8f);
            setKnob(*p, "WANDER", 0.9f);
            setKnob(*p, "DIFFUSE", 0.2f);
            setKnob(*p, "GATE", 0.1f);
            setKnob(*p, "MIX", 0.6f);
            return run(*p, 2 * sec, in, {}, block);
        };

        const auto reference = make(512);
        double worst = 0.0;

        for (const int block : { 1, 7, 4096 })
        {
            const auto r = make(block);

            for (size_t i = 0; i < reference.l.size(); ++i)
                worst = std::max(worst, static_cast<double>(std::abs(r.l[i] - reference.l[i])));
        }

        // An empty buffer is a legal call.
        auto p = fresh();
        juce::AudioBuffer<float> empty(2, 0);
        juce::MidiBuffer midi;
        p->processBlock(empty, midi);

        std::snprintf(text, sizeof text, "QQ. block sizes 1, 7 and 4096 agree with 512 (worst difference %.1e); an empty buffer is fine", worst);
        check(text, worst < 1.0e-6);
    }

    // RR. Sample rates from 44.1 to 192 kHz, all layers: finite and bounded. Memory per instance for each.
    {
        bool ok = true;
        std::string log;

        for (const double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        {
            auto p = fresh(rate);
            setKnob(*p, "COMPLEXITY", 1.0f);
            setKnob(*p, "ENERGY", 0.9f);
            setKnob(*p, "MIX", 0.6f);
            setKnob(*p, "CHARACTER", 0.9f);
            setKnob(*p, "DIFFUSE", 0.9f);

            const long samples = static_cast<long>(6 * rate);
            const auto r = run(*p, samples, noise(0.3, 33), [&](long start)
            {
                if (start == 4608)  setKnob(*p, "LOOP_ARM", 1.0f);
                if (start == static_cast<long>(3.1 * rate) / 512 * 512) setKnob(*p, "HOLD", 1.0f);
            }, 512);

            for (size_t i = 0; i < r.l.size(); ++i)
                ok = ok && std::isfinite(r.l[i]) && std::abs(r.l[i]) <= 1.0f;

            // Memory: five chains of two lines (a power of two at least 16 s), the 60 s Loop and the 32 s Hold ring, in MB.
            auto pow2 = [](double v) { double s = 1.0; while (s < v) s *= 2.0; return s; };
            const double chains = 5.0 * 2.0 * pow2(16.0 * rate + 8.0) * 4.0;
            const double loopBuffer = 2.0 * 60.0 * rate * 4.0, holdBuffer = 2.0 * 32.0 * rate * 4.0;
            char piece[64];
            std::snprintf(piece, sizeof piece, "%.0f kHz %.0f MB; ", rate / 1000.0, (chains + loopBuffer + holdBuffer) / 1.0e6);
            log += piece;
        }

        std::snprintf(text, sizeof text, "RR. 44.1, 48, 88.2, 96, 192 kHz with every layer: finite, bounded. Memory per instance: %s", log.c_str());
        check(text, ok);
    }

    // SS. Transport chaos while the Loop records and the Hold holds: stops, starts, jumps, tempo and signature changes.
    {
        auto p = fresh();
        TestPlayHead host;
        p->setPlayHead(&host);
        setKnob(*p, "MIX", 0.7f);
        setKnob(*p, "ENERGY", 0.8f);
        std::mt19937 rng(77);
        bool ok = true;
        double ppq = 0.0;

        const auto r = run(*p, 60 * sec, noise(0.2, 5), [&](long)
        {
            if (rng() % 9 == 0)  host.playing = (rng() & 1) != 0;
            if (rng() % 13 == 0) ppq = static_cast<double>(rng() % 4000) / 10.0;            // a jump
            if (rng() % 17 == 0) host.bpm = 20.0 + static_cast<double>(rng() % 280);
            if (rng() % 19 == 0) { host.numerator = 1 + static_cast<int>(rng() % 12); host.denominator = 1 << (1 + rng() % 4); }
            ppq += 512.0 / fsRate * host.bpm / 60.0;
            host.ppq = ppq;

            if (rng() % 15 == 0) setKnob(*p, "LOOP_ARM", (rng() & 1) ? 1.0f : 0.0f);
            if (rng() % 15 == 0) setKnob(*p, "HOLD", (rng() & 1) ? 1.0f : 0.0f);
            if (rng() % 8 == 0)  setKnob(*p, "GRID", static_cast<float>(rng() % 17) / 16.0f);
        });

        for (size_t i = 0; i < r.l.size(); ++i)
            ok = ok && std::isfinite(r.l[i]) && std::abs(r.l[i]) <= 1.0f;

        // Then everything off: the Loop clears and the Hold releases.
        setKnob(*p, "LOOP_CLEAR", 1.0f);
        setKnob(*p, "HOLD", 0.0f);
        host.playing = true;
        run(*p, 3 * sec, nullptr);

        const bool idle = static_cast<fluxion::LoopEngine::State>(p->loopState.load()) == fluxion::LoopEngine::State::Idle
                       && static_cast<fluxion::HoldEngine::State>(p->holdState.load()) == fluxion::HoldEngine::State::Idle;

        std::snprintf(text, sizeof text, "SS. 60 s of random stops, starts, jumps, tempo and signature changes: finite, bounded, and the Loop and Hold come back to Idle: %s", idle ? "yes" : "no");
        check(text, ok && idle);
    }

    // TT. Denormals: after loud noise, long silence with feedback up costs no more than the noise did.
    {
        auto p = fresh();
        setKnob(*p, "ENERGY", 1.0f);
        setKnob(*p, "COMPLEXITY", 1.0f);
        setKnob(*p, "CHARACTER", 0.8f);
        setKnob(*p, "DIFFUSE", 0.8f);
        setKnob(*p, "MIX", 0.6f);

        auto timed = [&](long samples, const std::function<float(long)>& in)
        {
            const auto start = std::chrono::steady_clock::now();
            run(*p, samples, in);
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / (static_cast<double>(samples) / fsRate);
        };

        const double loud = timed(10 * sec, noise(0.8, 3));
        const double quiet = timed(60 * sec, nullptr);

        std::snprintf(text, sizeof text, "TT. denormals: cost per second of audio, loud noise %.4f s, then 60 s of decaying silence %.4f s (ratio %.2f)", loud, quiet, quiet / loud);
        check(text, quiet < 3.0 * loud);
    }

    // UU. The centre state, measured and reported (the numbers to compare release to release).
    {
        auto p = fresh();
        const auto r = run(*p, 8 * sec, sine(1000.0, std::pow(10.0, -18.0 / 20.0)));
        const double inRms = std::pow(10.0, -18.0 / 20.0) / std::sqrt(2.0);
        const double outRms = rmsOf(r.l, 4 * sec, 8 * sec);

        // Silent input gives exact silence; the default delay lands at 500 ms and the first repeat's level.
        auto q = fresh();
        const Echo e = firstEcho(*q, 0.6);

        // A steady tone adds to its own echo, so the level changes by a few dB (the comb of a delay), up to about +5 dB
        // at 35% wet. This number is recorded to compare release to release, not a limit on the sound.
        std::snprintf(text, sizeof text, "UU. centre state (defaults): 1 kHz at -18 dBFS changes by %+.2f dB (a tone adds to its own echo); silent input gives exact silence (check C); first echo at %ld samples (500 ms)",
                      toDb(outRms / inRms), e.position);
        check(text, std::abs(toDb(outRms / inRms)) < 6.0 && e.position == 24000);
    }

    // T. CPU: 60 s of stereo audio at 48 kHz, 512 sample blocks, highest Energy.
    {
        auto p = fresh();
        setKnob(*p, "ENERGY", 1.0f);
        setKnob(*p, "COMPLEXITY", 1.0f);          // all five chains
        setKnob(*p, "CHARACTER", 1.0f);           // with the oversampled analogue stage in every loop
        setKnob(*p, "WANDER", 1.0f);
        setKnob(*p, "GATE", 0.0f);
        setKnob(*p, "DIFFUSE", 1.0f);
        setKnob(*p, "MIX", 0.5f);

        const auto start = std::chrono::steady_clock::now();
        run(*p, 60 * sec, noise(0.5, 77));
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

        std::snprintf(text, sizeof text, "T. cost with all five chains, the analogue stage, Wander, Gate and Diffuse: 60 s of audio in %.2f s, %.2f%% of one core (includes the test's own noise and copying)", seconds, seconds / 60.0 * 100.0);
        check(text, seconds < 60.0 * 0.25);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
