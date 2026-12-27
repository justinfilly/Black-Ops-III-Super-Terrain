// SuperTerrain rules graph canvas: where the nodes sit, what the mouse is over, dragging and linking, and drawing through
// a small Painter interface. No Windows or Qt code in here; the plugin draws with GDI+, the tests with a plain rasterizer.
#pragma once
#include "st_core.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace stg
{
    struct Painter
    {
        virtual ~Painter() = default;
        virtual void Clear(uint32_t argb) = 0;
        virtual void Fill(double x, double y, double w, double h, double radius, uint32_t argb) = 0;
        virtual void Stroke(double x, double y, double w, double h, double radius, double width, uint32_t argb) = 0;
        virtual void Line(double x0, double y0, double x1, double y1, double width, uint32_t argb) = 0;
        virtual void Curve(double x0, double y0, double x1, double y1, double width, uint32_t argb) = 0;   // a link: leaves right, arrives from the left
        virtual void Dot(double cx, double cy, double r, uint32_t fill, uint32_t ring) = 0;
        virtual void Text(double x, double y, const std::string& text, double px, bool bold, uint32_t argb, double maxWidth) = 0;   // top-left, cut with "..." past maxWidth
        virtual void Picture(double x, double y, double w, double h, const uint32_t* argb, int pw, int ph) = 0;
    };

    // a node's preview picture: 0xAARRGGBB, rows top first
    struct Thumb { int w = 0, h = 0; std::vector<uint32_t> px; };
    Thumb MakeThumb(const st::NodeField& f, int n, int side);       // n = the terrain grid's side; the top view, north up

    enum Part { P_None, P_Body, P_Header, P_Out, P_In };
    struct Hit { Part part = P_None; int node = 0, socket = 0; };

    struct Canvas
    {
        double panX = 40, panY = 40, zoom = 1;
        int selected = 0;
        // what a drag is doing
        enum Drag { D_None, D_Move, D_Pan, D_Link } drag = D_None;
        int dragNode = 0;              // D_Move: the node, D_Link: the node the link comes from
        double lastX = 0, lastY = 0, linkX = 0, linkY = 0;
        bool moved = false;
        std::string message;           // the last thing worth telling the user, such as why a link was refused

        // node size in graph units
        static constexpr double kW = 176, kHead = 24, kRow = 20, kThumb = 96, kPad = 8;
        static double Height(const st::GNode& n);
        double SX(double gx) const { return gx * zoom + panX; }
        double SY(double gy) const { return gy * zoom + panY; }
        double GX(double sx) const { return (sx - panX) / zoom; }
        double GY(double sy) const { return (sy - panY) / zoom; }
        void InPos(const st::GNode& n, int i, double& x, double& y) const;     // a socket's place on screen
        void OutPos(const st::GNode& n, double& x, double& y) const;

        Hit HitTest(const st::Graph& g, double x, double y) const;
        // mouse: button 0 left, 1 middle, 2 right. Each returns true when the graph itself changed (needs working out again)
        bool Press(st::Graph& g, double x, double y, int button);
        bool Move(st::Graph& g, double x, double y);
        bool Release(st::Graph& g, double x, double y);
        void Wheel(double x, double y, double steps);             // zoom about the cursor
        void Frame(const st::Graph& g, double w, double h);       // everything in view
        void Arrange(st::Graph& g);                               // tidy columns from the output back
        void Draw(Painter& p, const st::Graph& g, double w, double h, const std::unordered_map<int, Thumb>& thumbs, const std::string& title) const;
    };

    // GDI+ drawing into 0xAARRGGBB pixels (st_draw_win.cpp; the tests bring their own)
    bool RenderCanvas(const Canvas& c, const st::Graph& g, int w, int h, const std::unordered_map<int, Thumb>& thumbs, const std::string& title, std::vector<uint32_t>& out);
    void ShutdownCanvas();

    // node types by palette group, in the order the palette shows them
    std::vector<std::pair<std::string, std::vector<int>>> Palette(bool colourGraph);
}
