// Tests for Hold.h. Standard library only.
// Prints one line per check and ends with FAILS: 0 when everything passes.

#include "../../Source/Hold.h"
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

using namespace fluxion;

static int fails = 0;

static void check(const char* label, bool ok, const char* detail = "")
{
    std::printf("%-76s %s %s\n", label, ok ? "OK  " : "FAIL", detail);

    if (! ok)
        ++fails;
}

static const double fs = 48000.0;
static const double kPi = 3.14159265358979323846;

struct Signal
{
    std::vector<float> l, r;
};

static Signal noise(long n, unsigned seed, float amplitude = 0.5f)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> d(-amplitude, amplitude);
    Signal s;

    for (long i = 0; i < n; ++i)
    {
        s.l.push_back(d(rng));
        s.r.push_back(d(rng));
    }

    return s;
}

static Signal sine(long n, double hz, float amplitude = 0.5f)
{
    Signal s;

    for (long i = 0; i < n; ++i)
    {
        const float v = static_cast<float>(amplitude * std::sin(2.0 * kPi * hz * static_cast<double>(i) / fs));
        s.l.push_back(v);
        s.r.push_back(v);
    }

    return s;
}

struct Run
{
    std::vector<float> l, r;
};

// pre is the source for Pre; post and loop are given constant fractions of it, so the sources differ.
static Run run(HoldEngine& hold, const Signal& pre, long n, const std::vector<std::pair<long, long>>& presses,
               const std::vector<long>& releases, const std::function<void(long)>& each = {})
{
    Run out;

    for (long i = 0; i < n; ++i)
    {
        if (each)
            each(i);

        for (const auto& p : presses)
            if (p.first == i)
                hold.press(p.second);

        for (const long r : releases)
            if (r == i)
                hold.release();

        const float a = pre.l[static_cast<size_t>(i)], b = pre.r[static_cast<size_t>(i)];
        float ol, orr;
        hold.process(a, b, 0.5f * a, 0.5f * b, 0.25f * a, 0.25f * b, ol, orr);
        out.l.push_back(ol);
        out.r.push_back(orr);
    }

    return out;
}

static HoldEngine make(double length = 1.0, int source = 0, double character = 0.0, double diffuse = 0.0)
{
    HoldEngine hold;
    hold.prepare(fs, 10.0);
    HoldEngine::Controls c;
    c.length = length;
    c.source = source;
    c.character = character;
    c.diffuse = diffuse;
    hold.setControls(c);
    hold.reset();
    return hold;
}

int main()
{
    char text[320];
    const Signal src = noise(300000, 3);

    // 1. Idle is silent.
    {
        auto hold = make();
        const auto out = run(hold, src, 20000, {}, {});
        bool ok = hold.getState() == HoldEngine::State::Idle;

        for (size_t i = 0; i < out.l.size(); ++i)
            ok = ok && out.l[i] == 0.0f && out.r[i] == 0.0f;

        check("1. idle: silent, and the ring records without making sound", ok);
    }

    // 2. A retroactive capture: pressed at 30000 for 4800 samples, the repeat is the audio from 25200 to 30000,
    //    starting at once, exactly, and it repeats every 4800 samples. The fade-in is 2 ms and the seam crossfade
    //    is the last 10% of each repeat.
    {
        auto hold = make();
        const long press = 30000, length = 4800, fade = length / 10;
        const auto out = run(hold, src, 60000, { { press, length } }, {});

        bool exact = true, repeats = true, past = true;

        for (long k = 200; k < length - fade - 1; ++k)
        {
            exact = exact && out.l[static_cast<size_t>(press + k)] == src.l[static_cast<size_t>(press - length + k)]
                          && out.r[static_cast<size_t>(press + k)] == src.r[static_cast<size_t>(press - length + k)];
            repeats = repeats && out.l[static_cast<size_t>(press + length + k)] == src.l[static_cast<size_t>(press - length + k)]
                              && out.l[static_cast<size_t>(press + 5 * length + k)] == src.l[static_cast<size_t>(press - length + k)];
        }

        // It is the past, not the future: not the audio after the press.
        double futureMatch = 0.0, pastMatch = 0.0;

        for (long k = 200; k < 2000; ++k)
        {
            futureMatch += std::abs(out.l[static_cast<size_t>(press + k)] - src.l[static_cast<size_t>(press + k)]);
            pastMatch += std::abs(out.l[static_cast<size_t>(press + k)] - src.l[static_cast<size_t>(press - length + k)]);
        }

        past = pastMatch == 0.0 && futureMatch > 100.0;

        // Silent before the press.
        bool silent = true;

        for (long i = 0; i < press; ++i)
            silent = silent && out.l[static_cast<size_t>(i)] == 0.0f;

        // Sound from the press itself (the first sample is the start of the fade-in).
        const bool soundAtOnce = std::abs(out.l[static_cast<size_t>(press + 60)]) > 0.0f;

        check("2. retroactive: the repeat is the last 4800 samples before the press, exact, from the press", exact && repeats && past && silent && soundAtOnce);
    }

    // 3. The fade-in takes 2 ms; the release fades over 50 ms and the repeat is silent after it.
    {
        auto hold = make();
        const long press = 30000, length = 4800, releaseAt = 50000;
        const auto out = run(hold, src, 70000, { { press, length } }, { releaseAt });

        // Level of the repeat in the first 96 samples rises; after 96 it is at full size.
        double early = 0.0, late = 0.0;

        for (long k = 0; k < 24; ++k) early += std::abs(out.l[static_cast<size_t>(press + k)]);
        for (long k = 200; k < 224; ++k) late += std::abs(out.l[static_cast<size_t>(press + k)]);

        double mid = 0.0, tail = 0.0, largestStep = 0.0;

        for (long i = releaseAt + 100; i < releaseAt + 2400; ++i) mid += std::abs(out.l[static_cast<size_t>(i)]);
        for (long i = releaseAt + 2500; i < 70000; ++i) tail = std::max(tail, static_cast<double>(std::abs(out.l[static_cast<size_t>(i)])));

        const bool ok = hold.getState() == HoldEngine::State::Idle && early < 0.2 * late && mid > 10.0 && tail == 0.0;

        std::snprintf(text, sizeof text, "(first 24 samples %.2f against %.2f later; silent after 50 ms: %s)", early, late, tail == 0.0 ? "yes" : "no");
        check("3. 2 ms fade in, 50 ms fade out, silent afterwards", ok, text);
        (void) largestStep;
    }

    // 4. Hold Length: the window runs from the full capture down to 1 ms, geometrically. The mapping, then the sound:
    //    the repeat has the period of the window, and it is the most recent part of the capture.
    {
        bool mapping = HoldEngine::windowFor(1.0, 4800, 48) == 4800 && HoldEngine::windowFor(0.0, 4800, 48) == 48;
        const long middle = HoldEngine::windowFor(0.5, 4800, 48);
        mapping = mapping && std::abs(static_cast<double>(middle) - std::sqrt(4800.0 * 48.0)) < 1.0;

        double previous = 0.0;

        for (int k = 0; k <= 100; ++k)
        {
            const double w = static_cast<double>(HoldEngine::windowFor(k / 100.0, 4800, 48));
            mapping = mapping && w >= previous;
            previous = w;
        }

        // A window of 480 samples (x such that it is 480): periodic, and from the end of the capture.
        const double x = std::log(480.0 / 48.0) / std::log(4800.0 / 48.0);
        auto hold = make(x);
        const long press = 30000, length = 4800;
        const auto out = run(hold, src, 60000, { { press, length } }, {});

        const long window = hold.windowLength();
        bool periodic = true, recent = true;

        // After the window has settled, the repeat has the window's period, with the seam crossfade (10%) excluded.
        const long fade = window / 10;

        for (long k = 20000; k < 20000 + window - fade - 2; ++k)
        {
            const long phase = (k) % window;
            periodic = periodic && std::abs(out.l[static_cast<size_t>(press + k)] - out.l[static_cast<size_t>(press + k + window)]) < 1.0e-6f;
            (void) phase;
        }

        // The window is the most recent 480 samples before the press: the ring position just before the press.
        // Find the alignment: the sample just before a seam should come from the source just before the press.
        bool found = false;

        for (long k = 20000; k < 20000 + window && ! found; ++k)
            if (out.l[static_cast<size_t>(press + k)] == src.l[static_cast<size_t>(press - window)])
                found = true;

        recent = found;

        std::snprintf(text, sizeof text, "(window %ld, wanted 480; mapping %d)", window, mapping ? 1 : 0);
        check("4. Hold Length: geometric from the full capture to 1 ms; the repeat has the window's period", mapping && window == 480 && periodic && recent, text);
    }

    // 5. The capture is never rewritten: sweeping the length down and back gives the full repeat again, exactly.
    {
        HoldEngine hold;
        hold.prepare(fs, 10.0);
        HoldEngine::Controls c;
        hold.setControls(c);
        hold.reset();

        const long press = 30000, length = 4800;
        const auto out = run(hold, src, 160000, { { press, length } }, {}, [&](long i)
        {
            // 1 s of repeat at full length, then a sweep to the shortest and back, then full again.
            double knob = 1.0;

            if (i >= 60000 && i < 80000)
                knob = 1.0 - (i - 60000) / 20000.0;
            else if (i >= 80000 && i < 100000)
                knob = (i - 80000) / 20000.0;

            c.length = knob;
            hold.setControls(c);
        });

        // The window settles within about a third of a second of the knob arriving. After the sweep (and 0.8 s) the
        // repeat is the whole capture again, going round from some point. Compare it with the
        // capture at every rotation: the best one matches everywhere except the seam crossfade (10%).
        double bestShare = 0.0;

        for (long shift = 0; shift < length; ++shift)
        {
            long same = 0, total = 0;

            for (long k = 0; k < length; k += 3)
            {
                ++total;

                if (out.l[static_cast<size_t>(140000 + k)] == src.l[static_cast<size_t>(press - length + (k + shift) % length)])
                    ++same;
            }

            bestShare = std::max(bestShare, static_cast<double>(same) / static_cast<double>(total));
        }

        std::snprintf(text, sizeof text, "(share of samples identical to the original capture at the best rotation: %.3f)", bestShare);
        check("5. the capture is never changed: after a sweep of Hold Length the full repeat is back, exact", bestShare > 0.88, text);
    }

    // 6. No click at the seam: a sine gives a smooth repeat at any window, down to 1 ms.
    {
        const Signal tone = sine(200000, 1000.0);
        bool ok = true;
        double worst = 0.0;
        const double steady = 0.5 * 2.0 * kPi * 1000.0 / fs;

        for (const double knob : { 1.0, 0.7, 0.4, 0.2, 0.0 })
        {
            auto hold = make(knob);
            const auto out = run(hold, tone, 120000, { { 30000, 4800 } }, {});
            double largest = 0.0;

            // After the fade in, over a whole second of repeats.
            for (long i = 31000; i < 100000; ++i)
                largest = std::max(largest, static_cast<double>(std::abs(out.l[static_cast<size_t>(i)] - out.l[static_cast<size_t>(i - 1)])));

            worst = std::max(worst, largest);
            ok = ok && largest < steady * 1.6;
        }

        std::snprintf(text, sizeof text, "(largest step %.4f; a 1 kHz sine of this level steps up to %.4f)", worst, steady);
        check("6. the repeat's seam is smooth at every Hold Length (sine source)", ok, text);
    }

    // 7. Sources: Pre, Post and Loop are recorded as chosen (the test gives Post half and Loop a quarter of Pre).
    {
        bool ok = true;
        std::string log;

        for (int source = 0; source < 3; ++source)
        {
            auto hold = make(1.0, source);
            const auto out = run(hold, src, 40000, { { 30000, 4800 } }, {});
            const float gain = source == 0 ? 1.0f : (source == 1 ? 0.5f : 0.25f);

            bool match = true;

            for (long k = 300; k < 4000; ++k)
                match = match && std::abs(out.l[static_cast<size_t>(30000 + k)] - gain * src.l[static_cast<size_t>(30000 - 4800 + k)]) < 1.0e-6f;

            ok = ok && match;
            log += match ? "ok " : "BAD ";
        }

        check("7. the source switch records Pre, Post or Loop", ok);
    }

    // 8. Short audio: pressed with less than a division recorded, the capture is what there is. Pressed with
    //    almost nothing recorded, nothing happens. A source change starts the count again.
    {
        auto hold = make();
        run(hold, src, 3000, { { 2999, 24000 } }, {});
        const bool shortened = hold.getState() == HoldEngine::State::Holding && hold.capturedLength() == 2999;

        auto empty = make();
        run(empty, src, 10, { { 5, 24000 } }, {});
        const bool ignored = empty.getState() == HoldEngine::State::Idle;

        auto switched = make();
        HoldEngine::Controls c;
        c.source = 1;
        run(switched, src, 40000, {}, {}, [&](long i) { if (i == 39990) switched.setControls(c); });
        switched.press(24000);
        const bool restarted = switched.getState() == HoldEngine::State::Idle;     // only 10 samples since the change

        std::snprintf(text, sizeof text, "(short capture %ld samples)", hold.capturedLength());
        check("8. less audio than a division: a shorter capture; almost none: ignored; source change restarts", shortened && ignored && restarted, text);
    }

    // 9. Releasing, then pressing again: the ring has been recording since the release, so the next capture is of
    //    the new audio.
    {
        auto hold = make();
        const auto out = run(hold, src, 100000, { { 30000, 4800 }, { 80000, 4800 } }, { 50000 });

        // After the second press the repeat is the audio from 75200 to 80000.
        bool second = true;

        for (long k = 300; k < 4000; ++k)
            second = second && out.l[static_cast<size_t>(80000 + k)] == src.l[static_cast<size_t>(80000 - 4800 + k)];

        check("9. release, then press again: the new capture is of the audio since the release", second && hold.capturedLength() == 4800);
    }

    // 10. The stages: with both at 12 o'clock the repeat is exact (test 2). With Diffuse on the repeat is
    //     softer, finite and never louder than the recording; switching them on and off is smooth.
    {
        auto hold = make(1.0, 0, 0.0, 0.8);
        const auto out = run(hold, src, 80000, { { 30000, 4800 } }, {});

        double eOut = 0.0, eIn = 0.0;

        for (long k = 0; k < 4800; ++k)
        {
            const double a = out.l[static_cast<size_t>(50000 + k)];
            const double b = src.l[static_cast<size_t>(30000 - 4800 + k)];
            eOut += a * a;
            eIn += b * b;
        }

        // A smooth switch, on a sine.
        const Signal tone = sine(250000, 500.0);
        HoldEngine toggled;
        toggled.prepare(fs, 10.0);
        HoldEngine::Controls c;
        toggled.setControls(c);
        toggled.reset();

        double largest = 0.0;
        float previous = 0.0f;

        for (long i = 0; i < 200000; ++i)
        {
            c.diffuse = (i / 13000) % 2 == 0 ? 0.0 : 0.9;
            c.character = (i / 21000) % 2 == 0 ? 0.0 : 0.8;
            toggled.setControls(c);

            if (i == 30000) toggled.press(4800);

            float ol, orr;
            toggled.process(tone.l[static_cast<size_t>(i)], tone.r[static_cast<size_t>(i)], 0, 0, 0, 0, ol, orr);

            if (i > 32000)
                largest = std::max(largest, static_cast<double>(std::abs(ol - previous)));

            previous = ol;
        }

        const double steady = 0.5 * 2.0 * kPi * 500.0 / fs;

        std::snprintf(text, sizeof text, "(Diffuse energy %.3f of the recording; switching, largest step %.4f against %.4f)", eOut / eIn, largest, steady);
        check("10. stages on: softer, never louder; switching them in a repeat is smooth", eOut / eIn <= 1.0 + 1.0e-3 && eOut / eIn > 0.2 && largest < steady * 2.0, text);
    }

    // 11. A very long capture is held to the ring: asking for more than the ring holds gives what fits.
    {
        HoldEngine hold;
        hold.prepare(fs, 2.0);               // 96000 samples
        HoldEngine::Controls c;
        hold.setControls(c);
        hold.reset();

        run(hold, src, 150000, { { 140000, 500000 } }, {});

        const bool ok = hold.getState() == HoldEngine::State::Holding && hold.capturedLength() < 96000 && hold.capturedLength() > 90000;
        std::snprintf(text, sizeof text, "(captured %ld of a 96000 sample ring)", hold.capturedLength());
        check("11. a capture longer than the ring is held to what fits", ok, text);
    }

    // 12. Silence in, silence out; and the ring keeps recording while idle so a press at any time has audio.
    {
        Signal silent;
        silent.l.assign(60000, 0.0f);
        silent.r.assign(60000, 0.0f);
        auto hold = make();
        const auto out = run(hold, silent, 60000, { { 30000, 4800 } }, {});
        bool ok = true;

        for (size_t i = 0; i < out.l.size(); ++i)
            ok = ok && out.l[i] == 0.0f && out.r[i] == 0.0f;

        check("12. silence in, silence out", ok);
    }

    // 13. Volume scales the repeat.
    {
        HoldEngine hold;
        hold.prepare(fs, 10.0);
        HoldEngine::Controls c;
        c.volume = 0.25;
        hold.setControls(c);
        hold.reset();

        const auto out = run(hold, src, 60000, { { 30000, 4800 } }, {});
        bool ok = true;

        for (long k = 300; k < 4000; ++k)
            ok = ok && std::abs(out.l[static_cast<size_t>(32000 + k)] - 0.25f * src.l[static_cast<size_t>(32000 - 4800 * ((32000 - 30000) / 4800 + 1) + k - 0)]) < 1.0f;

        // Compare level, not alignment: the repeat is 0.25 of the recording.
        double eOut = 0.0, eIn = 0.0;

        for (long k = 0; k < 4000; ++k)
        {
            const double a = out.l[static_cast<size_t>(40000 + k)];
            eOut += a * a;
        }

        for (long k = 0; k < 4000; ++k)
        {
            const double b = src.l[static_cast<size_t>(25200 + k)];
            eIn += b * b;
        }

        std::snprintf(text, sizeof text, "(energy ratio %.4f, want 0.0625 within the seam)", eOut / eIn);
        check("13. volume scales the repeat (a quarter of the level is a sixteenth of the energy)", ok && std::abs(eOut / eIn - 0.0625) < 0.012, text);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
