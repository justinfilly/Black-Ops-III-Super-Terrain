// Tests the material workshop core. With a folder of GDTs as argv[1] it also builds tess_materials.gdt from every
// mw4_ material in it and writes it to argv[2], checking each copy against its original.
#include "../st_material.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <map>
using namespace stm;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
static std::string Read(const std::string& p) { std::ifstream f(p, std::ios::binary); return { std::istreambuf_iterator<char>(f), {} }; }

static double Corr(const std::vector<float>& a, const std::vector<float>& b)
{
    double ma = 0, mb = 0; for (size_t i = 0; i < a.size(); ++i) { ma += a[i]; mb += b[i]; } ma /= a.size(); mb /= b.size();
    double sab = 0, saa = 0, sbb = 0; for (size_t i = 0; i < a.size(); ++i) { sab += (a[i] - ma) * (b[i] - mb); saa += (a[i] - ma) * (a[i] - ma); sbb += (b[i] - mb) * (b[i] - mb); }
    return sab / std::sqrt(saa * sbb);
}

int main(int argc, char** argv)
{
    // ---- GDT text
    {
        const std::string t = "{\r\n\t\"a\" ( \"material.gdf\" )\r\n\t{\r\n\t\t\"baseImage\" \"x\\\\y.png\"\r\n\t\t\"q\" \"say \\\"hi\\\"\"\r\n\t}\r\n\t\"b\" [ \"a\" ]\r\n\t{\r\n\t\t\"q\" \"2\"\r\n\t}\r\n}\r\n";
        std::vector<Entry> e; std::string err; CHECK(ParseGdt(t, e, err) && e.size() == 2 && e[1].derived && e[1].gdf == "a" && WriteGdt(e) == t);
        CHECK(Unescape(e[0].Get("baseImage")) == "x\\y.png" && Escape("x\\y.png") == e[0].Get("baseImage"));
        Library lib; lib.Add("f", e); Entry r; CHECK(lib.Resolve("b", r, err) && r.Get("q") == "2" && r.Get("baseImage") == "x\\\\y.png" && !r.derived && r.name == "b");
        CHECK(lib.Materials("") == std::vector<std::string>({ "a", "b" }));
        CHECK(!ParseGdt("{ \"a\" ( \"m.gdf\" ) { \"k\" } }", e, err) && !err.empty());
        CHECK(!ParseGdt("junk", e, err));
        CHECK(ParseGdt("{\n}\n", e, err) && e.empty());
        std::vector<Entry> loop = { Entry{ "x", "y", true, {} }, Entry{ "y", "x", true, {} } }; Library l2; l2.Add("g", loop); CHECK(!l2.Resolve("x", r, err));
    }
    // ---- only one file may be written
    CHECK(IsWritableGdt("source_data\\tess_materials.gdt") && IsWritableGdt("Source_Data/TESS_materials.GDT") && IsWritableGdt(".\\source_data\\tess_materials.gdt"));
    CHECK(!IsWritableGdt("texture_assets\\_mikeyray\\mw4\\dirt\\mw4_dirt_textures.gdt") && !IsWritableGdt("source_data\\tess_materials.gdt.bak") && !IsWritableGdt("source_data\\x\\tess_materials.gdt") && !IsWritableGdt("..\\source_data\\tess_materials.gdt"));
    // ---- kinds
    CHECK(KindFor("lit_plus") == TK_Tess && KindFor("lit_detail_plus") == TK_Tess && KindFor("lit_advanced_fullspec") == TK_Tess && KindFor("lit_decal_plus") == TK_DecalParallax);
    CHECK(KindFor("lit_decal_reveal_plus") == TK_RevealParallax && KindFor("lit_detail_decal_reveal_plus") == TK_RevealParallax && KindFor("lit_alphatest_plus") == TK_None && KindFor("water") == TK_None);
    // ---- settings
    {
        Entry o; o.name = "m"; o.gdf = "material.gdf"; o.kv = { { "materialCategory", "Geometry Plus" }, { "materialType", "lit_plus" }, { "occMap", "i_o" }, { "cg00_x", "0" } };
        Entry img; img.name = "i_o"; img.gdf = "image.gdf"; img.kv = { { "baseImage", "texture_assets\\\\a\\\\o.png" }, { "semantic", "occlusionMap" } };
        Made m; std::string why; CHECK(MakeTess(o, [&](const std::string& n) { return n == "i_o" ? &img : nullptr; }, nullptr, m, why));
        CHECK(m.material.name == "m_tess" && m.material.Get("materialType") == "lit_tess_st" && m.material.Get("alphaRevealMap") == "i_m_tess_h" && m.image.Get("baseImage") == "texture_assets\\\\a\\\\o.png" && m.image.Get("semantic") == "revealMap");
        TessSettings s = ReadSettings(m.material); CHECK(s.depth == 2 && s.offset == 1 && s.worldSize == 0);
        s.depth = 5.5; s.offset = 0; s.worldSize = 512; WriteSettings(m.material, s); TessSettings t = ReadSettings(m.material); CHECK(t.depth == 5.5 && t.offset == 0 && t.worldSize == 512);
        s.depth = 99999; WriteSettings(m.material, s); CHECK(ReadSettings(m.material).depth == 1024);
        o.Set("materialType", "lit_alphatest_plus"); CHECK(!MakeTess(o, [&](const std::string&) { return &img; }, nullptr, m, why) && why.find("alpha") != std::string::npos);
        o.Set("materialType", "lit_plus"); CHECK(!MakeTess(o, [&](const std::string&) { return nullptr; }, nullptr, m, why));
        // adding twice keeps the first, with its edits
        std::vector<Entry> book; std::vector<const Entry*> list = { &o }; auto find = [&](const std::string& n) { return n == "i_o" ? &img : nullptr; };
        AddReport r = AddTessCopies(book, list, find, nullptr); CHECK(r.added == 1 && book.size() == 2 && book[0].IsMaterial() && book[1].IsImage());
        book[0].Set("cg00_x", "7"); r = AddTessCopies(book, list, find, nullptr); CHECK(r.added == 0 && r.kept == 1 && book.size() == 2 && book[0].Get("cg00_x") == "7");
        // copies made for the community lit_tess move to Super Terrain's lit_tess_st, keeping their settings
        { Entry old = book[0]; old.Set("materialType", "lit_tess"); CHECK(KindOf(old) == TK_Tess && FixSlots(old, find) >= 1 && old.Get("materialType") == "lit_tess_st" && old.Get("cg00_x") == "7"); CHECK(FixSlots(old, find) == 0); }
        // a specular MASK in lit_tess's specular COLOUR slot is cleared ("Usage mismatch" in APE); a real specular map stays
        Entry sm; sm.name = "i_s"; sm.gdf = "image.gdf"; sm.kv = { { "semantic", "specularMask" } };
        Entry sc; sc.name = "i_sc"; sc.gdf = "image.gdf"; sc.kv = { { "semantic", "specularMap" } };
        auto find2 = [&](const std::string& n) -> const Entry* { return n == "i_o" ? &img : n == "i_s" ? &sm : n == "i_sc" ? &sc : nullptr; };
        for (const char* v : { "$spec_simple", "$specular_mask", "i_s" }) { o.Set("specColorMap", v); CHECK(MakeTess(o, find2, nullptr, m, why) && m.material.Get("specColorMap").empty()); }
        o.Set("specColorMap", "i_sc"); CHECK(MakeTess(o, find2, nullptr, m, why) && m.material.Get("specColorMap") == "i_sc");
        // old copies with the wrong slot are repaired on the next make, keeping their edits
        book[0].Set("specColorMap", "$spec_simple"); r = AddTessCopies(book, list, find2, nullptr); CHECK(r.kept == 1 && r.fixed == 1 && book[0].Get("specColorMap").empty() && book[0].Get("cg00_x") == "7");
    }
    // ---- pictures
    {
        st::Image im; im.w = 37; im.h = 5; for (int i = 0; i < im.w * im.h; ++i) im.px.push_back((i * 7 % 256) / 255.0f);
        st::Image back; std::string err; CHECK(st::DecodePng(EncodePngGray8(im), back, err) && back.w == 37 && back.h == 5);
        double worst = 0; for (size_t i = 0; i < im.px.size(); ++i) worst = std::max(worst, (double)std::fabs(im.px[i] - back.px[i])); CHECK(worst < 0.003);
        st::Image big; big.w = big.h = 300; big.px.assign(90000, 0.5f); CHECK(st::DecodePng(EncodePngGray8(big), back, err) && back.px.size() == 90000);   // several stored blocks
        st::Image g0, g1, a3; CHECK(st::DecodePng(EncodePngGray8(im), g0, err) && st::DecodePng(EncodePngGray8(im), g1, err, 1) && g0.px == g1.px && st::DecodePng(EncodePngGray8(im), a3, err, 3) && a3.px == std::vector<float>(a3.px.size(), 1.0f));
    }
    // ---- heights from normals: a known surface, its normal map, and back
    {
        const int n = 128; st::Image H, R, G; H.w = R.w = G.w = H.h = R.h = G.h = n;
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
        {
            const double a = 2 * M_PI * x / n, b = 2 * M_PI * y / n;
            H.px.push_back(float(std::sin(a) * std::cos(2 * b) + 0.5 * std::sin(3 * a + b) + 0.25 * std::cos(5 * b)));
        }
        const double k = 8;      // height scale in pixels, so slopes are reasonable
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
        {
            auto h = [&](int xx, int yy) { xx = (xx + n) % n; yy = (yy + n) % n; return H.px[yy * n + xx] * k; };
            const double dx = (h(x + 1, y) - h(x - 1, y)) / 2, dy = (h(x, y + 1) - h(x, y - 1)) / 2, l = std::sqrt(dx * dx + dy * dy + 1);
            R.px.push_back(float((-dx / l + 1) / 2)); G.px.push_back(float((dy / l + 1) / 2));    // DirectX style: green = down
        }
        st::Image out; std::string err; CHECK(HeightFromNormals(R, G, false, 0.35, out, err) && out.w == n);
        const double c = Corr(out.px, H.px); printf("  height from normals matches the real surface: %.4f\n", c); CHECK(c > 0.99);
        st::Image flip; HeightFromNormals(R, G, true, 0.35, flip, err); CHECK(Corr(flip.px, H.px) < c - 0.2);
        st::Image odd = R, oddg = G; ResizeTo(odd, 100, 60); ResizeTo(oddg, 100, 60); CHECK(HeightFromNormals(odd, oddg, false, 0.35, out, err) && out.w == 64 && out.h == 32);
        HeightOptions o; Finish(H, o); float lo = 2, hi = -2; for (float v : H.px) { lo = std::min(lo, v); hi = std::max(hi, v); } CHECK(lo == 0 && hi == 1);
        auto before = H.px; o.invert = true; o.smooth = 0.02; Finish(H, o); CHECK(Corr(H.px, before) < -0.9);
    }

    // ---- the real thing: every mw4_ material in a folder of GDTs
    if (argc > 2)
    {
        std::set<std::string> onDisk; if (argc > 3) { std::ifstream l(argv[3]); for (std::string s; std::getline(l, s);) if (!s.empty()) onDisk.insert(s); }   // the game folder's files, one relative path a line
        namespace fs = std::filesystem; Library lib; std::map<std::string, std::string> bytes; int files = 0;
        for (auto& f : fs::recursive_directory_iterator(argv[1]))
        {
            if (f.path().extension() != ".gdt") continue;
            const std::string t = Read(f.path().string()); std::vector<Entry> e; std::string err;
            if (!ParseGdt(t, e, err)) { printf("FAIL %s: %s\n", f.path().c_str(), err.c_str()); ++fails; continue; }
            CHECK(WriteGdt(e) == t);      // reading and writing changes nothing
            bytes[f.path().string()] = t; lib.Add(f.path().string(), std::move(e)); ++files;
        }
        const std::vector<std::string> names = lib.Materials("mw4_");
        std::vector<Entry> resolved(names.size()); std::vector<const Entry*> list;
        for (size_t i = 0; i < names.size(); ++i) { std::string err; CHECK(lib.Resolve(names[i], resolved[i], err)); list.push_back(&resolved[i]); }
        const Entry* tmpl = nullptr; for (auto& f : lib.files) for (auto& e : f.second) if (!tmpl && e.IsImage() && e.Get("semantic") == "revealMap") tmpl = &e;
        std::vector<Entry> book; AddReport r = AddTessCopies(book, list, [&](const std::string& n) { return lib.Find(n); }, tmpl);
        printf("  %d GDTs, %zu mw4_ materials: %d tess copies, %d refused\n", files, names.size(), r.added, r.refused); for (auto& s : r.notes) printf("    not made: %s\n", s.c_str());
        CHECK(r.added + r.refused == (int)names.size() && r.added > 0);
        // each copy is its original with only the expected keys changed, and its height picture exists
        std::set<std::string> seen; std::map<std::string, int> kinds, sources; int specFixed = 0;
        for (auto& e : book)
        {
            CHECK(seen.insert(e.name).second && !lib.Find(e.name) && !e.derived);
            if (!e.IsMaterial()) continue;
            Entry o; std::string err; lib.Resolve(e.name.substr(0, e.name.size() - 5), o, err);
            static const std::set<std::string> ok = { "materialCategory", "materialType", "alphaRevealMap", "colorMap01", "cg00_x", "cg00_y", "cg00_z", "cg00_w", "cg01_x", "cg01_y", "cg01_z", "cg02_x", "cg02_y", "flagRipple1ScrollU", "flagRipple1ScrollV", "specColorMap", "colorMap00" };
            for (auto& p : e.kv) if (!ok.count(p.first) && o.Get(p.first) != p.second) { printf("FAIL %s changed %s\n", e.name.c_str(), p.first.c_str()); ++fails; }
            for (auto& p : o.kv) if (!e.Has(p.first)) { printf("FAIL %s lost %s\n", e.name.c_str(), p.first.c_str()); ++fails; }
            if (KindOf(e) == TK_Tess && !e.Get("specColorMap").empty() && e.Get("specColorMap")[0] != '$') { const Entry* sp = lib.Find(e.Get("specColorMap")); CHECK(!sp || sp->Get("semantic") == "specularMap"); }
            if (KindOf(e) == TK_Tess) CHECK(e.Get("specColorMap").empty() || e.Get("specColorMap")[0] != '$' || e.Get("specColorMap") == "$specular");
            if (e.Get("specColorMap") != o.Get("specColorMap")) ++specFixed;
            ++kinds[KindName(KindOf(e))];
            const Entry* h = nullptr; for (auto& x : book) if (x.name == HeightImageOf(e)) h = &x;
            CHECK(h && h->IsImage());
            if (h && !onDisk.empty()) { std::string p = Unescape(h->Get("baseImage")); for (auto& c : p) c = c == '\\' ? '/' : (char)std::tolower((unsigned char)c); if (!onDisk.count(p)) { printf("FAIL missing picture %s\n", p.c_str()); ++fails; } }
        }
        for (auto& k : kinds) printf("    %s: %d\n", k.first.c_str(), k.second);
        printf("    specular slot cleared on %d\n", specFixed);
        // the originals are untouched in memory and on disk
        for (auto& f : lib.files) CHECK(WriteGdt(f.second) == bytes[f.first] && Read(f.first) == bytes[f.first]);
        // the written file reads back the same
        const std::string text = WriteGdt(book); std::vector<Entry> again; std::string err; CHECK(ParseGdt(text, again, err) && again.size() == book.size() && WriteGdt(again) == text);
        std::ofstream(argv[2], std::ios::binary) << text;
        // a second run adds nothing
        CHECK(AddTessCopies(again, list, [&](const std::string& n) { return lib.Find(n); }, tmpl).added == 0 && WriteGdt(again) == text);
    }
    // Blakintosh Shaders' blend material from a ground tess copy and layer tess copies
    {
        Entry g; g.name = "mw4_dirt_tess"; g.gdf = "material.gdf"; g.Set("materialType", "lit_tess_st"); g.Set("alphaRevealMap", "i_dirt_h"); g.Set("colorMap", "i_dirt_c"); g.Set("normalMap", "i_dirt_n"); g.Set("specColorMap", "i_mask"); g.Set("cg00_x", "3"); g.Set("cg01_z", "1"); g.Set("colorMap14", "$white_reveal"); g.Set("usage", "terrain");
        Entry l1 = g; l1.name = "mw4_rock_tess"; l1.Set("colorMap", "i_rock_c"); l1.Set("specColorMap", "i_rock_s"); l1.Set("cosinePowerMap", "i_rock_g"); l1.Set("alphaRevealMap", "i_rock_h");
        Entry l2; l2.name = "mw4_mud_tess"; l2.gdf = "material.gdf"; l2.Set("materialType", "lit_decal_reveal_parallax"); l2.Set("colorMap01", "i_mud_h"); l2.Set("colorMap", "i_mud_c");
        Entry mask; mask.name = "i_mask"; mask.gdf = "image.gdf"; mask.Set("semantic", "specularMask"); Entry rs; rs.name = "i_rock_s"; rs.gdf = "image.gdf"; rs.Set("semantic", "specularMap");
        auto img = [&](const std::string& n) -> const Entry* { return n == "i_mask" ? &mask : n == "i_rock_s" ? &rs : nullptr; };
        const std::string name = BlakName(g.name, { l1.name, l2.name }); CHECK(name.rfind("st_blak_mw4_dirt_", 0) == 0 && name.size() == 25 && name == BlakName("MW4_DIRT_TESS", { "mw4_rock_tess", "mw4_mud_tess" }) && name != BlakName(g.name, { l2.name, l1.name }));
        Entry out; std::string why; CHECK(MakeBlak(name, g, { &l1, &l2 }, BlakDefaults(g), img, out, why));
        CHECK(IsBlak(out) && out.Get("materialType") == "lit_advanced_fullspec_blend3_tess" && out.Get("colorMap08") == "i_dirt_h" && out.Get("alphaRevealMap").empty() && out.Get("specColorMap").empty() && out.Get("usage") == "terrain");
        CHECK(out.Get("colorMap09") == "i_rock_c" && out.Get("colorMap11") == "i_rock_s" && out.Get("colorMap12") == "i_rock_g" && out.Get("colorMap13") == "i_rock_h" && out.Get("colorMap00") == "i_mud_c" && out.Get("colorMap04") == "i_mud_h" && out.Get("colorMap14").empty());
        CHECK(out.Get("cg10_y") == "3" && out.Get("cg10_z") == "1" && out.Get("cg11_w") == "1" && out.Get("cg10_x") == "8");
        CHECK(!MakeBlak(name, l2, {}, BlakSettings(), img, out, why) && !why.empty());
        CHECK(!MakeBlak(name, g, { &l1, &l1, &l1, &l1 }, BlakSettings(), img, out, why));
        CHECK(MakeBlak(name, g, {}, BlakSettings(), img, out, why) && out.Get("materialType") == "lit_advanced_fullspec_parallax_tess");
    }
    printf(fails ? "material: %d FAILED\n" : "material: all passed\n", fails); return fails ? 1 : 0;
}
