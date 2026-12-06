// Generates one Mass slab of the makeup table in Source/Makeup.h: 21 rows (Heat) of 21 values (Pressure), in dB.
//   ./makeup_table 0     prints the slab for Mass knob 0.0
//   ./makeup_table 5     prints the slab for Mass knob 0.5 ... up to 10 for Mass knob 1.0
// Each value is the gain that returns pink noise at -18 dBFS RMS to its own level after Mass, Pressure and Heat
// (Redux is not in it: Redux is level matched to the main path). The 12 o'clock entry is set to the Simmer value.
//
// Paste all eleven slabs, in order, between the BEGIN TABLE and END TABLE markers, each slab in its own braces.

#include "../../Source/Heat.h"
#include "../../Source/Influence.h"
#include "../../Source/Mass.h"
#include "../../Source/OrganicMod.h"
#include "../../Source/Pressure.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace caldera;

static const double fs = 48000.0;

int main(int argc, char** argv)
{
    const int slab = argc > 1 ? std::atoi(argv[1]) : 5;
    const double massKnob = slab / 10.0;
    const size_t n = static_cast<size_t>(7.0 * fs), from = static_cast<size_t>(1.5 * fs);

    Rng rng;
    rng.reseed(5);
    std::vector<double> in(n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0, sq = 0;

    for (size_t i = 0; i < n; ++i)
    {
        const double w = rng.gaussian();
        b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.969 * b2 + w * 0.153852;
        b3 = 0.8665 * b3 + w * 0.3104856; b4 = 0.55 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.016898;
        in[i] = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362; b6 = w * 0.115926;
        sq += in[i] * in[i];
    }

    const double scale = std::pow(10.0, -18.0 / 20.0) / std::sqrt(sq / static_cast<double>(n));
    for (auto& v : in) v *= scale;

    double inSq = 0;
    for (size_t i = from; i < n; ++i) inSq += in[i] * in[i];

    std::printf("    {\n");

    for (int h = 0; h <= 20; ++h)
    {
        std::printf("        { ");

        for (int p = 0; p <= 20; ++p)
        {
            double value;

            if (slab == 5 && h == 10 && p == 10)
            {
                value = 2.1;
            }
            else
            {
                MassEngine mass;
                PressureEngine pressure;
                HeatEngine heat;
                mass.prepare(fs); pressure.prepare(fs); heat.prepare(fs);
                mass.setSeed(12345); heat.setSeed(12345);
                mass.setControls(massMapping(massKnob));

                // The influence hooks that are built, with Vent at 12 o'clock (the table does not depend on Vent).
                const InfluenceStrengths hooks = computeInfluences(h / 20.0, massKnob, p / 20.0, 0.5);
                mass.setInfluences({ hooks[1], hooks[2], hooks[11], hooks[12] });
                heat.setInfluences({ hooks[5], hooks[6], hooks[9], hooks[10] });
                pressure.setInfluences({ hooks[3], hooks[4], hooks[7], hooks[8] });
                const PressureControls pc = pressureMapping(p / 20.0);
                pressure.setSeed(12345);
                pressure.setControls(pc);
                heat.setControls(heatMapping(h / 20.0));
                double outSq = 0;

                for (size_t i = 0; i < n; ++i)
                {
                    float l = static_cast<float>(in[i]), r = l;
                    mass.processStereo(l, r);
                    pressure.processStereo(l, r);
                    heat.beginSample();
                    const double y = heat.process(0, static_cast<double>(l), pressure.effectiveShaper());

                    if (i >= from)
                        outSq += y * y;
                }

                value = 10.0 * std::log10(inSq / outSq);
            }

            std::printf("%.1f%s", value, p < 20 ? ", " : " }");
        }

        std::printf("%s\n", h < 20 ? "," : "");
    }

    std::printf("    }");
    return 0;
}
