// SuperTerrain material workshop core. See st_material.h.
#include "st_material.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <unordered_map>

namespace stm
{
    // ---------------------------------------------------------------- GDT files
    namespace
    {
        const std::string kEmpty;
        struct Lex
        {
            const std::string& t; size_t at = 0;
            void Skip() { while (at < t.size() && (t[at] == ' ' || t[at] == '\t' || t[at] == '\r' || t[at] == '\n')) ++at; }
            bool Peek(char c) { Skip(); return at < t.size() && t[at] == c; }
            bool Eat(char c) { if (!Peek(c)) return false; ++at; return true; }
            bool Str(std::string& out)      // raw text between quotes; a backslash keeps the next character
            {
                if (!Eat('"')) return false;
                const size_t from = at;
                while (at < t.size() && t[at] != '"') { if (t[at] == '\\' && at + 1 < t.size()) ++at; if (t[at] == '\n') return false; ++at; }
                if (at >= t.size()) return false;
                out.assign(t, from, at - from); ++at; return true;
            }
            int Line() const { return 1 + static_cast<int>(std::count(t.begin(), t.begin() + std::min(at, t.size()), '\n')); }
        };
        std::string Lower(std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }
    }

    const std::string& Entry::Get(const std::string& key) const { for (auto& p : kv) if (p.first == key) return p.second; return kEmpty; }
    bool Entry::Has(const std::string& key) const { for (auto& p : kv) if (p.first == key) return true; return false; }
    void Entry::Set(const std::string& key, const std::string& value) { for (auto& p : kv) if (p.first == key) { p.second = value; return; } kv.emplace_back(key, value); }

    bool ParseGdt(const std::string& text, std::vector<Entry>& out, std::string& err)
    {
        out.clear(); Lex x{ text };
        auto fail = [&](const char* what) { err = std::string(what) + " near line " + std::to_string(x.Line()); out.clear(); return false; };
        if (!x.Eat('{')) return fail("The file does not start with {");
        while (!x.Eat('}'))
        {
            Entry e;
            if (!x.Str(e.name)) return fail("An asset name was expected");
            if (x.Eat('(')) { if (!x.Str(e.gdf) || !x.Eat(')')) return fail("A broken ( \"type.gdf\" )"); }
            else if (x.Eat('[')) { e.derived = true; if (!x.Str(e.gdf) || !x.Eat(']')) return fail("A broken [ \"parent\" ]"); }
            else return fail("( or [ was expected after an asset name");
            if (!x.Eat('{')) return fail("{ was expected");
            while (!x.Eat('}'))
            {
                std::string k, v;
                if (!x.Str(k) || !x.Str(v)) return fail("A \"key\" \"value\" pair was expected");
                e.kv.emplace_back(std::move(k), std::move(v));
            }
            out.push_back(std::move(e));
        }
        x.Skip(); if (x.at != text.size()) return fail("Text after the closing }");
        err.clear(); return true;
    }

    std::string WriteGdt(const std::vector<Entry>& entries)
    {
        std::string s = "{\r\n";
        for (const Entry& e : entries)
        {
            s += "\t\"" + e.name + (e.derived ? "\" [ \"" + e.gdf + "\" ]\r\n" : "\" ( \"" + e.gdf + "\" )\r\n") + "\t{\r\n";
            for (auto& p : e.kv) s += "\t\t\"" + p.first + "\" \"" + p.second + "\"\r\n";
            s += "\t}\r\n";
        }
        return s + "}\r\n";
    }

    void Library::Add(const std::string& path, std::vector<Entry> entries)
    {
        files.emplace_back(path, std::move(entries)); const size_t f = files.size() - 1;
        for (size_t i = 0; i < files[f].second.size(); ++i) if (index.emplace(files[f].second[i].name, std::make_pair(f, i)).second) order.emplace_back(files[f].second[i].name, std::make_pair(f, i));
    }
    const Entry* Library::Find(const std::string& name) const { auto it = index.find(name); return it == index.end() ? nullptr : &files[it->second.first].second[it->second.second]; }
    std::string Library::FileOf(const std::string& name) const { auto it = index.find(name); return it == index.end() ? "" : files[it->second.first].first; }
    bool Library::Resolve(const std::string& name, Entry& out, std::string& err) const
    {
        std::vector<const Entry*> chain; std::string at = name;
        for (;;)
        {
            const Entry* e = Find(at); if (!e) { err = "\"" + at + "\" is not in any GDT that was read"; return false; }
            chain.push_back(e); if (!e->derived) break;
            if (chain.size() > 16) { err = "\"" + name + "\" derives from itself"; return false; }
            at = e->gdf;
        }
        out = *chain.back(); out.name = name;
        for (size_t i = chain.size() - 1; i-- > 0;) for (auto& p : chain[i]->kv) out.Set(p.first, p.second);
        err.clear(); return true;
    }
    std::vector<std::string> Library::Materials(const std::string& prefix) const
    {
        std::vector<std::string> r; Entry e; std::string err;
        for (auto& o : order)
        {
            if (o.first.compare(0, prefix.size(), prefix) != 0) continue;
            const Entry& x = files[o.second.first].second[o.second.second];
            if (x.IsMaterial() || (x.derived && Resolve(x.name, e, err) && e.IsMaterial())) r.push_back(x.name);
        }
        return r;
    }

    std::string Unescape(const std::string& raw) { std::string s; for (size_t i = 0; i < raw.size(); ++i) { if (raw[i] == '\\' && i + 1 < raw.size()) ++i; s += raw[i]; } return s; }
    std::string Escape(const std::string& plain) { std::string s; for (char c : plain) { if (c == '\\' || c == '"') s += '\\'; s += c; } return s; }

    // ---------------------------------------------------------------- tessellation copies
    TessKind KindFor(const std::string& t)
    {
        static const char* geo[] = { "lit", "lit_plus", "lit_advanced", "lit_advanced_fullspec", "lit_detail", "lit_detail_plus", "lit_detail_advanced", "lit_detail_advanced_fullspec", "lit_tess", "lit_parallax" };
        static const char* decal[] = { "lit_decal", "lit_decal_plus", "lit_decal_advanced", "lit_detail_decal", "lit_detail_decal_plus", "lit_detail_decal_advanced", "lit_decal_parallax" };
        static const char* reveal[] = { "lit_decal_reveal", "lit_decal_reveal_plus", "lit_decal_reveal_advanced", "lit_decal_reveal_advanced_fullspec", "lit_detail_decal_reveal", "lit_detail_decal_reveal_plus", "lit_detail_decal_reveal_advanced", "lit_decal_reveal_parallax" };
        for (const char* g : geo) if (t == g) return TK_Tess;
        for (const char* d : decal) if (t == d) return TK_DecalParallax;
        for (const char* r : reveal) if (t == r) return TK_RevealParallax;
        return TK_None;
    }
    TessKind KindOf(const Entry& m)
    {
        const std::string& t = m.Get("materialType");
        return t == "lit_tess" || t == "lit_tess_st" ? TK_Tess : t == "lit_decal_parallax" ? TK_DecalParallax : t == "lit_decal_reveal_parallax" ? TK_RevealParallax : TK_None;
    }
    const char* KindName(TessKind k) { return k == TK_Tess ? "lit_tess_st" : k == TK_DecalParallax ? "lit_decal_parallax" : k == TK_RevealParallax ? "lit_decal_reveal_parallax" : ""; }
    const char* WhyNot(const std::string& t)
    {
        if (t.find("alphatest") != std::string::npos) return "it is alpha-tested (cut-out), and the tessellation types have no alpha test";
        if (t.find("water") != std::string::npos || t.find("sky") != std::string::npos) return "water and sky materials cannot be tessellated";
        if (t.empty()) return "it has no material type";
        return "its material type has no tessellation or parallax version";
    }
    std::string TessName(const std::string& o) { return o + kSuffix; }
    std::string HeightImageName(const std::string& t) { return "i_" + t + "_h"; }

    namespace
    {
        double Num(const Entry& e, const char* k, double def) { const std::string& s = e.Get(k); if (s.empty()) return def; char* end = nullptr; double v = std::strtod(s.c_str(), &end); return end == s.c_str() || !std::isfinite(v) ? def : v; }
        std::string Txt(double v) { char b[40]; snprintf(b, sizeof b, "%.6g", v); return b; }
    }
    TessSettings ReadSettings(const Entry& m)
    {
        TessSettings s; const TessKind k = KindOf(m);
        s.depth = Num(m, "cg00_x", k == TK_Tess ? 2 : 1);
        if (k == TK_Tess) { s.offset = Num(m, "cg01_z", 0); s.worldSize = Num(m, "cg01_y", 0); }
        else { s.fade = Num(m, "cg00_y", 2000); s.cavity = Num(m, "cg00_z", 0); }
        return s;
    }
    void WriteSettings(Entry& m, const TessSettings& s)
    {
        const TessKind k = KindOf(m);
        m.Set("cg00_x", Txt(std::clamp(s.depth, 0.0, k == TK_Tess ? 1024.0 : 64.0)));
        if (k == TK_Tess) { m.Set("cg01_z", Txt(std::clamp(s.offset, 0.0, 1.0))); m.Set("cg01_y", Txt(std::clamp(s.worldSize, 0.0, 8192.0))); }
        else { m.Set("cg00_y", Txt(std::clamp(s.fade, 0.0, 20000.0))); m.Set("cg00_z", Txt(std::clamp(s.cavity, 0.0, 1.0))); }
    }
    const std::string& HeightImageOf(const Entry& m) { return KindOf(m) == TK_Tess ? m.Get("alphaRevealMap") : m.Get("colorMap01"); }

    Entry HeightImage(const std::string& name, const std::string& base, const Entry* tmpl)
    {
        Entry e; e.name = name; e.gdf = "image.gdf";
        if (tmpl) e.kv = tmpl->kv;
        else e.kv = { { "baseImage", "" }, { "compressionMethod", "compressed" }, { "coreSemantic", "Linear1ch" }, { "imageType", "Texture" },
                      { "mipBase", "1/1" }, { "mipMode", "Average" }, { "semantic", "revealMap" }, { "streamable", "1" }, { "type", "image" } };
        e.Set("baseImage", Escape(base)); e.Set("semantic", "revealMap"); e.Set("coreSemantic", "Linear1ch");
        return e;
    }

    int FixSlots(Entry& m, const std::function<const Entry*(const std::string&)>& image)
    {
        // slot -> the image semantic the techset declares for it, and the built-in images that match it
        struct Need { const char* slot; const char* semantic; std::vector<std::string> builtins; };
        std::vector<Need> needs;
        const TessKind k = KindOf(m);
        if (k == TK_Tess) needs.push_back({ "specColorMap", "specularMap", { "$specular", "$black_specular", "$white_specular" } });
        else if (k != TK_None) needs.push_back({ "colorMap00", "revealMap", { "$white_reveal", "$black_reveal" } });
        int cleared = 0;
        // the community lit_tess breaks in game; Super Terrain's own lit_tess_st reads the same keys
        if (k == TK_Tess && m.Get("materialType") == "lit_tess") { m.Set("materialType", "lit_tess_st"); ++cleared; }
        for (const Need& n : needs)
        {
            const std::string v = m.Get(n.slot); if (v.empty()) continue;
            bool ok;
            if (v[0] == '$') ok = std::find(n.builtins.begin(), n.builtins.end(), v) != n.builtins.end();
            else { const Entry* im = image(v); ok = !im || !im->Has("semantic") || im->Get("semantic") == n.semantic; }
            if (!ok) { m.Set(n.slot, ""); ++cleared; }
        }
        return cleared;
    }

    bool MakeTess(const Entry& o, const std::function<const Entry*(const std::string&)>& image, const Entry* tmpl, Made& out, std::string& why)
    {
        const std::string& type = o.Get("materialType");
        const TessKind k = KindFor(type);
        if (k == TK_None) { why = WhyNot(type); return false; }
        out = Made(); out.material = o; out.material.derived = false; out.material.gdf = "material.gdf"; out.material.name = TessName(o.name);
        for (const char* slot : { "occMap", "cosinePowerMap", "colorMap" })
        {
            const std::string& n = o.Get(slot); if (n.empty() || n[0] == '$') continue;
            const Entry* im = image(n); if (!im) continue;
            const std::string base = Unescape(im->Get("baseImage")); if (base.empty()) continue;
            out.image = HeightImage(HeightImageName(out.material.name), base, tmpl); out.sourceSlot = slot; out.sourceImage = n; break;
        }
        if (out.sourceSlot.empty()) { why = "none of its occlusion, gloss or colour pictures could be found"; return false; }
        Entry& m = out.material;
        if (k == TK_Tess)
        {
            m.Set("materialCategory", "Geometry Custom"); m.Set("materialType", "lit_tess_st"); m.Set("alphaRevealMap", out.image.name);
            m.Set("cg00_x", "2"); m.Set("cg01_x", "0"); m.Set("cg01_y", "0"); m.Set("cg01_z", "1");
            m.Set("flagRipple1ScrollU", "0"); m.Set("flagRipple1ScrollV", "0");
        }
        else
        {
            m.Set("materialCategory", "Decal"); m.Set("materialType", KindName(k)); m.Set("colorMap01", out.image.name);
            m.Set("cg00_x", "1"); m.Set("cg00_y", "2000"); m.Set("cg00_z", "0"); m.Set("cg00_w", "0"); m.Set("cg02_x", "8"); m.Set("cg02_y", "32");
        }
        FixSlots(m, image);
        why.clear(); return true;
    }

    AddReport AddTessCopies(std::vector<Entry>& book, const std::vector<const Entry*>& originals, const std::function<const Entry*(const std::string&)>& image, const Entry* tmpl)
    {
        AddReport r; std::unordered_map<std::string, size_t> at;
        for (size_t i = 0; i < book.size(); ++i) at[book[i].name] = i;
        std::vector<Entry> images;
        for (const Entry* o : originals)
        {
            if (at.count(TessName(o->name))) { ++r.kept; r.fixed += FixSlots(book[at[TessName(o->name)]], image); continue; }
            Made m; std::string why;
            if (!MakeTess(*o, image, tmpl, m, why)) { ++r.refused; r.notes.push_back(o->name + ": " + why); continue; }
            if (at.count(m.image.name)) m.image.name.clear();      // an image of that name is already in the book: keep it
            at[m.material.name] = book.size(); book.push_back(std::move(m.material)); ++r.added;
            if (!m.image.name.empty()) { at[m.image.name] = 0; images.push_back(std::move(m.image)); }
        }
        // materials first, then images, so the file reads well in a text editor
        std::stable_partition(book.begin(), book.end(), [](const Entry& e) { return !e.IsImage(); });
        for (auto& e : images) book.push_back(std::move(e));
        return r;
    }

    std::string TessGdtRelative() { return "source_data\\tess_materials.gdt"; }
    std::string HeightFolderRelative() { return "texture_assets\\super_terrain\\tess_heights"; }
    bool IsWritableGdt(const std::string& p)
    {
        std::string s = Lower(p); for (auto& c : s) if (c == '/') c = '\\';
        while (s.rfind(".\\", 0) == 0) s.erase(0, 2);
        return s == Lower(TessGdtRelative());
    }

    // ---------------------------------------------------------------- Blakintosh Shaders
    const char* BlakType(int n)
    {
        static const char* t[4] = { "lit_advanced_fullspec_parallax_tess", "lit_advanced_fullspec_blend2_tess", "lit_advanced_fullspec_blend3_tess", "lit_advanced_fullspec_blend4_tess" };
        return t[std::clamp(n, 0, 3)];
    }
    bool IsBlak(const Entry& m) { const std::string& t = m.Get("materialType"); for (int i = 0; i < 4; ++i) if (t == BlakType(i)) return true; return false; }

    BlakSettings BlakDefaults(const Entry& g)
    {
        BlakSettings b; const TessSettings s = ReadSettings(g);
        if (KindOf(g) == TK_Tess) { b.height = std::clamp(s.depth, 0.0, 256.0); b.mid = std::clamp(s.offset, 0.0, 1.0); }
        else b.height = std::clamp(s.depth * 2, 0.0, 256.0);
        return b;
    }

    std::string BlakName(const std::string& ground, const std::vector<std::string>& layers)
    {
        uint64_t h = 1469598103934665603ull; auto mix = [&](const std::string& s) { for (char c : Lower(s)) { h ^= static_cast<unsigned char>(c); h *= 1099511628211ull; } h ^= 0xff; h *= 1099511628211ull; };
        mix(ground); for (auto& l : layers) mix(l);
        std::string g = Lower(ground); if (g.size() > 5 && g.compare(g.size() - 5, 5, kSuffix) == 0) g.resize(g.size() - 5);
        if (g.size() > 32) g.resize(32);
        char hex[16]; snprintf(hex, sizeof hex, "%08x", static_cast<unsigned>(h ^ (h >> 32)));
        return "st_blak_" + g + "_" + hex;
    }

    bool MakeBlak(const std::string& name, const Entry& g, const std::vector<const Entry*>& layers, const BlakSettings& s,
                  const std::function<const Entry*(const std::string&)>& image, Entry& out, std::string& why)
    {
        if (layers.size() > 3) { why = "Blakintosh's blend materials take at most 3 layers over the ground."; return false; }
        const std::string& gh = HeightImageOf(g);
        if (KindOf(g) != TK_Tess || gh.empty()) { why = g.name + " is not a tess copy with a height map. Make one in the Material editor first."; return false; }
        for (const Entry* l : layers) if (!l || HeightImageOf(*l).empty()) { why = (l ? l->name : std::string("A layer")) + " has no height map. Make its tess copy in the Material editor first."; return false; }
        out = g; out.name = name; out.derived = false; out.gdf = "material.gdf";
        out.Set("materialCategory", "Geometry Advanced"); out.Set("materialType", BlakType(static_cast<int>(layers.size())));
        out.Set("alphaRevealMap", "");          // lit_tess_st's height slot, unused here
        for (int i = 0; i < 16; ++i) { char k[16]; snprintf(k, sizeof k, "colorMap%02d", i); out.Set(k, ""); }
        out.Set("colorMap08", gh);              // layer 1's height
        // a specular slot only takes a specular colour image (a mask there stops the material loading)
        auto spec = [&](const std::string& v) -> std::string {
            if (v.empty() || v[0] == '$') return v == "$specular" || v == "$black_specular" || v == "$white_specular" ? v : "";
            const Entry* im = image(v); return !im || !im->Has("semantic") || im->Get("semantic") == "specularMap" ? v : ""; };
        out.Set("specColorMap", spec(g.Get("specColorMap")));
        // layer 2: colorMap09-13, layer 3: 00-04, layer 4: 05, 06, 07, 14, 15 (colour, normal, specular, gloss, height)
        static const int slot[3][5] = { { 9, 10, 11, 12, 13 }, { 0, 1, 2, 3, 4 }, { 5, 6, 7, 14, 15 } };
        for (size_t i = 0; i < layers.size(); ++i)
        {
            const Entry& l = *layers[i];
            const std::string v[5] = { l.Get("colorMap"), l.Get("normalMap"), spec(l.Get("specColorMap")), l.Get("cosinePowerMap"), HeightImageOf(l) };
            for (int k = 0; k < 5; ++k) { char key[16]; snprintf(key, sizeof key, "colorMap%02d", slot[i][k]); out.Set(key, v[k]); }
        }
        out.Set("cg10_x", Txt(std::clamp(s.spacing, 1.0, 256.0))); out.Set("cg10_y", Txt(std::clamp(s.height, 0.0, 256.0)));
        out.Set("cg10_z", Txt(std::clamp(s.mid, 0.0, 1.0)));       out.Set("cg10_w", "0");
        out.Set("cg11_x", "0"); out.Set("cg11_y", "0");              // near / far: the shader's 256 / 2048
        out.Set("cg11_z", Txt(std::clamp(s.worldScale, 0.0, 8192.0))); out.Set("cg11_w", "1");     // vertex alpha 0..1 scales the relief
        out.Set("cg12_x", Txt(std::clamp(s.softness, 0.0, 1.0)));
        out.Set("cg12_y", Txt(std::clamp(s.layerHeight[0], 0.0, 1.0))); out.Set("cg12_z", Txt(std::clamp(s.layerHeight[1], 0.0, 1.0))); out.Set("cg12_w", Txt(std::clamp(s.layerHeight[2], 0.0, 1.0)));
        out.Set("cg13_x", "3"); out.Set("cg13_y", "0"); out.Set("cg13_z", "0"); out.Set("cg13_w", "0");
        out.Set("tessSize", Txt(std::clamp(s.parallax, 0.0, 1.0)));
        out.Set("cg00_x", "16"); out.Set("cg00_y", "4");             // parallax samples, read in the editors only
        out.Set("cg01_x", "0"); out.Set("cg01_y", "0"); out.Set("cg01_z", "0"); out.Set("cg02_x", "0");      // lit_tess_st's controls, unused here
        why.clear(); return true;
    }

    // ---------------------------------------------------------------- height maps
    const char* SourceName(int s)
    {
        static const char* n[HS_Count] = { "Ambient occlusion map", "Gloss map", "Colour map", "Made from the normal map" };
        return s >= 0 && s < HS_Count ? n[s] : "";
    }

    namespace
    {
        using cd = std::complex<double>;
        void Fft(std::vector<cd>& a, bool inverse)       // in place, size a power of two
        {
            const size_t n = a.size();
            for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
            for (size_t len = 2; len <= n; len <<= 1)
            {
                const double ang = 2 * 3.14159265358979323846 / double(len) * (inverse ? 1 : -1); const cd wl(std::cos(ang), std::sin(ang));
                for (size_t i = 0; i < n; i += len) { cd w(1); for (size_t j = 0; j < len / 2; ++j) { cd u = a[i + j], v = a[i + j + len / 2] * w; a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wl; } }
            }
            if (inverse) for (auto& x : a) x /= double(n);
        }
        void Fft2(std::vector<cd>& a, int w, int h, bool inverse)
        {
            std::vector<cd> line;
            line.resize(w); for (int y = 0; y < h; ++y) { std::copy(a.begin() + size_t(y) * w, a.begin() + size_t(y + 1) * w, line.begin()); Fft(line, inverse); std::copy(line.begin(), line.end(), a.begin() + size_t(y) * w); }
            line.resize(h); for (int x = 0; x < w; ++x) { for (int y = 0; y < h; ++y) line[y] = a[size_t(y) * w + x]; Fft(line, inverse); for (int y = 0; y < h; ++y) a[size_t(y) * w + x] = line[y]; }
        }
        int Pow2Below(int v) { int p = 1; while (p * 2 <= v) p *= 2; return p; }
        float Wrap(const st::Image& im, int x, int y) { x %= im.w; y %= im.h; if (x < 0) x += im.w; if (y < 0) y += im.h; return im.px[size_t(y) * im.w + x]; }
    }

    void ResizeTo(st::Image& im, int w, int h)
    {
        if (im.Empty() || (im.w == w && im.h == h) || w < 1 || h < 1) return;
        if (im.w > w * 2 || im.h > h * 2) st::Shrink(im, std::max(w, h) * 2 > std::max(im.w, im.h) ? std::max(w, h) : std::max(w, h) * 2);    // area average first, so nothing aliases
        st::Image o; o.w = w; o.h = h; o.px.resize(size_t(w) * h);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
        {
            const double u = (x + 0.5) * im.w / w - 0.5, v = (y + 0.5) * im.h / h - 0.5; const int x0 = int(std::floor(u)), y0 = int(std::floor(v)); const double fx = u - x0, fy = v - y0;
            o.px[size_t(y) * w + x] = float((Wrap(im, x0, y0) * (1 - fx) + Wrap(im, x0 + 1, y0) * fx) * (1 - fy) + (Wrap(im, x0, y0 + 1) * (1 - fx) + Wrap(im, x0 + 1, y0 + 1) * fx) * fy);
        }
        im = std::move(o);
    }

    // Frankot-Chellappa: the height whose slopes best match the normal map, worked out in the frequency domain.
    // It treats the picture as tiling, which texture normal maps are, so the result tiles too.
    bool HeightFromNormals(const st::Image& r, const st::Image& g, bool flipGreen, double detail, st::Image& out, std::string& err)
    {
        if (r.Empty() || r.w != g.w || r.h != g.h) { err = "The normal map could not be read."; return false; }
        const int w = Pow2Below(r.w), h = Pow2Below(r.h);
        st::Image rr = r, gg = g; ResizeTo(rr, w, h); ResizeTo(gg, w, h);
        std::vector<cd> p(size_t(w) * h), q(size_t(w) * h);
        for (size_t i = 0; i < p.size(); ++i)
        {
            const double nx = rr.px[i] * 2 - 1, ny = (gg.px[i] * 2 - 1) * (flipGreen ? 1 : -1), nz = std::max(0.25, std::sqrt(std::max(0.0, 1 - nx * nx - ny * ny)));
            p[i] = -nx / nz; q[i] = -ny / nz;      // slopes along x (right) and y (down the picture)
        }
        Fft2(p, w, h, false); Fft2(q, w, h, false);
        std::vector<cd> z(p.size());
        const double tilt = (std::clamp(detail, 0.0, 1.0) - 0.35) * 1.6;      // 0.35 = plain integration; more favours small detail, less big shapes
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
        {
            const double u = 2 * 3.14159265358979323846 * (x <= w / 2 ? x : x - w) / w, v = 2 * 3.14159265358979323846 * (y <= h / 2 ? y : y - h) / h, d = u * u + v * v;
            const size_t i = size_t(y) * w + x; if (d == 0) { z[i] = 0; continue; }
            z[i] = (cd(0, -1) * u * p[i] + cd(0, -1) * v * q[i]) / d * std::pow(std::sqrt(d) / 3.14159265358979323846, tilt);
        }
        Fft2(z, w, h, true);
        out.w = w; out.h = h; out.px.resize(z.size()); for (size_t i = 0; i < z.size(); ++i) out.px[i] = float(z[i].real());
        err.clear(); return true;
    }

    void Finish(st::Image& im, const HeightOptions& o)
    {
        if (im.Empty()) return;
        // levels: 0.5% and 99.5% of the picture become black and white
        std::vector<float> s = im.px; const size_t lo = s.size() / 200, hi = s.size() - 1 - lo;
        std::nth_element(s.begin(), s.begin() + lo, s.end()); const float a = s[lo]; std::nth_element(s.begin(), s.begin() + hi, s.end()); const float b = s[hi];
        const float span = b - a > 1e-6f ? b - a : 1.0f;
        const double c = std::clamp(o.contrast, 0.25, 4.0);
        for (auto& v : im.px) { double t = std::clamp((v - a) / span, 0.0f, 1.0f); t = std::clamp((t - 0.5) * c + 0.5, 0.0, 1.0); v = float(t); }
        const int rad = int(std::clamp(o.smooth, 0.0, 0.05) * std::max(im.w, im.h) + 0.5);
        for (int pass = 0; rad > 0 && pass < 2; ++pass)        // two box blurs, wrapping, look close to a soft blur
            for (int dir = 0; dir < 2; ++dir)
            {
                st::Image t = im;
                for (int y = 0; y < im.h; ++y) for (int x = 0; x < im.w; ++x)
                { double sum = 0; for (int k = -rad; k <= rad; ++k) sum += dir ? Wrap(t, x, y + k) : Wrap(t, x + k, y); im.px[size_t(y) * im.w + x] = float(sum / (2 * rad + 1)); }
            }
        if (o.invert) for (auto& v : im.px) v = 1 - v;
    }

    namespace
    {
        uint32_t Crc(const std::string& s, size_t from)
        {
            static uint32_t t[256]; static bool made = false;
            if (!made) { for (uint32_t n = 0; n < 256; ++n) { uint32_t c = n; for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[n] = c; } made = true; }
            uint32_t c = 0xFFFFFFFFu; for (size_t i = from; i < s.size(); ++i) c = t[(c ^ uint8_t(s[i])) & 0xFF] ^ (c >> 8); return c ^ 0xFFFFFFFFu;
        }
        void Be32(std::string& s, uint32_t v) { for (int k = 3; k >= 0; --k) s += char((v >> (k * 8)) & 0xFF); }
        void Chunk(std::string& png, const char* id, const std::string& data)
        {
            Be32(png, uint32_t(data.size())); const size_t from = png.size(); png += id; png += data; Be32(png, Crc(png, from));
        }
    }
    namespace { std::string StoredPng(int w, int h, int colourType, const std::string& raw); }
    std::string EncodePngGray8(const st::Image& im)
    {
        std::string raw; raw.reserve(size_t(im.w + 1) * im.h);
        for (int y = 0; y < im.h; ++y) { raw += '\0'; for (int x = 0; x < im.w; ++x) raw += char(uint8_t(std::clamp(im.px[size_t(y) * im.w + x], 0.0f, 1.0f) * 255 + 0.5f)); }
        return StoredPng(im.w, im.h, 0, raw);
    }
    std::string EncodePngRGBA8(const uint32_t* argb, int w, int h)
    {
        std::string raw; raw.reserve(size_t(w * 4 + 1) * h);
        for (int y = 0; y < h; ++y) { raw += '\0'; for (int x = 0; x < w; ++x) { const uint32_t c = argb[size_t(y) * w + x]; raw += char((c >> 16) & 0xFF); raw += char((c >> 8) & 0xFF); raw += char(c & 0xFF); raw += char(c >> 24); } }
        return StoredPng(w, h, 6, raw);
    }
    namespace
    {
    std::string StoredPng(int w, int h, int colourType, const std::string& raw)
    {
        std::string png = "\x89PNG\r\n\x1a\n", ihdr;
        Be32(ihdr, uint32_t(w)); Be32(ihdr, uint32_t(h)); ihdr += char(8); ihdr += char(colourType); ihdr += std::string("\x00\x00\x00", 3); Chunk(png, "IHDR", ihdr);
        // zlib with stored blocks: no compression, but any PNG reader opens it
        std::string z = "\x78\x01"; uint32_t s1 = 1, s2 = 0;
        for (unsigned char c : raw) { s1 = (s1 + c) % 65521; s2 = (s2 + s1) % 65521; }
        for (size_t at = 0; at < raw.size() || at == 0;)
        {
            const size_t n = std::min<size_t>(65535, raw.size() - at); const bool last = at + n >= raw.size();
            z += char(last ? 1 : 0); z += char(n & 0xFF); z += char(n >> 8); z += char(~n & 0xFF); z += char((~n >> 8) & 0xFF); z.append(raw, at, n); at += n; if (last) break;
        }
        Be32(z, s2 << 16 | s1);
        Chunk(png, "IDAT", z); Chunk(png, "IEND", ""); return png;
    }
    }
}
