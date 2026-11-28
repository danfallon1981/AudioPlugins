#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cstdio>
#include <random>

static double fsRate = 48000.0;

static void setKnob(OortAudioProcessor& p, const char* id, float v01)
{
    auto* prm = p.apvts.getParameter(id);
    prm->setValueNotifyingHost(v01);
}
static void setChoice(OortAudioProcessor& p, const char* id, int index, int count)
{
    setKnob(p, id, (float) index / (float) (count - 1));
}

struct Render { std::vector<float> l, r; };

// events: (sampleIndex, noteNumber, on?)
struct Ev { int at; int note; bool on; };

static Render run(OortAudioProcessor& p, int totalSamples, const std::vector<Ev>& events,
                  std::function<float(int)> input)
{
    Render out; out.l.reserve(totalSamples); out.r.reserve(totalSamples);
    const int block = 512;
    juce::AudioBuffer<float> buf(2, block);
    for (int start = 0; start < totalSamples; start += block)
    {
        const int n = std::min(block, totalSamples - start);
        buf.setSize(2, n, false, false, true);
        for (int i = 0; i < n; ++i) { float x = input ? input(start + i) : 0.f; buf.setSample(0, i, x); buf.setSample(1, i, x); }
        juce::MidiBuffer midi;
        for (auto& e : events)
            if (e.at >= start && e.at < start + n)
                midi.addEvent(e.on ? juce::MidiMessage::noteOn(1, e.note, (juce::uint8) 100) : juce::MidiMessage::noteOff(1, e.note), e.at - start);
        p.processBlock(buf, midi);
        for (int i = 0; i < n; ++i) { out.l.push_back(buf.getSample(0, i)); out.r.push_back(buf.getSample(1, i)); }
    }
    return out;
}

static double goertzel(const std::vector<float>& x, int from, int to, double f)
{
    double c = 0, s = 0; const double w = 2 * 3.14159265358979 * f / fsRate;
    for (int i = from; i < to; ++i) { c += x[i] * std::cos(w * i); s += x[i] * std::sin(w * i); }
    return std::sqrt(c * c + s * s) * 2.0 / (to - from);
}
static double peakFreq(const std::vector<float>& x, int from, int to, double lo, double hi)
{
    double best = 0, bf = 0;
    for (double f = lo; f < hi; f += 0.25) { double m = goertzel(x, from, to, f); if (m > best) { best = m; bf = f; } }
    return bf;
}
static float peakOf(const std::vector<float>& x, int from, int to)
{
    float m = 0; for (int i = from; i < to; ++i) m = std::max(m, std::abs(x[i])); return m;
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    if (argc > 1 && std::string(argv[1]) == "notes")
    {
        // For every note from 48 to 84, hold it for 3 s and measure how loud it is once it has settled.
        for (float mix : { 0.5f, 0.0f })
        {
            std::printf("\nMIX %.1f, defaults otherwise (TIME at noon, FORM 0), plain sine generator, VCA open\n", mix);
            std::printf("note  freq(Hz)  settled level   predicted\n");
            double reference = 0;
            std::vector<std::tuple<int, double, double, double>> rows;
            for (int note = 48; note <= 84; ++note)
            {
                auto p = std::make_unique<OortAudioProcessor>(); p->setPlayConfigDetails(2, 2, fsRate, 512); p->prepareToPlay(fsRate, 512);
                setKnob(*p, "GEN_LEVEL", 1.f); setChoice(*p, "GEN_WAVE", 1, 5); setKnob(*p, "MIX", mix);
                auto o = run(*p, 3 * 48000, { { 0, note, true } }, nullptr);
                const double f = 440.0 * std::pow(2.0, (note - 69) / 12.0);
                const double level = goertzel(o.l, 2 * 48000, 3 * 48000, f);
                const double predicted = (mix == 0.f) ? 1.0 : std::sqrt(2.0) * std::abs(std::cos(3.14159265358979 * f * 0.08));
                reference = std::max(reference, level); rows.emplace_back(note, f, level, predicted);
            }
            int dips = 0;
            for (auto& [note, f, level, predicted] : rows)
            {
                const bool dip = level < 0.3 * reference;
                if (dip) ++dips;
                if (dip || note == 60 || note == 62 || note == 71) std::printf("%4d  %8.2f  %8.3f (%5.1f%%)  %6.3f %s\n", note, f, level, 100.0 * level / reference, predicted, dip ? "<- weak" : "");
            }
            std::printf("%d of %zu notes are below 30%% of the loudest\n", dips, rows.size());
        }
        return 0;
    }

    if (argc > 1 && std::string(argv[1]) == "fixes")
    {
        struct Case { const char* name; const char* id; float value; };
        const Case cases[] = { { "default (TIME 0.50, FORM 0, MIX 0.5)", "TIME", 0.5f }, { "TIME nudged to 0.52", "TIME", 0.52f }, { "FORM raised to 0.3", "FORM", 0.3f }, { "MIX lowered to 0.3", "MIX", 0.3f }, { "MIX raised to 0.7", "MIX", 0.7f } };
        std::printf("settled level, percent of a clean note (note 62 / note 71 / note 60):\n");
        for (auto& c : cases)
        {
            std::printf("  %-38s", c.name);
            for (int note : { 62, 71, 60 })
            {
                auto p = std::make_unique<OortAudioProcessor>(); p->setPlayConfigDetails(2, 2, fsRate, 512); p->prepareToPlay(fsRate, 512);
                setKnob(*p, "GEN_LEVEL", 1.f); setChoice(*p, "GEN_WAVE", 1, 5); setKnob(*p, c.id, c.value);
                auto o = run(*p, 4 * 48000, { { 0, note, true } }, nullptr);
                const double f = 440.0 * std::pow(2.0, (note - 69) / 12.0);
                // loudest short-window level over the last two seconds, so slow wobble counts
                double weakest = 1e9, strongest = 0;
                for (int start = 2 * 48000; start + 4800 <= 4 * 48000; start += 4800) { double v = goertzel(o.l, start, start + 4800, f); weakest = std::min(weakest, v); strongest = std::max(strongest, v); }
                const double clean = 0.72 * (c.id == std::string("MIX") ? std::cos(c.value * 1.5707963) : 1.0);
                std::printf("  %5.1f%% (weakest window %5.1f%%)", 100.0 * strongest / 0.72, 100.0 * weakest / 0.72); (void) clean;
            }
            std::printf("\n");
        }
        return 0;
    }

    if (argc > 1 && std::string(argv[1]) == "snapshot")
    {
        auto p = std::make_unique<OortAudioProcessor>();
        p->setPlayConfigDetails(2, 2, fsRate, 512);
        p->prepareToPlay(fsRate, 512);
        setKnob(*p, "GEN_LEVEL", 0.6f); setKnob(*p, "DRIFT", 0.3f); setKnob(*p, "DRIFT_SPEED", 0.55f);
        setKnob(*p, "WARP", 0.25f); setKnob(*p, "FEED", 0.7f); setKnob(*p, "CELL", 0.62f); setKnob(*p, "FIELD", 0.35f);
        setKnob(*p, "BASIS_CV", 0.8f); setKnob(*p, "FORM_CV", 0.3f); setKnob(*p, "MIX", 0.6f); setKnob(*p, "FORM", 0.4f);
        setChoice(*p, "SEL_B", 1, 3); setChoice(*p, "VCA_SRC", 1, 3); setChoice(*p, "GEN_WAVE", 0, 5);
        run(*p, 9600, {}, [](int i) { return 0.5f * (float) std::sin(2 * 3.14159265358979 * 220.0 * i / fsRate); });
        std::unique_ptr<juce::AudioProcessorEditor> editor(p->createEditor());
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400);
        auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 1.0f);
        juce::File file(argc > 2 ? argv[2] : "/home/claude/oort_ui.png");
        file.deleteFile();
        juce::FileOutputStream out(file);
        juce::PNGImageFormat().writeImageToStream(image, out);
        std::printf("snapshot %dx%d written\n", image.getWidth(), image.getHeight());
        return 0;
    }

    int fails = 0;
    auto fresh = []() {
        auto p = std::make_unique<OortAudioProcessor>();
        p->setPlayConfigDetails(2, 2, fsRate, 512);
        p->prepareToPlay(fsRate, 512);
        return p;
    };
    const int sec = 48000;

    // A. generator on, VCA open: default note 48 = 130.81 Hz
    {
        auto p = fresh();
        setKnob(*p, "GEN_LEVEL", 1.f);
        auto o = run(*p, 2 * sec, {}, nullptr);
        double f = peakFreq(o.l, sec, 2 * sec, 100, 170);
        float pk = peakOf(o.l, sec, 2 * sec);
        std::printf("A. generator drone, VCA open: pitch %.2f Hz (want 130.81), peak %.3f %s\n", f, pk, (std::abs(f - 130.81) < 0.6 && pk > 0.05f) ? "OK" : "FAIL");
        if (!(std::abs(f - 130.81) < 0.6 && pk > 0.05f)) ++fails;
    }
    // B. VCA = MIDI: silent without a note, plays note 60, silent after release
    {
        auto p = fresh();
        setKnob(*p, "GEN_LEVEL", 1.f);
        setChoice(*p, "VCA_SRC", 1, 3);
        std::vector<Ev> ev = { { sec, 60, true }, { 2 * sec + 1000, 60, false } };
        auto o = run(*p, 4 * sec, ev, nullptr);
        float before = peakOf(o.l, 12000, sec - 100);
        double f = peakFreq(o.l, sec + 12000, 2 * sec, 200, 330);
        float during = peakOf(o.l, sec + 12000, 2 * sec);
        float after = peakOf(o.l, 3 * sec + 24000, 4 * sec);
        bool ok = before < 1e-3f && std::abs(f - 261.63) < 1.0 && during > 0.05f && after < 3e-3f;
        std::printf("B. VCA MIDI: before note %.5f, note 60 pitch %.2f Hz (want 261.63) peak %.3f, after release %.5f %s\n", before, f, during, after, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // C. BASIS transposes: +12 semitones (knob 0.75) from note 48 gives 261.6 Hz
    {
        auto p = fresh();
        setKnob(*p, "GEN_LEVEL", 1.f);
        setKnob(*p, "BASIS", 0.75f);
        auto o = run(*p, 2 * sec, {}, nullptr);
        double f = peakFreq(o.l, sec, 2 * sec, 200, 330);
        std::printf("C. BASIS +12 st: pitch %.2f Hz (want 261.63) %s\n", f, std::abs(f - 261.63) < 1.0 ? "OK" : "FAIL");
        if (!(std::abs(f - 261.63) < 1.0)) ++fails;
    }
    // D. Generator off, MIX fully dry: input passes through unchanged
    {
        auto p = fresh();
        setKnob(*p, "GEN_LEVEL", 0.f); setKnob(*p, "MIX", 0.f);
        auto o = run(*p, sec, {}, [](int i) { return 0.4f * (float) std::sin(2 * 3.14159265358979 * 1000 * i / fsRate); });
        double a = goertzel(o.l, 24000, 48000, 1000.0);
        std::printf("D. generator off, MIX dry: 1 kHz in at 0.400 -> out %.3f %s\n", a, std::abs(a - 0.4) < 0.01 ? "OK" : "FAIL");
        if (!(std::abs(a - 0.4) < 0.01)) ++fails;
    }
    // E. Algorithm other than A1B1 mutes the generator
    {
        auto p = fresh();
        setKnob(*p, "GEN_LEVEL", 1.f);
        setChoice(*p, "SEL_A", 1, 3);
        auto o = run(*p, 2 * sec, {}, nullptr);
        float pk = peakOf(o.l, sec, 2 * sec);
        std::printf("E. selector A = 2: generator silent, peak %.5f %s\n", pk, pk < 1e-4f ? "OK" : "FAIL");
        if (!(pk < 1e-4f)) ++fails;
    }
    // F. VCA = Audio: generator follows the input level
    {
        auto p = fresh();
        setKnob(*p, "GEN_LEVEL", 1.f);
        setChoice(*p, "VCA_SRC", 2, 3);
        setKnob(*p, "MIX", 0.f);
        // input: 1 s of quiet noise-free tone burst at 2 kHz between 1.0 s and 1.5 s, silence otherwise
        auto o = run(*p, 3 * sec, {}, [](int i) { return (i > 48000 && i < 72000) ? 0.3f * (float) std::sin(2 * 3.14159265358979 * 2000 * i / fsRate) : 0.f; });
        float quiet = peakOf(o.l, 12000, 40000);
        float loud = peakOf(o.l, 52000, 72000);
        float later = peakOf(o.l, 5 * sec / 2, 3 * sec);
        bool ok = quiet < 1e-3f && loud > 0.1f && later < 1e-3f;
        std::printf("F. VCA audio: silent %.5f, during input %.3f, after %.5f %s\n", quiet, loud, later, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // H. Default generator level is silent
    {
        auto p = fresh();
        auto o = run(*p, 2 * sec, {}, nullptr);
        float pk = peakOf(o.l, sec, 2 * sec);
        std::printf("H. default generator level: peak %.5f (want silent) %s\n", pk, pk < 1e-4f ? "OK" : "FAIL");
        if (!(pk < 1e-4f)) ++fails;
    }
    // I. Generator knob: quiet at the bottom of its travel, rising smoothly
    {
        float peaks[4]; const float knobs[4] = { 0.1f, 0.3f, 0.6f, 1.0f };
        for (int k = 0; k < 4; ++k)
        {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", knobs[k]); setKnob(*p, "MIX", 0.f);
            auto o = run(*p, 2 * sec, {}, nullptr); peaks[k] = peakOf(o.l, sec, 2 * sec);
        }
        bool ok = peaks[0] < peaks[1] && peaks[1] < peaks[2] && peaks[2] < peaks[3] && peaks[0] < 0.02f;
        std::printf("I. generator knob 0.1 / 0.3 / 0.6 / 1.0: peaks %.4f %.4f %.4f %.4f %s\n", peaks[0], peaks[1], peaks[2], peaks[3], ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // J. CV: VCA=MIDI, BASIS attenuverter full clockwise. Held note opens the CV fully,
    //    so BASIS goes from 0.5 to its top (+24 semitones): 130.81 Hz -> 523.25 Hz
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setChoice(*p, "VCA_SRC", 1, 3); setKnob(*p, "BASIS_CV", 1.0f);
        auto o = run(*p, 2 * sec, { { 0, 48, true } }, nullptr);
        double f = peakFreq(o.l, sec / 2, 2 * sec, 400, 650);
        std::printf("J. BASIS CV +1 with a held note: pitch %.2f Hz (want 523.25) %s\n", f, std::abs(f - 523.25) < 2.0 ? "OK" : "FAIL");
        if (!(std::abs(f - 523.25) < 2.0)) ++fails;
    }
    // J2. Counter-clockwise inverts: pitch drops to the bottom (-24 semitones = 32.70 Hz)
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setChoice(*p, "VCA_SRC", 1, 3); setKnob(*p, "BASIS_CV", 0.0f);
        auto o = run(*p, 3 * sec, { { 0, 48, true } }, nullptr);
        double f = peakFreq(o.l, sec, 3 * sec, 25, 45);
        std::printf("J2. BASIS CV -1 with a held note: pitch %.2f Hz (want 32.70) %s\n", f, std::abs(f - 32.70) < 0.8 ? "OK" : "FAIL");
        if (!(std::abs(f - 32.70) < 0.8)) ++fails;
    }
    // K. VCA Open: small offset acts as fine tune. BASIS CV full => 0.1 of the range = +4.8 semitones = 172.6 Hz
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "BASIS_CV", 1.0f);
        auto o = run(*p, 2 * sec, {}, nullptr);
        double f = peakFreq(o.l, sec, 2 * sec, 150, 200);
        std::printf("K. VCA open, BASIS CV +1 (fine-tune offset): pitch %.2f Hz (want 172.6) %s\n", f, std::abs(f - 172.6) < 1.0 ? "OK" : "FAIL");
        if (!(std::abs(f - 172.6) < 1.0)) ++fails;
    }
    // L. Attenuverter at noon does nothing, even with a note held
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setChoice(*p, "VCA_SRC", 1, 3);
        auto o = run(*p, 2 * sec, { { 0, 48, true } }, nullptr);
        double f = peakFreq(o.l, sec / 2, 2 * sec, 100, 170);
        std::printf("L. attenuverters at noon, held note: pitch %.2f Hz (want 130.81) %s\n", f, std::abs(f - 130.81) < 0.8 ? "OK" : "FAIL");
        if (!(std::abs(f - 130.81) < 0.8)) ++fails;
    }
    // M. Key-mappable selector buttons: each press selects its choice, then switches itself off
    {
        auto p = fresh();
        auto choiceOf = [&](const char* id) { return (int) p->apvts.getRawParameterValue(id)->load(); };
        auto valueOf = [&](const char* id) { return p->apvts.getRawParameterValue(id)->load(); };
        setKnob(*p, "SEL_B_3", 1.f); setKnob(*p, "SEL_A_2", 1.f); setKnob(*p, "VCA_2", 1.f);
        p->pollSelectorTriggers();
        bool ok = choiceOf("SEL_B") == 2 && choiceOf("SEL_A") == 1 && choiceOf("VCA_SRC") == 1;
        ok = ok && valueOf("SEL_B_3") < 0.5f && valueOf("SEL_A_2") < 0.5f && valueOf("VCA_2") < 0.5f;
        // a second press elsewhere moves the choice, and pressing the same one again keeps it
        setKnob(*p, "SEL_B_1", 1.f); p->pollSelectorTriggers();
        ok = ok && choiceOf("SEL_B") == 0;
        setKnob(*p, "SEL_B_1", 1.f); p->pollSelectorTriggers();
        ok = ok && choiceOf("SEL_B") == 0 && valueOf("SEL_B_1") < 0.5f;
        // selecting A position 2 mutes the generator, because only A1B1 is built
        setKnob(*p, "GEN_LEVEL", 1.f);
        setChoice(*p, "VCA_SRC", 0, 3);   // back to Open so the drone is audible
        auto o = run(*p, 2 * sec, {}, nullptr);
        ok = ok && peakOf(o.l, sec, 2 * sec) < 1e-4f;
        std::printf("M. selector buttons: choices set and buttons reset %s\n", ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // N. A1B2 (A1, B2): sine carrier at the root pitch with everything neutral
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setChoice(*p, "SEL_B", 1, 3);
        auto o = run(*p, 2 * sec, {}, nullptr);
        double f = peakFreq(o.l, sec, 2 * sec, 100, 170);
        double h2 = goertzel(o.l, sec, 2 * sec, 261.62), h1 = goertzel(o.l, sec, 2 * sec, f);
        float pk = peakOf(o.l, sec, 2 * sec);
        bool ok = std::abs(f - 130.81) < 0.6 && pk > 0.1f && h2 < 0.05 * h1;
        std::printf("N. A1B2 drone: pitch %.2f Hz (want 130.81), peak %.3f, 2nd harmonic %.4f of first %.3f %s\n", f, pk, h2, h1, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // O. Switching from A1B1 to A1B2 in the middle of a note is smooth
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 0.8f); setKnob(*p, "MIX", 0.f);
        auto o1 = run(*p, sec, {}, nullptr);
        setChoice(*p, "SEL_B", 1, 3);
        auto o2 = run(*p, sec, {}, nullptr);
        float before = 0, across = 0;
        for (int i = 1000; i < sec - 1000; ++i) before = std::max(before, std::abs(o1.l[i] - o1.l[i - 1]));
        for (int i = 1; i < 12000; ++i) across = std::max(across, std::abs(o2.l[i] - o2.l[i - 1]));
        bool ok = across < std::max(0.25f, before * 3.f);
        std::printf("O. switch A1B1 -> A1B2: biggest sample step before %.3f, across the switch %.3f %s\n", before, across, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // P. FUSE clockwise is saturation in A1B2, but not in A1B1
    {
        auto distortion = [&](int selB) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 0.f); setKnob(*p, "MIX", 0.f); setChoice(*p, "SEL_B", selB, 3); setKnob(*p, "FUSE", 1.0f);
            auto o = run(*p, sec, {}, [](int i) { return 0.3f * (float) std::sin(2 * 3.14159265358979 * 500 * i / fsRate); });
            return goertzel(o.l, 24000, 48000, 1500.0) / goertzel(o.l, 24000, 48000, 500.0);
        };
        double a1b1 = distortion(0), a1b2 = distortion(1);
        bool ok = a1b2 > 0.1 && a1b1 < 0.01;
        std::printf("P. FUSE full clockwise, 3rd harmonic relative to first: A1B1 %.4f, A1B2 %.4f %s\n", a1b1, a1b2, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // Q. FUSE counter-clockwise in A1B2 changes the delay sound (audio-rate modulation)
    {
        auto render = [&](float fuse) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 0.f); setKnob(*p, "MIX", 1.f); setChoice(*p, "SEL_B", 1, 3);
            setKnob(*p, "FUSE", fuse); setKnob(*p, "FEED", 0.2f); setKnob(*p, "FORM", 0.3f);
            return run(*p, 2 * sec, {}, [](int i) { return (i % 12000) < 2000 ? 0.4f * (float) std::sin(2 * 3.14159265358979 * 400 * i / fsRate) : 0.f; });
        };
        auto a = render(0.0f), b = render(0.5f);
        double diff = 0; float pk = 0; for (size_t i = 0; i < a.l.size(); ++i) { diff += std::abs(a.l[i] - b.l[i]); pk = std::max(pk, std::abs(a.l[i])); }
        bool ok = diff > 5.0 && pk <= 1.0001f;
        std::printf("Q. A1B2 FUSE counter-clockwise: output differs by %.1f from neutral, peak %.3f %s\n", diff, pk, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // R. Which processor is heard: a click returns after 80 ms in A1B1 (dungeon) and 64 ms in A1B2 (reflekta)
    {
        auto echoAt = [&](int selB) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 0.f); setKnob(*p, "MIX", 1.f); setChoice(*p, "SEL_B", selB, 3); setKnob(*p, "FORM", 0.f);
            const int click = 2 * sec;
            auto o = run(*p, 3 * sec, {}, [click](int i) { return i == click ? 0.5f : 0.f; });
            int at = 0; float pk = 0; for (int i = click + 100; i < click + 20000; ++i) if (std::abs(o.l[i]) > pk) { pk = std::abs(o.l[i]); at = i - click; }
            return at;
        };
        int dungeonAt = echoAt(0), reflektaAt = echoAt(1);
        bool ok = std::abs(dungeonAt - 3840) < 5 && std::abs(reflektaAt - 3072) < 5;
        std::printf("R. click returns after %d samples in A1B1 (want 3840) and %d in A1B2 (want 3072) %s\n", dungeonAt, reflektaAt, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // S. Drift defaults: depth zero is identical to no drift at all, whatever the speed or attenuverters
    {
        auto render = [&](float depth, float speed, float att) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 0.8f); setKnob(*p, "FORM", 0.4f); setKnob(*p, "FEED", 0.25f); setKnob(*p, "FIELD", 0.35f);
            setKnob(*p, "DRIFT", depth); setKnob(*p, "DRIFT_SPEED", speed);
            for (auto id : { "MORPH_CV", "BASIS_CV", "FIELD_CV", "TIME_CV", "FORM_CV" }) setKnob(*p, id, att);
            return run(*p, 2 * sec, {}, [](int i) { return (i % 9000) < 300 ? 0.3f : 0.f; });
        };
        auto reference = render(0.f, 0.5f, 1.0f);
        auto otherSpeed = render(0.f, 1.0f, 1.0f);
        auto noonAtt = render(1.0f, 1.0f, 0.5f);       // depth full, but attenuverters at noon
        auto noonRef = render(0.f, 1.0f, 0.5f);
        float d1 = 0, d2 = 0; for (size_t i = 0; i < reference.l.size(); ++i) { d1 = std::max(d1, std::abs(reference.l[i] - otherSpeed.l[i])); d2 = std::max(d2, std::abs(noonAtt.l[i] - noonRef.l[i])); }
        bool ok = d1 == 0.f && d2 == 0.f;
        std::printf("S. drift defaults: depth 0 with full attenuverters, speed changed: largest difference %.1e; depth 1 with attenuverters at noon: %.1e %s\n", d1, d2, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // T. BASIS drift stays inside about one semitone and actually moves
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f);
        setKnob(*p, "BASIS_CV", 1.f); setKnob(*p, "DRIFT", 1.f); setKnob(*p, "DRIFT_SPEED", 1.f);
        const int total = 10 * sec; auto o = run(*p, total, {}, nullptr);
        double lo = 1e9, hi = -1e9;
        for (int start = sec; start + 24000 <= total; start += 24000)
        {
            double f = peakFreq(o.l, start, start + 24000, 110, 240);
            double st = 12.0 * std::log2(f / 130.81) - 4.8; lo = std::min(lo, st); hi = std::max(hi, st);   // 4.8 st is the open-VCA fine-tune offset
        }
        bool ok = std::max(std::abs(lo), std::abs(hi)) <= 1.25 && (hi - lo) > 0.3;
        std::printf("T. BASIS drift at full depth and speed: pitch wandered from %.2f to %.2f semitones around its centre %s\n", lo, hi, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // U. At the slowest speed the drift is nearly still, even at full depth
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f);
        setKnob(*p, "BASIS_CV", 1.f); setKnob(*p, "DRIFT", 1.f); setKnob(*p, "DRIFT_SPEED", 0.f);
        auto o = run(*p, 6 * sec, {}, nullptr);
        double f1 = peakFreq(o.l, sec, sec + 24000, 110, 240), f2 = peakFreq(o.l, 5 * sec, 5 * sec + 24000, 110, 240);
        double move = std::abs(12.0 * std::log2(f2 / f1));
        std::printf("U. slowest speed, full depth: pitch moved %.3f semitones in 4 s %s\n", move, move < 0.2 ? "OK" : "FAIL");
        if (!(move < 0.2)) ++fails;
    }
    // V. FIELD drift: the filtered level swings over time with drift on, and barely at all with it off
    {
        auto swing = [&](float depth) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 0.f); setKnob(*p, "MIX", 0.f);
            setKnob(*p, "FIELD", 0.25f); setKnob(*p, "FIELD_CV", 1.f); setKnob(*p, "DRIFT", depth); setKnob(*p, "DRIFT_SPEED", 1.f);
            const int total = 12 * sec;
            auto o = run(*p, total, {}, [](int i) { unsigned v = (unsigned) i * 1103515245u + 12345u; return 0.4f * ((float) ((v >> 8) & 0xFFFF) / 32768.f - 1.f); });
            double lo = 1e9, hi = 0;
            for (int start = sec; start + 12000 <= total; start += 12000)
            { double e = 0; for (int i = start; i < start + 12000; ++i) e += o.l[i] * o.l[i]; e = std::sqrt(e / 12000); lo = std::min(lo, e); hi = std::max(hi, e); }
            return hi / lo;
        };
        double on = swing(1.f), off = swing(0.f);
        bool ok = on > 1.3 && off < 1.05;
        std::printf("V. FIELD drift: loudest/quietest window ratio %.2f with drift on, %.3f with it off %s\n", on, off, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // W. Plain tones: sine, square, saw and noise, in an algorithm whose own generator is not built (A2B1)
    {
        auto tone = [&](int wave) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f);
            setChoice(*p, "SEL_A", 1, 3); setChoice(*p, "GEN_WAVE", wave, 5);
            return run(*p, 3 * sec, {}, nullptr);
        };
        auto harmonics = [&](const Render& o, double& h1, double& h2, double& h3) {
            h1 = goertzel(o.l, sec, 3 * sec, 130.81); h2 = goertzel(o.l, sec, 3 * sec, 261.62); h3 = goertzel(o.l, sec, 3 * sec, 392.43);
        };
        double h1, h2, h3;
        auto sine = tone(1); harmonics(sine, h1, h2, h3);
        bool okSine = h1 > 0.5 && h2 < 0.01 * h1 && h3 < 0.01 * h1;
        std::printf("W1. sine (in A2B1): fundamental %.3f, 2nd %.4f, 3rd %.4f %s\n", h1, h2, h3, okSine ? "OK" : "FAIL");
        auto square = tone(2); harmonics(square, h1, h2, h3);
        bool okSquare = std::abs(h3 / h1 - 1.0 / 3.0) < 0.04 && h2 < 0.03 * h1;
        std::printf("W2. square: 2nd/1st %.3f (want 0), 3rd/1st %.3f (want 0.333) %s\n", h2 / h1, h3 / h1, okSquare ? "OK" : "FAIL");
        auto saw = tone(3); harmonics(saw, h1, h2, h3);
        bool okSaw = std::abs(h2 / h1 - 0.5) < 0.05 && std::abs(h3 / h1 - 1.0 / 3.0) < 0.05;
        std::printf("W3. saw: 2nd/1st %.3f (want 0.500), 3rd/1st %.3f (want 0.333) %s\n", h2 / h1, h3 / h1, okSaw ? "OK" : "FAIL");
        auto noise = tone(4);
        double rms = 0, cross = 0, el = 0, er = 0;
        for (int i = sec; i < 3 * sec; ++i) { rms += noise.l[i] * noise.l[i]; cross += noise.l[i] * noise.r[i]; el += noise.l[i] * noise.l[i]; er += noise.r[i] * noise.r[i]; }
        rms = std::sqrt(rms / (2 * sec)); double corr = cross / std::sqrt(el * er + 1e-12);
        double tonal = goertzel(noise.l, sec, 3 * sec, 130.81);
        bool okNoise = rms > 0.1 && std::abs(corr) < 0.05 && tonal < 0.02;
        std::printf("W4. noise: rms %.3f, left/right correlation %.3f, energy at 130.8 Hz %.4f %s\n", rms, corr, tonal, okNoise ? "OK" : "FAIL");
        if (!(okSine && okSquare && okSaw && okNoise)) ++fails;
    }
    // X. Wave buttons: key-mappable triggers select the wave and reset
    {
        auto p = fresh();
        auto choiceOf = [&](const char* id) { return (int) p->apvts.getRawParameterValue(id)->load(); };
        auto valueOf = [&](const char* id) { return p->apvts.getRawParameterValue(id)->load(); };
        bool ok = choiceOf("GEN_WAVE") == 0;
        setKnob(*p, "GEN_WAVE_5", 1.f); p->pollSelectorTriggers();
        ok = ok && choiceOf("GEN_WAVE") == 4 && valueOf("GEN_WAVE_5") < 0.5f;
        setKnob(*p, "GEN_WAVE_1", 1.f); p->pollSelectorTriggers();
        ok = ok && choiceOf("GEN_WAVE") == 0 && valueOf("GEN_WAVE_1") < 0.5f;
        std::printf("X. generator wave buttons: default Algo, triggers select and reset %s\n", ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // Y. A1B3 (A1, B3): the six-oscillator cluster
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f); setChoice(*p, "SEL_B", 2, 3);
        auto o = run(*p, 2 * sec, {}, nullptr);
        double near = 0, all = 0; for (double f = 100; f < 170; f += 0.25) { double m = goertzel(o.l, sec, 2 * sec, f); m *= m; all += m; if (std::abs(f - 130.81) < 4.0) near += m; }
        float pk = peakOf(o.l, sec, 2 * sec);
        bool ok = near / all > 0.8 && pk > 0.1f;
        std::printf("Y1. A1B3 cluster drone: %.0f%% of the energy within 4 Hz of the root, peak %.3f %s\n", 100.0 * near / all, pk, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // Y2. FUSE in A1B3: counter-clockwise is chorus, clockwise is noise modulation of the oscillators
    {
        auto render = [&](float fuse) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f); setChoice(*p, "SEL_B", 2, 3); setKnob(*p, "FUSE", fuse);
            return run(*p, 2 * sec, {}, nullptr);
        };
        auto neutral = render(0.5f), chorus = render(0.0f), noise = render(1.0f);
        double dc = 0, dn = 0; for (size_t i = sec; i < neutral.l.size(); ++i) { dc += std::abs(chorus.l[i] - neutral.l[i]); dn += std::abs(noise.l[i] - neutral.l[i]); }
        bool ok = dc > 50.0 && dn > 50.0;
        std::printf("Y2. A1B3 FUSE: chorus side differs from neutral by %.0f, noise side by %.0f %s\n", dc, dn, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // Y3. SEED in A1B3 retunes the cluster, MORPH scans to the open stack
    {
        auto partial = [&](float seed) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f); setChoice(*p, "SEL_B", 2, 3); setKnob(*p, "MORPH", 1.f / 3.f); setKnob(*p, "SEED", seed);
            auto o = run(*p, 2 * sec, {}, nullptr); return goertzel(o.l, sec, 2 * sec, 130.81 * std::pow(2.0, 7.0 / 12.0));
        };
        double without = partial(0.f), with = partial(0.37f);
        bool ok = without > 0.05 && with < 0.03;
        std::printf("Y3. A1B3 MORPH 1/3 puts a partial at +7 st: %.3f; with SEED 0.37 it moves away: %.3f %s\n", without, with, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // Z1. SUB: a sine an octave below the tone, at about 0.7 of its level; absent when off
    {
        auto ratio = [&](bool subOn) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f); setChoice(*p, "GEN_WAVE", 1, 5); setKnob(*p, "SUB", subOn ? 1.f : 0.f);
            auto o = run(*p, 3 * sec, {}, nullptr);
            return goertzel(o.l, sec, 3 * sec, 65.405) / goertzel(o.l, sec, 3 * sec, 130.81);
        };
        double on = ratio(true), off = ratio(false);
        bool ok = std::abs(on - 0.7) < 0.08 && off < 0.01;
        std::printf("Z1. sub oscillator: octave-below level relative to the tone %.3f on (want ~0.70), %.4f off %s\n", on, off, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // Z2. ADSR: silent before a note, holds the sustain level, falls away after release
    {
        auto render = [&](float sustain, float attack) {
            auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f); setChoice(*p, "GEN_WAVE", 1, 5);
            setKnob(*p, "ENV_ON", 1.f); setKnob(*p, "ENV_S", sustain); setKnob(*p, "ENV_A", attack);
            return run(*p, 4 * sec, { { 24000, 48, true }, { 72000, 48, false } }, nullptr);
        };
        auto full = render(1.0f, 0.15f), half = render(0.5f, 0.15f);
        float before = peakOf(full.l, 12000, 22000), after = peakOf(full.l, 3 * sec, 4 * sec);
        float sustainFull = peakOf(full.l, 48000, 70000), sustainHalf = peakOf(half.l, 48000, 70000);
        double ratio = sustainHalf / sustainFull;
        bool ok = before < 1e-3f && after < 0.01f * sustainFull && sustainFull > 0.3f && std::abs(ratio - 0.5) < 0.05;
        std::printf("Z2. ADSR: before note %.5f, sustain level %.3f, half-sustain ratio %.3f (want 0.5), after release %.5f %s\n", before, sustainFull, ratio, after, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
        // slow attack: much quieter in the first 50 ms than later on
        auto slow = render(1.0f, 0.7f);
        float early = peakOf(slow.l, 24000, 24000 + 2400), later = peakOf(slow.l, 24000 + 19000, 24000 + 21400);
        bool okAttack = early < 0.35f * later;
        std::printf("Z3. slow attack (about 1.0 s): peak in the first 50 ms %.3f, around 0.4 s %.3f %s\n", early, later, okAttack ? "OK" : "FAIL");
        if (!okAttack) ++fails;
    }
    // Z4. ADSR switched on while a note is already held picks up the envelope, and off leaves the drone untouched
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f); setChoice(*p, "GEN_WAVE", 1, 5);
        auto drone = run(*p, 2 * sec, { { 100, 48, true } }, nullptr);
        setKnob(*p, "ENV_ON", 1.f); setKnob(*p, "ENV_S", 0.5f);
        auto shaped = run(*p, 2 * sec, {}, nullptr);
        float a = peakOf(drone.l, sec, 2 * sec), b = peakOf(shaped.l, sec, 2 * sec);
        bool ok = a > 0.3f && std::abs(b / a - 0.5) < 0.05;
        std::printf("Z4. ADSR on mid-note: level %.3f -> %.3f (want half) %s\n", a, b, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // E2. ADSR ranges and readouts: A 0.00 ms to 20 s, D 1.00 ms to 60 s, R 1.00 ms to 60 s
    {
        auto p = fresh();
        auto text = [&](const char* id, float v) { return p->apvts.getParameter(id)->getText(v, 20).toStdString(); };
        auto value = [&](const char* id, const char* t) { auto* prm = p->apvts.getParameter(id); return prm->getValueForText(t); };
        const std::string a0 = text("ENV_A", 0.f), a1 = text("ENV_A", 1.f), d0 = text("ENV_D", 0.f), d1 = text("ENV_D", 1.f), r0 = text("ENV_R", 0.f), r1 = text("ENV_R", 1.f);
        bool ok = a0 == "0.00 ms" && a1 == "20.0 s" && d0 == "1.00 ms" && d1 == "60.0 s" && r0 == "1.00 ms" && r1 == "60.0 s";
        // typing a time finds the knob again
        ok = ok && std::abs(value("ENV_A", "20 s") - 1.f) < 0.002f && std::abs(value("ENV_D", "60 s") - 1.f) < 0.002f && std::abs(value("ENV_R", "1 ms")) < 0.002f;
        const float midA = value("ENV_A", "250 ms"), backA = p->apvts.getParameter("ENV_A")->getText(midA, 20).getFloatValue();
        ok = ok && std::abs(backA - 250.f) < 3.f;
        std::printf("E2. ADSR ranges: attack %s .. %s, decay %s .. %s, release %s .. %s; typed '250 ms' reads back %.0f %s\n", a0.c_str(), a1.c_str(), d0.c_str(), d1.c_str(), r0.c_str(), r1.c_str(), backA, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
    }
    // E3. A very long release really is long, and a very long attack really ramps slowly
    {
        auto p = fresh(); setKnob(*p, "GEN_LEVEL", 1.f); setKnob(*p, "MIX", 0.f); setChoice(*p, "GEN_WAVE", 1, 5);
        setKnob(*p, "ENV_ON", 1.f); setKnob(*p, "ENV_A", 0.0f); setKnob(*p, "ENV_S", 1.0f); setKnob(*p, "ENV_R", 0.85f);   // release about 20 s? 0.001 * 60000^0.85
        const double releaseSeconds = 0.001 * std::pow(60000.0, 0.85);
        auto o = run(*p, 6 * sec, { { 1000, 48, true }, { 2 * sec, 48, false } }, nullptr);
        float atOff = peakOf(o.l, 2 * sec - 2400, 2 * sec), oneSecondLater = peakOf(o.l, 3 * sec, 3 * sec + 2400), fourSecondsLater = peakOf(o.l, 6 * sec - 2400, 6 * sec);
        // exponential release with a time constant of releaseSeconds / 4.6
        const double expected1 = std::exp(-4.6 * 1.0 / releaseSeconds), expected4 = std::exp(-4.6 * 4.0 / releaseSeconds);
        bool ok = std::abs(oneSecondLater / atOff - expected1) < 0.03 && std::abs(fourSecondsLater / atOff - expected4) < 0.05;
        std::printf("E3. release of %.1f s: level 1 s later %.3f of the held level (want %.3f), 4 s later %.3f (want %.3f) %s\n", releaseSeconds, oneSecondLater / atOff, expected1, fourSecondsLater / atOff, expected4, ok ? "OK" : "FAIL");
        if (!ok) ++fails;
        // attack at zero is effectively instant
        float first = peakOf(o.l, 1000, 1000 + 480);
        std::printf("E4. attack at 0.00 ms: first 10 ms already reaches %.3f of full %s\n", first / atOff, first / atOff > 0.5f ? "OK" : "FAIL");
        if (!(first / atOff > 0.5f)) ++fails;
    }
    // G. Everything random, notes flying about, 8 s at two rates
    for (double rate : { 44100.0, 96000.0 })
    {
        fsRate = rate;
        auto p = fresh();
        std::mt19937 rng(5); std::uniform_real_distribution<float> u(0.f, 1.f);
        const char* ids[] = { "TIME","FORM","FEED","CELL","SEED","MIX","BASIS","SPAN","WARP","MORPH","SCAN","FIELD","FUSE","INPUT","GEN_LEVEL","SUB","ENV_ON","ENV_A","ENV_D","ENV_S","ENV_R","MORPH_CV","BASIS_CV","FIELD_CV","TIME_CV","FORM_CV","DRIFT","DRIFT_SPEED" };
        bool bad = false; float worst = 0;
        juce::AudioBuffer<float> buf(2, 512);
        for (int blockIndex = 0; blockIndex < (int) (rate * 8 / 512); ++blockIndex)
        {
            if (blockIndex % 8 == 0) for (auto id : ids) setKnob(*p, id, u(rng));
            if (blockIndex % 40 == 0) { setChoice(*p, "VCA_SRC", (int) (u(rng) * 2.99f), 3); }
            if (blockIndex % 30 == 0) { setChoice(*p, "GEN_WAVE", (int) (u(rng) * 4.99f), 5); }
            if (blockIndex % 25 == 0) { setChoice(*p, "SEL_A", (int) (u(rng) * 2.99f), 3); setChoice(*p, "SEL_B", (int) (u(rng) * 2.99f), 3); }
            for (int i = 0; i < 512; ++i) { float x = 0.4f * (u(rng) - 0.5f); buf.setSample(0, i, x); buf.setSample(1, i, -x); }
            juce::MidiBuffer midi;
            if (blockIndex % 5 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 24 + (int) (u(rng) * 90), (juce::uint8) 90), (int) (u(rng) * 500));
            if (blockIndex % 7 == 0) midi.addEvent(juce::MidiMessage::allNotesOff(1), 3);
            p->processBlock(buf, midi);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { float v = buf.getSample(c, i); if (!std::isfinite(v)) bad = true; worst = std::max(worst, std::abs(v)); }
        }
        std::printf("G. random everything at %.0f Hz: worst peak %.3f, NaN %d %s\n", rate, worst, (int) bad, (!bad && worst <= 1.0001f) ? "OK" : "FAIL");
        if (bad || worst > 1.0001f) ++fails;
    }
    std::printf("\nFAILS: %d\n", fails);
    return fails;
}
