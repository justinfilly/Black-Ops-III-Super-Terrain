// The rules graph canvas without Windows: hit testing, dragging, linking, and a drawing written to a PNG to look at.
#include "../st_graph.h"
#include "../st_material.h"
#include <cmath>
#include <cstdio>
#include <fstream>
using namespace st;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

// a plain rasterizer: enough to see where things land
struct Raster : stg::Painter
{
    int w, h; std::vector<uint32_t> px; int texts = 0, pictures = 0, curves = 0;
    Raster(int w_, int h_) : w(w_), h(h_), px(size_t(w_) * h_) {}
    void Put(int x, int y, uint32_t c)
    {
        if (x < 0 || y < 0 || x >= w || y >= h) return; uint32_t& d = px[size_t(y) * w + x]; const uint32_t a = c >> 24;
        auto mix = [&](int s) { return (((c >> s) & 255) * a + ((d >> s) & 255) * (255 - a)) / 255; };
        d = 0xFF000000u | mix(16) << 16 | mix(8) << 8 | mix(0);
    }
    void Clear(uint32_t c) override { std::fill(px.begin(), px.end(), c); }
    void Fill(double x, double y, double ww, double hh, double, uint32_t c) override { for (int j = int(y); j < int(y + hh); ++j) for (int i = int(x); i < int(x + ww); ++i) Put(i, j, c); }
    void Stroke(double x, double y, double ww, double hh, double, double, uint32_t c) override { Line(x, y, x + ww, y, 1, c); Line(x, y + hh, x + ww, y + hh, 1, c); Line(x, y, x, y + hh, 1, c); Line(x + ww, y, x + ww, y + hh, 1, c); }
    void Line(double x0, double y0, double x1, double y1, double, uint32_t c) override { const int n = int(std::max(std::fabs(x1 - x0), std::fabs(y1 - y0))) + 1; for (int k = 0; k <= n; ++k) Put(int(x0 + (x1 - x0) * k / n), int(y0 + (y1 - y0) * k / n), c); }
    void Curve(double x0, double y0, double x1, double y1, double wd, uint32_t c) override
    {
        ++curves; const double d = std::max(40.0, std::fabs(x1 - x0) * 0.5); double px_ = x0, py_ = y0;
        for (int k = 1; k <= 40; ++k) { const double t = k / 40.0, u = 1 - t; const double x = u * u * u * x0 + 3 * u * u * t * (x0 + d) + 3 * u * t * t * (x1 - d) + t * t * t * x1, y = u * u * u * y0 + 3 * u * u * t * y0 + 3 * u * t * t * y1 + t * t * t * y1; Line(px_, py_, x, y, wd, c); Line(px_, py_ + 1, x, y + 1, wd, c); px_ = x; py_ = y; }
    }
    void Dot(double cx, double cy, double r, uint32_t f, uint32_t ring) override { for (int j = int(cy - r - 1); j <= int(cy + r + 1); ++j) for (int i = int(cx - r - 1); i <= int(cx + r + 1); ++i) { const double d = std::hypot(i - cx, j - cy); if (d <= r - 1) Put(i, j, f); else if (d <= r + 0.5) Put(i, j, ring); } }
    void Text(double x, double y, const std::string& t, double size, bool, uint32_t c, double maxW) override
    {
        ++texts; double cx = x; for (char ch : t) { const double cw = size * 0.55; if (cx + cw > x + maxW) break; if (ch != ' ') Fill(cx + 1, y + size * 0.25, cw - 2, size * 0.7, 0, (c & 0x00FFFFFF) | 0x90000000u); cx += cw; }
    }
    void Picture(double x, double y, double ww, double hh, const uint32_t* p, int pw, int ph) override
    {
        ++pictures; for (int j = 0; j < int(hh); ++j) for (int i = 0; i < int(ww); ++i) Put(int(x) + i, int(y) + j, p[size_t(std::min(ph - 1, j * ph / int(hh))) * pw + std::min(pw - 1, i * pw / int(ww))]);
    }
};

int main(int argc, char** argv)
{
    Terrain t = NewTerrain(); t.tiles = 6; t.Add(LT_Noise); Layer& m = t.Add(LT_Material); m.material = "rock"; m.p[0] = 1;
    std::vector<float> h; Evaluate(t, h);
    Graph g = StarterGraph(false); stg::Canvas c; c.Arrange(g); c.Frame(g, 900, 520);
    // where things are
    const GNode& slope = g.nodes[0]; double ox, oy; c.OutPos(slope, ox, oy);
    CHECK(c.HitTest(g, ox, oy).part == stg::P_Out && c.HitTest(g, ox, oy).node == slope.id);
    CHECK(c.HitTest(g, c.SX(slope.x) + 30, c.SY(slope.y) + 6).part == stg::P_Header);
    CHECK(c.HitTest(g, c.SX(slope.x) + 60, c.SY(slope.y) + 100 * c.zoom).part == stg::P_Body);
    CHECK(c.HitTest(g, 2, 2).part == stg::P_None);
    // every node is in view after Frame
    for (auto& n : g.nodes) CHECK(c.SX(n.x) >= 0 && c.SX(n.x + stg::Canvas::kW) <= 900 && c.SY(n.y) >= 0 && c.SY(n.y + stg::Canvas::Height(n)) <= 520);
    // drag a node
    const int sid = slope.id; const double before = g.Find(sid)->x; c.Press(g, c.SX(g.Find(sid)->x) + 30, c.SY(g.Find(sid)->y) + 6, 0); c.Move(g, c.lastX + 50, c.lastY); CHECK(!c.Release(g, c.lastX, c.lastY)); CHECK(std::fabs(g.Find(sid)->x - (before + 50 / c.zoom)) < 1e-6);
    CHECK(g.nodes.back().id == sid && c.selected == sid);
    c.Arrange(g); c.Frame(g, 900, 520);
    // pick a link up from an input and drop it on nothing: it is gone
    const GNode* mul = nullptr; for (auto& n : g.nodes) if (n.type == NT_Multiply) mul = &n; const int mid = mul->id; double ix, iy; c.InPos(*mul, 0, ix, iy);
    CHECK(c.Press(g, ix, iy, 0)); CHECK(g.Find(mid)->in[0] == 0 && c.drag == stg::Canvas::D_Link); c.Move(g, 5, 5); CHECK(!c.Release(g, 5, 5)); CHECK(g.Find(mid)->in[0] == 0);
    // link it again: output to input
    c.OutPos(*g.Find(sid), ox, oy); c.InPos(*g.Find(mid), 0, ix, iy); c.Press(g, ox, oy, 0); c.Move(g, ix, iy); CHECK(c.Release(g, ix, iy)); CHECK(g.Find(mid)->in[0] == sid);
    // dropped on a node's body: its first free input
    GNode& inv = AddNode(g, NT_Invert, 0, 0); const int iid = inv.id; c.Arrange(g); c.Frame(g, 900, 520); c.OutPos(*g.Find(sid), ox, oy);
    c.Press(g, ox, oy, 0); const double bx = c.SX(g.Find(iid)->x) + 50, by = c.SY(g.Find(iid)->y) + 90 * c.zoom; c.Move(g, bx, by); CHECK(c.Release(g, bx, by) && g.Find(iid)->in[0] == sid);
    // a loop is refused with a reason
    GNode* out = nullptr; for (auto& n : g.nodes) if (n.type == NT_AlphaOut) out = &n; (void)out;
    const GNode* lv = nullptr; for (auto& n : g.nodes) if (n.type == NT_Levels) lv = &n; c.OutPos(*lv, ox, oy); c.InPos(*g.Find(mid), 1, ix, iy); c.Press(g, ox, oy, 0); c.Move(g, ix, iy); CHECK(!c.Release(g, ix, iy) && c.message.find("loop") != std::string::npos);
    // panning and zooming about the cursor
    const double px0 = c.panX; c.Press(g, 3, 300, 2); c.Move(g, 43, 300); c.Release(g, 43, 300); CHECK(std::fabs(c.panX - px0 - 40) < 1e-9);
    const double gx = c.GX(450), gy = c.GY(260); c.Wheel(450, 260, 2); CHECK(std::fabs(c.GX(450) - gx) < 1e-9 && std::fabs(c.GY(260) - gy) < 1e-9 && c.zoom > 0.3);
    for (int k = 0; k < 50; ++k) c.Wheel(1, 1, -1); CHECK(c.zoom >= 0.3 - 1e-12);
    // palette
    auto pa = stg::Palette(false), pc = stg::Palette(true); bool alphaOut = false, colorOut = false; for (auto& gr : pa) for (int ty : gr.second) { alphaOut |= ty == NT_AlphaOut; colorOut |= ty == NT_ColorOut; } CHECK(alphaOut && !colorOut);
    CHECK(pc.front().first == "Color"); alphaOut = colorOut = false; for (auto& gr : pc) for (int ty : gr.second) { alphaOut |= ty == NT_AlphaOut; colorOut |= ty == NT_ColorOut; } CHECK(!alphaOut && colorOut);
    // draw it, with previews
    c.Arrange(g); c.Frame(g, 900, 520);
    std::unordered_map<int, NodeField> all; NodeField f; CHECK(EvalGraph(t, m, g, h, f, &all)); std::unordered_map<int, stg::Thumb> th; for (auto& a : all) th[a.first] = stg::MakeThumb(a.second, t.N(), 64);
    for (auto& a : th) CHECK(a.second.w == 64 && a.second.px.size() == 64 * 64);
    Raster r(900, 520); c.Draw(r, g, 900, 520, th, "Rock: Material Alpha Rules"); CHECK(r.pictures == (int)g.nodes.size() && r.curves >= 4 && r.texts > 10);
    Graph cg = StarterGraph(true); stg::Canvas cc; cc.Arrange(cg); cc.Frame(cg, 900, 360); all.clear(); EvalGraph(t, m, cg, h, f, &all); std::unordered_map<int, stg::Thumb> th2; for (auto& a : all) th2[a.first] = stg::MakeThumb(a.second, t.N(), 64);
    Raster r2(900, 360); cc.Draw(r2, cg, 900, 360, th2, "Rock: Material Color Rules");
    if (argc > 1) { std::ofstream(argv[1], std::ios::binary) << stm::EncodePngRGBA8(r.px.data(), r.w, r.h); std::ofstream(std::string(argv[1]) + ".color.png", std::ios::binary) << stm::EncodePngRGBA8(r2.px.data(), r2.w, r2.h); }
    // empty graph still draws
    Graph e; Raster r3(300, 200); c.Draw(r3, e, 300, 200, {}, ""); CHECK(r3.texts == 1);
    printf(fails ? "graph: %d FAILED\n" : "graph: all passed\n", fails); return fails ? 1 : 0;
}
