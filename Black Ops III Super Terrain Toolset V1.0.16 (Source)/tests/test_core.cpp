#include <sstream>
#include <ctime>
#include "../st_core.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <algorithm>
#include <chrono>
#include <set>
#include <unordered_map>
using namespace st;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
static std::string Read(const char* p) { std::ifstream f(p, std::ios::binary); return { std::istreambuf_iterator<char>(f), {} }; }

// A hand-made sample in the form MTPlugins documents. swap = rows along y
std::string Sample(bool swap, const char* extra = "", const char* kind = "mesh")
{
    std::string s = "{\nguid \"{AAAAAAAA-0000-4000-8000-000000000001}\"\n\"classname\" \"worldspawn\"\n// brush 0\n {\n  guid \"{BBBBBBBB-0000-4000-8000-000000000002}\"\n  ";
    s += kind; s += "\n  {\n   toolFlags splitGeo;\n   t7_test_dirt\n   lightmap_gray\n   smoothing smoothing_hard\n   3 3 16 8\n";
    for (int r = 0; r < 3; ++r) { s += "   (\n"; for (int c = 0; c < 3; ++c) { int x = (swap ? c : r) * 128 - 64, y = (swap ? r : c) * 128 + 32; char b[200]; snprintf(b, sizeof b, "    v %d %d 0%s t %d %d %g %g\n", x, y, extra, x * 8, -y * 8, x / 16.0, y / 16.0 + 3); s += b; } s += "   )\n"; }
    return s + "  }\n }\n}\n";
}

int main(int argc, char** argv)
{
    std::string err; PatchTemplate a, b;
    CHECK(LearnPatch(Sample(false), "{bbbbbbbb-0000-4000-8000-000000000002}", a, err)); CHECK(!a.rowsAlongY); CHECK(!a.hasColor); CHECK(a.material == "t7_test_dirt"); CHECK(a.sizeTail == " 16 8"); CHECK(a.nuv == 4);
    CHECK(std::fabs(a.uv[0][0] - 8) < 1e-6 && std::fabs(a.uv[1][1] + 8) < 1e-6 && std::fabs(a.uv[3][2] - 3) < 1e-6);
    CHECK(LearnPatch(Sample(true, " c 255 255 255 128"), "", b, err)); CHECK(b.rowsAlongY && b.hasColor);
    CHECK(!LearnPatch(Sample(false, "", "curve"), "{BBBBBBBB-0000-4000-8000-000000000002}", b, err)); CHECK(err.find("curve") != std::string::npos);
    CHECK(!LearnPatch(Sample(false, " zz 1"), "", b, err));
    CHECK(!LearnPatch("{\n}\n", "", b, err));
    { std::string cut = Sample(false); cut.erase(cut.find("    v 192 288")); CHECK(!LearnPatch(cut, "", b, err)); }
    CHECK(LoadTemplate(SaveTemplate(a), b)); CHECK(b.head == a.head && b.sizeTail == a.sizeTail && std::fabs(b.uv[0][0] - a.uv[0][0]) < 1e-9);

    Terrain t = NewTerrain(); t.tiles = 4; t.layers.clear(); t.Add(LT_Paint).name = "Default";
    std::vector<float> h; Evaluate(t, h); CHECK(h.size() == 33 * 33 && *std::max_element(h.begin(), h.end()) == 0);
    for (int type = 0; type < LT_Count; ++type)
    {
        Layer& l = t.Add(type); if (type == LT_Image) { l.image.w = l.image.h = 2; l.image.px = { 0, 1, 0, 1 }; l.p[6] = 0; }
        Evaluate(t, h); for (float v : h) if (!std::isfinite(v) || std::fabs(v) > 60000) { CHECK(!"finite"); break; }
        float lo = *std::min_element(h.begin(), h.end()), hi = *std::max_element(h.begin(), h.end()); printf("%-13s range %.1f .. %.1f\n", Type(type).name, lo, hi);
    }
    std::vector<float> h2; Evaluate(t, h2); CHECK(h == h2);
    // mask 0 hides a layer, opacity scales it
    { Terrain q = NewTerrain(); Layer& l = q.Add(LT_Noise); std::vector<float> full, half, none; Evaluate(q, full); l.opacity = 0.5; Evaluate(q, half); l.mask.assign(full.size(), 0.0f); Evaluate(q, none); bool ok = true; for (size_t i = 0; i < full.size(); ++i) ok &= std::fabs(full[i] / 2 - half[i]) < 0.01 && none[i] == 0; CHECK(ok); }
    // picture orientation: white right half is +x
    { Terrain q = NewTerrain(); Layer& l = q.Add(LT_Image); l.image.w = l.image.h = 2; l.image.px = { 0, 1, 0, 0 }; l.p[6] = 0; Evaluate(q, h); int n = q.N(); CHECK(h[size_t(n) * n - 1] > 1400 && h[n - 1] < 1 && h[0] < 1 && h[size_t(n - 1) * n] < 1); }
    // brushes
    for (int m = 0; m < BR_Count; ++m)
    {
        int n = 65; std::vector<float> g(n * n), src; for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) g[y * n + x] = float((x * 37 + y * 91) % 50); src = g; auto o = g;
        Image im; im.w = im.h = 1; im.px = { 1 }; Dab d; d.mode = m; d.gx = d.gy = 32; d.radius = 10; d.value = 200; d.source = &src; d.cdx = 5; d.stamp = &im;
        Rect r; for (int k = 0; k < 60; ++k) r.Add(ApplyDab(g, n, d)); CHECK(!r.Empty()); CHECK(g[32 * n + 32] != o[32 * n + 32] || g[32 * n + 33] != o[32 * n + 33]); CHECK(g[0] == o[0] && g[32 * n + 43] == o[32 * n + 43]);
        for (float v : g) if (!std::isfinite(v)) { CHECK(!"brush"); break; }
        printf("%-14s centre %.1f -> %.1f\n", BrushName(m), o[32 * n + 32], g[32 * n + 32]);
        d.gx = -50; CHECK(ApplyDab(g, n, d).Empty());
    }
    { int n = 33; std::vector<float> m(n * n, 1.0f); Dab d; d.gx = d.gy = 16; d.lo = 0; d.hi = 1; d.invert = true; for (int k = 0; k < 200; ++k) ApplyDab(m, n, d); CHECK(m[16 * n + 16] == 0 && m[0] == 1); }
    // ray: straight down and at an angle
    Evaluate(t, h); t.origin[0] = -1000; t.origin[1] = 500; t.origin[2] = 64;
    { double o[3] = { -300, 1200, 20000 }, d[3] = { 0, 0, -1 }, p[3]; CHECK(RayHit(t, h, o, d, p)); CHECK(std::fabs(p[2] - 64 - HeightAt(h, t.N(), 700 / 64.0, 700 / 64.0)) < 0.5);
      double s = std::sqrt(1 + .25 + .3 * .3), e[3] = { 1 / s, .3 / s, -.5 / s }, o2[3] = { -6000, 100, 4500 }; if (RayHit(t, h, o2, e, p)) CHECK(std::fabs(p[2] - 64 - HeightAt(h, t.N(), (p[0] + 1000) / 64, (p[1] - 500) / 64)) < 0.5); else CHECK(!"angled ray");
      double up[3] = { 0, 0, 1 }; CHECK(!RayHit(t, h, o, up, p)); }
    // patch text: shared edges identical, facing up, guid unique
    for (int flip = 0; flip < 2; ++flip)
    {
        std::string text; CHECK(BuildMapText(t, h, a, "my_mat", flip != 0, 42, text, err));
        std::set<std::string> ids; size_t at = 0; int meshes = 0; while ((at = text.find("\n mesh\n", at)) != std::string::npos) { ++meshes; ++at; } CHECK(meshes == 16);
        for (int k = 0; k < 16; ++k) { std::string g = TileGuid(42, k); ids.insert(g); CHECK(g.size() == 38); PatchTemplate q; CHECK(LearnPatch(text, g, q, err)); CHECK(q.rowsAlongY == (flip != 0)); CHECK(q.material == "my_mat"); CHECK(std::fabs(q.uv[0][0] - 8) < 1e-3); } CHECK(ids.size() == 16);
    }
    { float p[243], q[243]; TilePoints(t, h, 0, 0, false, p); TilePoints(t, h, 1, 0, false, q); bool same = true; for (int c = 0; c < 9; ++c) for (int k = 0; k < 3; ++k) same &= p[(8 * 9 + c) * 3 + k] == q[c * 3 + k]; CHECK(same); }
    { std::string text; CHECK(!BuildMapText(t, h, a, "bad name", false, 1, text, err)); PatchTemplate none; CHECK(!BuildMapText(t, h, none, "", false, 1, text, err)); Terrain far = t; far.origin[0] = 65000; CHECK(!BuildMapText(far, h, a, "", false, 1, text, err)); }
    // blend patches
    { Terrain q = NewTerrain(); q.tiles = 4; q.layers.clear(); q.Add(LT_Peaks); Layer& l = q.Add(LT_Material); l.material = "mud"; std::vector<float> g; Evaluate(q, g); Blend b; b.material = "mud"; b.sort = "Water"; b.texSize = 128; MaterialAlpha(q, l, g, b.alpha); CHECK(*std::max_element(b.alpha.begin(), b.alpha.end()) == 0); std::vector<Blend> v{ b }; std::string text; CHECK(BuildMapText(q, g, a, "dirt", false, 1, text, err, &v)); std::vector<Found> f; ReadPatches(text, f); CHECK(f.size() == 16);
      l.p[0] = 1; MaterialAlpha(q, l, g, v[0].alpha); CHECK(*std::min_element(v[0].alpha.begin(), v[0].alpha.end()) == 1); l.p[1] = 25; MaterialAlpha(q, l, g, v[0].alpha); CHECK(*std::min_element(v[0].alpha.begin(), v[0].alpha.end()) < 0.1f); CHECK(BuildMapText(q, g, a, "dirt", false, 1, text, err, &v)); ReadPatches(text, f); CHECK(f.size() > 16); PatchTemplate o; CHECK(LearnPatch(text, f.back().guid, o, err)); CHECK(o.sort == "Water" && o.hasColor && o.material == "mud" && o.head[0] == "contents nonColliding;" && std::fabs(o.uv[0][0] - 8) < 1e-3); CHECK(MaterialOf(text, f.back().guid) == "mud");
      PatchTemplate nc = a; nc.head.insert(nc.head.begin(), "contents nonColliding detail;"); ++nc.materialLine; std::string one = TileText(q, g, 0, 0, nc, "dirt", false, TileGuid(1, 1)); CHECK(one.find("onColliding") == std::string::npos && one.find("contents detail;") != std::string::npos); for (int n = 1; n <= kMaxBlends; ++n) { std::set<std::string> u; for (int i = 0; i < n; ++i) u.insert(BlendSort(i, n)); CHECK((int)u.size() == n && std::string(BlendSort(n - 1, n)) == "Debris (top)"); } 
      CHECK(MaterialOf("{\nguid \"{X}\"\n( 0 0 0 ) ( 1 0 0 ) ( 0 1 0 ) volume 64 64 0 0 0 0 lightmap_gray 1 1 0 0 0 0\n}\n", "{x}") == "volume"); }
    // project round trip
    t.layers[0].content[40] = 12.5f; t.layers[1].mask.assign(size_t(t.N()) * t.N(), 0.0f); t.layers[1].mask[3] = 0.25f; t.layers[2].name = "Big  hills";
    { Terrain r; CHECK(LoadTerrain(SaveTerrain(t), r, err)); CHECK(r.layers.size() == t.layers.size() && r.layers[0].content[40] == 12.5f && r.layers[1].mask[3] == 0.25f && r.layers[1].mask[4] == 0 && r.layers[2].name == "Big  hills" && r.nextId == t.nextId); std::string s = SaveTerrain(t); CHECK(!LoadTerrain(s.substr(0, s.size() / 2), r, err)); }
    { Terrain r = t; Resample(r, 8, 32); CHECK(r.layers[0].content.size() == 65 * 65 && std::fabs(r.Size() - t.Size()) < 1e-9); Evaluate(r, h2); CHECK(h2.size() == 65 * 65); }
    // PNGs written by another program
    for (int i = 1; i < argc; ++i) { Image im; bool ok = DecodePng(Read(argv[i]), im, err); CHECK(ok); if (ok) { double e = 0; for (int y = 0; y < im.h; ++y) for (int x = 0; x < im.w; ++x) e = std::max(e, std::fabs(im.px[size_t(y) * im.w + x] - double(x + y) / (im.w + im.h - 2))); printf("%s %dx%d worst error %.5f\n", argv[i], im.w, im.h, e); CHECK(e < 0.005); } }
    { Image im; CHECK(!DecodePng("nonsense", im, err)); std::string f = argc > 1 ? Read(argv[1]) : ""; if (!f.empty()) CHECK(!DecodePng(f.substr(0, f.size() / 2), im, err)); }
    { Terrain big = NewTerrain(); big.tiles = 32; big.layers.clear(); for (int k = 0; k < LT_Image; ++k) big.Add(k); auto s = std::chrono::steady_clock::now(); Evaluate(big, h); printf("257 x 257 with 7 layers: %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s).count()); }
    // ---- clutter
    {
        Terrain q = NewTerrain(); q.Add(LT_Noise); Layer& l = q.Add(LT_Clutter); l.p[0] = 1; l.p[2] = 90; l.p[6] = 0; l.p[7] = 8000; Model& tree = l.AddModel("t7_tree", 80); CHECK(tree.p[MP_Spacing] == 200 && tree.p[MP_Room] == 48); l.AddModel("t7_grass", 10).p[MP_Spacing] = 100; const int id = l.id;
        std::vector<float> g; Evaluate(q, g); std::vector<Spot> s, s2; Scatter(q, g, s); Scatter(q, g, s2); CHECK(s.size() > 2000 && s.size() == s2.size() && SpotText(s[7], "a") == SpotText(s2[7], "a"));
        size_t trees = 0; for (auto& a : s) trees += a.model == 1; double want = q.Size() * q.Size() / (200 * 200 * 0.866); printf("trees %zu, %.0f fit the spacing; all %zu\n", trees, want, s.size()); CHECK(trees > want * 0.93 && trees < want * 1.07);
        // grass keeps its distance to trees, nothing outside, same kind never piles up
        double nearT = 1e9, nearS = 1e9; for (size_t i = 0; i < s.size(); ++i) { CHECK(s[i].pos[0] >= q.origin[0] - 1 && s[i].pos[0] <= q.origin[0] + q.Size() + 1); if (s[i].model != 1) continue; for (size_t k = 0; k < s.size(); ++k) if (k != i) { double d = std::hypot(s[i].pos[0] - s[k].pos[0], s[i].pos[1] - s[k].pos[1]); (s[k].model == 1 ? nearS : nearT) = std::min(s[k].model == 1 ? nearS : nearT, d); } } printf("closest: grass to tree %.0f, tree to tree %.0f\n", nearT, nearS); CHECK(nearT > 42 && nearS > 50);
        // upright unless told to lean; leaning means the angles' own up direction is the ground's normal (id's AnglesToAxis)
        for (auto& a : s) if (a.ang[0] != 0 || a.ang[2] != 0) { CHECK(!"not upright"); break; }
        q.Find(id)->models[0].p[MP_Lean] = 1; Scatter(q, g, s); double worst = 0; int n = q.N();
        for (auto& a : s) if (a.model == 1) { double d = 0.01745329252, sp = sin(a.ang[0] * d), cp = cos(a.ang[0] * d), sy = sin(a.ang[1] * d), cy = cos(a.ang[1] * d), sr = sin(a.ang[2] * d), cr = cos(a.ang[2] * d), up[3] = { cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp }; double gx = (a.pos[0] - q.origin[0]) / q.spacing, gy = (a.pos[1] - q.origin[1]) / q.spacing; if (gx < 1 || gy < 1 || gx > n - 2 || gy > n - 2) continue; double nx = (HeightAt(g, n, gx - .5, gy) - HeightAt(g, n, gx + .5, gy)) / q.spacing, ny = (HeightAt(g, n, gx, gy - .5) - HeightAt(g, n, gx, gy + .5)) / q.spacing, len = sqrt(nx * nx + ny * ny + 1); worst = std::max(worst, acos(std::min(1.0, (up[0] * nx + up[1] * ny + up[2]) / len)) / d); } printf("lean: worst error %.2f degrees\n", worst); CHECK(worst < 1);
        // density follows the paint, tiers, limit, seed
        q.Find(id)->p[0] = 0.25; Scatter(q, g, s); size_t quarter = 0; for (auto& a : s) quarter += a.model == 1; CHECK(quarter > trees * 0.2 && quarter < trees * 0.3); q.Find(id)->models[0].p[MP_From] = 0.5; Scatter(q, g, s); for (auto& a : s) if (a.model == 1) { CHECK(!"tier"); break; } CHECK(s.size() > 100);
        q.Find(id)->p[0] = 1; q.Find(id)->p[7] = 300; int cut = 0; Scatter(q, g, s, &cut); CHECK(s.size() == 300 && cut > 1000); double mx = 0; for (auto& a : s) mx += a.pos[0] - q.origin[0] - q.Size() / 2; CHECK(std::fabs(mx / 300) < q.Size() * 0.08);
        q.Find(id)->p[6] = 1; q.Find(id)->p[7] = 8000; Scatter(q, g, s); printf("fully clumped: %zu\n", s.size()); CHECK(s.size() > 800 && s.size() < s2.size() * 0.7);
        q.Find(id)->skip.push_back(s[5].cell); uint64_t gone = s[5].cell; q.Find(id)->follow = 2; q.Find(id)->followMode = 2; std::string e, f = SaveTerrain(q); Terrain r; CHECK(LoadTerrain(f, r, e) && SaveTerrain(r) == f); Scatter(q, g, s); Scatter(r, g, s2); CHECK(s.size() == s2.size()); for (auto& a : s) if (a.cell == gone) CHECK(!"skipped"); Layer& c = *r.Find(id); CHECK(c.models.size() == 2 && c.nextModel == 3 && c.followMode == 2 && c.skip.size() == 1);
        // dense settings on the largest terrain stay usable
        Terrain big = NewTerrain(); big.tiles = 32; big.spacing = 1024; for (auto& x : big.layers) x.content.assign(size_t(big.N()) * big.N(), 0.0f); Layer& w = big.Add(LT_Clutter); w.p[0] = 1; w.p[7] = 8000; w.AddModel("a", 1).p[MP_Spacing] = 16; Evaluate(big, g); clock_t t0 = clock(); Scatter(big, g, s); printf("largest: %zu models in %.0f ms\n", s.size(), (clock() - t0) * 1000.0 / CLOCKS_PER_SEC); CHECK(s.size() == 8000);
        // files from 0.3 have seven numbers a layer
        CHECK(LoadTerrain("SuperTerrain 1\nterrain 0 0 0 1 64 5\nlayer 1 1 0 1 1 256 3000 5 0.45 1 0 0\nname A\nlayer 4 8 0 1 0.5 1 0 30 -8192 8192 0.2 256\nname M\nmaterial mud\nend\n", r, e) && r.layers.size() == 2 && r.layers[1].p[6] == 256 && r.layers[1].p[8] == 0 && r.layers[1].material == "mud"); CHECK(!LoadTerrain("SuperTerrain 1\nterrain 0 0 0 1 64 5\nlayer 1 1 0 1 1 256 3000 5\nend\n", r, e));
        CHECK(!LoadTerrain("SuperTerrain 1\nterrain 0 0 0 1 64 5\nlayer 1 9 0 1 1 0 0 0 0 0 0 0 5 1\nmodel 1 2 3 x\nend\n", r, e));
    }
    // ---- splines
    {
        Terrain q = NewTerrain(); q.Add(LT_Noise); const int below = q.layers.back().id; Layer& l = q.Add(LT_Spline); const int id = l.id; std::vector<float> g, b; Evaluate(q, b); Evaluate(q, g); CHECK(g == b);      // no points, no change
        auto S = [&]() -> Layer& { return *q.Find(id); }; const int n = q.N(); S().knots = { { 1000, 1000, 100 }, { 3000, 1500, 100 }, { 5000, 5000, 400 }, { 7000, 5200, 400 } };
        std::vector<CurvePt> c; SplineCurve(S(), 10, c); for (auto& k : S().knots) CHECK(CurveDistance(c, k.x, k.y) < 0.01); for (size_t i = 1; i < c.size(); ++i) { CHECK(std::hypot(c[i].x - c[i - 1].x, c[i].y - c[i - 1].y) < 25); CHECK(c[i].z >= 99.99 && c[i].z <= 400.01); }
        clock_t t0 = clock(); Evaluate(q, g); printf("spline on 129 x 129: %.0f ms\n", (clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
        // the bed is level across and smooth along, ground beyond the blend is untouched, the sides have no jumps bigger than a straight bank would give
        double cross = 0, jump = 0; for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) { size_t i = size_t(y) * n + x; double d = CurveDistance(c, x * 64.0, y * 64.0); if (d > 128 + 256 + 3) { if (g[i] != b[i]) { CHECK(!"outside"); y = n; break; } continue; } if (d > 120) continue; double best = 1e9, z = 0; for (auto& k : c) { double e = std::hypot(k.x - x * 64.0, k.y - y * 64.0); if (e < best) { best = e; z = k.z; } } cross = std::max(cross, std::fabs(g[i] - z)); if (x + 1 < n && CurveDistance(c, (x + 1) * 64.0, y * 64.0) < 120) jump = std::max(jump, double(std::fabs(g[i + 1] - g[i]))); } printf("bed: at most %.1f off the curve's height, steps up to %.1f\n", cross, jump); CHECK(cross < 12 && jump < 25);
        // depth, round bed, loop, one point, follow ground, opacity
        S().p[SP_Depth] = 100; std::vector<float> deep; Evaluate(q, deep); size_t mid = size_t(16) * n + 16; { size_t i = size_t(std::lround(c[c.size() / 2].y / 64)) * n + std::lround(c[c.size() / 2].x / 64); mid = i; } CHECK(std::fabs(g[mid] - deep[mid] - 100) < 0.1); S().p[SP_Round] = 1; std::vector<float> rnd; Evaluate(q, rnd); CHECK(rnd[mid] >= deep[mid] - 0.01 && rnd[mid] < g[mid]);
        S().p[SP_Depth] = 0; S().p[SP_Follow] = 1; Evaluate(q, rnd); { double off = 0; for (size_t i = 0; i < b.size(); ++i) off = std::max(off, double(std::fabs(rnd[i] - b[i]))); CHECK(off < 0.01); } S().p[SP_Follow] = 0; S().opacity = 0; Evaluate(q, rnd); CHECK(rnd == b); S().opacity = 1;
        S().p[SP_Loop] = 1; std::vector<CurvePt> c2; SplineCurve(S(), 10, c2); CHECK(c2.size() > c.size() && std::hypot(c2.back().x - 1000, c2.back().y - 1000) < 1); S().p[SP_Loop] = 0;
        { auto keep = S().knots; S().knots = { { 4096, 4096, 500 } }; Evaluate(q, rnd); CHECK(std::fabs(rnd[size_t(64) * n + 64] - 500) < 0.01 && rnd[0] == b[0]); S().knots = { { 4096, 4096, 500 }, { 4096, 4096, 500 }, { 4096, 4096, 100 } }; Evaluate(q, rnd); for (float v : rnd) if (!std::isfinite(v)) { CHECK(!"finite"); break; } S().knots = { { -9000, 0, 0 }, { 90000, 70000, 9 } }; Evaluate(q, rnd); S().knots = keep; }
        // a tight hairpin stays smooth
        { auto keep = S().knots; S().knots = { { 2000, 2000, 0 }, { 5000, 2000, 300 }, { 5000, 2300, 330 }, { 2000, 2300, 600 } }; S().p[SP_Width] = 128; S().p[SP_Blend] = 64; Evaluate(q, rnd); SplineCurve(S(), 10, c2); double worst = 0; for (int y = 25; y < 42; ++y) for (int x = 72; x < 84; ++x) if (CurveDistance(c2, x * 64., y * 64.) < 60 && CurveDistance(c2, x * 64. + 64, y * 64.) < 60) worst = std::max(worst, double(std::fabs(rnd[size_t(y) * n + x] - rnd[size_t(y) * n + x + 1]))); printf("hairpin: steps up to %.0f\n", worst); CHECK(worst < 40); S().knots = keep; S().p[SP_Width] = 256; S().p[SP_Blend] = 256; }
        EvenSlope(S()); CHECK(S().knots[0].z == 100 && S().knots[3].z == 400 && S().knots[1].z > 150 && S().knots[1].z < 220 && S().knots[2].z > S().knots[1].z && S().knots[2].z < 350); Evaluate(q, g); SplineCurve(S(), 10, c);
        // material along it, only for the layer it names
        Layer& m = q.Add(LT_Material); const int mid2 = m.id; m.material = "asphalt"; q.Add(LT_Material).material = "other"; const int other = q.layers.back().id; std::vector<float> a, r; MaterialAlpha(q, *q.Find(mid2), g, a); CHECK(*std::max_element(a.begin(), a.end()) == 0); S().follow = mid2; S().followMode = 1; S().p[SP_Rough] = 0; MaterialAlpha(q, *q.Find(mid2), g, a); int wrong = 0, shown = 0; for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) { double d = CurveDistance(c, x * 64., y * 64.); float v = a[size_t(y) * n + x]; shown += v > 0.5f; wrong += (d < 90 && v < 0.95f) || (d > 165 && v > 0.05f); } printf("material: %d points, %d wrong\n", shown, wrong); CHECK(shown > 300 && wrong == 0); MaterialAlpha(q, *q.Find(other), g, r); CHECK(*std::max_element(r.begin(), r.end()) == 0);
        q.Find(mid2)->content.assign(g.size(), -1.0f); MaterialAlpha(q, *q.Find(mid2), g, a); CHECK(*std::max_element(a.begin(), a.end()) == 0); q.Find(mid2)->content.assign(g.size(), 0.0f); S().p[SP_Rough] = 1; MaterialAlpha(q, *q.Find(mid2), g, r); CHECK(r != a);
        // clutter stays off by its gap, and comes back when the layer is switched off
        Layer& k = q.Add(LT_Clutter); k.p[0] = 1; k.p[2] = 90; k.p[6] = 0; k.p[7] = 8000; k.AddModel("bush", 0).p[MP_Spacing] = 110; std::vector<Spot> s1, s2; Scatter(q, g, s1); double nearest = 1e9; for (auto& s : s1) nearest = std::min(nearest, CurveDistance(c, s.pos[0] - q.origin[0], s.pos[1] - q.origin[1])); S().on = false; Scatter(q, g, s2); S().on = true; printf("clutter: %zu without the road, %zu with, nearest %.1f\n", s2.size(), s1.size(), nearest); CHECK(nearest > 159 && nearest < 175 && s1.size() < s2.size()); { size_t same = 0; std::set<std::string> was; for (auto& s : s2) was.insert(std::to_string(s.cell)); for (auto& s : s1) same += was.count(std::to_string(s.cell)); CHECK(same == s1.size()); }
        std::string e, f = SaveTerrain(q); Terrain t2; CHECK(LoadTerrain(f, t2, e) && SaveTerrain(t2) == f && t2.Find(id)->knots.size() == 4 && t2.Find(id)->followMode == 1); std::vector<float> g2; Evaluate(q, g); Evaluate(t2, g2); { double off = 0; for (size_t i = 0; i < g.size(); ++i) off = std::max(off, double(std::fabs(g[i] - g2[i]))); CHECK(off < 0.01); } Resample(t2, 8, 64); CHECK(std::fabs(t2.Find(id)->knots[0].x - 500) < 0.01); (void)below;
        Terrain big = NewTerrain(); big.tiles = 32; for (auto& x : big.layers) x.content.assign(size_t(big.N()) * big.N(), 0.0f); Layer& w = big.Add(LT_Spline); w.p[SP_Width] = 2000; w.p[SP_Blend] = 2000; for (int i = 0; i < 40; ++i) w.knots.push_back({ 400.0 * i, 8000 + 5000 * sin(i * 0.7), 50.0 * i }); t0 = clock(); Evaluate(big, g); printf("large spline: %.0f ms\n", (clock() - t0) * 1000.0 / CLOCKS_PER_SEC);
    }
    // ---- rules
    {
        Terrain q = NewTerrain(); q.Add(LT_Noise).p[0] = 600; std::vector<float> g; Evaluate(q, g); const int n = q.N(); Layer& l = q.Add(LT_Material); const int id = l.id; l.material = "a"; l.p[0] = 1; std::vector<float> a, b; auto L = [&]() -> Layer& { return *q.Find(id); }; auto run = [&](std::vector<float>& o) { MaterialAlpha(q, L(), g, o); for (float v : o) if (!(v >= 0 && v <= 1)) { CHECK(!"range"); break; } double s = 0; for (float v : o) s += v; return s / o.size(); };
        CHECK(run(a) > 0.999);
        for (int r = 0; r < RT_Count; ++r) { L().rules.clear(); L().AddRule(r); double c = run(a); L().rules[0].invert = true; double d = run(b); L().rules[0].invert = false; L().rules[0].amount = 0; double z = run(b); printf("  %-14s covers %.2f, inverted %.2f\n", RuleInfo(r).name, c, d); CHECK(z > 0.999 && std::string(RuleInfo(r).about).size() > 15); if (!RuleInfo(r).adjust) CHECK(std::fabs(c + d - 1) < 0.01); if (r < RT_Layer) CHECK(c > 0.02 && c < 0.98); }
        // valleys are low, peaks high; direction faces where it says
        auto mean = [&](const std::vector<float>& w) { double s = 0, k = 0; std::vector<float> m = g; for (size_t i = 0; i < g.size(); ++i) { double loc = 0; int c = 0, x = int(i % n), y = int(i / n); for (int dy = -8; dy <= 8; dy += 4) for (int dx = -8; dx <= 8; dx += 4) if (x + dx >= 0 && y + dy >= 0 && x + dx < n && y + dy < n) { loc += g[size_t(y + dy) * n + x + dx]; ++c; } s += (g[i] - loc / c) * w[i]; k += w[i]; } return s / k; };
        L().rules.clear(); L().AddRule(RT_Valleys); run(a); CHECK(mean(a) < -5); L().rules.clear(); L().AddRule(RT_Peaks); run(a); CHECK(mean(a) > 5);
        L().rules.clear(); L().AddRule(RT_Direction).p[0] = 0; run(a); { double gx = 0; for (int y = 1; y < n - 1; ++y) for (int x = 1; x < n - 1; ++x) gx += (g[size_t(y) * n + x + 1] - g[size_t(y) * n + x - 1]) * a[size_t(y) * n + x]; CHECK(gx < 0); }      // faces right = falls to the right
        // order and ops
        L().rules.clear(); L().AddRule(RT_Noise); L().AddRule(RT_Cracks).op = OP_Subtract; double sub1 = run(a); L().rules[1].op = OP_Lighten; double lig = run(a); L().rules[1].op = OP_Darken; double dar = run(a); L().rules[1].op = OP_Add; double add = run(a); CHECK(sub1 < lig && dar < lig && add >= lig - 1e-6); L().AddRule(RT_Dither); run(a); { bool two = true; for (float v : a) two = two && (v == 0 || v == 1); CHECK(two); } std::swap(L().rules[1], L().rules[2]); run(b); CHECK(a != b);
        // near a layer, and two layers that look at each other
        Layer& o = q.Add(LT_Material); const int other = o.id; o.content.assign(g.size(), 0.0f); o.content[size_t(64) * n + 64] = 1; L().rules.clear(); L().AddRule(RT_Layer).ref = other; run(a); CHECK(a[size_t(64) * n + 64] == 1 && a[size_t(64) * n + 66] > 0.3f && a[size_t(64) * n + 66] < 1 && a[size_t(64) * n + 70] == 0); q.Find(other)->p[0] = 1; q.Find(other)->AddRule(RT_Layer).ref = id; run(a); MaterialAlpha(q, *q.Find(other), g, b); L().rules[0].ref = id; run(a); CHECK(*std::max_element(a.begin(), a.end()) == 0);
        std::string e, f = SaveTerrain(q); Terrain r; CHECK(LoadTerrain(f, r, e) && SaveTerrain(r) == f && r.Find(other)->rules.size() == 1 && r.Find(id)->nextRule == L().nextRule); CHECK(!LoadTerrain("SuperTerrain 1\nterrain 0 0 0 1 64 5\nlayer 1 8 0 1 1 0 0 0 0 0 0 0\nrule 1 99 0 1 0 0 1 0 0 0 0\nend\n", r, e));
        Terrain old; CHECK(LoadTerrain("SuperTerrain 1\nterrain 0 0 0 1 64 5\nlayer 1 9 0 1 1 1 0 35 -8192 8192 0 0.3 1500 1\nend\n", old, e) && old.layers[0].p[CP_KeepOff] == 0 && old.layers[0].p[CP_ObjectGap] == 16 && !old.UsesObjects());
    }
    // ---- objects
    {
        auto box = [](double x0, double y0, double z0, double x1, double y1, double z1, const char* m) { char s[1200]; snprintf(s, sizeof s, "{\n guid \"{X}\"\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64 64 0 0\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64 64\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64\n}\n", x0, y0, z1, x0, y1, z1, x1, y1, z1, m, x0, y0, z0, x1, y0, z0, x1, y1, z0, m, x0, y0, z0, x0, y0, z1, x1, y0, z1, m, x0, y1, z0, x1, y1, z0, x1, y1, z1, m, x0, y0, z0, x0, y1, z0, x0, y1, z1, m, x1, y0, z0, x1, y0, z1, x1, y1, z1, m); return std::string(s); };
        std::string m = "iwmap 4\n// entity 0\n{\n\"classname\" \"worldspawn\"\n" + box(0, 0, 0, 512, 256, 128, "brick") + box(-5000, -5000, -64, 5000, 5000, 900, "clip") + box(900, 900, 0, 1000, 1000, 64, "sky") + "{\n mesh\n {\n  toolFlags;\n  dirt\n  lightmap_gray\n  2 2 16 8\n (\n v 0 0 0 t 0 0\n )\n }\n}\n}\n{\n\"classname\" \"trigger_use\"\n" + box(0, 900, 0, 50, 950, 50, "trigger") + "}\n{\n\"classname\" \"script_brushmodel\"\n" + box(-100, 0, 0, -50, 50, 10, "wood") + "}\n{\n\"classname\" \"misc_prefab\"\n\"model\" \"_prefabs/a.map\"\n\"origin\" \"1000 0 8\"\n\"angles\" \"0 90 0\"\n}\n";
        std::vector<Foot> f, p; std::vector<PrefabRef> r; BrushOutlines(m, f, &r); CHECK(f.size() == 2 && f[0].o.size() == 4 && f[0].z0 == 0 && f[0].z1 == 128 && r.size() == 1 && r[0].origin[0] == 1000); double area = 0; for (size_t i = 0; i < 4; ++i) { auto& a = f[0].o[i], & b = f[0].o[(i + 1) % 4]; area += (a.first * b.second - b.first * a.second) / 2; } CHECK(std::fabs(area - 512 * 256) < 1);
        PlaceOutlines({ f[0] }, r[0], p); { double x0 = 1e9, x1 = -1e9, y1 = -1e9; for (auto& a : p[0].o) { x0 = std::min(x0, a.first); x1 = std::max(x1, a.first); y1 = std::max(y1, a.second); } CHECK(std::fabs(x0 - 744) < 0.01 && std::fabs(x1 - 1000) < 0.01 && std::fabs(y1 - 512) < 0.01 && p[0].z0 == 8 && p[0].z1 == 136); }      // turned a quarter to the left
        BrushOutlines("{\n{\n( junk", f); BrushOutlines("}}}\n}\n{\n\"classname\"\n\"a\n", f); CHECK(f.size() == 2);
        double lo[3] = { 0, 0, 0 }, hi[3] = { 400, 400, 600 }; Foot a; CHECK(ModelOutline(lo, hi, 90, "p7_crate", a) && a.o.size() == 4); CHECK(ModelOutline(lo, hi, 30, "p7_street_lamp", a) && a.o.size() == 12 && a.o[0].first == 400); CHECK(ModelOutline(lo, hi, 0, "t7_tree_oak", a) && std::fabs(a.o[0].first - 240) < 0.01); hi[0] = hi[1] = 9000; CHECK(!ModelOutline(lo, hi, 0, "skybox", a));
        // clutter keeps its gap; a roof high above and a floor far below do not count
        Terrain q = NewTerrain(); Layer& l = q.Add(LT_Clutter); const int id = l.id; l.p[0] = 1; l.p[6] = 0; l.p[7] = 8000; l.AddModel("x", 0).p[MP_Spacing] = 100; std::vector<float> g; Evaluate(q, g); std::vector<Spot> s0, s1; Scatter(q, g, s0); Foot wall{ { { 0, 0 }, { 700, 700 }, { 600, 800 }, { -100, 100 } }, -20, 200 }, roof{ { { 1000, 1000 }, { 3000, 1000 }, { 3000, 3000 }, { 1000, 3000 } }, 400, 500 }, deep = roof; deep.z0 = -900; deep.z1 = -600; SetObjects({ wall, roof, deep }); Scatter(q, g, s1);
        auto gap = [&](const Spot& s) { double best = 1e9; bool in = true; for (size_t i = 0; i < 4; ++i) { auto& u = wall.o[i], & v = wall.o[(i + 1) % 4]; double dx = v.first - u.first, dy = v.second - u.second, t = std::max(0., std::min(1., ((s.pos[0] - u.first) * dx + (s.pos[1] - u.second) * dy) / (dx * dx + dy * dy))); best = std::min(best, std::hypot(u.first + dx * t - s.pos[0], u.second + dy * t - s.pos[1])); in = in && (s.pos[0] - u.first) * dy - (s.pos[1] - u.second) * dx <= 0; } return in ? -best : best; }; size_t want = 0; for (auto& s : s0) want += gap(s) >= 16; double closest = 1e9; for (auto& s : s1) closest = std::min(closest, gap(s)); printf("objects: %zu of %zu left, closest %.0f\n", s1.size(), s0.size(), closest); CHECK(std::abs(int(want) - int(s1.size())) <= 2 && s1.size() < s0.size() && closest > 15.8); q.Find(id)->p[CP_KeepOff] = 0; Scatter(q, g, s1); CHECK(s1.size() == s0.size() && !q.UsesObjects());
        Layer& d = q.Add(LT_Material); d.material = "dirt"; d.p[0] = 1; d.AddRule(RT_Object); std::vector<float> al; MaterialAlpha(q, d, g, al); auto at = [&](double x, double y) { return al[size_t(std::lround((y - q.origin[1]) / 64)) * q.N() + std::lround((x - q.origin[0]) / 64)]; }; CHECK(at(320, 384) == 1 && at(2000, 2000) == 0 && at(-1000, -1000) == 0 && at(128, 0) > 0.1f && at(128, 0) < 1 && q.UsesObjects());
        std::vector<Foot> many; for (int i = 0; i < 30000; ++i) { double x = (i % 200) * 40 - 4000, y = (i / 200) * 50 - 4000; many.push_back({ { { x, y }, { x + 30, y }, { x + 30, y + 30 }, { x, y + 30 } }, -5, 100 }); } SetObjects(many); q.Find(id)->p[CP_KeepOff] = 1; clock_t t0 = clock(); Scatter(q, g, s1); MaterialAlpha(q, *q.Find(d.id), g, al); printf("30000 objects: %.0f ms\n", (clock() - t0) * 1000.0 / CLOCKS_PER_SEC); SetObjects({});
    }
    // ---- biomes
    {
        Terrain q = NewTerrain(); q.Add(LT_Noise); const int hill = q.layers.back().id; const int rock = q.Add(LT_Material).id, grass = q.Add(LT_Clutter).id; q.Add(LT_Spline); const int road = q.layers.back().id; const int moss = q.Add(LT_Material).id; auto L = [&](int id) -> Layer& { return *q.Find(id); };
        L(rock).material = "rock"; L(rock).p[0] = 1; L(rock).AddRule(RT_Peaks); L(moss).material = "moss"; L(moss).p[0] = 1; L(moss).AddRule(RT_Layer).ref = rock; L(grass).p[0] = 0.5; L(grass).p[2] = 90; L(grass).follow = moss; L(grass).followMode = 2; L(grass).AddModel("g", 0); L(grass).content[7] = 1; L(road).followMode = 1; L(road).follow = rock; L(road).knots = { { 1000, 1000, 0 }, { 6000, 5000, 0 } };
        std::vector<float> g, a0, a1, z; Evaluate(q, g); std::vector<Spot> s0, s1; MaterialAlpha(q, L(moss), g, a0); Scatter(q, g, s0); const int b = MakeBiome(q, "Pines"); CHECK(b && q.layers.size() == 7); std::vector<float> g2; Evaluate(q, g2); CHECK(g == g2); MaterialAlpha(q, L(moss), g, a1); Scatter(q, g, s1); CHECK(a0 == a1 && s0.size() == s1.size() && s0.size() > 100);      // grouping changes nothing
        auto under = [&](int bio) { int i = q.IndexOf(bio), n = 0; for (auto& l : q.layers) n += l.group == bio; for (int k = 1; k <= n; ++k) if (q.layers[size_t(i - k)].group != bio) return false; return n > 0; }; CHECK(under(b) && L(rock).group == b && !L(road).group && MakeBiome(q, "again") == 0);
        CHECK(q.IndexOf(rock) < q.IndexOf(grass) && q.IndexOf(grass) < q.IndexOf(moss)); CHECK(MoveLayer(q, rock, 1) && under(b) && q.IndexOf(grass) < q.IndexOf(rock)); CHECK(MoveLayer(q, rock, -1) && !MoveLayer(q, rock, -1)); CHECK(MoveLayer(q, b, -1) && under(b) && q.IndexOf(road) > q.IndexOf(b)); while (MoveLayer(q, b, -1)) {} CHECK(q.IndexOf(rock) == 0 && under(b) && q.layers.size() == 7); while (MoveLayer(q, b, 1)) {} CHECK(q.layers.back().id == b && !MoveLayer(q, q.layers[0].id, -1));
        // a file and back, into another terrain: links follow, nothing painted comes along
        int lost = -1; std::string f = SaveBiome(BiomeOf(q, b, &lost), "dirt_ground"), ground, e; CHECK(lost == 0 && f.size() < 6000); Terrain file; CHECK(LoadBiome(f, file, ground, e) && ground == "dirt_ground" && file.layers.size() == 4); CHECK(SaveBiome(file, ground) == f); CHECK(!LoadBiome("SuperTerrainBiome 1\n---\n" + SaveTerrain(q), file, ground, e) && !LoadBiome(f.substr(0, f.size() / 2), file, ground, e) && !LoadBiome("x", file, ground, e)); CHECK(LoadBiome(f, file, ground, e));
        Terrain w = NewTerrain(); w.tiles = 8; w.layers[0].content.assign(size_t(w.N()) * w.N(), 0.0f); w.Add(LT_Noise); for (int i = 0; i < 9; ++i) ++w.nextId; const int nb = AddBiome(w, file, 1); CHECK(nb && w.layers.size() == 6 && w.layers[0].id == 1 && w.layers.back().type == LT_Noise); int wr = 0, wm = 0, wg = 0; for (auto& l : w.layers) { if (l.material == "rock") wr = l.id; if (l.material == "moss") wm = l.id; if (l.type == LT_Clutter) wg = l.id; CHECK(l.type == LT_Noise || l.content.size() == size_t(w.N()) * w.N()); } CHECK(w.Find(wm)->rules[0].ref == wr && w.Find(wg)->follow == wm && w.Find(wg)->models.size() == 1 && w.Find(wr)->group == nb);
        // it shows only where its zone is painted, and the layers inside follow
        std::vector<float> wh; Evaluate(w, wh); MaterialAlpha(w, *w.Find(wr), wh, a0); Scatter(w, wh, s0); CHECK(*std::max_element(a0.begin(), a0.end()) == 0 && s0.empty()); const int n = w.N(); for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) w.Find(nb)->content[size_t(y) * n + x] = float(std::max(0., std::min(1., (n / 2 - x) / 6. + 0.5))); MaterialAlpha(w, *w.Find(nb), wh, z); CHECK(z[size_t(30) * n + 2] == 1 && z[size_t(30) * n + n - 2] == 0); { bool rough = false; for (int y = 1; y < n; ++y) rough = rough || std::fabs(z[size_t(y) * n + n / 2] - z[n / 2]) > 0.2; CHECK(rough); } Scatter(w, wh, s0); size_t right = 0; for (auto& s : s0) right += s.pos[0] - w.origin[0] > w.Size() * 0.65; CHECK(s0.size() > 20 && right == 0); w.Find(nb)->p[BP_Clutter] = 0.3; Scatter(w, wh, s1); CHECK(s1.size() < s0.size() * 0.6); w.Find(nb)->p[BP_Clutter] = 1;
        // a second biome on top takes over where it is painted; switching one off takes its layers along
        const int nb2 = AddBiome(w, file, nb); w.Find(nb2)->p[BP_Cover] = 1; MaterialAlpha(w, *w.Find(nb), wh, z); CHECK(*std::max_element(z.begin(), z.end()) == 0); w.Find(nb2)->on = false; MaterialAlpha(w, *w.Find(nb), wh, z); CHECK(z[size_t(30) * n + 2] == 1); for (auto& l : w.layers) if (l.group == nb2) CHECK(!w.Shows(l)); Scatter(w, wh, s1); CHECK(s1.size() == s0.size());
        // updating from a changed file keeps the painting and the models that did not change
        file.Find(rock)->p[0] = 0.25; Layer& extra = file.Add(LT_Material); extra.group = b; extra.material = "new"; Tidy(file); CHECK(UpdateBiome(w, nb, file)); CHECK(w.Find(wr) && w.Find(wr)->p[0] == 0.25 && w.Find(nb)->content[size_t(30) * n + 2] == 1 && w.Find(wm)->rules[0].ref == wr); { int m = 0; for (auto& l : w.layers) m += l.group == nb; CHECK(m == 4); } Scatter(w, wh, s1); size_t same = 0; std::set<std::string> was; for (auto& s : s0) was.insert(SpotText(s, "g")); for (auto& s : s1) same += was.count(SpotText(s, "g")); printf("biome update: %zu of %zu models unchanged\n", same, s0.size()); CHECK(same == s0.size()); CHECK(!UpdateBiome(w, wr, file));
        std::string all = SaveTerrain(w); Terrain back; CHECK(LoadTerrain(all, back, e) && SaveTerrain(back) == all); RemoveLayer(w, nb2); RemoveLayer(w, nb); CHECK(w.layers.size() == 2); w.Find(1)->group = 77; Tidy(w); CHECK(w.Find(1)->group == 0); (void)hill;
        BiomeOf(q, b, &lost); L(moss).rules[0].ref = road; BiomeOf(q, b, &lost); CHECK(lost == 1);
    }
    // ---- rules graph
    {
        Terrain t = NewTerrain(); t.tiles = 4; Layer& hills = t.Add(LT_Noise); (void)hills; Layer& m = t.Add(LT_Material); m.material = "rock"; m.p[0] = 1; const int mid = m.id;
        std::vector<float> h; Evaluate(t, h); const size_t cnt = h.size(); std::string why;
        Graph g = StarterGraph(false); CHECK(g.Used() && g.nodes.size() == 5);
        // kinds, loops and sockets
        const int a = g.nodes[0].id, mul = g.nodes[2].id, out = g.nodes[4].id; CHECK(!Connect(g, mul, a, 0, &why));           // Slope has no inputs
        CHECK(!Connect(g, out, mul, 0, &why) && why.find("output") != std::string::npos);
        GNode& inv = AddNode(g, NT_Invert, 0, 0); const int iv = inv.id; CHECK(Connect(g, mul, iv, 0)); CHECK(!Connect(g, iv, mul, 1, &why) && why.find("loop") != std::string::npos); CHECK(!Connect(g, iv, iv, 0, &why));
        RemoveNode(g, iv); for (auto& n : g.nodes) for (int i : n.in) CHECK(i != iv);
        // it takes the place of the rules list, scaled by Auto cover
        std::vector<float> before, after; t.Find(mid)->AddRule(RT_Height); MaterialAlpha(t, *t.Find(mid), h, before);
        t.Find(mid)->alphaGraph = g; MaterialAlpha(t, *t.Find(mid), h, after); CHECK(before != after && after.size() == cnt);
        NodeField f; std::unordered_map<int, NodeField> all; CHECK(EvalGraph(t, *t.Find(mid), g, h, f, &all) && all.size() == g.nodes.size() && f.kind == NK_Mask);
        for (size_t i = 0; i < cnt; ++i) CHECK(std::fabs(after[i] - f.v[i]) < 1e-5f);
        t.Find(mid)->p[0] = 0.5; MaterialAlpha(t, *t.Find(mid), h, after); CHECK(std::fabs(after[cnt / 2] - f.v[cnt / 2] * 0.5f) < 1e-5f); t.Find(mid)->p[0] = 1;
        t.Find(mid)->alphaGraph.on = false; MaterialAlpha(t, *t.Find(mid), h, after); CHECK(after == before); t.Find(mid)->alphaGraph.on = true;
        // a graph with nothing reaching its output is not used
        Graph empty; AddNode(empty, NT_AlphaOut, 0, 0); CHECK(!empty.Used());
        // every node type works out, in range, without inputs
        for (int ty = 0; ty < NT_Count; ++ty) { Graph one; GNode& n = AddNode(one, ty, 0, 0); n.ref = mid; std::unordered_map<int, NodeField> fx; EvalGraph(t, *t.Find(mid), one, h, f, &fx); const NodeField& r = fx[n.id]; CHECK(r.v.size() == cnt * (r.kind == NK_Color ? 3 : 1)); bool ok = true; for (float v : r.v) ok = ok && v >= 0 && v <= 1.0001f; if (!ok) printf("  node %s out of range\n", NodeInfo(ty).name); CHECK(ok); CHECK(NodeInfo(ty).name && NodeInfo(ty).group && NodeInfo(ty).about); }
        // maths
        { Graph q; const int c1 = AddNode(q, NT_Constant, 0, 0).id, c2 = AddNode(q, NT_Constant, 0, 0).id, sub = AddNode(q, NT_Subtract, 0, 0).id, o = AddNode(q, NT_AlphaOut, 0, 0).id; q.Find(c1)->p[0] = 0.75; q.Find(c2)->p[0] = 0.25; Connect(q, c1, sub, 0); Connect(q, c2, sub, 1); Connect(q, sub, o, 0);
          CHECK(EvalGraph(t, m, q, h, f) && std::fabs(f.v[7] - 0.5f) < 1e-6f); q.Find(sub)->invert = true; EvalGraph(t, m, q, h, f); CHECK(std::fabs(f.v[7] - 0.5f) < 1e-6f); q.Find(c1)->p[0] = 1; EvalGraph(t, m, q, h, f); CHECK(std::fabs(f.v[7] - 0.25f) < 1e-6f);
          const int lv = AddNode(q, NT_Levels, 0, 0).id; q.Find(lv)->p[0] = 0.2; q.Find(lv)->p[1] = 0.3; Connect(q, sub, lv, 0); Connect(q, lv, o, 0); EvalGraph(t, m, q, h, f); CHECK(std::fabs(f.v[7] - 0.5f) < 1e-6f); }
        // colour: grey mask into a colour input, and on into the blend patch's vertex colour
        { Graph c = StarterGraph(true); CHECK(c.Used()); t.Find(mid)->colorGraph = c; std::vector<float> rgb; CHECK(MaterialColor(t, *t.Find(mid), h, rgb) && rgb.size() == cnt * 3);
          Graph w; const int col = AddNode(w, NT_Color, 0, 0).id, o = AddNode(w, NT_ColorOut, 0, 0).id; w.Find(col)->p[0] = 1; w.Find(col)->p[1] = 0.5; w.Find(col)->p[2] = 0; Connect(w, col, o, 0); t.Find(mid)->colorGraph = w;
          CHECK(MaterialColor(t, *t.Find(mid), h, rgb) && std::fabs(rgb[3] - 1) < 1e-6f && std::fabs(rgb[4] - 0.5f) < 1e-6f && rgb[5] == 0);
          w.Find(o)->p[0] = 0.5; t.Find(mid)->colorGraph = w; MaterialColor(t, *t.Find(mid), h, rgb); CHECK(std::fabs(rgb[5] - 0.5f) < 1e-6f);
          Blend bl; bl.material = "rock"; bl.sort = "x"; bl.alpha.assign(cnt, 1.0f); bl.rgb = rgb; PatchTemplate pt; CHECK(LearnPatch(Sample(true, " c 255 255 255 128"), "", pt, err));
          const std::string txt = TileText(t, h, 1, 1, pt, "rock", false, "{G}", &bl); CHECK(txt.find(" c 255 191 128 255 ") != std::string::npos && txt.find(" c 255 255 255 ") == std::string::npos);
          bl.rgb.clear(); CHECK(TileText(t, h, 1, 1, pt, "rock", false, "{G}", &bl).find(" c 255 255 255 255 ") != std::string::npos);
          Layer clutter; clutter.type = LT_Clutter; clutter.colorGraph = w; CHECK(!MaterialColor(t, clutter, h, rgb)); }
        // saved with the map, and read back the same
        { std::string e, txt = SaveTerrain(t); Terrain r; CHECK(LoadTerrain(txt, r, e) && SaveTerrain(r) == txt); CHECK(r.Find(mid)->alphaGraph.nodes.size() == g.nodes.size() && r.Find(mid)->colorGraph.Used() && r.Find(mid)->alphaGraph.nextId == g.nextId);
          std::vector<float> back; MaterialAlpha(r, *r.Find(mid), h, back); MaterialAlpha(t, *t.Find(mid), h, after); CHECK(back == after);
          std::string bad = txt; bad.replace(bad.find("node "), 5, "node 99 "); CHECK(!LoadTerrain(bad, r, e) || r.Find(mid)->alphaGraph.nodes.size() == g.nodes.size());
          CHECK(!LoadTerrain("SuperTerrain 1\nterrain 0 0 0 1 64 5\nlayer 1 8 0 1 1 0 0 0 0 0 0 0\nnode 1 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\nend\n", r, e));
          CHECK(!LoadTerrain("SuperTerrain 1\nterrain 0 0 0 1 64 5\nlayer 1 8 0 1 1 0 0 0 0 0 0 0\ngraph a 1 3\nnode 1 999 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\nend\n", r, e));
          CHECK(LoadTerrain("SuperTerrain 1\nterrain 0 0 0 1 64 5\nlayer 1 8 0 1 1 0 0 0 0 0 0 0\ngraph a 1 3\nnode 1 33 0 0 0 0 7 0 0 0 0 0 0 0 0 0 0\nend\n", r, e) && r.layers[0].alphaGraph.nodes[0].in[0] == 0); }
        // a biome keeps a graph that looks at another of its layers
        { Terrain q = NewTerrain(); Layer& x = q.Add(LT_Material); x.material = "a"; x.p[0] = 1; const int xid = x.id; Layer& y = q.Add(LT_Material); y.material = "b"; y.p[0] = 1; const int yid = y.id;
          Graph gg; const int near = AddNode(gg, NT_NearLayer, 0, 0).id, o = AddNode(gg, NT_AlphaOut, 0, 0).id; gg.Find(near)->ref = xid; Connect(gg, near, o, 0); q.Find(yid)->alphaGraph = gg;
          const int b = MakeBiome(q, "B"); int lost = -1; Terrain file = BiomeOf(q, b, &lost); CHECK(lost == 0); const Layer* fy = nullptr; const Layer* fx = nullptr; for (auto& l : file.layers) { if (l.material == "b") fy = &l; if (l.material == "a") fx = &l; }
          CHECK(fy && fx && fy->alphaGraph.nodes.size() == 2 && fy->alphaGraph.Find(near)->ref == fx->id); }
    }
    // the ground's own vertex colour for Blakintosh Shaders: solid, no sort, channels from the layers
    { Terrain q = NewTerrain(); q.tiles = 2; q.layers.clear(); q.Add(LT_Peaks); std::vector<float> g; Evaluate(q, g); PatchTemplate a2 = a;
      Blend l1, l2, l3; l1.material = "x"; l2.material = "y"; l3.material = "z"; l1.alpha.assign(g.size(), 0); l2.alpha = l1.alpha; l3.alpha = l1.alpha; l1.alpha[0] = 1; l2.alpha[1] = 0.5f; for (auto* b : { &l1, &l2, &l3 }) b->alpha[2] = 1;
      Blend gc = BlakGround(q, { &l1, &l2, &l3 }); CHECK(gc.ground && gc.rgb.size() == g.size() * 3 && gc.rgb[0] == 0 && gc.rgb[1] == 1 && std::fabs(gc.rgb[4] - 0.5f) < 1e-6 && gc.rgb[6] > 0 && gc.rgb[7] == 0 && gc.rgb[8] == 0 && gc.rgb[9] == 1);
      std::string text, e2; CHECK(BuildMapText(q, g, a2, "st_blak_t", false, 7, text, e2, nullptr, &gc)); std::vector<Found> f; ReadPatches(text, f); CHECK(f.size() == 4);
      PatchTemplate o; CHECK(LearnPatch(text, f[0].guid, o, e2) && o.hasColor && o.sort.empty() && o.material == "st_blak_t" && text.find("nonColliding") == std::string::npos && text.find("decalLayerSort") == std::string::npos);
      CHECK(text.find(" c 1 0 0 255 t") != std::string::npos && text.find(" c 0 255 255 255 t") != std::string::npos); }
    // clip brushes for clutter: a box around the model's middle, sized with it, faces outwards; old project files still load
    { Spot sp; sp.pos[0] = 100.4; sp.pos[1] = -50; sp.pos[2] = 12; sp.scale = 1.5; CHECK(ClipText(sp, 0, 100, kClipMaterial, "").empty() && ClipText(sp, 32, 100, "bad name", "").empty());
      const std::string c = ClipText(sp, 32, 100, kClipMaterial, "{11111111-2222-4333-8444-555555555555}"); CHECK(c.find("guid \"{11111111") != std::string::npos && c.find(" clip 64 64 0 0 0 0 lightmap_gray") != std::string::npos);
      std::vector<Foot> f; BrushOutlines("{\n\"classname\" \"worldspawn\"\n" + c + "}\n", f); CHECK(f.empty());      // a tool brush: clutter does not keep off it
      std::string solid = c; for (size_t at; (at = solid.find(" clip ")) != std::string::npos;) solid.replace(at, 6, " rock ");
      BrushOutlines("{\n\"classname\" \"worldspawn\"\n" + solid + "}\n", f); CHECK(f.size() == 1);
      if (f.size() == 1) { double lo[2] = { 1e9, 1e9 }, hi[2] = { -1e9, -1e9 }; for (auto& p : f[0].o) { lo[0] = std::min(lo[0], p.first); hi[0] = std::max(hi[0], p.first); lo[1] = std::min(lo[1], p.second); hi[1] = std::max(hi[1], p.second); }
        CHECK(std::fabs(hi[0] - lo[0] - 48) < 0.01 && std::fabs(hi[1] - lo[1] - 48) < 0.01 && std::fabs((lo[0] + hi[0]) / 2 - 100) < 1 && std::fabs(f[0].z1 - 162) < 0.01 && f[0].z0 < 12 - 15); }
      Terrain q = NewTerrain(); Layer& cl = q.Add(LT_Clutter); Model& m = cl.AddModel("t7_tree", 20, 140.2); CHECK(m.p[MP_ClipHeight] == 141 && m.p[MP_ClipWidth] == 0); m.p[MP_ClipWidth] = 40;
      std::string txt = SaveTerrain(q), e; Terrain r; CHECK(LoadTerrain(txt, r, e) && SaveTerrain(r) == txt && r.layers.back().models[0].p[MP_ClipWidth] == 40);
      const size_t at = txt.find("model "); const size_t end = txt.find('\n', at); std::string line = txt.substr(at, end - at); std::istringstream w(line); std::vector<std::string> tk; std::string x; while (w >> x) tk.push_back(x);
      std::string old = "model"; for (size_t i = 1; i + size_t(kModelParams - 9) < tk.size(); ++i) old += " " + tk[i]; old += " " + tk.back(); std::string oldTxt = txt; oldTxt.replace(at, end - at, old);      // 10 numbers, as 0.10 wrote them
      CHECK(LoadTerrain(oldTxt, r, e) && r.layers.back().models[0].p[MP_ClipWidth] == 0 && r.layers.back().models[0].p[MP_ClipHeight] == 128 && r.layers.back().models[0].p[MP_Bake] == 1 && r.layers.back().models[0].name == "t7_tree"); }
    { CHECK(st::TessCollisionVerts(256, 512, 8) == 1081600 && st::FitTessSpacing(256, 512, 8) == 20 && st::TessCollisionVerts(256, 512, 20) <= st::kCollisionBudget && st::TessCollisionVerts(256, 512, 19) > st::kCollisionBudget);
      CHECK(st::FitTessSpacing(4, 512, 8) == 8 && st::FitTessSpacing(256, 512, 40) == 40 && st::FitTessSpacing(256, 512, 2.5) == 20 && st::TessCollisionVerts(0, 512, 8) == 0); }
    {   // reflection probes: boxes cover every terrain point with room above; text round-trips
        Terrain t = NewTerrain(); t.tiles = 16; t.spacing = 64; t.origin[0] = -4096; t.origin[1] = -4096; t.origin[2] = 100; t.Add(LT_Noise); std::vector<float> h; Evaluate(t, h);
        std::vector<Probe> ps = ProbeLayout(t, h, 2048, 1024); CHECK(ps.size() == 16);
        const int N = t.N(); bool covered = true, inside = true;
        for (int y = 0; y < N; y += 3) for (int x = 0; x < N; x += 3) { double q[3] = { t.origin[0] + x * t.spacing, t.origin[1] + y * t.spacing, t.origin[2] + h[size_t(y) * N + x] }; bool any = false; for (auto& p : ps) { double up[3] = { q[0], q[1], q[2] + 900 }; any = any || (InProbe(p, q) && InProbe(p, up)); } covered = covered && any; }
        for (auto& p : ps) inside = inside && InProbe(p, p.origin) && p.blend[0] >= 16 && p.hi[0] - p.lo[0] > 2048;
        CHECK(covered && inside);
        Probe back; std::string res; CHECK(ProbeFromText("{\nguid \"{X}\"\n" + ProbeText(ps[5], "2x").substr(2), back, &res) && SameProbe(back, ps[5]) && res == "2x" && !SameProbe(back, ps[6]));
        CHECK(ProbeLayout(t, h, 100000, 512).size() == 1 && ProbeLayout(t, h, 512, 512).size() == 256 && ProbeLayout(t, std::vector<float>(), 2048, 512).empty());
        CHECK(!ProbeFromText("{\n\"classname\" \"misc_model\"\n}\n", back));
        Spot sp; sp.scale = 1; CHECK(SpotText(sp, "m").find("\"static\" \"1\"") != std::string::npos && SpotText(sp, "m", false).find("\"static\" \"0\"") != std::string::npos);
        CHECK(ModelDef(MP_Bake).def == 1 && ModelDef(MP_Bake).whole);
    }
    {   // FX layers: sparse defaults, fx entities, kept apart from models only among themselves, saved and loaded, part of a biome
        Terrain t = NewTerrain(); t.tiles = 8; Layer& fx = t.Add(LT_FX); CHECK(Type(LT_FX).p[7].def == 48 && Scatters(LT_FX) && Paints(LT_FX) && !Scatters(LT_Material));
        Model& d = fx.AddModel("dirt/fx_dust_ambient", 40); CHECK(d.p[MP_Spacing] == 1024 && d.p[MP_Delay] == 2000 && d.p[MP_Bake] == 0 && d.p[MP_ClipWidth] == 0);
        const int fid = fx.id; t.Find(fid)->p[0] = 1; t.Find(fid)->p[5] = 0;      // auto cover everywhere
        Layer& cl = t.Add(LT_Clutter); cl.p[0] = 1; Model& tree = cl.AddModel("t7_tree", 60); tree.p[MP_Room] = 1000; const int cid = cl.id;
        std::vector<float> h; Evaluate(t, h); std::vector<Spot> sp; Scatter(t, h, sp);
        size_t nfx = 0, nm = 0; for (auto& s : sp) (s.layer == fid ? nfx : nm)++;
        printf("  fx scatter: %zu fx, %zu models on an 8x8 terrain\n", nfx, nm); CHECK(nfx > 0 && nfx <= 48 && nm > 0);
        for (auto& s : sp) if (s.layer == fid) { const std::string e = FxText(s, *t.Find(fid)->FindModel(s.model)); CHECK(e.find("\"classname\" \"fx\"") != std::string::npos && e.find("\"fxdef\" \"dirt/fx_dust_ambient\"") != std::string::npos && e.find("\"delay\" \"") != std::string::npos && e.find("timescale") == std::string::npos); break; }
        Model m2 = *t.Find(fid)->FindModel(d.id); m2.p[MP_TimeScale] = 2; m2.p[MP_Outdoor] = 1; m2.p[MP_Delay] = 0; Spot s0; CHECK(FxText(s0, m2).find("\"timescale\" \"2\"") != std::string::npos && FxText(s0, m2).find("\"outdoor\" \"1\"") != std::string::npos && FxText(s0, m2).find("\"delay\" \"0\"") != std::string::npos);
        std::string txt = SaveTerrain(t), e; Terrain r; CHECK(LoadTerrain(txt, r, e) && SaveTerrain(r) == txt && r.Find(fid) && r.Find(fid)->type == LT_FX && r.Find(fid)->models[0].p[MP_Delay] == 2000);
        (void)cid;
        const int b = MakeBiome(t, "Dusty"); CHECK(b && t.Find(fid)->group == b);
    }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails); return fails != 0;
}
