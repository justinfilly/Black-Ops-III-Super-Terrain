// test-only stand-in for st_draw_win.cpp: a flat fill, so the panel code runs without GDI+
#include "../st_graph.h"
namespace stg {
    int renders = 0;
    bool RenderCanvas(const Canvas&, const st::Graph& g, int w, int h, const std::unordered_map<int, Thumb>&, const std::string&, std::vector<uint32_t>& out) { ++renders; out.assign(size_t(w) * h, 0xFF202830u + uint32_t(g.nodes.size())); return true; }
    void ShutdownCanvas() {}
}
