#include "st_graph.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <cstring>

namespace stg
{
namespace
{
    uint32_t GroupColour(const char* g)
    {
        const std::string s = g ? g : "";
        if (s == "Terrain") return 0xFFB8732Au;
        if (s == "Patterns") return 0xFF2C8A88u;
        if (s == "Nearby") return 0xFF7357BBu;
        if (s == "Adjust") return 0xFF3A6CAAu;
        if (s == "Math") return 0xFF4C8A3Au;
        if (s == "Color") return 0xFFA9447Au;
        return 0xFFC09A26u;      // Output
    }
    uint32_t KindColour(int kind) { return kind == st::NK_Color ? 0xFFE3A23Cu : 0xFFC8CCD2u; }
    int Rows(const st::GNode& n) { return std::max(1, st::NodeInfo(n.type).inputs); }
    double Clamp(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
}

    Thumb MakeThumb(const st::NodeField& f, int n, int side)
    {
        Thumb t; if (n < 2 || side < 1) return t;
        const size_t count = size_t(n) * n; const bool colour = f.kind == st::NK_Color && f.v.size() == count * 3, mask = f.kind != st::NK_Color && f.v.size() == count;
        if (!colour && !mask) return t;
        t.w = t.h = side; t.px.resize(size_t(side) * side);
        for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x)
        {
            const int gx = std::min(n - 1, int((x + 0.5) * n / side)), gy = std::min(n - 1, int((side - 1 - y + 0.5) * n / side));      // top of the picture is the top of the top view
            const size_t i = size_t(gy) * n + gx; uint32_t r, g, b;
            if (colour) { r = uint32_t(Clamp(f.v[i * 3], 0, 1) * 255 + 0.5); g = uint32_t(Clamp(f.v[i * 3 + 1], 0, 1) * 255 + 0.5); b = uint32_t(Clamp(f.v[i * 3 + 2], 0, 1) * 255 + 0.5); }
            else r = g = b = uint32_t(Clamp(f.v[i], 0, 1) * 255 + 0.5);
            t.px[size_t(y) * side + x] = 0xFF000000u | r << 16 | g << 8 | b;
        }
        return t;
    }

    double Canvas::Height(const st::GNode& n) { return kHead + Rows(n) * kRow + kPad + kThumb + kPad; }
    void Canvas::InPos(const st::GNode& n, int i, double& x, double& y) const { x = SX(n.x); y = SY(n.y + kHead + (i + 0.5) * kRow); }
    void Canvas::OutPos(const st::GNode& n, double& x, double& y) const { x = SX(n.x + kW); y = SY(n.y + kHead + 0.5 * kRow); }

    Hit Canvas::HitTest(const st::Graph& g, double x, double y) const
    {
        const double r = std::max(7.0, 8 * zoom);
        for (size_t k = g.nodes.size(); k-- > 0;)
        {
            const st::GNode& n = g.nodes[k]; const st::NodeDef& d = st::NodeInfo(n.type); double sx, sy;
            if (d.out != st::NK_None) { OutPos(n, sx, sy); if (std::hypot(x - sx, y - sy) <= r) return { P_Out, n.id, 0 }; }
            for (int i = 0; i < d.inputs; ++i) { InPos(n, i, sx, sy); if (std::hypot(x - sx, y - sy) <= r) return { P_In, n.id, i }; }
            if (x >= SX(n.x) && x <= SX(n.x + kW) && y >= SY(n.y) && y <= SY(n.y + Height(n))) return { y <= SY(n.y + kHead) ? P_Header : P_Body, n.id, 0 };
        }
        return {};
    }

    bool Canvas::Press(st::Graph& g, double x, double y, int button)
    {
        lastX = x; lastY = y; moved = false; message.clear(); drag = D_None;
        if (button != 0) { drag = D_Pan; return false; }
        const Hit h = HitTest(g, x, y);
        switch (h.part)
        {
        case P_Out: drag = D_Link; dragNode = h.node; linkX = x; linkY = y; selected = h.node; return false;
        case P_In:
        {
            st::GNode* n = g.Find(h.node); selected = h.node;
            if (n && n->in[h.socket]) { dragNode = n->in[h.socket]; n->in[h.socket] = 0; drag = D_Link; linkX = x; linkY = y; return true; }      // pick the link up to move it
            message = "Drag from a node's output, on its right side, to this input.";
            return false;
        }
        case P_Header: case P_Body:
        {
            selected = h.node; drag = D_Move; dragNode = h.node;
            auto it = std::find_if(g.nodes.begin(), g.nodes.end(), [&](const st::GNode& n) { return n.id == h.node; });      // on top of the others
            if (it != g.nodes.end() && it + 1 != g.nodes.end()) { st::GNode n = *it; g.nodes.erase(it); g.nodes.push_back(n); }
            return false;
        }
        default: selected = 0; drag = D_Pan; return false;
        }
    }
    bool Canvas::Move(st::Graph& g, double x, double y)
    {
        const double dx = x - lastX, dy = y - lastY; lastX = x; lastY = y; if (dx != 0 || dy != 0) moved = true;
        if (drag == D_Move) { if (st::GNode* n = g.Find(dragNode)) { n->x += dx / zoom; n->y += dy / zoom; } }
        else if (drag == D_Pan) { panX += dx; panY += dy; }
        else if (drag == D_Link) { linkX = x; linkY = y; }
        return false;
    }
    bool Canvas::Release(st::Graph& g, double x, double y)
    {
        Move(g, x, y); const Drag was = drag; drag = D_None; if (was != D_Link) return false;
        const Hit h = HitTest(g, x, y); if (h.part == P_None || h.part == P_Out || h.node == dragNode) return false;
        int input = h.socket;
        if (h.part != P_In)      // dropped on a node: its first free input, or its first
        {
            const st::GNode* n = g.Find(h.node); const int count = n ? st::NodeInfo(n->type).inputs : 0; if (!count) { message = "That node has no inputs."; return false; }
            input = 0; for (int i = 0; i < count; ++i) if (!n->in[i]) { input = i; break; }
        }
        std::string why; if (!st::Connect(g, dragNode, h.node, input, &why)) { message = why; return false; }
        selected = h.node; return true;
    }
    void Canvas::Wheel(double x, double y, double steps)
    {
        const double gx = GX(x), gy = GY(y); zoom = Clamp(zoom * std::pow(1.12, steps), 0.3, 2.5);
        panX = x - gx * zoom; panY = y - gy * zoom;
    }
    void Canvas::Frame(const st::Graph& g, double w, double h)
    {
        if (g.nodes.empty()) { zoom = 1; panX = 40; panY = 40; return; }
        double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
        for (auto& n : g.nodes) { x0 = std::min(x0, n.x); y0 = std::min(y0, n.y); x1 = std::max(x1, n.x + kW); y1 = std::max(y1, n.y + Height(n)); }
        const double m = 28; zoom = Clamp(std::min((w - 2 * m) / std::max(1.0, x1 - x0), (h - 2 * m - 24) / std::max(1.0, y1 - y0)), 0.3, 1.2);
        panX = (w - (x1 - x0) * zoom) / 2 - x0 * zoom; panY = 24 + (h - 24 - (y1 - y0) * zoom) / 2 - y0 * zoom;
    }
    void Canvas::Arrange(st::Graph& g)
    {
        // column = steps to the output, worked out from the output back; nodes that reach nothing go in a last row
        std::map<int, int> depth; std::function<void(int, int)> walk = [&](int id, int d) {
            auto it = depth.find(id); if (it != depth.end() && it->second >= d) return; if (d > 64) return;
            depth[id] = d; if (const st::GNode* n = g.Find(id)) for (int i : n->in) if (i) walk(i, d + 1); };
        for (auto& n : g.nodes) if (st::NodeInfo(n.type).out == st::NK_None) walk(n.id, 0);
        int most = 0; for (auto& d : depth) most = std::max(most, d.second);
        std::map<int, double> nextY; double loose = 0;
        for (auto& n : g.nodes)
        {
            auto it = depth.find(n.id);
            if (it == depth.end()) continue;
            const int col = most - it->second; n.x = col * (kW + 60); n.y = nextY[col]; nextY[col] += Height(n) + 24; loose = std::max(loose, nextY[col]);
        }
        double x = 0; for (auto& n : g.nodes) if (!depth.count(n.id)) { n.x = x; n.y = loose + 40; x += kW + 30; }
    }

    void Canvas::Draw(Painter& p, const st::Graph& g, double w, double h, const std::unordered_map<int, Thumb>& thumbs, const std::string& title) const
    {
        p.Clear(0xFF26282Bu);
        const double step = 32 * zoom;
        if (step >= 8)
        {
            const double ox = std::fmod(panX, step) - step, oy = std::fmod(panY, step) - step; int k = int(std::floor(panX / step));
            for (double x = ox; x < w; x += step, ++k) p.Line(x, 0, x, h, 1, (k % 4 == 0) ? 0xFF34373Bu : 0xFF2D3033u);
            k = int(std::floor(panY / step)); for (double y = oy; y < h; y += step, ++k) p.Line(0, y, w, y, 1, (k % 4 == 0) ? 0xFF34373Bu : 0xFF2D3033u);
        }
        const bool words = zoom >= 0.45; const double px = 12 * zoom;
        // links under the nodes
        for (auto& n : g.nodes) for (int i = 0; i < st::NodeInfo(n.type).inputs; ++i) if (n.in[i])
        {
            const st::GNode* a = g.Find(n.in[i]); if (!a) continue; double x0, y0, x1, y1; OutPos(*a, x0, y0); InPos(n, i, x1, y1);
            p.Curve(x0, y0, x1, y1, std::max(1.5, 2.5 * zoom), (KindColour(st::NodeInfo(a->type).out) & 0x00FFFFFFu) | 0xDD000000u);
        }
        for (auto& n : g.nodes)
        {
            const st::NodeDef& d = st::NodeInfo(n.type); const double x = SX(n.x), y = SY(n.y), nw = kW * zoom, nh = Height(n) * zoom, hd = kHead * zoom, rad = 6 * zoom;
            if (x > w || y > h || x + nw < 0 || y + nh < 0) continue;
            p.Fill(x + 3, y + 4, nw, nh, rad, 0x55000000u);
            p.Fill(x, y, nw, nh, rad, 0xFF3A3D42u);
            p.Fill(x, y, nw, hd, rad, GroupColour(d.group)); p.Fill(x, y + hd - rad, nw, rad, 0, GroupColour(d.group));
            if (words) p.Text(x + 8 * zoom, y + (kHead - 15) / 2 * zoom, std::string(d.name) + (n.invert ? "  (inverted)" : ""), px, true, 0xFFFFFFFFu, nw - 16 * zoom);
            for (int i = 0; i < d.inputs; ++i)
            {
                double sx, sy; InPos(n, i, sx, sy); const bool on = n.in[i] != 0;
                p.Dot(sx, sy, 5 * zoom, on ? KindColour(d.inKind[i]) : 0xFF3A3D42u, KindColour(d.inKind[i]));
                if (words) p.Text(sx + 10 * zoom, sy - 8 * zoom, d.inName[i] ? d.inName[i] : "", px * 0.92, false, 0xFFD5D8DCu, nw * 0.6);
            }
            if (d.out != st::NK_None)
            {
                double sx, sy; OutPos(n, sx, sy); p.Dot(sx, sy, 5 * zoom, KindColour(d.out), 0xFF1E1F22u);
                if (words) { const char* t = d.out == st::NK_Color ? "Color" : "Mask"; p.Text(sx - 12 * zoom - std::strlen(t) * px * 0.56, sy - 8 * zoom, t, px * 0.92, false, 0xFFD5D8DCu, nw * 0.4); }
            }
            const double tx = x + kPad * zoom, ty = y + (kHead + Rows(n) * kRow + kPad) * zoom, ts = kThumb * zoom;
            auto it = thumbs.find(n.id);
            if (it != thumbs.end() && it->second.w > 0) { const double side = std::min(ts, nw - 2 * kPad * zoom); p.Picture(tx + (nw - 2 * kPad * zoom - side) / 2, ty, side, side, it->second.px.data(), it->second.w, it->second.h); }
            else { p.Fill(tx, ty, nw - 2 * kPad * zoom, ts, 3 * zoom, 0xFF2E3034u); if (words) p.Text(tx + 6 * zoom, ty + ts / 2 - 8 * zoom, d.inputs ? "Connect an input" : "", px * 0.9, false, 0xFF8A8F96u, nw); }
            if (n.id == selected) p.Stroke(x - 1, y - 1, nw + 2, nh + 2, rad + 1, 2, 0xFFF0C24Au);
        }
        if (drag == D_Link) if (const st::GNode* a = g.Find(dragNode)) { double x0, y0; OutPos(*a, x0, y0); p.Curve(x0, y0, linkX, linkY, std::max(1.5, 2.5 * zoom), 0xFFF0C24Au); }
        if (!title.empty()) { p.Fill(0, 0, w, 24, 0, 0xCC1E1F22u); p.Text(8, 4, title, 12, true, 0xFFE8ECF2u, w - 16); }
        if (g.nodes.empty()) p.Text(16, 40, "Empty graph. Pick a node in the list and press Add node, or press Start from example.", 12, false, 0xFF9AA0A8u, w - 32);
    }

    std::vector<std::pair<std::string, std::vector<int>>> Palette(bool colourGraph)
    {
        std::vector<std::pair<std::string, std::vector<int>>> out;
        const char* order[] = { "Terrain", "Patterns", "Nearby", "Adjust", "Math", "Color", "Output" };
        for (const char* grp : order)
        {
            std::vector<int> v;
            for (int t = 0; t < st::NT_Count; ++t)
            {
                const st::NodeDef& d = st::NodeInfo(t); if (std::string(d.group) != grp) continue;
                if (t == st::NT_AlphaOut && colourGraph) continue;
                if ((t == st::NT_ColorOut || std::string(grp) == "Color") && !colourGraph) continue;
                v.push_back(t);
            }
            if (!v.empty()) out.push_back({ grp, v });
        }
        if (colourGraph) { auto it = std::find_if(out.begin(), out.end(), [](const std::pair<std::string, std::vector<int>>& p) { return p.first == "Color"; }); if (it != out.end()) std::rotate(out.begin(), it, it + 1); }
        return out;
    }
}
