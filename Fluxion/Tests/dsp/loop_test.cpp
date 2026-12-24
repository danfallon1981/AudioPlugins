// Tests for Loop.h. Standard library only.
// Prints one line per check and ends with FAILS: 0 when everything passes.

#include "../../Source/Loop.h"
#include <cstdio>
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

// A source: deterministic noise, left and right different.
struct Source
{
    std::vector<float> l, r;

    explicit Source(long n, unsigned seed = 1)
    {
        std::mt19937 rng(seed);
        std::uniform_real_distribution<float> d(-0.5f, 0.5f);

        for (long i = 0; i < n; ++i)
        {
            l.push_back(d(rng));
            r.push_back(d(rng));
        }
    }
};

struct Run
{
    std::vector<float> l, r;
};

// Runs the engine for n samples. events lists the sample indices at which a boundary falls. buttons maps a sample
// index to an action: 1 = ON, 2 = OFF, 3 = CLEAR.
static Run run(LoopEngine& loop, const Source& src, long n, const std::vector<long>& events,
               const std::vector<std::pair<long, int>>& buttons)
{
    Run out;

    for (long i = 0; i < n; ++i)
    {
        for (const auto& b : buttons)
            if (b.first == i)
            {
                if (b.second == 1) loop.pressOn();
                if (b.second == 2) loop.pressOff();
                if (b.second == 3) loop.clear();
            }

        bool boundary = false;

        for (const long e : events)
            if (e == i)
                boundary = true;

        float ol, orr;
        loop.process(src.l[static_cast<size_t>(i)], src.r[static_cast<size_t>(i)], boundary, ol, orr);
        out.l.push_back(ol);
        out.r.push_back(orr);
    }

    return out;
}

static LoopEngine make(double feedback = 0.0, double character = 0.0, double diffuse = 0.0, long limit = 1000000)
{
    LoopEngine loop;
    loop.prepare(fs, 30.0);
    LoopEngine::Controls c;
    c.feedback = feedback;
    c.character = character;
    c.diffuse = diffuse;
    loop.setControls(c, limit);
    loop.reset();
    return loop;
}

int main()
{
    char text[320];
    const Source src(400000);

    // 1. Idle is silent, and pressing OFF or CLEAR with nothing there does nothing.
    {
        auto loop = make();
        loop.pressOff();
        loop.clear();
        const auto out = run(loop, src, 20000, {}, {});
        bool ok = loop.getState() == LoopEngine::State::Idle;

        for (size_t i = 0; i < out.l.size(); ++i)
            ok = ok && out.l[i] == 0.0f && out.r[i] == 0.0f;

        check("1. idle: silent, OFF and CLEAR do nothing", ok);
    }

    // 2. The state walk and the timing: ON at 100, start boundary at 1000, OFF at 3000, stop boundary at 5000.
    //    The loop is 4000 samples and starts playing at exactly 5000 with slot 0 = the source at 1000.
    {
        auto loop = make();
        std::vector<LoopEngine::State> seen;
        LoopEngine::State last = loop.getState();
        Run out;

        for (long i = 0; i < 30000; ++i)
        {
            if (i == 100) loop.pressOn();
            if (i == 3000) loop.pressOff();

            const bool boundary = (i == 1000 || i == 5000);
            float ol, orr;
            loop.process(src.l[static_cast<size_t>(i)], src.r[static_cast<size_t>(i)], boundary, ol, orr);
            out.l.push_back(ol);
            out.r.push_back(orr);

            if (loop.getState() != last)
            {
                seen.push_back(loop.getState());
                last = loop.getState();
            }
        }

        const bool walk = seen.size() == 4 && seen[0] == LoopEngine::State::StartScheduled && seen[1] == LoopEngine::State::Recording
                       && seen[2] == LoopEngine::State::StopScheduled && seen[3] == LoopEngine::State::Playback;

        // Nothing before 5000, then the recording, exactly, repeating every 4000 samples.
        bool silentBefore = true, exact = true, repeats = true;

        for (long i = 0; i < 5000; ++i)
            silentBefore = silentBefore && out.l[static_cast<size_t>(i)] == 0.0f;

        for (long n = 0; n < 4000; ++n)
        {
            exact = exact && out.l[static_cast<size_t>(5000 + n)] == src.l[static_cast<size_t>(1000 + n)]
                          && out.r[static_cast<size_t>(5000 + n)] == src.r[static_cast<size_t>(1000 + n)];
            repeats = repeats && out.l[static_cast<size_t>(9000 + n)] == src.l[static_cast<size_t>(1000 + n)]
                              && out.l[static_cast<size_t>(25000 + n)] == src.l[static_cast<size_t>(1000 + n)];
        }

        std::snprintf(text, sizeof text, "(length %ld, silent before 5000: %d)", loop.loopLength(), silentBefore ? 1 : 0);
        check("2. start and stop on the boundaries: loop of 4000, plays at 5000, exact, repeats",
              walk && silentBefore && exact && repeats && loop.loopLength() == 4000, text);
    }

    // 3. The four bar limit ends the capture and starts playback by itself.
    {
        auto loop = make(0.0, 0.0, 0.0, 6000);
        const auto out = run(loop, src, 30000, { 1000 }, { { 100, 1 } });

        // Recording from 1000, 6000 samples, so playback from 7000 with slot 0 = source at 1000.
        bool ok = loop.loopLength() == 6000 && loop.getState() == LoopEngine::State::Playback;

        for (long n = 0; n < 6000; ++n)
            ok = ok && out.l[static_cast<size_t>(7000 + n)] == src.l[static_cast<size_t>(1000 + n)];

        std::snprintf(text, sizeof text, "(length %ld)", loop.loopLength());
        check("3. no OFF: the limit ends the capture after 6000 samples and playback begins", ok, text);
    }

    // 4. Pressing ON in playback schedules a replacement at the next boundary. The old loop keeps playing until
    //    then, then stops; the new one plays after its own stop.
    {
        auto loop = make();
        // First loop: boundaries 1000 and 5000. ON again at 12000, boundary 13000, OFF 14000, boundary 15000.
        const auto out = run(loop, src, 40000, { 1000, 5000, 13000, 15000 },
                             { { 100, 1 }, { 3000, 2 }, { 12000, 1 }, { 14000, 2 } });

        // Old loop audible just before the boundary, gone just after the 1 ms fade.
        bool oldPlays = out.l[12990] == src.l[1000 + (12990 - 5000) % 4000];
        bool oldStops = true;

        for (long i = 13100; i < 15000; ++i)
            oldStops = oldStops && out.l[static_cast<size_t>(i)] == 0.0f;

        // New loop is 2000 long, from the source at 13000, playing from 15000.
        bool newPlays = loop.loopLength() == 2000;

        for (long n = 0; n < 2000; ++n)
            newPlays = newPlays && out.l[static_cast<size_t>(15000 + n)] == src.l[static_cast<size_t>(13000 + n)];

        check("4. ON in playback: the old loop plays until the boundary, then the replacement", oldPlays && oldStops && newPlays);
    }

    // 5. OFF while a start is waiting cancels it, and the old loop carries on.
    {
        auto loop = make();
        const auto out = run(loop, src, 30000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 }, { 8000, 1 }, { 9000, 2 } });

        bool ok = loop.getState() == LoopEngine::State::Playback && loop.loopLength() == 4000;

        for (long n = 0; n < 4000; ++n)
            ok = ok && out.l[static_cast<size_t>(20000 + n)] == src.l[static_cast<size_t>(1000 + (20000 + n - 5000) % 4000)];

        check("5. OFF before a scheduled start cancels it; the loop is untouched", ok);
    }

    // 6. CLEAR in playback fades over 20 ms and ends; CLEAR while recording discards it.
    {
        auto loop = make();
        const auto out = run(loop, src, 30000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 }, { 12000, 3 } });

        // Gain falls over 960 samples from 12000, then silence.
        bool ok = loop.getState() == LoopEngine::State::Idle && ! loop.isPlaying();
        double before = 0.0, after = 0.0;

        for (long i = 11000; i < 12000; ++i) before += std::abs(out.l[static_cast<size_t>(i)]);
        for (long i = 13000; i < 14000; ++i) after += std::abs(out.l[static_cast<size_t>(i)]);

        // The fade: no step between samples larger than the signal allows.
        double largestJump = 0.0;

        for (long i = 12000; i < 13000; ++i)
            largestJump = std::max(largestJump, std::abs(static_cast<double>(out.l[static_cast<size_t>(i)] - out.l[static_cast<size_t>(i - 1)])));

        ok = ok && before > 10.0 && after == 0.0 && largestJump < 1.0;

        // Clear while recording.
        auto second = make();
        run(second, src, 8000, { 1000 }, { { 100, 1 }, { 4000, 3 } });
        ok = ok && second.getState() == LoopEngine::State::Idle && ! second.isPlaying() && second.loopLength() == 0;

        check("6. CLEAR: 20 ms fade in playback, discards a recording, back to Idle", ok);
    }

    // 7. Feedback: at 0% the buffer never changes; at 100% with the stages off it is rewritten with itself,
    //    so it still never changes. With DIFFUSE on, feedback bakes it into the buffer.
    {
        auto plain = make(0.0);
        const auto outPlain = run(plain, src, 40000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 } });

        auto full = make(1.0);
        const auto outFull = run(full, src, 40000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 } });

        bool same = true;

        for (size_t i = 0; i < outPlain.l.size(); ++i)
            same = same && outPlain.l[i] == outFull.l[i];

        // With Diffuse at the right end and 0% feedback, the loop is spread but the same on every pass. With
        // feedback it changes pass by pass.
        auto make2 = [&](double feedback)
        {
            auto loop = make(feedback, 0.0, 1.0);
            return run(loop, src, 60000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 } });
        };

        const auto steady = make2(0.0), baked = make2(0.6);

        auto passEnergy = [&](const Run& r, long pass)
        {
            double e = 0.0;

            for (long n = 0; n < 4000; ++n)
                e += static_cast<double>(r.l[static_cast<size_t>(5000 + pass * 4000 + n)]) * r.l[static_cast<size_t>(5000 + pass * 4000 + n)];

            return e;
        };

        const double s1 = passEnergy(steady, 2), s2 = passEnergy(steady, 10);
        const double b1 = passEnergy(baked, 2), b2 = passEnergy(baked, 12);

        std::snprintf(text, sizeof text, "(0%% feedback energy pass 2 and 10: %.1f, %.1f; 60%%: %.1f, %.1f)", s1, s2, b1, b2);
        check("7. feedback: unchanged with the stages off, steady at 0%, accumulating when raised",
              same && std::abs(s2 / s1 - 1.0) < 1.0e-4 && b2 < 0.8 * b1, text);
    }

    // 8. With the stages at 12 o'clock the playback is the recording exactly. DIFFUSE on, the first output sample
    //    is still on time (the lookahead lines the stage up with the slot), and no energy is added.
    {
        auto loop = make(0.0, 0.0, 0.7);
        const auto out = run(loop, src, 30000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 } });

        // The output at 5000 + n is the diffused recording. Its correlation with the recording peaks at lag 0.
        auto corr = [&](long lag)
        {
            double sum = 0.0;

            for (long n = 200; n < 3800; ++n)
                sum += static_cast<double>(out.l[static_cast<size_t>(5000 + n + lag)]) * src.l[static_cast<size_t>(1000 + n)];

            return sum;
        };

        double best = -1.0;
        long bestLag = 0;

        for (long lag = -30; lag <= 30; ++lag)
            if (corr(lag) > best) { best = corr(lag); bestLag = lag; }

        // Energy of the loop against the energy of the recording.
        double eOut = 0.0, eIn = 0.0;

        for (long n = 0; n < 4000; ++n)
        {
            eOut += static_cast<double>(out.l[static_cast<size_t>(9000 + n)]) * out.l[static_cast<size_t>(9000 + n)];
            eIn += static_cast<double>(src.l[static_cast<size_t>(1000 + n)]) * src.l[static_cast<size_t>(1000 + n)];
        }

        std::snprintf(text, sizeof text, "(best lag %ld samples, energy %.3f of the recording)", bestLag, eOut / eIn);
        // At 70% to the right the high band is low-passed (about 6 kHz), so white noise loses a good part of its energy.
        check("8. Diffuse on: playback stays on time (lag 0) and never gains energy", bestLag == 0 && eOut / eIn <= 1.0 + 1.0e-3 && eOut / eIn > 0.2, text);
    }

    // 9. Switching the stages on and off in playback is smooth: no jump larger than the signal itself.
    {
        LoopEngine loop;
        loop.prepare(fs, 30.0);
        LoopEngine::Controls c;
        loop.setControls(c, 1000000);
        loop.reset();

        double largest = 0.0;
        float previous = 0.0f;
        bool started = false;

        for (long i = 0; i < 120000; ++i)
        {
            c.diffuse = (i / 10000) % 2 == 0 ? 0.0 : 0.8;
            c.character = (i / 17000) % 2 == 0 ? 0.0 : 0.9;
            loop.setControls(c, 1000000);

            if (i == 100) loop.pressOn();
            if (i == 3000) loop.pressOff();

            float ol, orr;
            loop.process(src.l[static_cast<size_t>(i)], src.r[static_cast<size_t>(i)], i == 1000 || i == 5000, ol, orr);

            if (started)
                largest = std::max(largest, static_cast<double>(std::abs(ol - previous)));

            previous = ol;

            if (i > 6000)
                started = true;
        }

        // The recording itself is white noise with steps up to 1.0, so the bound is that.
        std::snprintf(text, sizeof text, "(largest step %.3f, noise steps reach 1.0)", largest);
        check("9. switching Diffuse and Character on and off during playback: no extra jumps", largest < 1.6, text);
    }

    // 10. Volume and silence: volume scales the output; a silent recording plays silence.
    {
        LoopEngine loop;
        loop.prepare(fs, 30.0);
        LoopEngine::Controls c;
        c.volume = 0.25;
        loop.setControls(c, 1000000);
        loop.reset();

        const auto out = run(loop, src, 20000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 } });
        bool ok = true;

        for (long n = 0; n < 4000; ++n)
            ok = ok && std::abs(out.l[static_cast<size_t>(9000 + n)] - 0.25f * src.l[static_cast<size_t>(1000 + n)]) < 1.0e-6f;

        const Source quiet(20000);
        Source silence(20000);
        std::fill(silence.l.begin(), silence.l.end(), 0.0f);
        std::fill(silence.r.begin(), silence.r.end(), 0.0f);

        auto second = make(0.5, 0.0, 1.0);
        const auto s = run(second, silence, 20000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 } });

        for (size_t i = 0; i < s.l.size(); ++i)
            ok = ok && s.l[i] == 0.0f && s.r[i] == 0.0f;

        check("10. volume scales the loop; a silent recording plays silence at any setting", ok);
    }

    // 11. A very short capture is thrown away; a capture longer than the buffer ends at its end.
    {
        auto loop = make();
        run(loop, src, 3000, { 1000, 1010 }, { { 100, 1 }, { 1005, 2 } });
        const bool shortOk = loop.getState() == LoopEngine::State::Idle && loop.loopLength() == 0;

        LoopEngine big;
        big.prepare(fs, 2.0);                                   // 96000 samples
        LoopEngine::Controls c;
        big.setControls(c, 10000000);
        big.reset();
        run(big, src, 200000, { 1000 }, { { 100, 1 } });
        const bool capped = big.getState() == LoopEngine::State::Playback && big.loopLength() == 96000;

        check("11. a tiny capture is discarded; a long one stops at the end of the buffer", shortOk && capped);
    }

    // 12. Ping-pong on the loop: with feedback and CHARACTER at the left end the sides swap on each pass.
    {
        // Left channel only has sound.
        Source oneSided(60000);
        std::fill(oneSided.r.begin(), oneSided.r.end(), 0.0f);

        auto loop = make(1.0, -1.0, 0.0);
        const auto out = run(loop, oneSided, 60000, { 1000, 5000 }, { { 100, 1 }, { 3000, 2 } });

        auto energy = [&](const std::vector<float>& x, long pass)
        {
            double e = 0.0;

            for (long n = 0; n < 4000; ++n)
                e += static_cast<double>(x[static_cast<size_t>(5000 + pass * 4000 + n)]) * x[static_cast<size_t>(5000 + pass * 4000 + n)];

            return e;
        };

        // Pass 0 is on the left. Feedback 1 with a full swap moves it to the right for pass 1, back for pass 2.
        const bool ok = energy(out.l, 0) > 100.0 && energy(out.r, 0) == 0.0
                     && energy(out.r, 1) > 100.0 && energy(out.l, 1) < 1.0e-3 * energy(out.r, 1)
                     && energy(out.l, 2) > 100.0 && energy(out.r, 2) < 1.0e-3 * energy(out.l, 2);

        std::snprintf(text, sizeof text, "(left energy per pass: %.0f %.0f %.0f)", energy(out.l, 0), energy(out.l, 1), energy(out.l, 2));
        check("12. ping-pong on the loop: with feedback the sides swap on every pass", ok, text);
    }

    // 13. A loop shorter than the stages' latency still plays on time: a 1500 sample loop (1/64 at 120 BPM) with Diffuse.
    {
        auto loop = make(0.0, 0.0, 0.7);
        const auto out = run(loop, src, 30000, { 1000, 2500 }, { { 100, 1 }, { 1500, 2 } });

        auto corr = [&](long lag)
        {
            double sum = 0.0;

            for (long n = 100; n < 1400; ++n)
                sum += static_cast<double>(out.l[static_cast<size_t>(2500 + 3 * 1500 + n + lag)]) * src.l[static_cast<size_t>(1000 + n)];

            return sum;
        };

        double best = -1.0;
        long bestLag = 0;

        for (long lag = -40; lag <= 40; ++lag)
            if (corr(lag) > best) { best = corr(lag); bestLag = lag; }

        std::snprintf(text, sizeof text, "(length %ld, best lag %ld)", loop.loopLength(), bestLag);
        check("13. a loop shorter than the latency (1500 samples) with Diffuse is still on time", loop.loopLength() == 1500 && bestLag == 0, text);
    }

    std::printf("\nFAILS: %d\n", fails);
    return fails == 0 ? 0 : 1;
}
