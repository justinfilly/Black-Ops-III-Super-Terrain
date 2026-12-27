// Draws the rules graph canvas with GDI+ into a pixel buffer, which the Workspace hands to a Qt label. Windows only.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <algorithm>
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include "st_graph.h"
#pragma comment(lib, "gdiplus.lib")

namespace
{
    ULONG_PTR g_token = 0;
    std::wstring Wide(const std::string& s)
    {
        if (s.empty()) return L""; const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
        std::wstring w(size_t(n > 0 ? n : 0), L'\0'); if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), &w[0], n); return w;
    }
    Gdiplus::Color C(uint32_t argb) { return Gdiplus::Color(BYTE(argb >> 24), BYTE(argb >> 16), BYTE(argb >> 8), BYTE(argb)); }
    void Rounded(Gdiplus::GraphicsPath& p, float x, float y, float w, float h, float r)
    {
        r = std::min(r, std::min(w, h) / 2); if (r < 0.5f) { p.AddRectangle(Gdiplus::RectF(x, y, w, h)); return; }
        const float d = r * 2; p.AddArc(x, y, d, d, 180, 90); p.AddArc(x + w - d, y, d, d, 270, 90); p.AddArc(x + w - d, y + h - d, d, d, 0, 90); p.AddArc(x, y + h - d, d, d, 90, 90); p.CloseFigure();
    }

    struct GdiPainter : stg::Painter
    {
        Gdiplus::Graphics& g; std::map<std::pair<int, bool>, std::unique_ptr<Gdiplus::Font>> fonts; Gdiplus::FontFamily family{ L"Segoe UI" };
        explicit GdiPainter(Gdiplus::Graphics& gr) : g(gr) {}
        Gdiplus::Font& FontFor(double px, bool bold)
        {
            const int k = std::max(6, int(px + 0.5)); auto& f = fonts[{ k, bold }];
            if (!f) f.reset(new Gdiplus::Font(family.IsAvailable() ? &family : Gdiplus::FontFamily::GenericSansSerif(), Gdiplus::REAL(k), bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel));
            return *f;
        }
        void Clear(uint32_t argb) override { g.Clear(C(argb)); }
        void Fill(double x, double y, double w, double h, double r, uint32_t argb) override
        {
            Gdiplus::SolidBrush b(C(argb)); if (r <= 0.5) { g.FillRectangle(&b, Gdiplus::REAL(x), Gdiplus::REAL(y), Gdiplus::REAL(w), Gdiplus::REAL(h)); return; }
            Gdiplus::GraphicsPath p; Rounded(p, float(x), float(y), float(w), float(h), float(r)); g.FillPath(&b, &p);
        }
        void Stroke(double x, double y, double w, double h, double r, double width, uint32_t argb) override
        {
            Gdiplus::Pen pen(C(argb), Gdiplus::REAL(width)); Gdiplus::GraphicsPath p; Rounded(p, float(x), float(y), float(w), float(h), float(r)); g.DrawPath(&pen, &p);
        }
        void Line(double x0, double y0, double x1, double y1, double width, uint32_t argb) override
        {
            Gdiplus::Pen pen(C(argb), Gdiplus::REAL(width)); g.DrawLine(&pen, Gdiplus::REAL(x0), Gdiplus::REAL(y0), Gdiplus::REAL(x1), Gdiplus::REAL(y1));
        }
        void Curve(double x0, double y0, double x1, double y1, double width, uint32_t argb) override
        {
            const double d = std::max(40.0, std::fabs(x1 - x0) * 0.5); Gdiplus::Pen pen(C(argb), Gdiplus::REAL(width));
            g.DrawBezier(&pen, Gdiplus::REAL(x0), Gdiplus::REAL(y0), Gdiplus::REAL(x0 + d), Gdiplus::REAL(y0), Gdiplus::REAL(x1 - d), Gdiplus::REAL(y1), Gdiplus::REAL(x1), Gdiplus::REAL(y1));
        }
        void Dot(double cx, double cy, double r, uint32_t fill, uint32_t ring) override
        {
            Gdiplus::SolidBrush b(C(fill)); Gdiplus::Pen pen(C(ring), 1.5f);
            g.FillEllipse(&b, Gdiplus::REAL(cx - r), Gdiplus::REAL(cy - r), Gdiplus::REAL(2 * r), Gdiplus::REAL(2 * r)); g.DrawEllipse(&pen, Gdiplus::REAL(cx - r), Gdiplus::REAL(cy - r), Gdiplus::REAL(2 * r), Gdiplus::REAL(2 * r));
        }
        void Text(double x, double y, const std::string& text, double px, bool bold, uint32_t argb, double maxWidth) override
        {
            if (text.empty() || maxWidth < 4) return; Gdiplus::SolidBrush b(C(argb)); Gdiplus::StringFormat f;
            f.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter); f.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            const std::wstring w = Wide(text); g.DrawString(w.c_str(), INT(w.size()), &FontFor(px, bold), Gdiplus::RectF(Gdiplus::REAL(x), Gdiplus::REAL(y), Gdiplus::REAL(maxWidth), Gdiplus::REAL(px * 1.5 + 2)), &f, &b);
        }
        void Picture(double x, double y, double w, double h, const uint32_t* px, int pw, int ph) override
        {
            Gdiplus::Bitmap bmp(pw, ph, pw * 4, PixelFormat32bppARGB, reinterpret_cast<BYTE*>(const_cast<uint32_t*>(px)));
            const auto mode = g.GetInterpolationMode(); g.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
            g.DrawImage(&bmp, Gdiplus::RectF(Gdiplus::REAL(x), Gdiplus::REAL(y), Gdiplus::REAL(w), Gdiplus::REAL(h))); g.SetInterpolationMode(mode);
        }
    };
}

namespace stg
{
    bool RenderCanvas(const Canvas& c, const st::Graph& graph, int w, int h, const std::unordered_map<int, Thumb>& thumbs, const std::string& title, std::vector<uint32_t>& out)
    {
        if (w <= 0 || h <= 0) return false;
        if (!g_token) { Gdiplus::GdiplusStartupInput in; if (Gdiplus::GdiplusStartup(&g_token, &in, nullptr) != Gdiplus::Ok) { g_token = 0; return false; } }
        Gdiplus::Bitmap bmp(w, h, PixelFormat32bppARGB);
        {
            Gdiplus::Graphics g(&bmp); g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias); g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit); g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            GdiPainter p(g); c.Draw(p, graph, w, h, thumbs, title);
        }
        Gdiplus::BitmapData d; Gdiplus::Rect r(0, 0, w, h);
        if (bmp.LockBits(&r, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &d) != Gdiplus::Ok) return false;
        out.resize(size_t(w) * h);
        for (int y = 0; y < h; ++y) memcpy(&out[size_t(y) * w], static_cast<const char*>(d.Scan0) + ptrdiff_t(y) * d.Stride, size_t(w) * 4);
        bmp.UnlockBits(&d); return true;
    }
    void ShutdownCanvas() { if (g_token) { Gdiplus::GdiplusShutdown(g_token); g_token = 0; } }
}
