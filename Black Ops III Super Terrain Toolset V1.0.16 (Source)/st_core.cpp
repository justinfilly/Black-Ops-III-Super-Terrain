#include "st_core.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace st
{
namespace
{
    double Clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
    double Smooth01(double t) { t = Clamp(t, 0, 1); return t * t * (3 - 2 * t); }

    uint32_t Hash(int x, int y, uint32_t seed)
    {
        uint32_t h = seed * 374761393u + static_cast<uint32_t>(x) * 668265263u + static_cast<uint32_t>(y) * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h = (h ^ (h >> 15)) * 2654435761u;
        return h ^ (h >> 16);
    }
    double Grad(uint32_t h, double x, double y)
    {
        static const double g[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{0.70710678,0.70710678},{-0.70710678,0.70710678},{0.70710678,-0.70710678},{-0.70710678,-0.70710678} };
        return g[h & 7][0] * x + g[h & 7][1] * y;
    }
    // gradient noise, about -1..1
    double Perlin(double x, double y, uint32_t seed)
    {
        double fx = std::floor(x), fy = std::floor(y);
        int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
        double dx = x - fx, dy = y - fy;
        double u = dx * dx * dx * (dx * (dx * 6 - 15) + 10), v = dy * dy * dy * (dy * (dy * 6 - 15) + 10);
        double a = Grad(Hash(ix, iy, seed), dx, dy),         b = Grad(Hash(ix + 1, iy, seed), dx - 1, dy);
        double c = Grad(Hash(ix, iy + 1, seed), dx, dy - 1), d = Grad(Hash(ix + 1, iy + 1, seed), dx - 1, dy - 1);
        return Clamp(((a + (b - a) * u) * (1 - v) + (c + (d - c) * u) * v) * 1.5, -1, 1);
    }
    double Fbm(double x, double y, int octaves, double rough, uint32_t seed)
    {
        double sum = 0, amp = 1, total = 0;
        for (int o = 0; o < octaves; ++o) { sum += Perlin(x, y, seed + o * 101u) * amp; total += amp; amp *= rough; x = x * 2 + 17.3; y = y * 2 - 9.1; }
        return total > 0 ? sum / total : 0;
    }
    double Ridged(double x, double y, int octaves, double sharp, uint32_t seed)
    {
        double sum = 0, amp = 1, total = 0, weight = 1;
        for (int o = 0; o < octaves; ++o)
        {
            double r = std::pow(1 - std::fabs(Perlin(x, y, seed + o * 101u)), sharp * 2);
            sum += r * amp * weight; total += amp; weight = Clamp(r, 0, 1); amp *= 0.5; x = x * 2 + 17.3; y = y * 2 - 9.1;
        }
        return total > 0 ? sum / total : 0;
    }

    void BoxBlur(std::vector<float>& h, int n, int r)
    {
        std::vector<float> tmp(h.size());
        for (int pass = 0; pass < 2; ++pass)      // rows, then columns
        {
            for (int a = 0; a < n; ++a)
            {
                auto at = [&](int b) -> float { b = b < 0 ? 0 : b >= n ? n - 1 : b; return pass == 0 ? h[size_t(a) * n + b] : h[size_t(b) * n + a]; };
                double sum = 0;
                for (int b = -r; b <= r; ++b) sum += at(b);
                for (int b = 0; b < n; ++b)
                {
                    tmp[pass == 0 ? size_t(a) * n + b : size_t(b) * n + a] = static_cast<float>(sum / (2 * r + 1));
                    sum += double(at(b + r + 1)) - at(b - r);
                }
            }
            h.swap(tmp);
        }
    }

    struct Rng { uint32_t s; uint32_t Next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; } double F() { return Next() / 4294967296.0; } };

    void Erode(std::vector<float>& h, int n, double spacing, const double* p)
    {
        const double drops = p[0], strength = p[1], talus = std::tan(Clamp(p[2], 5, 85) * 3.14159265358979 / 180) * spacing;
        const int thermal = static_cast<int>(p[3]);
        Rng rng{ static_cast<uint32_t>(p[4]) * 2654435761u + 88172645u };
        if (!rng.s) rng.s = 1;
        // rain: each drop runs downhill, picks soil up where it speeds up and leaves it where it slows
        const long count = static_cast<long>(drops * n * n);
        for (long k = 0; k < count && strength > 0; ++k)
        {
            double x = rng.F() * (n - 1.001), y = rng.F() * (n - 1.001), dx = 0, dy = 0, speed = 1, water = 1, soil = 0;
            for (int step = 0; step < 30; ++step)
            {
                int ix = static_cast<int>(x), iy = static_cast<int>(y);
                double u = x - ix, v = y - iy;
                size_t i = size_t(iy) * n + ix;
                double a = h[i], b = h[i + 1], c = h[i + n], d = h[i + n + 1];
                double gx = ((b - a) * (1 - v) + (d - c) * v) / spacing, gy = ((c - a) * (1 - u) + (d - b) * u) / spacing;
                double old = a * (1 - u) * (1 - v) + b * u * (1 - v) + c * (1 - u) * v + d * u * v;
                dx = dx * 0.05 - gx * 0.95; dy = dy * 0.05 - gy * 0.95;
                double len = std::sqrt(dx * dx + dy * dy);
                if (len < 1e-6) break;
                dx /= len; dy /= len;
                double nx = x + dx, ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= n - 1.001 || ny >= n - 1.001) break;
                double now = HeightAt(h, n, nx, ny), dh = (now - old) / spacing;
                double cap = std::max(-dh, 0.01) * speed * water * 4;
                double w[4] = { (1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v };
                size_t at[4] = { i, i + 1, i + n, i + size_t(n) + 1 };
                if (soil > cap || dh > 0)
                {
                    double put = dh > 0 ? std::min(dh, soil) : (soil - cap) * 0.3;
                    soil -= put;
                    for (int q = 0; q < 4; ++q) h[at[q]] += static_cast<float>(put * w[q] * spacing);
                }
                else
                {
                    double take = std::min((cap - soil) * strength * 0.3, -dh);
                    soil += take;
                    for (int q = 0; q < 4; ++q) h[at[q]] -= static_cast<float>(take * w[q] * spacing);
                }
                speed = std::sqrt(std::max(0.0, speed * speed - dh * 4));
                water *= 0.98; x = nx; y = ny;
            }
        }
        // slides: slopes steeper than the rest angle shed soil downhill
        std::vector<float> delta;
        for (int pass = 0; pass < thermal; ++pass)
        {
            delta.assign(h.size(), 0.0f);
            for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
            {
                size_t i = size_t(y) * n + x;
                const int ox[4] = { 1,-1,0,0 }, oy[4] = { 0,0,1,-1 };
                for (int q = 0; q < 4; ++q)
                {
                    int x2 = x + ox[q], y2 = y + oy[q];
                    if (x2 < 0 || y2 < 0 || x2 >= n || y2 >= n) continue;
                    size_t j = size_t(y2) * n + x2;
                    double over = double(h[i]) - h[j] - talus;
                    if (over > 0) { float m = static_cast<float>(over * 0.125); delta[i] -= m; delta[j] += m; }
                }
            }
            for (size_t i = 0; i < h.size(); ++i) h[i] += delta[i];
        }
    }

    const TypeDef kTypes[LT_Count] = {
        { "Paint Height", 0, {}, false, "Ground you sculpt by hand with the brush. Keep one near the top of the list for finishing touches." },
        { "Noise", 5, { { "Height", 0, 4096, 256, false, "How tall the bumps are, above and below the ground." }, { "Scale", 128, 16384, 3000, false, "How wide the hills are, in units. Bigger means broader, gentler hills." },
            { "Octaves", 1, 8, 5, true, "How many sizes of bump are mixed in. More adds finer detail." }, { "Roughness", 0, 1, 0.45, false, "How strong the fine detail is. Low is smooth, high is rugged." }, { "Seed", 0, 9999, 1, true, "Change the number to get a different random layout." } }, true,
            "Random rolling hills. A good first layer for natural ground." },
        { "Peaks", 5, { { "Height", 0, 8192, 1200, false, "How tall the highest ridges are." }, { "Scale", 128, 16384, 5000, false, "How far apart the mountains are, in units." },
            { "Octaves", 1, 8, 5, true, "How many sizes of ridge are mixed in. More adds finer detail." }, { "Sharpness", 0.5, 4, 1.5, false, "Higher makes thinner, sharper ridges." }, { "Seed", 0, 9999, 1, true, "Change the number to get different mountains." } }, true,
            "Sharp mountain ridges." },
        { "Distort", 4, { { "Strength", 0, 2048, 250, false, "How far the ground is pushed sideways, in units." }, { "Scale", 128, 16384, 1800, false, "How wide the bends are, in units." },
            { "Octaves", 1, 6, 3, true, "How many sizes of bend are mixed in. More adds finer wobble." }, { "Seed", 0, 9999, 7, true, "Change the number to bend the ground differently." } }, false,
            "Pushes the ground below it sideways, so shapes look less regular and more natural." },
        { "Levels", 5, { { "Multiply", -4, 4, 1, false, "Scales all height below. 2 is twice as tall, 0.5 is half, negative turns hills into holes." }, { "Offset", -4096, 4096, 0, false, "Moves everything below up or down." }, { "Floor", -8192, 8192, -8192, false, "Nothing goes lower than this. Useful for flat valley bottoms." },
            { "Ceiling", -8192, 8192, 8192, false, "Nothing goes higher than this. Useful for flat hilltops." }, { "Terrace step", 0, 1024, 0, false, "Cuts the ground into steps this tall. 0 turns steps off." } }, false,
            "Adjusts the height of everything below it: taller, flatter, capped, or cut into steps." },
        { "Smooth", 2, { { "Radius", 1, 16, 2, true, "How far the smoothing reaches, in terrain points." }, { "Passes", 1, 4, 1, true, "How many times it is smoothed." } }, false,
            "Softens everything below it." },
        { "Erosion", 5, { { "Rain", 0, 4, 1, false, "How much rain falls. More carves deeper gullies." }, { "Strength", 0, 1, 0.4, false, "How much soil each raindrop washes away." }, { "Rest angle", 10, 80, 45, false, "Slopes steeper than this many degrees slide down." },
            { "Slide passes", 0, 60, 10, true, "How long steep slopes keep sliding. More makes softer cliffs." }, { "Seed", 0, 9999, 3, true, "Change the number to move the gullies." } }, false,
            "Wears the ground below it down with rain and landslides. Makes hills look real." },
        { "Heightmap", 7, { { "Height", -8192, 8192, 1500, false, "How high pure white in the picture is." }, { "Offset", -4096, 4096, 0, false, "Moves the whole picture up or down." }, { "Position X", 0, 1, 0.5, false, "Where its centre sits, left to right. 0.5 is the middle." },
            { "Position Y", 0, 1, 0.5, false, "Where its centre sits, bottom to top. 0.5 is the middle." }, { "Size", 0.05, 2, 1, false, "How wide it is. 1 covers the whole terrain." }, { "Rotation", 0, 360, 0, false, "Turns the picture, in degrees." }, { "Edge fade", 0, 1, 0.1, false, "Blends its edges into the ground. 0 is a hard edge." } }, true,
            "Shapes the ground from a black and white picture: black is low, white is high." },
        { "Blend Material", 7, { { "Auto cover", 0, 1, 0, false, "0 shows it only where you paint. Higher also places it by itself, using the settings below." }, { "Slope from", 0, 90, 0, false, "Auto cover starts at this steepness, in degrees. 0 is flat ground." }, { "Slope to", 0, 90, 90, false, "Auto cover stops at this steepness, in degrees. 90 is a wall." },
            { "Height from", -8192, 8192, -8192, false, "Auto cover starts at this height above the terrain's base." }, { "Height to", -8192, 8192, 8192, false, "Auto cover stops at this height above the terrain's base." }, { "Break up", 0, 1, 0, false, "Makes auto cover patchy, so it looks less even." }, { "Texture size", 0, 1024, 0, false, "Units before the texture repeats. 0 uses the same size as the ground." } }, false,
            "Lays a second material over the ground, such as mud or rock. Paint it on, or let Auto cover place it." },
        { "Clutter", 11, { { "Auto cover", 0, 1, 0, false, "0 puts models only where you paint. Higher also places them by itself, using the settings below. Low numbers are sparse." }, { "Slope from", 0, 90, 0, false, "Auto cover starts at this steepness, in degrees. 0 is flat ground." }, { "Slope to", 0, 90, 35, false, "Auto cover stops at this steepness, in degrees. 90 is a wall." },
            { "Height from", -8192, 8192, -8192, false, "Auto cover starts at this height above the terrain's base." }, { "Height to", -8192, 8192, 8192, false, "Auto cover stops at this height above the terrain's base." }, { "Break up", 0, 1, 0, false, "Makes auto cover patchy, so it looks less even." },
            { "Clumping", 0, 1, 0.3, false, "Gathers models into groups with gaps between them. 0 spreads them evenly." }, { "Most models", 1, kMaxModels, 1500, true, "This layer never places more than this. Every model costs performance, so raise it with care." }, { "Seed", 0, 9999, 1, true, "Change the number to get a different arrangement." },
            { "Keep off objects", 0, 1, 1, true, "1 keeps these models out of buildings and off props. The map is checked when you build, or when you press Update objects." }, { "Object gap", -512, 1024, 16, false, "How far from objects they stay, in units. Negative lets them come closer, for example under wide trees." } }, false,
            "Scatters models such as grass, rocks and trees over the ground. Paint where they go, or let Auto cover place them." },
        { "Spline", 9, { { "Width", 16, 4096, 256, false, "How wide the road or river bed is, in units." }, { "Edge blend", 0, 4096, 256, false, "How far each side takes to blend into the ground. Low makes steep banks, high makes gentle ones." }, { "Depth", -1024, 1024, 0, false, "Digs it this far below its points, for rivers and ditches. Negative raises it, for a dam or a raised road." },
            { "Round bed", 0, 1, 0, false, "0 keeps the bottom flat like a road. 1 curves it like a river bed." }, { "Follow ground", 0, 1, 0, false, "0 levels the ground to the points, good for roads. 1 keeps the bumps that are there, good for footpaths." },
            { "Material edge", -1024, 1024, 0, false, "How far the chosen material reaches past the width, in units. Negative keeps it inside." }, { "Rough edges", 0, 1, 0.3, false, "Makes the material's edge uneven, so it looks less cut out." },
            { "Clutter gap", -2048, 2048, 32, false, "Keeps clutter this far from its sides, in units. Negative lets plants grow over the edges." }, { "Closed loop", 0, 1, 0, true, "1 joins the last point to the first, for a ring road or a lake shore." } }, false,
            "A road, river or path drawn with points. It shapes the ground, can lay a material along itself, and keeps clutter off." },
        { "Biome", 3, { { "Auto cover", 0, 1, 0, false, "0 puts the biome only where you paint it. 1 covers the whole terrain, and you paint with Shift to take it away." }, { "Rough edges", 0, 1, 0.5, false, "Makes its border uneven, so two biomes run into each other naturally." }, { "Clutter amount", 0, 2, 1, false, "Thins out or fills up all of the biome's clutter at once. 0 removes it, 1 is as it was saved." } }, false,
            "A saved set of materials and clutter that you paint as one. The layers inside it decide the details." },
        { "FX", 11, { { "Auto cover", 0, 1, 0, false, "0 puts FX only where you paint. Higher also places them by itself. Keep it low: every effect plays all the time." }, { "Slope from", 0, 90, 0, false, "Auto cover starts at this steepness, in degrees. 0 is flat ground." }, { "Slope to", 0, 90, 35, false, "Auto cover stops at this steepness, in degrees. 90 is a wall." },
            { "Height from", -8192, 8192, -8192, false, "Auto cover starts at this height above the terrain's base." }, { "Height to", -8192, 8192, 8192, false, "Auto cover stops at this height above the terrain's base." }, { "Break up", 0, 1, 0.3, false, "Makes auto cover patchy, so it looks less even." },
            { "Clumping", 0, 1, 0, false, "Gathers effects into groups with gaps between them. 0 spreads them evenly." }, { "Most FX", 1, 512, 48, true, "This layer never places more than this. FX cost far more than models, so keep it low; 48 is a safe start." }, { "Seed", 0, 9999, 1, true, "Change the number to get a different arrangement." },
            { "Keep off objects", 0, 1, 1, true, "1 keeps these FX out of buildings and off props. The map is checked when you build, or when you press Update objects." }, { "Object gap", -512, 1024, 64, false, "How far from objects they stay, in units." } }, false,
            "Scatters FX such as dust, mist, falling leaves or insects. Paint where they go. FX cost performance, so the defaults are sparse: about 1024 units apart and at most 48 a layer." },
    };
    const ParamDef kStrength = { "Strength", 0, 1, 1, false, "How much this rule counts. 0 is off, 1 is full." };
    const RuleDef kRules[RT_Count] = {
        { "Valleys", 2, { { "Reach", 64, 4096, 512, false, "How wide the dips are that it looks for, in units." }, { "Depth", 4, 1024, 48, false, "How far below its surroundings the ground has to be to count fully." } }, false, "Shows where the ground is lower than around it. Good for mud, snow drifts and wet ground." },
        { "Peaks", 2, { { "Reach", 64, 4096, 512, false, "How wide the bumps are that it looks for, in units." }, { "Height", 4, 1024, 48, false, "How far above its surroundings the ground has to be to count fully." } }, false, "Shows where the ground is higher than around it. Good for bare rock and worn ridges." },
        { "Direction", 2, { { "Facing", 0, 360, 90, false, "The way slopes have to face, in degrees. 0 is right in the top view, 90 is up, 180 is left, 270 is down." }, { "Spread", 5, 180, 60, false, "How far from that direction still counts, in degrees." } }, false, "Shows on slopes that face one way. Good for moss on the shady side or snow blown from one side." },
        { "Slope", 3, { { "From", 0, 90, 20, false, "Starts at this steepness, in degrees. 0 is flat ground." }, { "To", 0, 90, 90, false, "Stops at this steepness, in degrees. 90 is a wall." }, { "Fade", 1, 45, 6, false, "How gradually it begins and ends, in degrees." } }, false, "Shows between two steepnesses. Use it when you need a second one besides the layer's own." },
        { "Height", 3, { { "From", -8192, 8192, 0, false, "Starts at this height above the terrain's base." }, { "To", -8192, 8192, 8192, false, "Stops at this height above the terrain's base." }, { "Fade", 1, 2048, 96, false, "How gradually it begins and ends, in units." } }, false, "Shows between two heights. Good for a shore line or a snow line." },
        { "Noise", 4, { { "Scale", 64, 8192, 700, false, "How wide the patches are, in units." }, { "Detail", 1, 6, 4, true, "How many sizes of patch are mixed in. More makes rougher edges." }, { "Contrast", 0, 1, 0.5, false, "Low is soft and cloudy, high makes clear patches." }, { "Seed", 0, 9999, 1, true, "Change the number for other patches." } }, false, "Random patches. Good for breaking up anything that looks too even." },
        { "Cracks", 4, { { "Size", 128, 8192, 1200, false, "How far apart the cracks are, in units." }, { "Width", 0.01, 1, 0.15, false, "How wide they are, compared with the space between them." }, { "Wobble", 0, 1, 0.4, false, "How crooked they run. 0 is straight." }, { "Seed", 0, 9999, 1, true, "Change the number for other cracks." } }, false, "A web of lines like dried mud. Tick Invert to fill the plates instead of the cracks." },
        { "Near a layer", 1, { { "Reach", 0, 4096, 256, false, "How far around that layer it still counts, in units. 0 is only where it shows." } }, false, "Shows where another Blend Material layer is, and around it. Tick Invert to stay away from it." },
        { "Near splines", 1, { { "Reach", 0, 4096, 256, false, "How far beyond the spline's sides it still counts, in units." } }, false, "Shows along roads, rivers and paths. Good for gravel beside a road or reeds beside water." },
        { "Near objects", 1, { { "Reach", 0, 2048, 160, false, "How far around them it still counts, in units." } }, false, "Shows under and around buildings and props. Good for dirt along walls. Press Update objects after changing the map." },
        { "Blur", 1, { { "Radius", 16, 2048, 128, false, "How far it spreads, in units." } }, true, "Softens everything the rules above it made." },
        { "Contrast", 2, { { "Black at", 0, 1, 0.3, false, "Anything weaker than this disappears." }, { "White at", 0, 1, 0.7, false, "Anything stronger than this shows fully." } }, true, "Makes the result so far harder or softer." },
        { "Edges", 1, { { "Width", 16, 1024, 96, false, "How wide the line is, in units." } }, true, "Keeps only the border of the result so far. Good for a rim of small plants around a patch." },
        { "Dither", 1, { { "Seed", 0, 9999, 1, true, "Change the number for other specks." } }, true, "Turns soft fades into scattered specks, like thin snow." } };
    const ParamDef kModelDefs[kModelParams] = {
        { "Spacing", 16, 4096, 128, false, "Average distance between two of this model, in units. Smaller is denser." }, { "Amount", 0, 1, 1, false, "How many of the possible places are used. 0.5 leaves out about half." },
        { "Smallest size", 0.1, 4, 0.9, false, "The smallest random size. 1 is the model's own size." }, { "Largest size", 0.1, 4, 1.1, false, "The largest random size. 1 is the model's own size." },
        { "Random turn", 0, 360, 360, false, "How far each one may be turned, in degrees. 0 makes them all face the same way." }, { "Follow slope", 0, 1, 0, false, "0 keeps it upright, good for trees. 1 tilts it with the ground, good for rocks and grass." },
        { "Sink", -256, 256, 0, false, "Pushes it into the ground by this many units, to hide its bottom edge on slopes. Negative lifts it." }, { "Paint from", 0, 1, 0, false, "Appears only where the paint is stronger than this. Use it to keep trees in the middle of a painted area." },
        { "Paint to", 0, 1, 1, false, "Appears only where the paint is weaker than this. Use it to keep small plants at the edges." }, { "Room", 0, 1024, 0, false, "Keeps other models this many units away from its middle. The model with the most room is placed first." },
        { "Clip width", 0, 512, 0, false, "Puts a square clip brush this wide in the middle of each one, so players and AI cannot walk through a trunk or rock. 0 = none. Grows and shrinks with the model." },
        { "Clip height", 0, 4096, 128, false, "How tall the clip is above the model's base, at size 1. Taken from the model when you add it from the map." },
        { "Bake lighting", 0, 1, 1, true, "1 puts it in the baked shadows and probes. 0 leaves it out, which makes the light bake much faster. Use 0 for grass and small debris." },
        { "Random delay", 0, 10000, 0, false, "FX only: each one starts up to this many milliseconds late, so loops placed together do not pulse in step." },
        { "Time scale", 0.1, 4, 1, false, "FX only: plays the effect faster (above 1) or slower (below 1)." },
        { "Outdoor only", 0, 1, 0, true, "FX only: 1 marks it as outdoor, so effects such as rain and snow are culled indoors." } };
}

    const TypeDef& Type(int t) { return kTypes[t < 0 || t >= LT_Count ? 0 : t]; }
    const RuleDef& RuleInfo(int t) { return kRules[t < 0 || t >= RT_Count ? 0 : t]; }
    const ParamDef& StrengthDef() { return kStrength; }
    const char* OpName(int op) { static const char* n[OP_Count] = { "Multiply", "Add", "Subtract", "Lighten", "Darken" }; return n[op < 0 || op >= OP_Count ? 0 : op]; }
    Rule& Layer::AddRule(int type) { Rule r; r.id = nextRule++; r.type = type; for (int i = 0; i < RuleInfo(type).params; ++i) r.p[i] = RuleInfo(type).p[i].def; rules.push_back(r); return rules.back(); }
    bool Terrain::UsesObjects() const
    {
        for (auto& l : layers) { if (!Shows(l) || !Paints(l.type)) continue; if (Scatters(l.type) && l.p[CP_KeepOff] >= 0.5) return true; for (auto& r : l.rules) if (r.on && r.type == RT_Object) return true; }
        return false;
    }
    bool Terrain::Shows(const Layer& l) const { if (!l.on) return false; if (l.group) for (auto& b : layers) if (b.id == l.group && b.type == LT_Biome) return b.on; return true; }
    const ParamDef& ModelDef(int i) { return kModelDefs[i < 0 || i >= kModelParams ? 0 : i]; }
    Model& Layer::AddModel(const std::string& n, double radius, double height)
    {
        Model m; m.id = nextModel++; m.name = n; for (int i = 0; i < kModelParams; ++i) m.p[i] = kModelDefs[i].def;
        if (radius > 0) { m.p[MP_Spacing] = Clamp(std::floor(radius * 2.5 + 0.5), 16, 4096); m.p[MP_Room] = Clamp(std::floor(radius * 0.6 + 0.5), 0, 1024); }
        if (height > 0) m.p[MP_ClipHeight] = Clamp(std::ceil(height), 8, 4096);
        if (type == LT_FX) FxDefaults(m);
        models.push_back(std::move(m)); return models.back();
    }
    Model* Layer::FindModel(int id) { for (auto& m : models) if (m.id == id) return &m; return nullptr; }
    const char* BrushName(int m)
    {
        static const char* n[BR_Count] = { "Raise / lower", "Smooth", "Flatten", "Noise", "Clone", "Clay", "Set height", "Stamp" };
        return n[m < 0 || m >= BR_Count ? 0 : m];
    }

    const char* BrushAbout(int m)
    {
        static const char* n[BR_Count] = { "Drag to raise the ground. Hold Shift to lower it. On a Blend Material or Clutter layer it paints, and Shift erases.", "Softens bumps and hard edges under the brush.",
            "Levels the ground to the height where you first clicked. Good for roads and building pads.", "Adds small random bumps.", "Copies ground from another place. Alt+click the place to copy, then paint.",
            "Builds up in soft layers and fills low spots first. Hold Shift to scrape away.", "Pulls the ground to the exact number in Set / stamp height. Alt+click the ground to pick a height.", "Presses a picture into the ground. Click for one, or drag for a row of them. Choose it with Pick stamp first." };
        return n[m < 0 || m >= BR_Count ? 0 : m];
    }

    Layer* Terrain::Find(int id) { for (auto& l : layers) if (l.id == id) return &l; return nullptr; }
    int Terrain::IndexOf(int id) const { for (size_t i = 0; i < layers.size(); ++i) if (layers[i].id == id) return static_cast<int>(i); return -1; }
    Layer& Terrain::Add(int type, int aboveId)
    {
        Layer l; l.id = nextId++; l.type = type; l.name = std::string(Type(type).name) + " Layer";
        for (int i = 0; i < Type(type).params; ++i) l.p[i] = Type(type).p[i].def;
        if (type == LT_Paint || Paints(type)) l.content.assign(size_t(N()) * N(), 0.0f);
        int at = IndexOf(aboveId);
        return *layers.insert(at < 0 ? layers.end() : layers.begin() + at + 1, std::move(l));
    }
    Terrain NewTerrain() { Terrain t; t.origin[0] = t.origin[1] = -t.Size() / 2; t.Add(LT_Paint).name = "Default"; return t; }

    float HeightAt(const std::vector<float>& h, int n, double gx, double gy)
    {
        gx = Clamp(gx, 0, n - 1); gy = Clamp(gy, 0, n - 1);
        int x = std::min(static_cast<int>(gx), n - 2), y = std::min(static_cast<int>(gy), n - 2);
        double u = gx - x, v = gy - y; size_t i = size_t(y) * n + x;
        return static_cast<float>((h[i] * (1 - u) + h[i + 1] * u) * (1 - v) + (h[i + n] * (1 - u) + h[i + n + 1] * u) * v);
    }

    void Shrink(Image& im, int side)
    {
        if (im.Empty() || (im.w <= side && im.h <= side)) return;
        Image o; double k = double(side) / std::max(im.w, im.h); o.w = std::max(1, static_cast<int>(im.w * k)); o.h = std::max(1, static_cast<int>(im.h * k)); o.px.resize(size_t(o.w) * o.h);
        for (int y = 0; y < o.h; ++y) for (int x = 0; x < o.w; ++x)
        {
            int x0 = static_cast<int>(int64_t(x) * im.w / o.w), x1 = std::max(x0 + 1, static_cast<int>(int64_t(x + 1) * im.w / o.w)), y0 = static_cast<int>(int64_t(y) * im.h / o.h), y1 = std::max(y0 + 1, static_cast<int>(int64_t(y + 1) * im.h / o.h));
            double sum = 0; for (int b = y0; b < y1; ++b) for (int a = x0; a < x1; ++a) sum += im.px[size_t(b) * im.w + a];
            o.px[size_t(y) * o.w + x] = static_cast<float>(sum / ((x1 - x0) * double(y1 - y0)));
        }
        im = std::move(o);
    }

    float SampleImage(const Image& im, double u, double v)
    {
        if (im.Empty()) return 0;
        double x = Clamp(u * im.w - 0.5, 0, im.w - 1), y = Clamp(v * im.h - 0.5, 0, im.h - 1);
        int x0 = static_cast<int>(x), y0 = static_cast<int>(y), x1 = std::min(x0 + 1, im.w - 1), y1 = std::min(y0 + 1, im.h - 1);
        double a = x - x0, b = y - y0;
        auto at = [&](int px, int py) { return im.px[size_t(py) * im.w + px]; };
        return static_cast<float>((at(x0, y0) * (1 - a) + at(x1, y0) * a) * (1 - b) + (at(x0, y1) * (1 - a) + at(x1, y1) * a) * b);
    }

    void SplineCurve(const Layer& l, double step, std::vector<CurvePt>& out)
    {
        out.clear(); std::vector<Knot> k; for (auto& q : l.knots) if (k.empty() || std::hypot(k.back().x - q.x, k.back().y - q.y) > 0.5 || std::fabs(k.back().z - q.z) > 0.5) k.push_back(q); else k.push_back({ k.back().x + 0.01, k.back().y, q.z });
        const int n = static_cast<int>(k.size()); if (!n) return;
        if (n == 1) { out.push_back({ k[0].x, k[0].y, k[0].z, 0 }); return; }
        const bool loop = l.p[SP_Loop] >= 0.5 && n > 2; const int segs = loop ? n : n - 1;
        auto at = [&](int i) -> Knot { if (loop) return k[size_t((i % n + n) % n)]; if (i < 0) return { 2 * k[0].x - k[1].x, 2 * k[0].y - k[1].y, 2 * k[0].z - k[1].z }; if (i >= n) return { 2 * k[size_t(n - 1)].x - k[size_t(n - 2)].x, 2 * k[size_t(n - 1)].y - k[size_t(n - 2)].y, 2 * k[size_t(n - 1)].z - k[size_t(n - 2)].z }; return k[size_t(i)]; };
        for (int s = 0; s < segs; ++s)      // centripetal Catmull-Rom: goes through every knot and never loops back on itself
        {
            const Knot p[4] = { at(s - 1), at(s), at(s + 1), at(s + 2) }; double t[4] = { 0 }; for (int i = 1; i < 4; ++i) t[i] = t[i - 1] + std::max(1e-3, std::sqrt(std::hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y)));
            const int m = std::max(1, std::min(512, static_cast<int>(std::ceil(std::hypot(p[2].x - p[1].x, p[2].y - p[1].y) * 1.1 / std::max(1.0, step)))));
            for (int i = 0; i < m + (s == segs - 1 ? 1 : 0); ++i)
            {
                const double u = t[1] + (t[2] - t[1]) * i / m; auto mix = [](const Knot& a, const Knot& b, double ta, double tb, double x) -> Knot { const double f = (x - ta) / (tb - ta); return { a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f }; };
                const Knot a1 = mix(p[0], p[1], t[0], t[1], u), a2 = mix(p[1], p[2], t[1], t[2], u), a3 = mix(p[2], p[3], t[2], t[3], u), b1 = mix(a1, a2, t[0], t[2], u), b2 = mix(a2, a3, t[1], t[3], u), r = mix(b1, b2, t[1], t[2], u);
                out.push_back({ r.x, r.y, Clamp(r.z, std::min(p[1].z, p[2].z), std::max(p[1].z, p[2].z)), s });      // never above or below the two knots it runs between
            }
        }
    }
namespace
{
    double SegDist(const CurvePt& a, const CurvePt& b, double x, double y, double* f = nullptr)
    {
        const double dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy, u = len > 1e-12 ? Clamp(((x - a.x) * dx + (y - a.y) * dy) / len, 0, 1) : 0;
        if (f) *f = u;
        return std::hypot(a.x + dx * u - x, a.y + dy * u - y);
    }
    // distance to the curve at every terrain point closer than reach (1e9 beyond), and the curve's height there
    void SplineField(const Terrain& t, const Layer& l, double reach, std::vector<float>& dist, std::vector<float>* z)
    {
        const int n = t.N(); dist.assign(size_t(n) * n, 1e9f); std::vector<CurvePt> c; SplineCurve(l, std::max(t.spacing * 0.5, reach / 16), c); if (c.empty()) return; if (c.size() == 1) c.push_back(c[0]);
        auto each = [&](auto fn) {
            for (size_t s = 0; s + 1 < c.size(); ++s)
            {
                const CurvePt& a = c[s], & b = c[s + 1]; const int x0 = std::max(0, static_cast<int>(std::floor((std::min(a.x, b.x) - reach) / t.spacing))), x1 = std::min(n - 1, static_cast<int>(std::ceil((std::max(a.x, b.x) + reach) / t.spacing)));
                const int y0 = std::max(0, static_cast<int>(std::floor((std::min(a.y, b.y) - reach) / t.spacing))), y1 = std::min(n - 1, static_cast<int>(std::ceil((std::max(a.y, b.y) + reach) / t.spacing)));
                for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) { double f; const double d = SegDist(a, b, x * t.spacing, y * t.spacing, &f); if (d < reach) fn(size_t(y) * n + x, d, a.z + (b.z - a.z) * f, std::hypot(b.x - a.x, b.y - a.y) + 1e-3); }
            } };
        each([&](size_t i, double d, double, double) { dist[i] = std::min(dist[i], static_cast<float>(d)); });
        if (!z) return;
        // height: an average of the stretch that is about equally near, so the inside of a bend has no step in it
        std::vector<double> sum(dist.size(), 0.0), w(dist.size(), 0.0); each([&](size_t i, double d, double h, double len) { const double q = std::exp(-(d - dist[i]) * 4 / t.spacing) * len; sum[i] += h * q; w[i] += q; });
        z->assign(dist.size(), 0.0f); for (size_t i = 0; i < w.size(); ++i) if (w[i] > 0) (*z)[i] = static_cast<float>(sum[i] / w[i]);
    }
    bool SplineOn(const Layer& l) { return l.type == LT_Spline && l.on && l.opacity > 0 && !l.knots.empty(); }
}
    double CurveDistance(const std::vector<CurvePt>& c, double x, double y)
    {
        if (c.size() == 1) return std::hypot(c[0].x - x, c[0].y - y);
        double best = 1e9; for (size_t i = 0; i + 1 < c.size(); ++i) best = std::min(best, SegDist(c[i], c[i + 1], x, y)); return best;
    }
    void EvenSlope(Layer& l)
    {
        const size_t n = l.knots.size(); if (n < 3) return; std::vector<CurvePt> c; SplineCurve(l, 16, c); std::vector<double> at(n, 0.0); double len = 0; int seg = 0;
        for (size_t i = 1; i < c.size(); ++i) { if (c[i].seg != seg) { seg = c[i].seg; if (size_t(seg) < n) at[size_t(seg)] = len + std::hypot(c[i].x - c[i - 1].x, c[i].y - c[i - 1].y); } len += std::hypot(c[i].x - c[i - 1].x, c[i].y - c[i - 1].y); if (size_t(seg) + 1 == n - 1) at[n - 1] = len; }
        const double a = l.knots[0].z, b = l.knots[n - 1].z; if (at[n - 1] > 0) for (size_t i = 1; i + 1 < n; ++i) l.knots[i].z = a + (b - a) * at[i] / at[n - 1];
    }

    void Evaluate(const Terrain& t, std::vector<float>& out, int upTo)
    {
        const int n = t.N(); const size_t count = size_t(n) * n;
        out.assign(count, 0.0f);
        std::vector<float> next;
        const size_t last = upTo < 0 ? t.layers.size() : std::min(t.layers.size(), size_t(upTo));
        for (size_t k = 0; k < last; ++k)
        {
            const Layer& l = t.layers[k];
            if (!l.on || l.opacity <= 0 || Paints(l.type)) continue;
            next = out;
            const double* p = l.p;
            const bool over = l.blend == BM_Override && Type(l.type).generator;
            const uint32_t seed = static_cast<uint32_t>(p[Type(l.type).params > 0 ? Type(l.type).params - 1 : 0]) * 7919u + 13u;
            // world position from the terrain corner, so a layer keeps its look when the terrain moves
            auto each = [&](auto fn) { for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) fn(size_t(y) * n + x, x * t.spacing, y * t.spacing); };
            switch (l.type)
            {
            case LT_Paint:
                if (l.content.size() == count) for (size_t i = 0; i < count; ++i) next[i] += l.content[i];
                break;
            case LT_Noise:
                each([&](size_t i, double x, double y) { double v = Fbm(x / p[1], y / p[1], static_cast<int>(p[2]), p[3], seed) * p[0]; next[i] = static_cast<float>(over ? v : next[i] + v); });
                break;
            case LT_Peaks:
                each([&](size_t i, double x, double y) { double v = Ridged(x / p[1], y / p[1], static_cast<int>(p[2]), p[3], seed) * p[0]; next[i] = static_cast<float>(over ? v : next[i] + v); });
                break;
            case LT_Distort:
                each([&](size_t i, double x, double y) {
                    double ox = Fbm(x / p[1], y / p[1], static_cast<int>(p[2]), 0.5, seed) * p[0], oy = Fbm(x / p[1] + 51.7, y / p[1] - 23.9, static_cast<int>(p[2]), 0.5, seed + 7) * p[0];
                    next[i] = HeightAt(out, n, (x + ox) / t.spacing, (y + oy) / t.spacing);
                });
                break;
            case LT_Levels:
                for (size_t i = 0; i < count; ++i)
                {
                    double v = next[i] * p[0] + p[1];
                    if (p[4] >= 1) { double s = v / p[4], f = std::floor(s); v = (f + Smooth01((s - f - 0.7) / 0.3)) * p[4]; }
                    next[i] = static_cast<float>(Clamp(v, std::min(p[2], p[3]), std::max(p[2], p[3])));
                }
                break;
            case LT_Smooth:
                for (int q = 0; q < static_cast<int>(p[1]) * 2; ++q) BoxBlur(next, n, std::max(1, static_cast<int>(p[0])));
                break;
            case LT_Spline:
            {
                if (l.knots.empty()) break;
                const double hw = p[SP_Width] / 2, bl = p[SP_Blend]; std::vector<float> d, z; SplineField(t, l, hw + std::max(bl, t.spacing * 0.01) + 1, d, &z);
                for (size_t i = 0; i < count; ++i)
                {
                    const double e = d[i], q = e < hw ? 1 : bl > 0 ? 1 - Smooth01((e - hw) / bl) : 0; if (q <= 0) continue;
                    const double in = std::min(1.0, e / hw), shape = 1 - p[SP_Round] * in * in, bed = z[i] + (double(out[i]) - z[i]) * p[SP_Follow] - p[SP_Depth] * shape;
                    next[i] = static_cast<float>(out[i] + (bed - out[i]) * q);
                }
                break;
            }
            case LT_Erosion: Erode(next, n, t.spacing, p); break;
            case LT_Image:
                if (!l.image.Empty())
                {
                    const double a = p[5] * 3.14159265358979 / 180, ca = std::cos(a), sa = std::sin(a), size = t.Size() * p[4], aspect = double(l.image.h) / l.image.w;
                    each([&](size_t i, double x, double y) {
                        double dx = x - p[2] * t.Size(), dy = y - p[3] * t.Size();
                        double u = (dx * ca + dy * sa) / size + 0.5, v = (-dx * sa + dy * ca) / (size * aspect) + 0.5;
                        const double e = 1e-9;
                        if (u < -e || v < -e || u > 1 + e || v > 1 + e) return;
                        double edge = std::min(std::min(u, 1 - u), std::min(v, 1 - v));
                        double fade = p[6] > 0 ? Smooth01(edge / (p[6] * 0.5)) : 1;
                        double val = SampleImage(l.image, u, 1 - v) * p[0] + p[1];      // top of the picture = +y, like Radiant's top view
                        next[i] = static_cast<float>(over ? out[i] + (val - out[i]) * fade : out[i] + val * fade);
                    });
                }
                break;
            }
            const bool masked = l.mask.size() == count;
            for (size_t i = 0; i < count; ++i)
            {
                double v = out[i] + (double(next[i]) - out[i]) * l.opacity * (masked ? l.mask[i] : 1.0f);
                out[i] = std::isfinite(v) ? static_cast<float>(Clamp(v, -60000, 60000)) : 0.0f;
            }
        }
    }

    // splines that lay this material, on top of whatever Auto cover gives
    static void SplineRules(const Terrain& t, const Layer& l, std::vector<float>& rules)
    {
        const int n = t.N(); for (auto& s : t.layers) if (SplineOn(s) && s.followMode == 1 && s.follow == l.id)
        {
            const double want = s.p[SP_Width] / 2 + s.p[SP_Paint], edge = s.p[SP_Paint] < 0 ? want : std::max(want, t.spacing * 0.75), soft = std::max(t.spacing, s.p[SP_Width] * 0.15), rough = s.p[SP_Rough] * (48 + s.p[SP_Width] * 0.25); if (edge + rough + soft <= 0) continue;
            std::vector<float> d; SplineField(t, s, edge + rough + soft, d, nullptr); const bool masked = s.mask.size() == rules.size();
            for (size_t i = 0; i < rules.size(); ++i)
            {
                if (d[i] > 1e8f) continue;
                const double x = double(i % size_t(n)) * t.spacing, y = double(i / size_t(n)) * t.spacing, e = edge + (rough > 0 ? rough * Fbm(x / 260, y / 260, 3, 0.6, static_cast<uint32_t>(s.id) * 977u + 3u) : 0);
                rules[i] = std::max(rules[i], static_cast<float>((1 - Smooth01((d[i] - e) / soft + 0.5)) * s.opacity * (masked ? s.mask[i] : 1.0f)));
            }
        }
    }
    // ---- objects
namespace
{
    std::vector<Foot> g_objects;
    const double kHeadroom = 160;      // things higher above the ground than this do not count
    bool Stands(const Foot& f, double ground) { return f.z0 < ground + kHeadroom && f.z1 > ground - 8; }
    // from a point to a convex outline, negative inside
    double FootDist(const Foot& f, double x, double y)
    {
        double out = 1e9, in = -1e9; const size_t n = f.o.size();
        for (size_t i = 0; i < n; ++i)
        {
            const auto& a = f.o[i], & b = f.o[(i + 1) % n]; const double dx = b.first - a.first, dy = b.second - a.second, len = std::hypot(dx, dy); if (len < 1e-9) continue;
            in = std::max(in, ((x - a.first) * dy - (y - a.second) * dx) / len);      // outlines run counter-clockwise, so right of an edge is outside
            const double u = Clamp(((x - a.first) * dx + (y - a.second) * dy) / (len * len), 0, 1); out = std::min(out, std::hypot(a.first + dx * u - x, a.second + dy * u - y));
        }
        return in > 0 ? out : in;
    }
    struct Near { const Foot* f; double x0, y0, x1, y1; };      // an object on this terrain, box in terrain coordinates
    void OnTerrain(const Terrain& t, double reach, std::vector<Near>& out)
    {
        for (auto& f : g_objects)
        {
            Near q{ &f, 1e9, 1e9, -1e9, -1e9 }; for (auto& p : f.o) { q.x0 = std::min(q.x0, p.first); q.y0 = std::min(q.y0, p.second); q.x1 = std::max(q.x1, p.first); q.y1 = std::max(q.y1, p.second); }
            q.x0 -= t.origin[0] + reach; q.x1 += reach - t.origin[0]; q.y0 -= t.origin[1] + reach; q.y1 += reach - t.origin[1]; if (q.x1 >= 0 && q.y1 >= 0 && q.x0 <= t.Size() && q.y0 <= t.Size() && f.o.size() > 2) out.push_back(q);
        }
    }
    // distance from each lit point, for "near a layer"
    void Spread(std::vector<float>& v, int n, double spacing, double reach)
    {
        std::vector<float> d(v.size()); for (size_t i = 0; i < v.size(); ++i) d[i] = v[i] >= 0.5f ? 0.0f : 1e9f;
        const float s = static_cast<float>(spacing), g = s * 1.41421356f; auto take = [&](size_t i, int x, int y, float add) { if (x >= 0 && y >= 0 && x < n && y < n) d[i] = std::min(d[i], d[size_t(y) * n + x] + add); };
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) { const size_t i = size_t(y) * n + x; take(i, x - 1, y, s); take(i, x, y - 1, s); take(i, x - 1, y - 1, g); take(i, x + 1, y - 1, g); }
        for (int y = n; y-- > 0;) for (int x = n; x-- > 0;) { const size_t i = size_t(y) * n + x; take(i, x + 1, y, s); take(i, x, y + 1, s); take(i, x + 1, y + 1, g); take(i, x - 1, y + 1, g); }
        for (size_t i = 0; i < v.size(); ++i) v[i] = std::max(v[i], static_cast<float>(1 - Smooth01(d[i] / std::max(1.0, reach))));
    }
    double Band(double v, double a, double b, double lo, double hi, double soft)      // full inside a..b, fading outside; an end at its limit never fades
    { return std::min(a <= lo ? 1.0 : Smooth01((v - a + soft) / soft), b >= hi ? 1.0 : Smooth01((b + soft - v) / soft)); }
    void Blur2(std::vector<float>& v, int n, double radius, double spacing) { const int r = std::max(1, std::min(n / 2, static_cast<int>(radius / spacing + 0.5))); BoxBlur(v, n, r); BoxBlur(v, n, r); }
    // ground slope at a point: uphill direction and steepness in degrees
    void SlopeAt(const std::vector<float>& h, int n, double spacing, int x, int y, double& gx, double& gy)
    {
        const int x0 = std::max(0, x - 1), x1 = std::min(n - 1, x + 1), y0 = std::max(0, y - 1), y1 = std::min(n - 1, y + 1);
        gx = (double(h[size_t(y) * n + x1]) - h[size_t(y) * n + x0]) / ((x1 - x0) * spacing); gy = (double(h[size_t(y1) * n + x]) - h[size_t(y0) * n + x]) / ((y1 - y0) * spacing);
    }
    void RuleValues(const Terrain& t, const Layer& l, const Rule& r, const std::vector<float>& h, std::vector<float>& v)
    {
        static thread_local std::vector<int> busy;      // layers whose rules are being worked out, so two that look at each other cannot go round for ever
        const int n = t.N(); const double* p = r.p; v.assign(h.size(), 0.0f);
        auto each = [&](auto fn) { for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) v[size_t(y) * n + x] = static_cast<float>(Clamp(fn(x, y, size_t(y) * n + x), 0, 1)); };
        switch (r.type)
        {
        case RT_Valleys: case RT_Peaks: { std::vector<float> b = h; Blur2(b, n, p[0] / 2, t.spacing); const double s = r.type == RT_Peaks ? 1 : -1; each([&](int, int, size_t i) { return Smooth01((double(h[i]) - b[i]) * s / p[1]); }); break; }
        case RT_Direction: each([&](int x, int y, size_t) { double gx, gy; SlopeAt(h, n, t.spacing, x, y, gx, gy); const double steep = std::atan(std::hypot(gx, gy)) * 57.29577951; double d = std::fabs(std::atan2(-gy, -gx) * 57.29577951 - p[0]); d = std::fmod(d, 360); if (d > 180) d = 360 - d; return Smooth01((steep - 1) / 6) * Smooth01((p[1] - d) / (p[1] * 0.5) + 0.5); }); break;
        case RT_Slope: each([&](int x, int y, size_t) { double gx, gy; SlopeAt(h, n, t.spacing, x, y, gx, gy); return Band(std::atan(std::hypot(gx, gy)) * 57.29577951, std::min(p[0], p[1]), std::max(p[0], p[1]), 0, 90, p[2]); }); break;
        case RT_Height: each([&](int, int, size_t i) { return Band(h[i], std::min(p[0], p[1]), std::max(p[0], p[1]), -8192, 8192, p[2]); }); break;
        case RT_Noise: each([&](int x, int y, size_t) { return 0.5 + Fbm(x * t.spacing / p[0], y * t.spacing / p[0], static_cast<int>(p[1]), 0.6, static_cast<uint32_t>(p[3]) * 7919u + 77u) * (0.7 + p[2] * p[2] * 12); }); break;
        case RT_Cracks:
        {
            const uint32_t seed = static_cast<uint32_t>(p[3]) * 7919u + 41u;
            each([&](int x, int y, size_t) {
                double u = x * t.spacing / p[0], w = y * t.spacing / p[0]; const double ox = Fbm(u * 2.3, w * 2.3, 3, 0.5, seed + 5) * p[2], oy = Fbm(u * 2.3 + 31, w * 2.3 - 17, 3, 0.5, seed + 6) * p[2]; u += ox; w += oy;
                const int iu = static_cast<int>(std::floor(u)), iw = static_cast<int>(std::floor(w)); double a = 1e9, b = 1e9, ax = 0, ay = 0, bx = 0, by = 0;
                for (int j = -2; j <= 2; ++j) for (int i = -2; i <= 2; ++i) { const uint32_t k = Hash(iu + i, iw + j, seed); const double cx = iu + i + (k & 0xFFFF) / 65536.0, cy = iw + j + (k >> 16) / 65536.0, d = (cx - u) * (cx - u) + (cy - w) * (cy - w); if (d < a) { b = a; bx = ax; by = ay; a = d; ax = cx; ay = cy; } else if (d < b) { b = d; bx = cx; by = cy; } }
                const double gap = (b - a) / (2 * std::max(1e-6, std::hypot(bx - ax, by - ay))), width = std::max(p[1] * 0.5, t.spacing * 0.75 / p[0]);      // distance to the border; never thinner than the grid can show
                return 1 - Smooth01(gap / width); });
            break;
        }
        case RT_Layer:
            for (auto& o : t.layers) if (o.id == r.ref && o.type == LT_Material && t.Shows(o) && std::find(busy.begin(), busy.end(), o.id) == busy.end() && o.id != l.id)
            { busy.push_back(l.id); try { MaterialAlpha(t, o, h, v); } catch (...) { busy.pop_back(); throw; } busy.pop_back(); if (p[0] > 0) Spread(v, n, t.spacing, p[0]); }
            break;
        case RT_Spline:
            for (auto& s : t.layers) if (SplineOn(s)) { const double hw = s.p[SP_Width] / 2, reach = std::max(p[0], t.spacing * 0.5); std::vector<float> d; SplineField(t, s, hw + reach, d, nullptr); for (size_t i = 0; i < v.size(); ++i) v[i] = std::max(v[i], static_cast<float>(1 - Smooth01((d[i] - hw) / reach))); }
            break;
        case RT_Object:
        {
            const double reach = std::max(p[0], t.spacing * 0.75); std::vector<Near> near_; OnTerrain(t, reach, near_);
            for (auto& q : near_)
            {
                const int x0 = std::max(0, static_cast<int>(std::ceil(q.x0 / t.spacing))), x1 = std::min(n - 1, static_cast<int>(std::floor(q.x1 / t.spacing))), y0 = std::max(0, static_cast<int>(std::ceil(q.y0 / t.spacing))), y1 = std::min(n - 1, static_cast<int>(std::floor(q.y1 / t.spacing)));
                for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) { const size_t i = size_t(y) * n + x; if (v[i] >= 1 || !Stands(*q.f, t.origin[2] + h[i])) continue; v[i] = std::max(v[i], static_cast<float>(1 - Smooth01(FootDist(*q.f, x * t.spacing + t.origin[0], y * t.spacing + t.origin[1]) / reach))); }
            }
            break;
        }
        }
    }
    void ApplyRules(const Terrain& t, const Layer& l, const std::vector<float>& h, std::vector<float>& v)
    {
        const int n = t.N(); std::vector<float> r;
        for (auto& q : l.rules)
        {
            if (!q.on || q.amount <= 0) continue;
            if (RuleInfo(q.type).adjust)
            {
                r = v; AdjustField(t, q.type, q.p, r);
                if (q.invert) for (float& x : r) x = 1 - x;
                for (size_t i = 0; i < v.size(); ++i) v[i] += (r[i] - v[i]) * static_cast<float>(q.amount);
                continue;
            }
            RuleValues(t, l, q, h, r);
            for (size_t i = 0; i < v.size(); ++i)
            {
                const double a = v[i], b = q.invert ? 1 - r[i] : r[i]; double to = a;
                switch (q.op) { case OP_Multiply: to = a * b; break; case OP_Add: to = a + b; break; case OP_Subtract: to = a - b; break; case OP_Lighten: to = std::max(a, b); break; case OP_Darken: to = std::min(a, b); break; }
                v[i] = static_cast<float>(Clamp(a + (Clamp(to, 0, 1) - a) * q.amount, 0, 1));
            }
        }
    }
}
    // ---------------------------------------------------------------- rules graph
    void RuleField(const Terrain& t, const Layer& l, int type, const double* p, int ref, const std::vector<float>& h, std::vector<float>& out)
    {
        Rule r; r.type = type; r.ref = ref; for (int i = 0; i < kRuleParams; ++i) r.p[i] = p[i];
        if (type < 0 || type >= RT_Count || RuleInfo(type).adjust) { out.assign(h.size(), 0.0f); return; }
        RuleValues(t, l, r, h, out);
    }
    void AdjustField(const Terrain& t, int type, const double* p, std::vector<float>& r)
    {
        const int n = t.N(); if (r.size() != size_t(n) * n) return;
        if (type == RT_Blur) Blur2(r, n, p[0] / 2, t.spacing);
        else if (type == RT_Contrast) { const double a = std::min(p[0], p[1]), b = std::max(a + 0.001, std::max(p[0], p[1])); for (float& x : r) x = static_cast<float>(Smooth01((x - a) / (b - a))); }
        else if (type == RT_Edge) { Blur2(r, n, p[0] / 2, t.spacing); for (float& x : r) x = static_cast<float>(Smooth01(1 - std::fabs(x - 0.5) * 2.6)); }
        else if (type == RT_Dither) for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) { float& k = r[size_t(y) * n + x]; k = k > (Hash(x, y, static_cast<uint32_t>(p[0]) * 7919u + 3u) & 0xFFFF) / 65536.0f ? 1.0f : 0.0f; }
    }

    GNode* Graph::Find(int id) { for (auto& n : nodes) if (n.id == id) return &n; return nullptr; }
    const GNode* Graph::Find(int id) const { for (auto& n : nodes) if (n.id == id) return &n; return nullptr; }
    const GNode* Graph::Output() const
    {
        for (auto& n : nodes) if ((n.type == NT_AlphaOut || n.type == NT_ColorOut) && n.in[0] && Find(n.in[0])) return &n;
        return nullptr;
    }

namespace
{
    std::vector<NodeDef> MakeNodeDefs()
    {
        std::vector<NodeDef> d(NT_Count);
        auto def = [&](int t, const char* name, const char* group, int out, std::initializer_list<std::pair<int, const char*>> in, std::initializer_list<ParamDef> p, const char* about, int rule = -1)
        {
            NodeDef& x = d[size_t(t)]; x = NodeDef(); x.name = name; x.group = group; x.out = out; x.rule = rule; x.about = about;
            for (auto& i : in) { x.inKind[x.inputs] = i.first; x.inName[x.inputs] = i.second; ++x.inputs; }
            for (auto& q : p) x.p[x.params++] = q;
        };
        const int rt[] = { RT_Valleys, RT_Peaks, RT_Direction, RT_Slope, RT_Height, RT_Noise, RT_Cracks, RT_Layer, RT_Spline, RT_Object };
        for (int i = 0; i <= NT_NearObjects; ++i)
        {
            const RuleDef& r = RuleInfo(rt[i]); NodeDef& x = d[size_t(i)]; x = NodeDef(); x.name = r.name; x.group = i == NT_Noise || i == NT_Cracks ? "Patterns" : i >= NT_NearLayer ? "Nearby" : "Terrain";
            x.out = NK_Mask; x.rule = rt[i]; x.about = r.about; x.params = r.params; for (int k = 0; k < r.params; ++k) x.p[k] = r.p[k];
        }
        const ParamDef seed = { "Seed", 0, 9999, 1, true, "Change the number for another pattern." };
        def(NT_Painted, "Painted alpha", "Terrain", NK_Mask, {}, {}, "What you painted on this layer with the brush. It is added on top of the graph as well, so use it with Invert or Levels.");
        def(NT_Altitude, "Altitude", "Terrain", NK_Mask, {}, {}, "0 at the terrain's lowest point, 1 at its highest.");
        def(NT_Voronoi, "Voronoi", "Patterns", NK_Mask, {}, { { "Scale", 32, 8192, 600, false, "How wide the cells are, in units." }, { "Jitter", 0, 1, 1, false, "0 lines the cells up in a grid, 1 scatters them." }, seed },
            "Cells like cobbles or dried mud: dark in the middle of each cell, bright at its edge.");
        def(NT_Waves, "Waves", "Patterns", NK_Mask, {}, { { "Wavelength", 32, 8192, 800, false, "Distance between two crests, in units." }, { "Angle", 0, 360, 0, false, "Which way the waves run, in degrees." }, { "Wobble", 0, 1, 0.3, false, "How much the lines bend." }, seed },
            "Parallel bands, like ripples in sand or ploughed rows.");
        def(NT_Constant, "Constant", "Patterns", NK_Mask, {}, { { "Value", 0, 1, 1, false, "The same value everywhere." } }, "One value everywhere. Useful as the second input of Mix or Multiply.");
        auto adjust = [&](int t, int rule, const char* name) { const RuleDef& r = RuleInfo(rule); def(t, name, "Adjust", NK_Mask, { { NK_Mask, "In" } }, {}, r.about, rule); NodeDef& x = d[size_t(t)]; x.params = r.params; for (int k = 0; k < r.params; ++k) x.p[k] = r.p[k]; };
        adjust(NT_Blur, RT_Blur, "Blur"); adjust(NT_Contrast, RT_Contrast, "Contrast"); adjust(NT_Edges, RT_Edge, "Edges"); adjust(NT_Dither, RT_Dither, "Dither");
        d[NT_Blur].about = "Softens its input."; d[NT_Contrast].about = "Makes its input harder or softer."; d[NT_Edges].about = "Keeps only the border of its input."; d[NT_Dither].about = "Turns soft fades into scattered specks.";
        def(NT_Invert, "Invert", "Adjust", NK_Mask, { { NK_Mask, "In" } }, {}, "Turns it around: 1 becomes 0 and 0 becomes 1.");
        def(NT_Levels, "Levels", "Adjust", NK_Mask, { { NK_Mask, "In" } }, { { "In black", 0, 1, 0, false, "Input at or below this becomes black." }, { "In white", 0, 1, 1, false, "Input at or above this becomes white." },
            { "Gamma", 0.1, 5, 1, false, "Above 1 brightens the middle tones, below 1 darkens them." }, { "Out black", 0, 1, 0, false, "The darkest the result gets." }, { "Out white", 0, 1, 1, false, "The brightest the result gets." } }, "Like Levels in an image editor.");
        def(NT_Clamp, "Clamp", "Adjust", NK_Mask, { { NK_Mask, "In" } }, { { "Lowest", 0, 1, 0, false, "Nothing goes below this." }, { "Highest", 0, 1, 1, false, "Nothing goes above this." } }, "Keeps values between two limits.");
        def(NT_Power, "Power", "Adjust", NK_Mask, { { NK_Mask, "In" } }, { { "Exponent", 0.1, 8, 2, false, "Above 1 shrinks the bright parts, below 1 grows them." } }, "Raises its input to a power.");
        auto math = [&](int t, const char* name, const char* about) { def(t, name, "Math", NK_Mask, { { NK_Mask, "A" }, { NK_Mask, "B" } }, {}, about); };
        math(NT_Multiply, "Multiply", "A times B: only where both show."); math(NT_Add, "Add", "A plus B: either one."); math(NT_Subtract, "Subtract", "A minus B: B takes away from A.");
        math(NT_Max, "Max", "The stronger of A and B, like Lighten."); math(NT_Min, "Min", "The weaker of A and B, like Darken.");
        def(NT_Mix, "Mix", "Math", NK_Mask, { { NK_Mask, "A" }, { NK_Mask, "B" }, { NK_Mask, "Mask" } }, {}, "A where Mask is black, B where it is white, and a blend between.");
        const ParamDef r_ = { "Red", 0, 1, 1, false, "" }, g_ = { "Green", 0, 1, 1, false, "" }, b_ = { "Blue", 0, 1, 1, false, "" };
        def(NT_Color, "Color", "Color", NK_Color, {}, { r_, g_, b_ }, "One colour everywhere. White leaves the material as it is.");
        def(NT_Ramp, "Color ramp", "Color", NK_Color, { { NK_Mask, "In" } }, { { "Low red", 0, 1, 0.55, false, "" }, { "Low green", 0, 1, 0.5, false, "" }, { "Low blue", 0, 1, 0.42, false, "" },
            { "High red", 0, 1, 1, false, "" }, { "High green", 0, 1, 1, false, "" }, { "High blue", 0, 1, 1, false, "" } }, "Turns a mask into colour: the low colour where it is black, the high colour where it is white.");
        def(NT_ColorMix, "Color mix", "Color", NK_Color, { { NK_Color, "A" }, { NK_Color, "B" }, { NK_Mask, "Mask" } }, {}, "Colour A where Mask is black, colour B where it is white.");
        def(NT_Brightness, "Brightness", "Color", NK_Color, { { NK_Color, "In" } }, { { "Brightness", 0, 2, 1, false, "1 leaves it as it is." }, { "Saturation", 0, 2, 1, false, "0 is grey, 1 leaves it as it is." } }, "Lighter, darker or greyer.");
        def(NT_AlphaOut, "Material alpha output", "Output", NK_None, { { NK_Mask, "Alpha" } }, {}, "Where the layer shows. It takes the place of the layer's Rules list, and Auto cover still scales it.");
        def(NT_ColorOut, "Material color output", "Output", NK_None, { { NK_Color, "Color" } }, { { "Strength", 0, 1, 1, false, "0 leaves the material white, 1 uses the full colour." } },
            "Tints the layer's patches through their vertex colour. White leaves the material as it is.");
        return d;
    }
    double Lum(const float* c) { return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]; }
    struct GraphEval
    {
        const Terrain& t; const Layer& l; const Graph& g; const std::vector<float>& h; size_t count;
        std::unordered_map<int, NodeField> done; std::vector<int> busy;
        const NodeField* Get(int id)
        {
            auto it = done.find(id); if (it != done.end()) return &it->second;
            const GNode* n = g.Find(id); if (!n || std::find(busy.begin(), busy.end(), id) != busy.end()) return nullptr;
            busy.push_back(id); NodeField f = Make(*n); busy.pop_back();
            return &(done[id] = std::move(f));
        }
        std::vector<float> Mask(int id, float def)          // an input as a mask; colour turns to its brightness
        {
            const NodeField* f = id ? Get(id) : nullptr; std::vector<float> v(count, def); if (!f) return v;
            if (f->kind == NK_Mask && f->v.size() == count) v = f->v;
            else if (f->kind == NK_Color && f->v.size() == count * 3) for (size_t i = 0; i < count; ++i) v[i] = static_cast<float>(Lum(&f->v[i * 3]));
            return v;
        }
        std::vector<float> Color(int id, float def)
        {
            const NodeField* f = id ? Get(id) : nullptr; std::vector<float> v(count * 3, def); if (!f) return v;
            if (f->kind == NK_Color && f->v.size() == count * 3) v = f->v;
            else if (f->kind == NK_Mask && f->v.size() == count) for (size_t i = 0; i < count; ++i) v[i * 3] = v[i * 3 + 1] = v[i * 3 + 2] = f->v[i];
            return v;
        }
        NodeField Make(const GNode& n)
        {
            NodeField f; const NodeDef& d = NodeInfo(n.type); const double* p = n.p; const int N = t.N(); f.kind = d.out == NK_None ? (n.type == NT_ColorOut ? NK_Color : NK_Mask) : d.out;
            auto each = [&](auto fn) { f.v.assign(count, 0.0f); for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) f.v[size_t(y) * N + x] = static_cast<float>(Clamp(fn(x, y, size_t(y) * N + x), 0, 1)); };
            switch (n.type)
            {
            case NT_Painted: f.v.assign(count, 0.0f); if (l.content.size() == count) for (size_t i = 0; i < count; ++i) f.v[i] = static_cast<float>(Clamp(l.content[i], 0, 1)); break;
            case NT_Altitude: { float lo = 1e30f, hi = -1e30f; for (float v : h) { lo = std::min(lo, v); hi = std::max(hi, v); } const double s = hi > lo ? 1.0 / (hi - lo) : 0; each([&](int, int, size_t i) { return (h[i] - lo) * s; }); break; }
            case NT_Voronoi:
            {
                const uint32_t seed = static_cast<uint32_t>(p[2]) * 7919u + 91u;
                each([&](int x, int y, size_t) {
                    const double u = x * t.spacing / p[0], w = y * t.spacing / p[0]; const int iu = static_cast<int>(std::floor(u)), iw = static_cast<int>(std::floor(w)); double a = 1e9;
                    for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { const uint32_t k = Hash(iu + i, iw + j, seed); const double cx = iu + i + 0.5 + ((k & 0xFFFF) / 65536.0 - 0.5) * p[1], cy = iw + j + 0.5 + ((k >> 16) / 65536.0 - 0.5) * p[1]; a = std::min(a, (cx - u) * (cx - u) + (cy - w) * (cy - w)); }
                    return std::sqrt(a) / 0.85; });
                break;
            }
            case NT_Waves:
            {
                const double ang = p[1] * 3.14159265358979 / 180, cx = std::cos(ang), cy = std::sin(ang); const uint32_t seed = static_cast<uint32_t>(p[3]) * 7919u + 17u;
                each([&](int x, int y, size_t) { const double wx = x * t.spacing, wy = y * t.spacing; const double s = (wx * cx + wy * cy) / p[0] + p[2] * 1.5 * Fbm(wx / p[0] * 0.5, wy / p[0] * 0.5, 3, 0.5, seed); return 0.5 + 0.5 * std::sin(s * 6.283185307179586); });
                break;
            }
            case NT_Constant: f.v.assign(count, static_cast<float>(Clamp(p[0], 0, 1))); break;
            case NT_Blur: case NT_Contrast: case NT_Edges: case NT_Dither: f.v = Mask(n.in[0], 0); AdjustField(t, d.rule, p, f.v); break;
            case NT_Invert: f.v = Mask(n.in[0], 0); for (float& v : f.v) v = 1 - v; break;
            case NT_Levels: { f.v = Mask(n.in[0], 0); const double a = p[0], b = std::max(p[0] + 1e-4, p[1]), gm = 1 / std::max(0.01, p[2]); for (float& v : f.v) v = static_cast<float>(Clamp(p[3] + (p[4] - p[3]) * std::pow(Clamp((v - a) / (b - a), 0, 1), gm), 0, 1)); break; }
            case NT_Clamp: f.v = Mask(n.in[0], 0); for (float& v : f.v) v = static_cast<float>(Clamp(v, std::min(p[0], p[1]), std::max(p[0], p[1]))); break;
            case NT_Power: f.v = Mask(n.in[0], 0); for (float& v : f.v) v = static_cast<float>(std::pow(Clamp(v, 0, 1), p[0])); break;
            case NT_Multiply: case NT_Add: case NT_Subtract: case NT_Max: case NT_Min:
            {
                f.v = Mask(n.in[0], 0); const std::vector<float> b = Mask(n.in[1], n.type == NT_Multiply ? 1.0f : 0.0f);
                for (size_t i = 0; i < count; ++i) { const double a = f.v[i], c = b[i]; double r = a; switch (n.type) { case NT_Multiply: r = a * c; break; case NT_Add: r = a + c; break; case NT_Subtract: r = a - c; break; case NT_Max: r = std::max(a, c); break; default: r = std::min(a, c); } f.v[i] = static_cast<float>(Clamp(r, 0, 1)); }
                break;
            }
            case NT_Mix: { f.v = Mask(n.in[0], 0); const std::vector<float> b = Mask(n.in[1], 0), m = Mask(n.in[2], 0.5f); for (size_t i = 0; i < count; ++i) f.v[i] += (b[i] - f.v[i]) * m[i]; break; }
            case NT_Color: f.v.resize(count * 3); for (size_t i = 0; i < count; ++i) for (int c = 0; c < 3; ++c) f.v[i * 3 + c] = static_cast<float>(Clamp(p[c], 0, 1)); break;
            case NT_Ramp: { const std::vector<float> m = Mask(n.in[0], 0); f.v.resize(count * 3); for (size_t i = 0; i < count; ++i) for (int c = 0; c < 3; ++c) f.v[i * 3 + c] = static_cast<float>(p[c] + (p[c + 3] - p[c]) * m[i]); break; }
            case NT_ColorMix: { f.v = Color(n.in[0], 1); const std::vector<float> b = Color(n.in[1], 1), m = Mask(n.in[2], 0.5f); for (size_t i = 0; i < count; ++i) for (int c = 0; c < 3; ++c) f.v[i * 3 + c] += (b[i * 3 + c] - f.v[i * 3 + c]) * m[i]; break; }
            case NT_Brightness: { f.v = Color(n.in[0], 1); for (size_t i = 0; i < count; ++i) { float* c = &f.v[i * 3]; const double y = Lum(c); for (int k = 0; k < 3; ++k) c[k] = static_cast<float>(Clamp((y + (c[k] - y) * p[1]) * p[0], 0, 1)); } break; }
            case NT_AlphaOut: f.v = Mask(n.in[0], 0); break;
            case NT_ColorOut: { f.v = Color(n.in[0], 1); for (float& v : f.v) v = static_cast<float>(1 + (Clamp(v, 0, 1) - 1) * Clamp(p[0], 0, 1)); break; }
            default:
                if (d.rule >= 0) { RuleField(t, l, d.rule, p, n.ref, h, f.v); if (f.v.size() != count) f.v.assign(count, 0.0f); }
                else f.v.assign(count, 0.0f);
            }
            if (n.invert && n.type != NT_AlphaOut && n.type != NT_ColorOut) for (float& v : f.v) v = 1 - v;
            return f;
        }
    };
}
    const NodeDef& NodeInfo(int type) { static const std::vector<NodeDef> d = MakeNodeDefs(); return d[size_t(type < 0 || type >= NT_Count ? 0 : type)]; }
    GNode& AddNode(Graph& g, int type, double x, double y)
    {
        GNode n; n.id = g.nextId++; n.type = type < 0 || type >= NT_Count ? 0 : type; n.x = x; n.y = y; const NodeDef& d = NodeInfo(n.type); for (int i = 0; i < d.params; ++i) n.p[i] = d.p[i].def;
        g.nodes.push_back(n); return g.nodes.back();
    }
    void RemoveNode(Graph& g, int id)
    {
        g.nodes.erase(std::remove_if(g.nodes.begin(), g.nodes.end(), [&](const GNode& n) { return n.id == id; }), g.nodes.end());
        for (auto& n : g.nodes) for (int& i : n.in) if (i == id) i = 0;
    }
    bool Connect(Graph& g, int from, int to, int input, std::string* why)
    {
        auto fail = [&](const char* w) { if (why) *why = w; return false; };
        GNode* a = g.Find(from); GNode* b = g.Find(to);
        if (!a || !b || input < 0 || input >= NodeInfo(b->type).inputs) return fail("That is not a socket.");
        if (NodeInfo(a->type).out == NK_None) return fail("An output node has nothing to give.");
        if (from == to) return fail("A node cannot read itself.");
        std::vector<int> todo = { from }; std::unordered_set<int> seen;      // would b reach a through its own inputs? then a -> b closes a loop
        while (!todo.empty()) { const int k = todo.back(); todo.pop_back(); if (k == to) return fail("That would make a loop."); if (!seen.insert(k).second) continue; if (const GNode* n = g.Find(k)) for (int i : n->in) if (i) todo.push_back(i); }
        b->in[input] = from; if (why) why->clear(); return true;
    }
    Graph StarterGraph(bool colour)
    {
        Graph g;
        if (colour)
        {
            GNode& a = AddNode(g, NT_Noise, 0, 0); const int na = a.id; GNode& r = AddNode(g, NT_Ramp, 230, 0); const int nr = r.id; GNode& o = AddNode(g, NT_ColorOut, 460, 0); const int no = o.id;
            Connect(g, na, nr, 0); Connect(g, nr, no, 0);
        }
        else
        {
            GNode& a = AddNode(g, NT_Slope, 0, 0); a.invert = true; const int na = a.id; GNode& b = AddNode(g, NT_Noise, 0, 190); const int nb = b.id; GNode& m = AddNode(g, NT_Multiply, 230, 90); const int nm = m.id;
            GNode& lv = AddNode(g, NT_Levels, 460, 90); const int nl = lv.id; GNode& o = AddNode(g, NT_AlphaOut, 690, 90); const int no = o.id;
            Connect(g, na, nm, 0); Connect(g, nb, nm, 1); Connect(g, nm, nl, 0); Connect(g, nl, no, 0);
        }
        return g;
    }
    bool EvalGraph(const Terrain& t, const Layer& l, const Graph& g, const std::vector<float>& h, NodeField& out, std::unordered_map<int, NodeField>* all)
    {
        const size_t count = size_t(t.N()) * t.N(); out = NodeField(); if (h.size() != count) return false;
        GraphEval e{ t, l, g, h, count, {}, {} };
        if (all) { for (auto& n : g.nodes) e.Get(n.id); }
        const GNode* o = g.Output(); bool ok = false;
        if (o) if (const NodeField* f = e.Get(o->id)) { out = *f; ok = true; }
        if (all) *all = std::move(e.done);
        return ok;
    }
    bool MaterialColor(const Terrain& t, const Layer& l, const std::vector<float>& h, std::vector<float>& rgb)
    {
        rgb.clear(); if (l.type != LT_Material || !l.colorGraph.Used()) return false;
        NodeField f; if (!EvalGraph(t, l, l.colorGraph, h, f) || f.v.empty()) return false;
        if (f.kind == NK_Mask) { rgb.resize(f.v.size() * 3); for (size_t i = 0; i < f.v.size(); ++i) rgb[i * 3] = rgb[i * 3 + 1] = rgb[i * 3 + 2] = f.v[i]; } else rgb = std::move(f.v);
        return true;
    }

    void SetObjects(std::vector<Foot> list) { g_objects = std::move(list); }
    const std::vector<Foot>& Objects() { return g_objects; }

    static void AutoRules(const Terrain& t, const Layer& l, const std::vector<float>& h, std::vector<float>& rules)
    {
        const int n = t.N(); const double* p = l.p; rules.assign(size_t(n) * n, 0.0f);
        if (h.size() != rules.size() || p[0] <= 0) return;
        if (l.alphaGraph.Used()) { NodeField f; if (EvalGraph(t, l, l.alphaGraph, h, f) && f.v.size() == rules.size()) for (size_t i = 0; i < rules.size(); ++i) rules[i] = static_cast<float>(Clamp(f.v[i], 0, 1) * p[0]); return; }
        const double s0 = std::min(p[1], p[2]), s1 = std::max(p[1], p[2]), h0 = std::min(p[3], p[4]), h1 = std::max(p[3], p[4]);
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
        {
            const size_t i = size_t(y) * n + x; double gx, gy; SlopeAt(h, n, t.spacing, x, y, gx, gy);
            double v = Band(std::atan(std::sqrt(gx * gx + gy * gy)) * 57.29577951, s0, s1, 0, 90, 6) * Band(h[i], h0, h1, -8192, 8192, 96);
            if (p[5] > 0) v *= 1 - p[5] + p[5] * Smooth01(0.5 + 1.6 * Fbm(x * t.spacing / 700, y * t.spacing / 700, 4, 0.6, static_cast<uint32_t>(l.id) * 733u + 5u));
            rules[i] = static_cast<float>(v);
        }
        ApplyRules(t, l, h, rules); for (float& v : rules) v = static_cast<float>(v * p[0]);
    }
    void MaterialRules(const Terrain& t, const Layer& l, const std::vector<float>& h, std::vector<float>& rules) 
    {
        if (l.type == LT_Biome) { rules.assign(h.size(), static_cast<float>(l.p[BP_Cover])); return; }
        AutoRules(t, l, h, rules);
        if (l.group) for (auto& b : t.layers) if (b.id == l.group && b.type == LT_Biome)      // a biome's layers place themselves only in its zone
        {
            std::vector<float> zone; MaterialAlpha(t, b, h, zone); const float k = Scatters(l.type) ? static_cast<float>(b.p[BP_Clutter]) : 1.0f;
            for (size_t i = 0; i < rules.size() && i < zone.size(); ++i) rules[i] = std::min(1.0f, rules[i] * zone[i] * k);
        }
        if (l.type == LT_Material && h.size() == rules.size()) SplineRules(t, l, rules);
    }
    void MaterialAlpha(const Terrain& t, const Layer& l, const std::vector<float>& h, std::vector<float>& a)
    {
        MaterialRules(t, l, h, a); const bool painted = l.content.size() == a.size(), masked = l.mask.size() == a.size();
        if (l.type == LT_Biome)
        {
            const size_t n = size_t(t.N()); const double rough = l.p[BP_Rough];
            for (size_t i = 0; i < a.size(); ++i)
            {
                double v = Clamp(a[i] + (painted ? l.content[i] : 0.0f), 0, 1);
                if (rough > 0 && v > 0 && v < 1) v = Smooth01((v - 0.5) * (1 + 2 * rough) + 0.5 + rough * 1.6 * std::sqrt(4 * v * (1 - v)) * Fbm(double(i % n) * t.spacing / 420, double(i / n) * t.spacing / 420, 4, 0.6, static_cast<uint32_t>(l.id) * 613u + 7u));
                a[i] = static_cast<float>(v * l.opacity * (masked ? l.mask[i] : 1.0f));
            }
            for (size_t k = t.layers.size(); k-- > 0 && t.layers[k].id != l.id;) if (t.layers[k].type == LT_Biome && t.layers[k].on && t.layers[k].opacity > 0)      // biomes higher in the list cover this one
            { std::vector<float> over; MaterialAlpha(t, t.layers[k], h, over); for (size_t i = 0; i < a.size(); ++i) a[i] *= 1 - over[i]; }
            return;
        }
        for (size_t i = 0; i < a.size(); ++i) a[i] = static_cast<float>(Clamp(a[i] + (painted ? l.content[i] : 0.0f), 0, 1) * l.opacity * (masked ? l.mask[i] : 1.0f));
        if (!Scatters(l.type) || !l.followMode) return;
        for (auto& o : t.layers) if (o.id == l.follow && o.type == LT_Material)
        {
            std::vector<float> b; if (t.Shows(o)) MaterialAlpha(t, o, h, b); else b.assign(a.size(), 0.0f);
            for (size_t i = 0; i < a.size(); ++i) a[i] *= l.followMode == 1 ? b[i] : 1 - b[i];
        }
    }

    void Scatter(const Terrain& t, const std::vector<float>& h, std::vector<Spot>& out, int* cut)
    {
        out.clear(); if (cut) *cut = 0;
        const int n = t.N(); if (h.size() != size_t(n) * n) return;
        const double size = t.Size(), tau = 6.283185307179586;
        struct Group { const Layer* l; const Model* m; int order; double room; };
        std::vector<Group> groups; std::unordered_map<int, std::vector<float>> alpha; double maxRoom = 0;
        for (size_t i = t.layers.size(); i-- > 0;)      // top layer first
        {
            const Layer& l = t.layers[i]; if (!Scatters(l.type) || !t.Shows(l) || l.opacity <= 0 || l.models.empty()) continue;
            MaterialAlpha(t, l, h, alpha[l.id]);
            for (auto& m : l.models) { const double room = m.p[MP_Room] * std::max(m.p[MP_SizeLo], m.p[MP_SizeHi]); maxRoom = std::max(maxRoom, room); groups.push_back({ &l, &m, static_cast<int>(groups.size()), room }); }
        }
        struct Road { const Layer* l; double clear; std::vector<CurvePt> c; std::vector<float> d; }; std::vector<Road> roads;      // splines keep clutter off
        if (!groups.empty()) for (auto& l : t.layers) if (SplineOn(l) && l.p[SP_Width] / 2 + l.p[SP_Gap] > 0) { roads.emplace_back(); Road& r = roads.back(); r.l = &l; r.clear = l.p[SP_Width] / 2 + l.p[SP_Gap]; SplineCurve(l, std::max(16.0, r.clear / 16), r.c); SplineField(t, l, r.clear + t.spacing * 2, r.d, nullptr); }
        auto gridKey = [](int64_t x, int64_t y) { return static_cast<int64_t>(static_cast<uint64_t>(x) << 32 ^ (static_cast<uint64_t>(y) & 0xFFFFFFFFull)); };
        // objects: which ones are near a spot, by square
        std::vector<Near> things; std::unordered_map<int64_t, std::vector<int>> byCell; double maxGap = -1e9; const double square = 256; for (auto& g : groups) if (g.l->p[CP_KeepOff] >= 0.5) maxGap = std::max(maxGap, g.l->p[CP_ObjectGap]);
        if (maxGap > -1e8) OnTerrain(t, std::max(0.0, maxGap), things);
        for (size_t i = 0; i < things.size(); ++i) for (int64_t y = static_cast<int64_t>(std::max(0.0, things[i].y0) / square), y1 = static_cast<int64_t>(std::min(size, things[i].y1) / square); y <= y1; ++y) for (int64_t x = static_cast<int64_t>(std::max(0.0, things[i].x0) / square), x1 = static_cast<int64_t>(std::min(size, things[i].x1) / square); x <= x1; ++x) byCell[gridKey(x, y)].push_back(static_cast<int>(i));
        auto inObject = [&](double x, double y, double gap) {
            auto it = byCell.find(gridKey(static_cast<int64_t>(x / square), static_cast<int64_t>(y / square))); if (it == byCell.end()) return false; const double ground = t.origin[2] + HeightAt(h, n, x / t.spacing, y / t.spacing);
            for (int i : it->second) { const Near& q = things[size_t(i)]; if (x >= q.x0 && x <= q.x1 && y >= q.y0 && y <= q.y1 && Stands(*q.f, ground) && FootDist(*q.f, x + t.origin[0], y + t.origin[1]) < gap) return true; }
            return false; };
        auto onRoad = [&](double x, double y) {
            const int gx = std::min(n - 1, static_cast<int>(x / t.spacing + 0.5)), gy = std::min(n - 1, static_cast<int>(y / t.spacing + 0.5)); const size_t i = size_t(gy) * n + gx;
            for (auto& r : roads) if (r.d[i] < r.clear + t.spacing && (r.l->mask.size() != h.size() || r.l->mask[i] >= 0.5f) && CurveDistance(r.c, x, y) < r.clear) return true;
            return false; };
        std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return a.room > b.room; });      // big things first, small ones fit in around them
        struct Cand { Spot s; double room; int group; uint32_t pick; };
        std::vector<Cand> all; std::unordered_map<int64_t, std::vector<int>> grid; const double cellSize = std::max(32.0, maxRoom);
        for (size_t g = 0; g < groups.size(); ++g)
        {
            const Layer& l = *groups[g].l; const Model& m = *groups[g].m; const std::vector<float>& a = alpha[l.id]; const std::unordered_set<uint64_t> skip(l.skip.begin(), l.skip.end());
            const double step = std::max(std::max(16.0, m.p[MP_Spacing]), size / 1200), rowStep = step * 0.8660254, lo = std::min(m.p[MP_From], m.p[MP_To]), hi = std::max(m.p[MP_From], m.p[MP_To]), clump = l.p[6];
            const uint32_t seed = static_cast<uint32_t>(l.p[8]) * 7919u + static_cast<uint32_t>(l.id) * 104729u + static_cast<uint32_t>(m.id) * 1299709u + 31u;
            const int rows = static_cast<int>(size / rowStep) + 1, cols = static_cast<int>(size / step) + 1;
            for (int cy = 0; cy <= rows; ++cy) for (int cx = 0; cx <= cols; ++cx)
            {
                const uint32_t r0 = Hash(cx, cy, seed), r1 = Hash(cx, cy, seed + 1), r2 = Hash(cx, cy, seed + 2);
                auto f16 = [](uint32_t v) { return (v & 0xFFFF) / 65536.0; };
                const double x = (cx + (cy & 1 ? 0.5 : 0) + (f16(r0) - 0.5) * 0.64) * step, y = cy * rowStep + (f16(r0 >> 16) - 0.5) * 0.64 * step;
                if (x < 0 || y < 0 || x > size || y > size) continue;
                const double gx = x / t.spacing, gy = y / t.spacing, v = HeightAt(a, n, gx, gy);
                if (v < 0.004 || v < lo || v > hi + 1e-6) continue;
                double rank = f16(r1);
                if (clump > 0) rank = rank * (1 - clump) + clump / (1 + std::exp(-7 * Fbm(x / (step * 7), y / (step * 7), 3, 0.5, seed + 9)));
                if (rank >= (hi - lo > 1e-6 ? (v - lo) / (hi - lo) : 1.0) * m.p[MP_Amount] * (1 - 0.5 * clump)) continue;
                const uint64_t cell = uint64_t(m.id) << 40 | uint64_t(cy) << 20 | uint64_t(cx);
                if (skip.count(cell) || onRoad(x, y) || (l.p[CP_KeepOff] >= 0.5 && inObject(x, y, l.p[CP_ObjectGap]))) continue;
                Cand c; c.group = static_cast<int>(g); c.pick = r2; c.s.layer = l.id; c.s.model = m.id; c.s.cell = cell;
                const double s0 = std::min(m.p[MP_SizeLo], m.p[MP_SizeHi]), s1 = std::max(m.p[MP_SizeLo], m.p[MP_SizeHi]);
                c.s.scale = std::floor((s0 + (s1 - s0) * f16(r1 >> 16)) * 100 + 0.5) / 100; c.room = m.p[MP_Room] * c.s.scale;
                const int64_t kx = static_cast<int64_t>(x / cellSize), ky = static_cast<int64_t>(y / cellSize); bool clash = false;
                if (groups.size() > 1) for (int64_t qy = ky - 1; qy <= ky + 1 && !clash; ++qy) for (int64_t qx = kx - 1; qx <= kx + 1 && !clash; ++qx)
                {
                    auto it = grid.find(gridKey(qx, qy)); if (it == grid.end()) continue;
                    for (int k : it->second) { const Cand& o = all[size_t(k)]; if (o.group == c.group || groups[size_t(o.group)].l->type != groups[g].l->type) continue; const double dx = o.s.pos[0] - x, dy = o.s.pos[1] - y, need = std::max(o.room, c.room); if (dx * dx + dy * dy < need * need) { clash = true; break; } }
                }
                if (clash) continue;
                c.s.pos[0] = x; c.s.pos[1] = y; if (groups.size() > 1) grid[gridKey(kx, ky)].push_back(static_cast<int>(all.size()));
                all.push_back(std::move(c));
            }
        }
        // limits: thin out evenly, always the same ones
        std::unordered_map<int, std::vector<int>> per; for (size_t i = 0; i < all.size(); ++i) per[all[i].s.layer].push_back(static_cast<int>(i));
        std::vector<char> keep(all.size(), 1); auto before = [&](int a, int b) { return all[size_t(a)].pick != all[size_t(b)].pick ? all[size_t(a)].pick < all[size_t(b)].pick : a < b; };
        auto limit = [&](std::vector<int>& v, size_t most) { if (v.size() <= most) return; std::sort(v.begin(), v.end(), before); for (size_t i = most; i < v.size(); ++i) { keep[size_t(v[i])] = 0; if (cut) ++*cut; } v.resize(most); };
        std::vector<int> total; for (auto& l : t.layers) { auto it = per.find(l.id); if (it == per.end()) continue; limit(it->second, size_t(std::max(1.0, l.p[7]))); total.insert(total.end(), it->second.begin(), it->second.end()); }
        limit(total, kMaxModels);
        for (size_t i = 0; i < all.size(); ++i) if (keep[i])
        {
            Spot s = all[i].s; const Model& m = *groups[size_t(all[i].group)].m; const double gx = s.pos[0] / t.spacing, gy = s.pos[1] / t.spacing;
            // stand it on the ground: up leans toward the slope, forward keeps its random direction
            const double e = 0.5, sx = (double(HeightAt(h, n, gx - e, gy)) - HeightAt(h, n, gx + e, gy)) / (2 * e * t.spacing), sy = (double(HeightAt(h, n, gx, gy - e)) - HeightAt(h, n, gx, gy + e)) / (2 * e * t.spacing);
            double up[3] = { sx, sy, 1 }, len = std::sqrt(sx * sx + sy * sy + 1); for (double& q : up) q /= len;
            const double lean = m.p[MP_Lean]; up[0] *= lean; up[1] *= lean; up[2] = 1 + (up[2] - 1) * lean; len = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]); for (double& q : up) q /= len;
            const double yaw = ((all[i].pick >> 8 & 0xFFFF) / 65536.0) * m.p[MP_Turn] / 360 * tau; double f[3] = { std::cos(yaw), std::sin(yaw), 0 }; const double d = f[0] * up[0] + f[1] * up[1];
            for (int q = 0; q < 3; ++q) f[q] -= up[q] * d;
            len = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]); for (double& q : f) q /= len;
            const double leftZ = up[0] * f[1] - up[1] * f[0], deg = 360 / tau;      // left = up x forward
            s.ang[0] = -std::asin(Clamp(f[2], -1, 1)) * deg; s.ang[1] = std::atan2(f[1], f[0]) * deg; s.ang[2] = std::atan2(leftZ, up[2]) * deg;
            for (double& q : s.ang) { q = std::floor(q * 10 + 0.5) / 10; if (q < 0) q += 360; if (q >= 360) q -= 360; }
            s.pos[2] = HeightAt(h, n, gx, gy) - m.p[MP_Sink] * s.scale;
            s.pos[0] = std::floor((s.pos[0] + t.origin[0]) * 10 + 0.5) / 10; s.pos[1] = std::floor((s.pos[1] + t.origin[1]) * 10 + 0.5) / 10; s.pos[2] = std::floor((s.pos[2] + t.origin[2]) * 4 + 0.5) / 4; out.push_back(s);
        }
    }
    uint64_t TextKey(const std::string& s) { uint64_t h = 1469598103934665603ull; for (char c : s) h = (h ^ static_cast<uint8_t>(c)) * 1099511628211ull; return h; }

    void Resample(Terrain& t, int tiles, double spacing)
    {
        const int o = t.N(); const double was = t.Size(); t.tiles = tiles; t.spacing = spacing; const int n = t.N();
        for (auto& l : t.layers) for (auto& k : l.knots) { k.x *= t.Size() / was; k.y *= t.Size() / was; }
        if (o == n) return;
        for (auto& l : t.layers) for (auto* v : { &l.content, &l.mask })
        {
            if (v->size() != size_t(o) * o) continue;
            std::vector<float> r(size_t(n) * n);
            for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) r[size_t(y) * n + x] = HeightAt(*v, o, double(x) * (o - 1) / (n - 1), double(y) * (o - 1) / (n - 1));
            v->swap(r);
        }
    }

    bool RayHit(const Terrain& t, const std::vector<float>& h, const double o[3], const double d[3], double hit[3])
    {
        const int n = t.N(); if (h.size() != size_t(n) * n) return false;
        double t0 = 0, t1 = 400000;
        for (int a = 0; a < 2; ++a)      // clip to the terrain's square
        {
            double lo = t.origin[a], hi = t.origin[a] + t.Size();
            if (std::fabs(d[a]) < 1e-9) { if (o[a] < lo || o[a] > hi) return false; continue; }
            double q0 = (lo - o[a]) / d[a], q1 = (hi - o[a]) / d[a];
            if (q0 > q1) std::swap(q0, q1);
            t0 = std::max(t0, q0); t1 = std::min(t1, q1);
        }
        if (t0 >= t1) return false;
        float mn = h[0], mx = h[0]; for (float v : h) { mn = std::min(mn, v); mx = std::max(mx, v); }
        if (std::fabs(d[2]) > 1e-9)      // and to its height range
        {
            double q0 = (t.origin[2] + mn - 1 - o[2]) / d[2], q1 = (t.origin[2] + mx + 1 - o[2]) / d[2];
            if (q0 > q1) std::swap(q0, q1);
            t0 = std::max(t0, q0); t1 = std::min(t1, q1);
            if (t0 >= t1) return false;
        }
        else if (o[2] < t.origin[2] + mn - 1 || o[2] > t.origin[2] + mx + 1) return false;
        auto above = [&](double s) { return o[2] + d[2] * s - t.origin[2] - HeightAt(h, n, (o[0] + d[0] * s - t.origin[0]) / t.spacing, (o[1] + d[1] * s - t.origin[1]) / t.spacing); };
        double flat = std::sqrt(d[0] * d[0] + d[1] * d[1]);
        double step = std::max((t1 - t0) / 4000, flat > 1e-6 ? t.spacing * 0.5 / flat : t1 - t0);
        double prev = t0; bool was = above(t0) > 0;
        for (double s = t0; ; )
        {
            s = std::min(s + step, t1);
            bool now = above(s) > 0;
            if (was && !now)
            {
                double a = prev, b = s;
                for (int i = 0; i < 24; ++i) { double m = (a + b) / 2; if (above(m) > 0) a = m; else b = m; }
                for (int i = 0; i < 3; ++i) hit[i] = o[i] + d[i] * b;
                return true;
            }
            was = now; prev = s;
            if (s >= t1) return false;
        }
    }

    void Rect::Add(const Rect& r) { if (r.Empty()) return; x0 = std::min(x0, r.x0); y0 = std::min(y0, r.y0); x1 = std::max(x1, r.x1); y1 = std::max(y1, r.y1); }

    Rect ApplyDab(std::vector<float>& h, int n, const Dab& d)
    {
        Rect r; const double R = std::max(0.75, d.radius);
        r.x0 = std::max(0, static_cast<int>(std::ceil(d.gx - R))); r.x1 = std::min(n - 1, static_cast<int>(std::floor(d.gx + R)));
        r.y0 = std::max(0, static_cast<int>(std::ceil(d.gy - R))); r.y1 = std::min(n - 1, static_cast<int>(std::floor(d.gy + R)));
        if (r.x1 < r.x0 || r.y1 < r.y0 || h.size() != size_t(n) * n) return Rect();
        std::vector<float> old; if (d.mode == BR_Smooth) old = h;
        const bool mask = d.hi <= 1.0;                              // painting alpha: strength is per second, not units
        const double inner = R * (1 - Clamp(d.softness, 0, 1)), rate = mask ? d.strength * 3 : d.strength * R * d.unit * 0.8;
        const double pull = 1 - std::exp(-d.strength * 10 * d.dt);  // how far toward a target in this time
        double avg = 0, w = 0;
        auto fall = [&](int x, int y) { double q = std::sqrt((x - d.gx) * (x - d.gx) + (y - d.gy) * (y - d.gy)); return q > R ? 0.0 : q <= inner ? 1.0 : 1 - Smooth01((q - inner) / (R - inner)); };
        if (d.mode == BR_Clay)
        {
            for (int y = r.y0; y <= r.y1; ++y) for (int x = r.x0; x <= r.x1; ++x) { double f = fall(x, y); avg += h[size_t(y) * n + x] * f; w += f; }
            avg = w > 0 ? avg / w : 0;
        }
        const double sign = d.invert ? -1 : 1, clay = avg + sign * (mask ? 0.3 : d.strength * R * d.unit * 0.12);
        for (int y = r.y0; y <= r.y1; ++y) for (int x = r.x0; x <= r.x1; ++x)
        {
            const double f = fall(x, y); if (f <= 0) continue;
            float& v = h[size_t(y) * n + x]; double o = v, to = o;
            switch (d.mode)
            {
            case BR_Raise: to = o + sign * rate * d.dt * f; break;
            case BR_Smooth:
            {
                double s = 0; int c = 0;
                for (int b = std::max(0, y - 1); b <= std::min(n - 1, y + 1); ++b) for (int a = std::max(0, x - 1); a <= std::min(n - 1, x + 1); ++a) { s += old[size_t(b) * n + a]; ++c; }
                to = o + (s / c - o) * std::min(1.0, pull * 2) * f; break;
            }
            case BR_Flatten: case BR_Set: to = o + (d.value - o) * pull * f; break;
            case BR_Noise: to = o + Perlin(x * 0.37, y * 0.37, 99) * rate * d.dt * f * sign; break;
            case BR_Clone:
                if (d.source && d.source->size() == h.size()) to = o + (HeightAt(*d.source, n, x + d.cdx, y + d.cdy) - o) * pull * f;
                break;
            case BR_Clay: if ((clay - o) * sign > 0) to = o + (clay - o) * pull * f; break;
            case BR_Stamp:
                if (d.stamp && !d.stamp->Empty()) { const double ca = std::cos(d.turn), sa = std::sin(d.turn), px = x - d.gx, py = y - d.gy; to = o + sign * SampleImage(*d.stamp, (px * ca + py * sa) / (2 * R) + 0.5, 0.5 - (py * ca - px * sa) / (2 * R)) * d.value * d.strength * f; }
                break;
            }
            v = static_cast<float>(Clamp(to, d.lo, d.hi));
        }
        return r;
    }

    // ---------------------------------------------------------------- patch text
namespace
{
    std::vector<std::string> Tokens(const std::string& s) { std::istringstream in(s); std::vector<std::string> v; std::string w; while (in >> w) v.push_back(w); return v; }
    std::string Trim(const std::string& s) { size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); }
    bool Num(const std::string& s, double& v) { char* e = nullptr; v = std::strtod(s.c_str(), &e); return e && e != s.c_str() && !*e && std::isfinite(v); }
    std::string Lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32); return s; }
    std::string N3(double v)
    {
        v = std::floor(v * 1000 + 0.5) / 1000; if (v == 0) v = 0;
        char b[48]; snprintf(b, sizeof b, "%.3f", v);
        std::string s = b; while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back();
        return s == "-0" ? "0" : s;
    }
    struct Vert { double x, y, z; std::vector<double> t; bool color; };

    // least squares v = a x + b y + c
    bool Fit(const std::vector<Vert>& v, size_t k, double out[3])
    {
        double mx = 0, my = 0, mv = 0; const double n = static_cast<double>(v.size());
        for (auto& q : v) { mx += q.x; my += q.y; mv += q.t[k]; }
        mx /= n; my /= n; mv /= n;
        double xx = 0, xy = 0, yy = 0, xv = 0, yv = 0;
        for (auto& q : v) { double x = q.x - mx, y = q.y - my, t = q.t[k] - mv; xx += x * x; xy += x * y; yy += y * y; xv += x * t; yv += y * t; }
        double det = xx * yy - xy * xy; if (det < 1e-6 * (xx * yy + 1)) return false;
        out[0] = (xv * yy - yv * xy) / det; out[1] = (yv * xx - xv * xy) / det; out[2] = mv - out[0] * mx - out[1] * my;
        return true;
    }
}

    bool LearnPatch(const std::string& text, const std::string& guid, PatchTemplate& out, std::string& err, std::string* raw)
    {
        out = PatchTemplate();
        std::vector<std::string> lines; { std::istringstream in(text); std::string l; while (std::getline(in, l)) lines.push_back(Trim(l)); }
        size_t i = 0;
        if (!guid.empty())
        {
            const std::string want = "guid \"" + Lower(guid) + "\"";
            while (i < lines.size() && Lower(lines[i]) != want) ++i;
            if (i == lines.size()) { err = "The selected object was not found in Radiant's text."; return false; }
            ++i;
            if (i < lines.size() && lines[i] == "curve") { err = "That is a curve patch. Select a terrain patch (a mesh) instead."; return false; }
            if (i >= lines.size() || lines[i] != "mesh") { err = "That is not a terrain patch. Select one flat terrain patch."; return false; }
        }
        else { while (i < lines.size() && lines[i] != "mesh") ++i; if (i == lines.size()) { err = "There is no terrain patch in that text."; return false; } }
        const size_t first = i++;
        if (i >= lines.size() || lines[i] != "{") { err = "Unexpected text after 'mesh'."; return false; }
        ++i;
        bool sized = false;
        for (; i < lines.size(); ++i)
        {
            const std::string& l = lines[i]; auto tk = Tokens(l); double r, c;
            if (tk.empty()) continue;
            if (l == "{" || l == "}" || l == "(") { err = "The patch header has no size line."; return false; }
            if (tk.size() >= 2 && Num(tk[0], r) && Num(tk[1], c))
            {
                out.rows = static_cast<int>(r); out.cols = static_cast<int>(c);
                for (size_t k = 2; k < tk.size(); ++k) out.sizeTail += " " + tk[k];
                sized = true; ++i; break;
            }
            if (tk[0] == "layer") continue;      // the sample's own Radiant layer is not part of the format
            const bool flag = l.find(';') != std::string::npos || Lower(tk[0]) == "smoothing" || Lower(tk[0]) == "toolflags" || Lower(tk[0]) == "contents";
            if (!flag && out.materialLine < 0) { out.materialLine = static_cast<int>(out.head.size()); out.material = l; }
            out.head.push_back(l);
        }
        if (!sized || out.materialLine < 0 || out.rows < 2 || out.cols < 2 || out.rows > 1024 || out.cols > 1024) { err = "The patch header is not in a form this tool knows."; return false; }
        std::vector<Vert> v; int blocks = 0; bool closed = false; size_t nt = 0;
        for (; i < lines.size() && !closed; ++i)
        {
            auto tk = Tokens(lines[i]); if (tk.empty()) continue;
            if (lines[i] == "(") { ++blocks; continue; }
            if (lines[i] == ")") continue;
            if (lines[i] == "}") { closed = true; break; }
            if (tk[0] == "decalLayerSort") { size_t a = lines[i].find('"'), b = lines[i].rfind('"'); if (b > a && a != std::string::npos) out.sort = lines[i].substr(a + 1, b - a - 1); continue; }
            if (tk[0] == "decalEditorSort") continue;
            Vert q{}; size_t k = 4; bool good = tk[0] == "v" && tk.size() > 5 && Num(tk[1], q.x) && Num(tk[2], q.y) && Num(tk[3], q.z);
            while (good && k < tk.size())
            {
                const std::string tag = tk[k++]; std::vector<double> nums; double x;
                while (k < tk.size() && Num(tk[k], x)) { nums.push_back(x); ++k; }
                if (tag == "c" && nums.size() == 4) q.color = out.hasColor = true;
                else if (tag == "t" && nums.size() >= 2 && nums.size() <= 8 && q.t.empty()) q.t = nums;
                else if (tag != "f") good = false;                  // f = a turned edge, belongs to the sample's own shape
            }
            if (!good || q.t.empty() || (nt && q.t.size() != nt)) { err = "A patch point is not in a form this tool knows: " + lines[i].substr(0, 90); return false; }
            nt = q.t.size(); v.push_back(q);
        }
        if (!closed || blocks != out.rows || v.size() != size_t(out.rows) * out.cols) { err = "The patch is incomplete (" + std::to_string(v.size()) + " points for " + std::to_string(out.rows) + " x " + std::to_string(out.cols) + ")."; return false; }
        out.nuv = static_cast<int>(nt);
        for (size_t k = 0; k < nt; ++k) if (!Fit(v, k, out.uv[k])) { err = "The patch is standing upright. Select a flat one, made in the top view."; return false; }
        const Vert& a = v[0], & b = v[v.size() - out.cols], & c = v[out.cols - 1];
        const double cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::fabs(cross) < 1) { err = "The patch has no area seen from above. Select a flat one, made in the top view."; return false; }
        out.rowsAlongY = cross < 0;
        if (raw) { raw->clear(); for (size_t k = first; k <= i && k < lines.size(); ++k) *raw += lines[k] + "\n"; }
        out.ok = true; return true;
    }

    std::string SaveTemplate(const PatchTemplate& t)
    {
        std::string s = "SuperTerrain patch format 1\n"; char b[160];
        snprintf(b, sizeof b, "%d %d %d %d %d\n", static_cast<int>(t.head.size()), t.materialLine, t.nuv, t.rowsAlongY ? 1 : 0, t.hasColor ? 1 : 0); s += b;
        for (auto& l : t.head) s += l + "\n";
        s += "tail" + t.sizeTail + "\n";
        for (int k = 0; k < t.nuv; ++k) { snprintf(b, sizeof b, "%.12g %.12g %.12g\n", t.uv[k][0], t.uv[k][1], t.uv[k][2]); s += b; }
        return s;
    }
    bool LoadTemplate(const std::string& s, PatchTemplate& t)
    {
        t = PatchTemplate(); std::istringstream in(s); std::string l; int heads = 0, along = 0, color = 0;
        if (!std::getline(in, l) || Trim(l) != "SuperTerrain patch format 1" || !std::getline(in, l)) return false;
        if (!(std::istringstream(l) >> heads >> t.materialLine >> t.nuv >> along >> color) || heads < 1 || heads > 32 || t.materialLine < 0 || t.materialLine >= heads || t.nuv < 2 || t.nuv > 8) return false;
        for (int i = 0; i < heads; ++i) { if (!std::getline(in, l)) return false; t.head.push_back(Trim(l)); }
        if (!std::getline(in, l) || l.compare(0, 4, "tail") != 0) return false;
        for (auto& w : Tokens(l.substr(4))) t.sizeTail += " " + w;
        for (int k = 0; k < t.nuv; ++k) if (!std::getline(in, l) || !(std::istringstream(l) >> t.uv[k][0] >> t.uv[k][1] >> t.uv[k][2])) return false;
        t.material = t.head[t.materialLine]; t.rowsAlongY = along != 0; t.hasColor = color != 0; return t.ok = true;
    }

    void TilePoints(const Terrain& t, const std::vector<float>& h, int tx, int ty, bool rowsAlongY, float* xyz)
    {
        const int n = t.N(), q = kTileQuads + 1;
        for (int r = 0; r < q; ++r) for (int c = 0; c < q; ++c)
        {
            int x = tx * kTileQuads + (rowsAlongY ? c : r), y = ty * kTileQuads + (rowsAlongY ? r : c);
            *xyz++ = static_cast<float>(t.origin[0] + x * t.spacing);
            *xyz++ = static_cast<float>(t.origin[1] + y * t.spacing);
            *xyz++ = static_cast<float>(std::floor((t.origin[2] + h[size_t(y) * n + x]) * 8 + 0.5) / 8);   // 1/8 unit, so neighbours always meet exactly
        }
    }

    std::string TileGuid(uint64_t seed, int index)
    {
        auto mix = [](uint64_t z) { z += 0x9E3779B97F4A7C15ull; z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull; z = (z ^ (z >> 27)) * 0x94D049BB133111EBull; return z ^ (z >> 31); };
        uint64_t a = mix(seed + uint64_t(index) * 2 + 1), b = mix(a ^ (seed << 1));
        char s[48];
        snprintf(s, sizeof s, "{%08X-%04X-4%03X-%04X-%04X%08X}", static_cast<unsigned>(a >> 32), static_cast<unsigned>(a >> 16) & 0xFFFF, static_cast<unsigned>(a) & 0xFFF,
            (static_cast<unsigned>(b >> 48) & 0x3FFF) | 0x8000, static_cast<unsigned>(b >> 32) & 0xFFFF, static_cast<unsigned>(b));
        return s;
    }

    // Names and order as Radiant saves them (decalLayerSortEnum 21, 12, 3, 1, 0: the lower, the nearer the top)
    const char* BlendSort(int i, int count)
    {
        static const char* n[kMaxBlends] = { "Asphalt (bottom)", "Signage - New", "Water", "Damage - New", "Debris (top)" };
        static const int pick[kMaxBlends][kMaxBlends] = { { 4 }, { 3, 4 }, { 0, 3, 4 }, { 0, 1, 3, 4 }, { 0, 1, 2, 3, 4 } };
        count = std::max(1, std::min(kMaxBlends, count)); return n[pick[count - 1][std::max(0, std::min(count - 1, i))]];
    }

    bool GoodMaterial(const std::string& m) { return !m.empty() && m.find_first_of(" \t\"{}();") == std::string::npos; }

    bool TileAlpha(const Terrain& t, const Blend& b, int tx, int ty, bool rowsAlongY, uint8_t* out)
    {
        const int n = t.N(), q = kTileQuads + 1; bool any = false;
        for (int r = 0; r < q; ++r) for (int c = 0; c < q; ++c)
        {
            int x = tx * kTileQuads + (rowsAlongY ? c : r), y = ty * kTileQuads + (rowsAlongY ? r : c);
            *out = static_cast<uint8_t>(Clamp(b.alpha[size_t(y) * n + x], 0, 1) * 255 + 0.5); any = any || *out > 0; ++out;
        }
        return any;
    }

namespace
{
    // The ground must be solid whatever the sample was; a blend patch lies on it and must not be
    std::vector<std::string> HeadFor(const PatchTemplate& p, const std::string& material, bool blend)
    {
        std::vector<std::string> out; bool contents = false;
        for (size_t i = 0; i < p.head.size(); ++i)
        {
            if (static_cast<int>(i) == p.materialLine) { out.push_back(material.empty() ? p.head[i] : material); continue; }
            if (Lower(p.head[i]).compare(0, 8, "contents") != 0) { out.push_back(p.head[i]); continue; }
            if (blend) { if (!contents) out.push_back("contents nonColliding;"); contents = true; continue; }
            std::string l; for (auto& w : Tokens(p.head[i].substr(0, p.head[i].find(';')))) if (Lower(w) != "noncolliding") l += (l.empty() ? "" : " ") + w;
            if (Tokens(l).size() > 1) out.push_back(l + ";");
        }
        if (blend && !contents) out.insert(out.begin(), "contents nonColliding;");
        return out;
    }
}

    std::string TileText(const Terrain& t, const std::vector<float>& h, int tx, int ty, const PatchTemplate& p, const std::string& material, bool flip, const std::string& guid, const Blend* blend)
    {
        const int q = kTileQuads + 1; float xyz[(kTileQuads + 1) * (kTileQuads + 1) * 3]; uint8_t al[(kTileQuads + 1) * (kTileQuads + 1)];
        TilePoints(t, h, tx, ty, p.rowsAlongY != flip, xyz);
        if (blend) TileAlpha(t, *blend, tx, ty, p.rowsAlongY != flip, al);
        const bool over = blend && !blend->ground;      // a patch on top, not the ground's own colour
        double scale = 1;      // texture only; the lightmap numbers after it stay as they are
        if (over && blend->texSize >= 1) { double len = std::sqrt(p.uv[0][0] * p.uv[0][0] + p.uv[0][1] * p.uv[0][1]); if (len > 1e-9) scale = 1024 / blend->texSize / len; }
        std::string s = "{\n guid \"" + guid + "\"\n mesh\n {\n";
        for (auto& l : HeadFor(p, material, over)) s += "  " + l + "\n";
        s += "  " + std::to_string(q) + " " + std::to_string(q) + p.sizeTail + "\n";
        const float* v = xyz;
        for (int r = 0; r < q; ++r)
        {
            s += "  (\n";
            for (int c = 0; c < q; ++c, v += 3)
            {
                s += "   v " + N3(v[0]) + " " + N3(v[1]) + " " + N3(v[2]);
                if (blend)
                {
                    int rgb[3] = { 255, 255, 255 };
                    if (blend->rgb.size() == size_t(t.N()) * t.N() * 3) { const bool along = p.rowsAlongY != flip; const int x = tx * kTileQuads + (along ? c : r), y = ty * kTileQuads + (along ? r : c); for (int k = 0; k < 3; ++k) rgb[k] = static_cast<int>(Clamp(blend->rgb[(size_t(y) * t.N() + x) * 3 + k], 0, 1) * 255 + 0.5); }
                    s += " c " + std::to_string(rgb[0]) + " " + std::to_string(rgb[1]) + " " + std::to_string(rgb[2]) + " " + std::to_string(al[r * q + c]);
                }
                s += " t";
                for (int k = 0; k < p.nuv; ++k) { const double m = k < 2 ? scale : 1; s += " " + N3(p.uv[k][0] * m * v[0] + p.uv[k][1] * m * v[1] + p.uv[k][2]); }
                s += "\n";
            }
            s += "  )\n";
        }
        if (over) s += "  decalLayerSort \"" + blend->sort + "\"\n  decalEditorSort -1\n";
        return s + " }\n}\n";
    }

    void ReadPatches(const std::string& text, std::vector<Found>& out)
    {
        out.clear(); std::istringstream in(text); std::string l, guid; int state = 0; Found f;      // 1 = in a patch header, 2 = wants the first point
        while (std::getline(in, l))
        {
            l = Trim(l); auto tk = Tokens(l); if (tk.empty()) continue;
            if (tk[0] == "guid" && tk.size() > 1) { guid = tk[1]; if (guid.size() > 2 && guid[0] == '"') guid = guid.substr(1, guid.size() - 2); state = 0; continue; }
            if (l == "mesh") { state = 1; f = Found(); f.guid = guid; continue; }
            if (state == 1 && l != "{")
            {
                const std::string a = Lower(tk[0]); if (a == "layer" || a == "contents" || a == "toolflags" || a == "smoothing" || l.find(';') != std::string::npos) continue;
                f.material = Lower(l); state = 2;
            }
            else if (state == 2 && tk[0] == "v" && tk.size() > 3) { Num(tk[1], f.x); Num(tk[2], f.y); out.push_back(f); state = 0; }
        }
    }

    std::string MaterialOf(const std::string& text, const std::string& guid)
    {
        std::istringstream in(text); std::string l; const std::string want = "guid \"" + Lower(guid) + "\""; bool here = false, patch = false;
        while (std::getline(in, l))
        {
            l = Trim(l); auto tk = Tokens(l); if (!here) { here = Lower(l) == want; continue; } if (tk.empty() || l == "{") continue;
            if (l == "mesh" || l == "curve") { patch = true; continue; }
            if (patch) { const std::string a = Lower(tk[0]); if (a == "layer" || a == "contents" || a == "toolflags" || a == "smoothing" || l.find(';') != std::string::npos) continue; return GoodMaterial(l) ? l : ""; }
            if (tk[0] == "(" && tk.size() > 15) return GoodMaterial(tk[15]) ? tk[15] : "";      // ( x y z ) ( x y z ) ( x y z ) material
            if (l == "}" || tk[0] == "guid") return "";
        }
        return "";
    }

    Blend BlakGround(const Terrain& t, const std::vector<const Blend*>& layers)
    {
        Blend g; g.ground = true; const size_t n = size_t(t.N()) * t.N(); g.alpha.assign(n, 1.0f); g.rgb.assign(n * 3, 1.0f);
        for (size_t i = 0; i < layers.size() && i < 3; ++i)
        {
            const Blend* b = layers[i]; if (!b || b->alpha.size() != n) continue;
            g.material += (g.material.empty() ? "" : "+") + b->material;
            for (size_t k = 0; k < n; ++k) g.rgb[k * 3 + i] = 1.0f - Clamp(b->alpha[k], 0, 1);
        }
        // the shader reads all black as unpainted (white). Only three fully painted layers make it, and then the top one
        // wins whatever layer 2's channel says, so nudging that channel keeps the look
        for (size_t k = 0; k < n; ++k) if (g.rgb[k * 3] + g.rgb[k * 3 + 1] + g.rgb[k * 3 + 2] < 0.5f / 255) g.rgb[k * 3] = 1.0f / 255;
        return g;
    }

    bool BuildMapText(const Terrain& t, const std::vector<float>& h, const PatchTemplate& p, const std::string& material, bool flip, uint64_t seed, std::string& out, std::string& err, const std::vector<Blend>* blends, const Blend* groundColour)
    {
        if (!p.ok) { err = "No patch format learned yet."; return false; }
        if (h.size() != size_t(t.N()) * t.N()) { err = "The terrain has not been calculated yet."; return false; }
        if (!material.empty() && !GoodMaterial(material)) { err = "The material name has a space or symbol in it."; return false; }
        for (int a = 0; a < 2; ++a) if (std::fabs(t.origin[a]) > 65536 || std::fabs(t.origin[a] + t.Size()) > 65536) { err = "The terrain reaches past 65,536 units from the map centre. Make it smaller or move it."; return false; }
        for (float v : h) if (std::fabs(t.origin[2] + v) > 65536) { err = "Part of the terrain is higher or lower than 65,536 units."; return false; }
        out = "{\n\"classname\" \"worldspawn\"\n"; int count = 0;
        auto add = [&](const std::string& s, const std::string& mat, const Blend* b, bool check) -> bool {
            if (check)      // read our own text back with the parser that learned the sample
            {
                PatchTemplate back; std::string why;
                const bool over = b && !b->ground;
                if (!LearnPatch(s, "", back, why) || back.rows != kTileQuads + 1 || back.cols != kTileQuads + 1 || back.nuv != p.nuv || back.sizeTail != p.sizeTail || back.head != HeadFor(p, mat, over) || back.hasColor != (b != nullptr) || back.sort != (over ? b->sort : std::string()) || back.rowsAlongY != (p.rowsAlongY != flip))
                { err = "Self-check failed, nothing was sent to Radiant. " + why; return false; }
            }
            out += "// brush " + std::to_string(count++) + "\n" + s; return true; };
        for (int ty = 0, k = 0; ty < t.tiles; ++ty) for (int tx = 0; tx < t.tiles; ++tx, ++k)
            if (!add(TileText(t, h, tx, ty, p, material, flip, TileGuid(seed, k), groundColour), material, groundColour, k == 0)) return false;
        if (blends) for (auto& b : *blends)
        {
            if (!GoodMaterial(b.material) || b.alpha.size() != h.size()) { err = "A blend layer has no usable material name."; return false; }
            if (b.sort.empty()) { err = "A blend layer has no sort level."; return false; }
            bool first = true; uint8_t al[(kTileQuads + 1) * (kTileQuads + 1)];
            for (int ty = 0; ty < t.tiles; ++ty) for (int tx = 0; tx < t.tiles; ++tx)
            {
                if (!TileAlpha(t, b, tx, ty, p.rowsAlongY != flip, al)) continue;
                if (!add(TileText(t, h, tx, ty, p, b.material, flip, TileGuid(seed, 100000 + count), &b), b.material, &b, first)) return false;
                first = false;
            }
        }
        out += "}\n"; return true;
    }

    // ---------------------------------------------------------------- outlines of brushes, models and prefabs
namespace
{
    bool ToolMaterial(const std::string& m)
    {
        for (const char* w : { "clip", "volume", "trigger", "umbra", "portal" }) if (m.find(w) != std::string::npos) return true;
        for (const char* w : { "sky", "hint", "skip", "fog", "nodraw", "ladder", "mantle", "lightgrid", "nav" }) if (m == w) return true;
        return m.compare(0, 4, "sky_") == 0;
    }
    bool Hull(std::vector<std::pair<double, double>> p, std::vector<std::pair<double, double>>& out)      // convex, counter-clockwise
    {
        out.clear(); std::sort(p.begin(), p.end()); p.erase(std::unique(p.begin(), p.end(), [](auto& a, auto& b) { return std::fabs(a.first - b.first) < 0.05 && std::fabs(a.second - b.second) < 0.05; }), p.end()); if (p.size() < 3) return false;
        auto turn = [](const std::pair<double, double>& a, const std::pair<double, double>& b, const std::pair<double, double>& c) { return (b.first - a.first) * (c.second - a.second) - (b.second - a.second) * (c.first - a.first); };
        for (int side = 0; side < 2; ++side) { const size_t base = out.size(); for (auto& q : p) { while (out.size() >= base + 2 && turn(out[out.size() - 2], out.back(), q) <= 1e-6) out.pop_back(); out.push_back(q); } out.pop_back(); std::reverse(p.begin(), p.end()); }
        return out.size() > 2;
    }
    struct Plane { double n[3], d; };
    bool Outline(const std::vector<Plane>& pl, Foot& f)      // corners = where three faces meet inside all others
    {
        for (double sign : { 1.0, -1.0 })
        {
            std::vector<std::pair<double, double>> pts; f.z0 = 1e9; f.z1 = -1e9; const size_t n = pl.size();
            for (size_t i = 0; i < n; ++i) for (size_t j = i + 1; j < n; ++j) for (size_t k = j + 1; k < n; ++k)
            {
                const double* a = pl[i].n, * b = pl[j].n, * c = pl[k].n, bc[3] = { b[1] * c[2] - b[2] * c[1], b[2] * c[0] - b[0] * c[2], b[0] * c[1] - b[1] * c[0] }, det = a[0] * bc[0] + a[1] * bc[1] + a[2] * bc[2]; if (std::fabs(det) < 1e-6) continue;
                const double ca[3] = { c[1] * a[2] - c[2] * a[1], c[2] * a[0] - c[0] * a[2], c[0] * a[1] - c[1] * a[0] }, ab[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] }; double v[3]; for (int q = 0; q < 3; ++q) v[q] = (bc[q] * pl[i].d + ca[q] * pl[j].d + ab[q] * pl[k].d) / det;
                bool in = true; for (auto& p : pl) if ((p.n[0] * v[0] + p.n[1] * v[1] + p.n[2] * v[2] - p.d) * sign > 0.1) { in = false; break; }
                if (!in) continue; pts.push_back({ v[0], v[1] }); f.z0 = std::min(f.z0, v[2]); f.z1 = std::max(f.z1, v[2]);
            }
            if (Hull(std::move(pts), f.o)) return true;
        }
        return false;
    }
}
    void BrushOutlines(const std::string& text, std::vector<Foot>& out, std::vector<PrefabRef>* prefabs)
    {
        int depth = 0; std::string cls; PrefabRef ref; std::vector<Plane> pl; bool solid = false, mesh = false;
        for (size_t at = 0; at < text.size();)
        {
            size_t end = text.find('\n', at); if (end == std::string::npos) end = text.size(); size_t a = at, b = end; at = end + 1; while (a < b && (text[a] == ' ' || text[a] == '\t')) ++a; while (b > a && (text[b - 1] == '\r' || text[b - 1] == ' ')) --b; if (a == b) continue;
            const char c0 = text[a];
            if (c0 == '{' && b - a == 1) { if (++depth == 1) { cls.clear(); ref = PrefabRef(); } else if (depth == 2) { pl.clear(); solid = mesh = false; } else mesh = true; continue; }
            if (c0 == '}' && b - a == 1)
            {
                if (depth == 2 && !mesh && solid && pl.size() >= 4 && pl.size() <= 64) { Foot f; if (Outline(pl, f)) out.push_back(std::move(f)); }
                if (depth == 1 && prefabs && cls == "misc_prefab" && !ref.model.empty()) prefabs->push_back(ref);
                if (depth > 0) --depth;
                continue;
            }
            if (depth == 1 && c0 == '"')
            {
                const size_t k1 = text.find('"', a + 1), v0 = k1 < b ? text.find('"', k1 + 1) : b, v1 = v0 < b ? text.find('"', v0 + 1) : b; if (v1 >= b) continue; const std::string key = text.substr(a + 1, k1 - a - 1), val = text.substr(v0 + 1, v1 - v0 - 1);
                if (key == "classname") cls = val; else if (key == "model") ref.model = val; else if (key == "origin" || key == "angles") { double* o = key == "origin" ? ref.origin : ref.angles; std::istringstream(val) >> o[0] >> o[1] >> o[2]; }
                continue;
            }
            if (depth != 2 || c0 != '(' || mesh || !(cls == "worldspawn" || cls == "script_brushmodel" || cls.compare(0, 5, "func_") == 0)) continue;
            double v[9]; int got = 0; const char* p = text.c_str() + a; const char* stop = text.c_str() + b;
            while (got < 9 && p < stop) { if (*p == '(' || *p == ')' || *p == ' ') { ++p; continue; } char* e = nullptr; v[got] = std::strtod(p, &e); if (e == p) break; ++got; p = e; }
            if (got < 9) { pl.clear(); mesh = true; continue; }
            while (p < stop && (*p == ')' || *p == ' ')) ++p; const char* m = p; while (p < stop && *p != ' ') ++p; if (!ToolMaterial(Lower(std::string(m, p)))) solid = true;
            const double u[3] = { v[0] - v[3], v[1] - v[4], v[2] - v[5] }, w[3] = { v[6] - v[3], v[7] - v[4], v[8] - v[5] }; Plane q{ { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] }, 0 }; const double len = std::sqrt(q.n[0] * q.n[0] + q.n[1] * q.n[1] + q.n[2] * q.n[2]); if (len < 1e-9) continue;
            for (double& x : q.n) x /= len; q.d = q.n[0] * v[3] + q.n[1] * v[4] + q.n[2] * v[5]; pl.push_back(q);
        }
    }
    void PlaceOutlines(const std::vector<Foot>& in, const PrefabRef& at, std::vector<Foot>& out)
    {
        const double d = 0.017453292519943295, sp = std::sin(at.angles[0] * d), cp = std::cos(at.angles[0] * d), sy = std::sin(at.angles[1] * d), cy = std::cos(at.angles[1] * d), sr = std::sin(at.angles[2] * d), cr = std::cos(at.angles[2] * d);
        const double f[3] = { cp * cy, cp * sy, -sp }, l[3] = { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp }, u[3] = { cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp };
        for (auto& q : in)
        {
            Foot o; o.z0 = 1e9; o.z1 = -1e9; std::vector<std::pair<double, double>> pts;
            for (auto& p : q.o) for (double z : { q.z0, q.z1 }) { double w[3]; for (int i = 0; i < 3; ++i) w[i] = at.origin[i] + f[i] * p.first + l[i] * p.second + u[i] * z; pts.push_back({ w[0], w[1] }); o.z0 = std::min(o.z0, w[2]); o.z1 = std::max(o.z1, w[2]); }
            if (Hull(std::move(pts), o.o)) out.push_back(std::move(o));
        }
    }
    bool ModelOutline(const double lo[3], const double hi[3], double yaw, const std::string& name, Foot& f)
    {
        double rx = (hi[0] - lo[0]) / 2, ry = (hi[1] - lo[1]) / 2; const double x = (hi[0] + lo[0]) / 2, y = (hi[1] + lo[1]) / 2; if (!(rx > 0.5 && ry > 0.5) || (rx > 1024 && ry > 1024)) return false;
        std::string n = Lower(name); for (size_t i; (i = n.find("street")) != std::string::npos;) n.erase(i, 6);
        bool plant = false; for (const char* w : { "tree", "foliage", "bush", "grass", "plant", "shrub", "fern", "palm", "pine_", "ivy", "flower", "weed" }) plant = plant || n.find(w) != std::string::npos;
        if (plant) rx = ry = std::max(4.0, std::min(rx, ry) * 0.2);      // only the trunk stands in the way
        f.o.clear(); f.z0 = lo[2]; f.z1 = hi[2]; double off = std::fabs(std::fmod(yaw, 90)); off = std::min(off, 90 - off);
        if (off < 4 && !plant) f.o = { { x - rx, y - ry }, { x + rx, y - ry }, { x + rx, y + ry }, { x - rx, y + ry } };
        else for (int i = 0; i < 12; ++i) f.o.push_back({ x + std::cos(i * 0.5235987756) * rx, y + std::sin(i * 0.5235987756) * ry });      // turned: its box is too big, so cut the corners
        return true;
    }

    // The keys every misc_model in real maps has
    std::string SpotText(const Spot& s, const std::string& model, bool bake)
    {
        std::string o = "{\n\"classname\" \"misc_model\"\n\"angles\" \"" + N3(s.ang[0]) + " " + N3(s.ang[1]) + " " + N3(s.ang[2]) + "\"\n\"model\" \"" + model + "\"\n\"origin\" \"" + N3(s.pos[0]) + " " + N3(s.pos[1]) + " " + N3(s.pos[2]) + "\"\n";
        for (char c = '1'; c <= '4'; ++c) o += std::string("\"lightingstate") + c + "\" \"1\"\n";
        return o + "\"modelscale\" \"" + N3(s.scale) + "\"\n\"static\" \"" + (bake ? "1" : "0") + "\"\n}\n";
    }

    std::string FxText(const Spot& s, const Model& fx)
    {
        const uint64_t hsh = (s.cell + 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull; const int most = static_cast<int>(Clamp(fx.p[MP_Delay], 0, 10000));
        const int delay = most > 0 ? static_cast<int>((hsh >> 33) % static_cast<uint64_t>(most + 1)) : 0;
        std::string o = "{\n\"classname\" \"fx\"\n\"angles\" \"" + N3(s.ang[0]) + " " + N3(s.ang[1]) + " " + N3(s.ang[2]) + "\"\n\"fxdef\" \"" + fx.name + "\"\n\"origin\" \"" + N3(s.pos[0]) + " " + N3(s.pos[1]) + " " + N3(s.pos[2]) + "\"\n\"delay\" \"" + std::to_string(delay) + "\"\n";
        if (std::fabs(fx.p[MP_TimeScale] - 1) > 1e-6) o += "\"timescale\" \"" + N3(Clamp(fx.p[MP_TimeScale], 0.1, 4)) + "\"\n";
        if (fx.p[MP_Outdoor] >= 0.5) o += "\"outdoor\" \"1\"\n";
        return o + "}\n";
    }
    void FxDefaults(Model& m)
    {
        m.p[MP_Spacing] = 1024; m.p[MP_Amount] = 0.5; m.p[MP_SizeLo] = m.p[MP_SizeHi] = 1; m.p[MP_Turn] = 360; m.p[MP_Lean] = 0; m.p[MP_Sink] = -8;
        m.p[MP_From] = 0.25; m.p[MP_To] = 1; m.p[MP_Room] = 384; m.p[MP_ClipWidth] = 0; m.p[MP_ClipHeight] = 0; m.p[MP_Bake] = 0; m.p[MP_Delay] = 2000; m.p[MP_TimeScale] = 1; m.p[MP_Outdoor] = 0;
    }

    const char* const kProbeQualities[3] = { "1x", "2x", "4x" };
    std::vector<Probe> ProbeLayout(const Terrain& t, const std::vector<float>& h, double spacing, double above)
    {
        std::vector<Probe> out; const int N = t.N(); if (N < 2 || h.size() != size_t(N) * N || !(spacing > 0)) return out;
        const double S = t.Size(), sp = t.spacing; const int n = static_cast<int>(Clamp(std::round(S / spacing), 1, 64)); const double cell = S / n;
        const double bxy = std::round(Clamp(cell / 16, 16, 256)), bz = 32; above = Clamp(above, 64, 8192);
        auto H = [&](int x, int y) { return double(h[size_t(std::clamp(y, 0, N - 1)) * N + std::clamp(x, 0, N - 1)]); };
        for (int j = 0; j < n; ++j) for (int i = 0; i < n; ++i)
        {
            const int x0 = static_cast<int>(std::floor(i * cell / sp)), x1 = std::min(N - 1, static_cast<int>(std::ceil((i + 1) * cell / sp)));
            const int y0 = static_cast<int>(std::floor(j * cell / sp)), y1 = std::min(N - 1, static_cast<int>(std::ceil((j + 1) * cell / sp)));
            double lo = 1e30, hi = -1e30; for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) { lo = std::min(lo, H(x, y)); hi = std::max(hi, H(x, y)); }
            Probe p; const double cx = t.origin[0] + (i + 0.5) * cell, cy = t.origin[1] + (j + 0.5) * cell;
            p.lo[0] = std::floor(t.origin[0] + i * cell - bxy / 2); p.hi[0] = std::ceil(t.origin[0] + (i + 1) * cell + bxy / 2);
            p.lo[1] = std::floor(t.origin[1] + j * cell - bxy / 2); p.hi[1] = std::ceil(t.origin[1] + (j + 1) * cell + bxy / 2);
            p.lo[2] = std::floor(t.origin[2] + lo - 64); p.hi[2] = std::ceil(t.origin[2] + hi + above);
            const double ground = t.origin[2] + H(static_cast<int>(std::lround((cx - t.origin[0]) / sp)), static_cast<int>(std::lround((cy - t.origin[1]) / sp)));
            p.origin[0] = std::round(cx); p.origin[1] = std::round(cy); p.origin[2] = std::round(std::min(p.hi[2] - 16, ground + 96));      // a little over head height at the middle
            p.blend[0] = p.blend[1] = bxy; p.blend[2] = bz; out.push_back(p);
        }
        return out;
    }
    std::string ProbeText(const Probe& p, const std::string& resolution)
    {
        auto v = [](double a, double b, double c) { return N3(a) + " " + N3(b) + " " + N3(c); };
        return "{\n\"classname\" \"reflection_probe\"\n\"origin\" \"" + v(p.origin[0], p.origin[1], p.origin[2]) + "\"\n\"angles\" \"0 0 0\"\n\"box\" \"1\"\n"
            "\"size_min\" \"" + v(p.origin[0] - p.lo[0], p.origin[1] - p.lo[1], p.origin[2] - p.lo[2]) + "\"\n\"size_max\" \"" + v(p.hi[0] - p.origin[0], p.hi[1] - p.origin[1], p.hi[2] - p.origin[2]) + "\"\n"
            "\"blend_mins\" \"" + v(p.blend[0], p.blend[1], p.blend[2]) + "\"\n\"blend_maxs\" \"" + v(p.blend[0], p.blend[1], p.blend[2]) + "\"\n\"resolution\" \"" + resolution + "\"\n}\n";
    }
    bool ProbeFromText(const std::string& text, Probe& p, std::string* resolution)
    {
        auto key = [&](const char* k) { const std::string n = std::string("\"") + k + "\" \""; const size_t at = text.find(n); if (at == std::string::npos) return std::string(); const size_t b = at + n.size(), e = text.find('"', b); return e == std::string::npos ? std::string() : text.substr(b, e - b); };
        auto vec = [&](const char* k, double o[3]) { std::istringstream in(key(k)); return static_cast<bool>(in >> o[0] >> o[1] >> o[2]); };
        if (key("classname") != "reflection_probe") return false;
        double mn[3], mx[3]; if (!vec("origin", p.origin) || !vec("size_min", mn) || !vec("size_max", mx)) return false;
        if (!vec("blend_mins", p.blend)) p.blend[0] = p.blend[1] = p.blend[2] = 3;
        for (int a = 0; a < 3; ++a) { p.lo[a] = p.origin[a] - mn[a]; p.hi[a] = p.origin[a] + mx[a]; }
        if (resolution) *resolution = key("resolution");
        return true;
    }
    bool SameProbe(const Probe& a, const Probe& b)
    {
        for (int i = 0; i < 3; ++i) if (std::fabs(a.origin[i] - b.origin[i]) > 0.5 || std::fabs(a.lo[i] - b.lo[i]) > 0.5 || std::fabs(a.hi[i] - b.hi[i]) > 0.5 || std::fabs(a.blend[i] - b.blend[i]) > 0.5) return false;
        return true;
    }
    bool InProbe(const Probe& p, const double q[3]) { for (int i = 0; i < 3; ++i) if (q[i] < p.lo[i] || q[i] > p.hi[i]) return false; return true; }

    long long TessCollisionVerts(int patches, double patchSize, double spacing)
    {
        if (patches < 1 || !(patchSize > 0) || !(spacing > 0)) return 0;
        const long long per = static_cast<long long>(std::ceil(patchSize / spacing - 1e-9)) + 1; return per * per * patches;
    }
    double FitTessSpacing(int patches, double patchSize, double spacing, long long budget)
    {
        double s = std::max(1.0, spacing); if (TessCollisionVerts(patches, patchSize, s) <= budget) return s;
        s = std::ceil(s); while (s < 256 && TessCollisionVerts(patches, patchSize, s) > budget) s += 1; return s;
    }
    bool ClipBox(const Spot& s, double width, double height, double lo[3], double hi[3])
    {
        if (width <= 0 || height <= 0) return false;
        const double hw = std::max(1.0, std::floor(width * s.scale / 2 + 0.5));
        lo[0] = std::floor(s.pos[0] - hw + 0.5); hi[0] = lo[0] + 2 * hw; lo[1] = std::floor(s.pos[1] - hw + 0.5); hi[1] = lo[1] + 2 * hw;
        lo[2] = std::floor(s.pos[2] - std::max(16.0, hw * 2)); hi[2] = std::max(lo[2] + 8, std::ceil(s.pos[2] + height * s.scale));
        return true;
    }
    std::string ClipText(const Spot& s, double width, double height, const std::string& material, const std::string& guid)
    {
        double lo[3], hi[3]; if (!GoodMaterial(material) || !ClipBox(s, width, height, lo, hi)) return "";
        const double x0 = lo[0], x1 = hi[0], y0 = lo[1], y1 = hi[1], z0 = lo[2], z1 = hi[2];
        // three points per face, ordered as Radiant writes them: (p2 - p0) x (p1 - p0) points out of the brush
        const double f[6][9] = { { x1, y1, z0, x0, y1, z0, x0, y0, z0 }, { x0, y0, z1, x0, y1, z1, x1, y1, z1 },
                                 { x1, y0, z0, x1, y1, z1, x1, y1, z0 }, { x0, y1, z0, x0, y0, z1, x0, y0, z0 },
                                 { x1, y1, z0, x1, y1, z1, x0, y1, z1 }, { x0, y0, z0, x0, y0, z1, x1, y0, z1 } };
        std::string o = "{\n"; if (!guid.empty()) o += " guid \"" + guid + "\"\n";
        for (auto& p : f) o += " ( " + N3(p[0]) + " " + N3(p[1]) + " " + N3(p[2]) + " ) ( " + N3(p[3]) + " " + N3(p[4]) + " " + N3(p[5]) + " ) ( " + N3(p[6]) + " " + N3(p[7]) + " " + N3(p[8]) + " ) " + material + " 64 64 0 0 0 0 lightmap_gray 16384 16384 0 0 0 0\n";
        return o + "}\n";
    }

    // ---------------------------------------------------------------- project file
    std::string SaveTerrain(const Terrain& t)
    {
        std::string s = "SuperTerrain 1\n"; char b[256];
        snprintf(b, sizeof b, "terrain %.10g %.10g %.10g %d %.10g %d\n", t.origin[0], t.origin[1], t.origin[2], t.tiles, t.spacing, t.nextId); s += b;
        for (auto& l : t.layers)
        {
            snprintf(b, sizeof b, "layer %d %d %d %d %.10g", l.id, l.type, l.blend, l.on ? 1 : 0, l.opacity); s += b;
            for (double v : l.p) { snprintf(b, sizeof b, " %.10g", v); s += b; }
            s += "\nname " + l.name + "\n";
            if (l.group) s += "group " + std::to_string(l.group) + "\n";
            if (l.src) s += "src " + std::to_string(l.src) + "\n";
            if (!l.source.empty()) s += "source " + l.source + "\n";
            if (!l.material.empty()) s += "material " + l.material + "\n";
            if (!l.imagePath.empty()) s += "image " + l.imagePath + "\n";
            for (auto& m : l.models) { s += "model " + std::to_string(m.id); for (double v : m.p) { snprintf(b, sizeof b, " %.10g", v); s += b; } s += " " + m.name + "\n"; }
            if (!l.knots.empty()) { s += "knots"; for (auto& k : l.knots) { snprintf(b, sizeof b, " %.10g %.10g %.10g", k.x, k.y, k.z); s += b; } s += "\n"; }
            for (auto& r : l.rules) { snprintf(b, sizeof b, "rule %d %d %d %d %d %d %.10g %.10g %.10g %.10g %.10g\n", r.id, r.type, r.op, r.on ? 1 : 0, r.invert ? 1 : 0, r.ref, r.amount, r.p[0], r.p[1], r.p[2], r.p[3]); s += b; }
            if (l.followMode) s += "follow " + std::to_string(l.follow) + " " + std::to_string(l.followMode) + "\n";
            for (int gi = 0; gi < 2; ++gi)
            {
                const Graph& g = gi ? l.colorGraph : l.alphaGraph; if (g.nodes.empty()) continue;
                snprintf(b, sizeof b, "graph %c %d %d\n", gi ? 'c' : 'a', g.on ? 1 : 0, g.nextId); s += b;
                for (auto& n : g.nodes) { snprintf(b, sizeof b, "node %d %d %d %d %.10g %.10g %d %d %d", n.id, n.type, n.ref, n.invert ? 1 : 0, n.x, n.y, n.in[0], n.in[1], n.in[2]); s += b; for (double v : n.p) { snprintf(b, sizeof b, " %.10g", v); s += b; } s += "\n"; }
            }
            if (!l.skip.empty()) { s += "skip"; for (uint64_t v : l.skip) s += " " + std::to_string(v); s += "\n"; }
            auto grid = [&](const char* tag, const std::vector<float>& v) {
                bool any = tag[0] == 'm'; for (float f : v) if (f != 0) { any = true; break; }
                if (v.empty() || !any) return;
                s += tag; for (float f : v) { snprintf(b, sizeof b, " %.9g", f); s += b; } s += "\n";
            };
            grid("content", l.content); grid("mask", l.mask);
        }
        return s + "end\n";
    }
    bool LoadTerrain(const std::string& s, Terrain& out, std::string& err)
    {
        Terrain t; std::istringstream in(s); std::string l; bool got = false, end = false; Graph* cur = nullptr;
        err = "The terrain file is damaged or from a newer version.";
        if (!std::getline(in, l) || Trim(l) != "SuperTerrain 1") return false;
        while (std::getline(in, l))
        {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            std::string tag = l.substr(0, l.find(' ')), rest = l.size() > tag.size() ? l.substr(tag.size() + 1) : "";
            if (tag == "terrain")
            {
                if (!(std::istringstream(rest) >> t.origin[0] >> t.origin[1] >> t.origin[2] >> t.tiles >> t.spacing >> t.nextId) || t.tiles < 1 || t.tiles > kMaxTiles || !(t.spacing >= 1 && t.spacing <= 4096)) return false;
                got = true;
            }
            else if (tag == "layer" && got)
            {
                Layer y; int on = 1; std::istringstream r(rest);
                if (!(r >> y.id >> y.type >> y.blend >> on >> y.opacity) || y.type < 0 || y.type >= LT_Count) return false;
                for (int i = 0; i < kParams; ++i)
                {
                    if (!(r >> y.p[i])) { if (i < 7 || !r.eof()) return false; y.p[i] = i < Type(y.type).params && !(Scatters(y.type) && i == CP_KeepOff) ? Type(y.type).p[i].def : 0; }      // older files have fewer, and their clutter stays where it is
                    if (i < Type(y.type).params) y.p[i] = Clamp(y.p[i], Type(y.type).p[i].lo, Type(y.type).p[i].hi);
                }
                y.on = on != 0; y.opacity = Clamp(y.opacity, 0, 1);
                if (y.type == LT_Paint || Paints(y.type)) y.content.assign(size_t(t.N()) * t.N(), 0.0f);
                t.nextId = std::max(t.nextId, y.id + 1); t.layers.push_back(std::move(y)); cur = nullptr;
            }
            else if (t.layers.empty()) { if (tag == "end") { end = true; break; } return false; }
            else if (tag == "name") t.layers.back().name = rest;
            else if (tag == "group") t.layers.back().group = std::atoi(rest.c_str());
            else if (tag == "src") t.layers.back().src = std::atoi(rest.c_str());
            else if (tag == "source") t.layers.back().source = rest;
            else if (tag == "material") t.layers.back().material = rest;
            else if (tag == "model")
            {
                // id, the numbers (10 before 0.11, which added the clip), the name
                Model m; std::istringstream r(rest); std::vector<std::string> w; std::string x; while (r >> x) w.push_back(x);
                const int count = static_cast<int>(w.size()) - 2; double id = 0; if (count < 10 || count > kModelParams || !Num(w[0], id)) return false; m.id = static_cast<int>(id);
                for (int i = 0; i < kModelParams; ++i) { m.p[i] = kModelDefs[i].def; if (i < count && !Num(w[size_t(i) + 1], m.p[i])) return false; m.p[i] = Clamp(m.p[i], kModelDefs[i].lo, kModelDefs[i].hi); }
                m.name = w.back(); if (!GoodMaterial(m.name)) return false;
                Layer& y = t.layers.back(); y.nextModel = std::max(y.nextModel, m.id + 1); y.models.push_back(std::move(m));
            }
            else if (tag == "graph")
            {
                char which = 0; int on = 1, next = 1; std::istringstream r(rest); if (!(r >> which >> on >> next) || (which != 'a' && which != 'c')) return false;
                Graph& g = which == 'c' ? t.layers.back().colorGraph : t.layers.back().alphaGraph; g = Graph(); g.on = on != 0; g.nextId = std::max(1, next); cur = &g;
            }
            else if (tag == "node")
            {
                if (!cur) return false; GNode n; int inv = 0; std::istringstream r(rest);
                if (!(r >> n.id >> n.type >> n.ref >> inv >> n.x >> n.y >> n.in[0] >> n.in[1] >> n.in[2]) || n.type < 0 || n.type >= NT_Count || !std::isfinite(n.x + n.y)) return false;
                const NodeDef& d = NodeInfo(n.type); for (int i = 0; i < kNodeParams; ++i) { if (!(r >> n.p[i])) return false; if (i < d.params) n.p[i] = Clamp(n.p[i], d.p[i].lo, d.p[i].hi); }
                n.invert = inv != 0; cur->nextId = std::max(cur->nextId, n.id + 1); cur->nodes.push_back(n);
            }
            else if (tag == "follow") { if (!(std::istringstream(rest) >> t.layers.back().follow >> t.layers.back().followMode)) return false; }
            else if (tag == "rule")
            {
                Rule q; int on = 1, inv = 0; std::istringstream r(rest); if (!(r >> q.id >> q.type >> q.op >> on >> inv >> q.ref >> q.amount >> q.p[0] >> q.p[1] >> q.p[2] >> q.p[3]) || q.type < 0 || q.type >= RT_Count || q.op < 0 || q.op >= OP_Count) return false;
                q.on = on != 0; q.invert = inv != 0; q.amount = Clamp(q.amount, 0, 1); for (int i = 0; i < RuleInfo(q.type).params; ++i) q.p[i] = Clamp(q.p[i], RuleInfo(q.type).p[i].lo, RuleInfo(q.type).p[i].hi);
                Layer& y = t.layers.back(); y.nextRule = std::max(y.nextRule, q.id + 1); y.rules.push_back(q);
            }
            else if (tag == "knots") { std::istringstream r(rest); Knot k; while (r >> k.x >> k.y >> k.z) { if (!std::isfinite(k.x + k.y + k.z)) return false; t.layers.back().knots.push_back(k); } }
            else if (tag == "skip") { std::istringstream r(rest); uint64_t v; while (r >> v) t.layers.back().skip.push_back(v); }
            else if (tag == "image") t.layers.back().imagePath = rest;
            else if (tag == "content" || tag == "mask")
            {
                std::vector<float> v; v.reserve(size_t(t.N()) * t.N()); const char* p = rest.c_str(); char* e = nullptr;
                for (;;) { double q = std::strtod(p, &e); if (e == p) break; v.push_back(std::isfinite(q) ? static_cast<float>(q) : 0.0f); p = e; }
                if (v.size() != size_t(t.N()) * t.N()) return false;
                (tag == "mask" ? t.layers.back().mask : t.layers.back().content).swap(v);
            }
            else if (tag == "end") { end = true; break; }
        }
        if (!got || !end) return false;
        for (auto& y : t.layers) for (Graph* g : { &y.alphaGraph, &y.colorGraph }) for (auto& n : g->nodes) for (int& i : n.in) if (i && (!g->Find(i) || i == n.id)) i = 0;
        Tidy(t); err.clear(); out = std::move(t); return true;
    }

    // ---------------------------------------------------------------- biomes
namespace
{
    // the list as whole pieces, bottom first: a loose layer, or a biome's members with the biome last
    std::vector<std::vector<Layer>> Pieces(Terrain& t)
    {
        std::unordered_set<int> biomes; for (auto& l : t.layers) if (l.type == LT_Biome) { biomes.insert(l.id); l.group = 0; }
        std::unordered_map<int, std::vector<Layer>> in; std::vector<std::vector<Layer>> out;
        for (auto& l : t.layers) { if (l.group && (!biomes.count(l.group) || (l.type != LT_Material && !Scatters(l.type)))) l.group = 0; if (l.group) in[l.group].push_back(std::move(l)); }
        for (auto& l : t.layers) { if (l.group) continue; std::vector<Layer> p; if (l.type == LT_Biome) p = std::move(in[l.id]); p.push_back(std::move(l)); out.push_back(std::move(p)); }
        return out;
    }
    void Join(Terrain& t, std::vector<std::vector<Layer>>& p) { t.layers.clear(); for (auto& q : p) for (auto& l : q) t.layers.push_back(std::move(l)); }
    // links between layers after their ids changed. Returns how many led nowhere
    int Relink(std::vector<Layer>& v, const std::unordered_map<int, int>& to)
    {
        int lost = 0; auto find = [&](int id) { auto it = to.find(id); return it == to.end() ? 0 : it->second; };
        for (auto& l : v) { if (l.followMode) { l.follow = find(l.follow); if (!l.follow) { l.followMode = 0; ++lost; } } for (auto& r : l.rules) if (r.type == RT_Layer && r.ref) { r.ref = find(r.ref); if (!r.ref) { r.on = false; ++lost; } } for (Graph* g : { &l.alphaGraph, &l.colorGraph }) for (auto& n : g->nodes) if (n.type == NT_NearLayer && n.ref) { n.ref = find(n.ref); if (!n.ref) ++lost; } }
        return lost;
    }
}
    void Tidy(Terrain& t) { auto p = Pieces(t); Join(t, p); }
    bool MoveLayer(Terrain& t, int id, int by)
    {
        auto p = Pieces(t); bool done = false;
        for (size_t i = 0; i < p.size() && !done; ++i) for (size_t k = 0; k < p[i].size() && !done; ++k) if (p[i][k].id == id)
        {
            if (k + 1 == p[i].size()) { const int j = static_cast<int>(i) + by; if (j >= 0 && j < static_cast<int>(p.size())) { std::swap(p[i], p[size_t(j)]); done = true; } }      // a loose layer or a whole biome
            else { const int j = static_cast<int>(k) + by; if (j >= 0 && j + 1 < static_cast<int>(p[i].size())) { std::swap(p[i][k], p[i][size_t(j)]); done = true; } }
            i = p.size() - 1; break;
        }
        Join(t, p); return done;
    }
    void RemoveLayer(Terrain& t, int id) { t.layers.erase(std::remove_if(t.layers.begin(), t.layers.end(), [&](const Layer& l) { return l.id == id || l.group == id; }), t.layers.end()); }
    int MakeBiome(Terrain& t, const std::string& name)
    {
        int top = 0; for (auto& l : t.layers) if ((l.type == LT_Material || Scatters(l.type)) && !l.group) top = l.id; if (!top) return 0;
        Layer& b = t.Add(LT_Biome, top); const int id = b.id; b.name = name; b.p[BP_Cover] = 1; for (auto& l : t.layers) if ((l.type == LT_Material || Scatters(l.type)) && !l.group) l.group = id;
        Tidy(t); return id;
    }
    Terrain BiomeOf(Terrain& t, int id, int* lost)
    {
        Terrain b; b.tiles = 1; b.spacing = 64; const size_t count = size_t(b.N()) * b.N(); std::unordered_map<int, int> to; std::unordered_set<int> used; int top = 0;
        auto mine = [&](const Layer& l) { return l.group == id || (l.id == id && l.type == LT_Biome); };
        for (auto& l : t.layers) if (mine(l)) { if (l.src && !used.insert(l.src).second) l.src = 0; top = std::max(top, l.src); }
        for (auto& l : t.layers) if (mine(l) && !l.src) { l.src = used.count(l.id) ? top + 1 : l.id; used.insert(l.src); top = std::max(top, l.src); }
        for (auto& l : t.layers) if (mine(l)) to[l.id] = l.src;
        for (auto& l : t.layers) if (mine(l)) { Layer c = l; c.content.assign(count, 0.0f); c.mask.clear(); c.skip.clear(); c.id = l.src; c.src = 0; c.source.clear(); if (c.group) c.group = to[id]; b.nextId = std::max(b.nextId, c.id + 1); b.layers.push_back(std::move(c)); }
        const int n = Relink(b.layers, to); if (lost) *lost = n; return b;
    }
    int AddBiome(Terrain& t, const Terrain& biome, int aboveId)
    {
        std::vector<Layer> v = biome.layers; std::unordered_map<int, int> to; int id = 0; for (auto& l : v) { to[l.id] = t.nextId; l.src = l.id; l.id = t.nextId++; if (l.type == LT_Biome) id = l.id; l.content.assign(size_t(t.N()) * t.N(), 0.0f); l.mask.clear(); }
        if (!id) return 0; Relink(v, to); for (auto& l : v) { l.group = l.id == id ? 0 : id; if (l.id == id) l.p[BP_Cover] = 0; }
        if (const Layer* a = t.Find(aboveId)) if (a->group) aboveId = a->group;
        const int at = t.IndexOf(aboveId); t.layers.insert(at < 0 ? t.layers.end() : t.layers.begin() + at + 1, std::make_move_iterator(v.begin()), std::make_move_iterator(v.end())); Tidy(t); return id;
    }
    bool UpdateBiome(Terrain& t, int id, const Terrain& biome)
    {
        Layer* b = t.Find(id); if (!b || b->type != LT_Biome) return false; std::vector<Layer> v = biome.layers; std::unordered_map<int, int> to; const size_t count = size_t(t.N()) * t.N(); bool has = false; for (auto& l : v) has = has || l.type == LT_Biome; if (!has) return false;
        for (auto& l : v)      // a layer that was here keeps its id, so its models stay where they are, and what was painted on it
        {
            const Layer* had = nullptr; for (auto& o : t.layers) if (l.type == LT_Biome ? o.id == id : o.group == id && o.src == l.id && o.type == l.type) had = &o;
            const int was = l.id; l.src = was; l.id = had ? had->id : t.nextId++; to[was] = l.id; l.content.assign(count, 0.0f); l.mask.clear(); if (!had) continue; l.content = had->content; l.mask = had->mask; l.skip = had->skip;
            if (l.type == LT_Biome) { l.name = had->name; l.on = had->on; l.opacity = had->opacity; l.source = had->source; std::copy(had->p, had->p + kParams, l.p); }
        }
        Relink(v, to); for (auto& l : v) l.group = l.id == id ? 0 : id;
        int at = 0; for (auto& l : t.layers) { if (l.id == id) break; if (l.group != id) ++at; }
        RemoveLayer(t, id); t.layers.insert(t.layers.begin() + at, std::make_move_iterator(v.begin()), std::make_move_iterator(v.end())); Tidy(t); return true;
    }
    std::string SaveBiome(const Terrain& b, const std::string& ground) { return "SuperTerrainBiome 1\nground " + ground + "\n---\n" + SaveTerrain(b); }
    bool LoadBiome(const std::string& s, Terrain& out, std::string& ground, std::string& err)
    {
        err = "The biome file is damaged or from a newer version."; std::istringstream in(s); std::string l, g; if (!std::getline(in, l) || Trim(l) != "SuperTerrainBiome 1") return false;
        while (std::getline(in, l) && Trim(l) != "---") { l = Trim(l); if (l.compare(0, 7, "ground ") == 0) g = l.substr(7); }
        std::string rest((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()), why; Terrain b; if (!LoadTerrain(rest, b, why)) return false;
        int biomes = 0; for (auto& x : b.layers) { if (x.type == LT_Biome) ++biomes; else if (!x.group) return false; } if (biomes != 1) return false;
        out = std::move(b); ground = GoodMaterial(g) ? g : ""; err.clear(); return true;
    }

    // ---------------------------------------------------------------- heightmap files
namespace
{
    struct Bits
    {
        const uint8_t* p; size_t n, at = 0; uint32_t buf = 0; int have = 0; bool bad = false;
        int Get(int c) { while (have < c) { if (at >= n) { bad = true; return 0; } buf |= uint32_t(p[at++]) << have; have += 8; } int v = static_cast<int>(buf & ((1u << c) - 1)); buf >>= c; have -= c; return v; }
    };
    struct Huff
    {
        int count[16] = {}, sym[320] = {};
        void Make(const uint8_t* len, int n) { std::fill(count, count + 16, 0); for (int i = 0; i < n; ++i) ++count[len[i]]; count[0] = 0; int off[16] = {}; for (int i = 1; i < 15; ++i) off[i + 1] = off[i] + count[i]; for (int i = 0; i < n; ++i) if (len[i]) sym[off[len[i]]++] = i; }
        int Read(Bits& b) const { int code = 0, first = 0, index = 0; for (int l = 1; l < 16; ++l) { code |= b.Get(1); if (b.bad) return -1; int c = count[l]; if (code - c < first) return sym[index + code - first]; index += c; first = (first + c) << 1; code <<= 1; } return -1; }
    };
    bool Inflate(const std::string& in, std::string& out, size_t limit)
    {
        if (in.size() < 6) return false;
        Bits b{ reinterpret_cast<const uint8_t*>(in.data()) + 2, in.size() - 2 };
        static const int lb[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 }, le[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
        static const int db[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 }, de[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
        for (bool last = false; !last;)
        {
            last = b.Get(1) != 0; int type = b.Get(2); if (b.bad) return false;
            if (type == 0)
            {
                b.buf = 0; b.have = 0; if (b.at + 4 > b.n) return false;
                size_t len = b.p[b.at] | (b.p[b.at + 1] << 8); b.at += 4; if (b.at + len > b.n || out.size() + len > limit) return false;
                out.append(reinterpret_cast<const char*>(b.p + b.at), len); b.at += len; continue;
            }
            if (type == 3) return false;
            Huff L, D; uint8_t len[320] = {};
            if (type == 1) { for (int i = 0; i < 288; ++i) len[i] = static_cast<uint8_t>(i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8); L.Make(len, 288); for (int i = 0; i < 30; ++i) len[i] = 5; D.Make(len, 30); }
            else
            {
                int nl = b.Get(5) + 257, nd = b.Get(5) + 1, nc = b.Get(4) + 4; static const int ord[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
                uint8_t cl[19] = {}; for (int i = 0; i < nc; ++i) cl[ord[i]] = static_cast<uint8_t>(b.Get(3));
                Huff C; C.Make(cl, 19);
                for (int i = 0; i < nl + nd;)
                {
                    int s = C.Read(b); if (s < 0) return false;
                    if (s < 16) { len[i++] = static_cast<uint8_t>(s); continue; }
                    int rep = s == 16 ? 3 + b.Get(2) : s == 17 ? 3 + b.Get(3) : 11 + b.Get(7); uint8_t v = 0;
                    if (s == 16) { if (!i) return false; v = len[i - 1]; }
                    if (i + rep > nl + nd || b.bad) return false;
                    while (rep--) len[i++] = v;
                }
                L.Make(len, nl); D.Make(len + nl, nd);
            }
            for (;;)
            {
                int s = L.Read(b); if (s < 0) return false;
                if (s < 256) { if (out.size() >= limit) return false; out.push_back(static_cast<char>(s)); continue; }
                if (s == 256) break;
                if ((s -= 257) >= 29) return false;
                int n = lb[s] + b.Get(le[s]), d = D.Read(b); if (d < 0 || d >= 30) return false;
                size_t dist = size_t(db[d]) + b.Get(de[d]); if (b.bad || dist > out.size() || out.size() + n > limit) return false;
                for (size_t from = out.size() - dist; n--; ++from) out.push_back(out[from]);
            }
        }
        return true;
    }
}

    bool DecodePng(const std::string& f, Image& out, std::string& err, int channel)
    {
        const uint8_t* d = reinterpret_cast<const uint8_t*>(f.data());
        auto U32 = [&](size_t a) { return uint32_t(d[a]) << 24 | uint32_t(d[a + 1]) << 16 | uint32_t(d[a + 2]) << 8 | d[a + 3]; };
        err = "That file is not a PNG this tool can read.";
        if (f.size() < 33 || memcmp(d, "\x89PNG\r\n\x1a\n", 8) != 0) return false;
        uint32_t w = 0, h = 0; int bits = 0, ct = 0; std::string z, pal;
        for (size_t a = 8; a + 12 <= f.size();)
        {
            size_t len = U32(a); if (len > f.size() - a - 12) return false;
            std::string id = f.substr(a + 4, 4);
            if (id == "IHDR" && len >= 13) { w = U32(a + 8); h = U32(a + 12); bits = d[a + 16]; ct = d[a + 17]; if (d[a + 20]) { err = "Interlaced PNGs are not supported. Save it without interlacing."; return false; } }
            else if (id == "PLTE") pal = f.substr(a + 8, len); else if (id == "IDAT") z.append(f, a + 8, len); else if (id == "IEND") break;
            a += len + 12;
        }
        const int ch = ct == 0 || ct == 3 ? 1 : ct == 2 ? 3 : ct == 4 ? 2 : ct == 6 ? 4 : 0;
        if (!w || !h || !ch || (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 16)) return false;
        if (w > 8192 || h > 8192) { err = "The picture is larger than 8192 pixels."; return false; }
        const size_t line = (size_t(w) * ch * bits + 7) / 8, bpp = std::max<size_t>(1, size_t(ch) * bits / 8);
        std::string raw; if (!Inflate(z, raw, (line + 1) * h) || raw.size() != (line + 1) * h) return false;
        uint8_t* r = reinterpret_cast<uint8_t*>(&raw[0]);
        out.w = static_cast<int>(w); out.h = static_cast<int>(h); out.px.assign(size_t(w) * h, 0.0f);
        for (uint32_t y = 0; y < h; ++y)
        {
            uint8_t* c = r + y * (line + 1) + 1, * up = y ? c - (line + 1) : nullptr; const int ft = c[-1];
            for (size_t i = 0; i < line; ++i)
            {
                int a = i >= bpp ? c[i - bpp] : 0, b = up ? up[i] : 0, q = up && i >= bpp ? up[i - bpp] : 0, add = 0;
                if (ft == 1) add = a; else if (ft == 2) add = b; else if (ft == 3) add = (a + b) / 2;
                else if (ft == 4) { int p = a + b - q, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - q); add = pa <= pb && pa <= pc ? a : pb <= pc ? b : q; }
                else if (ft) { out = Image(); return false; }
                c[i] = static_cast<uint8_t>(c[i] + add);
            }
            for (uint32_t x = 0; x < w; ++x)
            {
                auto get = [&](int k) -> double {
                    size_t at = size_t(x) * ch + k;
                    if (bits == 16) return (c[at * 2] * 256 + c[at * 2 + 1]) / 65535.0;
                    if (bits == 8) return ct == 3 ? c[at] : c[at] / 255.0;
                    int v = (c[at * bits / 8] >> (8 - bits - at * bits % 8)) & ((1 << bits) - 1); return ct == 3 ? v : double(v) / ((1 << bits) - 1); };
                double v;
                if (channel >= 0)      // one channel as it is stored: grey counts as R, G and B; no alpha means opaque
                {
                    if (ct == 3) { size_t e = static_cast<size_t>(get(0)) * 3 + std::min(channel, 2); v = channel < 3 && e < pal.size() ? uint8_t(pal[e]) / 255.0 : 1.0; }
                    else if (ch >= 3) v = channel < ch ? get(channel) : 1.0;
                    else v = channel < 3 ? get(0) : ch == 2 ? get(1) : 1.0;
                }
                else if (ct == 3) { size_t e = static_cast<size_t>(get(0)) * 3; v = e + 2 < pal.size() ? (0.2126 * uint8_t(pal[e]) + 0.7152 * uint8_t(pal[e + 1]) + 0.0722 * uint8_t(pal[e + 2])) / 255 : 0; }
                else v = ch >= 3 ? 0.2126 * get(0) + 0.7152 * get(1) + 0.0722 * get(2) : get(0);
                out.px[size_t(y) * w + x] = static_cast<float>(v);
            }
        }
        err.clear(); return true;
    }

    bool DecodeRaw16(const std::string& f, Image& out, std::string& err)
    {
        size_t n = static_cast<size_t>(std::sqrt(double(f.size() / 2)) + 0.5);
        if (n < 2 || n > 8193 || n * n * 2 != f.size()) { err = "A .raw heightmap must be square and 16-bit."; return false; }
        out.w = out.h = static_cast<int>(n); out.px.resize(n * n);
        for (size_t i = 0; i < n * n; ++i) out.px[i] = (uint8_t(f[i * 2]) + uint8_t(f[i * 2 + 1]) * 256) / 65535.0f;
        return true;
    }
}
