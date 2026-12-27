// SuperTerrain: a layered terrain editor for the Black Ops III Radiant, as an MTPlugins plugin (height layers, sculpting, blend materials, clutter, patches).
// Everything here runs on Radiant's main thread. The terrain itself lives in st_core, saved as <map>.superterrain beside the map.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define MODTOOLS_PLUGIN_IMPL
#include "modtools_plugin.hpp"
#include "st_core.h"
#include "st_material.h"
#include "st_graph.h"
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <memory>
#include <set>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace
{
    using st::Layer;
    const UINT_PTR kSubclass = 0x53544552;
    const double kMinBrush = 32, kMaxBrush = 8192;

    // One build in the map: which patch is which tile. Old builds stay listed, because Radiant's undo can bring them back.
    // A blend layer in the map: per tile the patch on top of the ground, and what it was made with
    struct Over { int layerId = 0; std::string key; std::vector<std::vector<std::string>> guids; std::vector<uint8_t> alpha; };
    struct Build { std::vector<std::string> guids; int tiles = 0; double spacing = 0, origin[3] = {}; bool along = false, flip = false; std::string material; std::vector<Over> overs; std::string blak, blakKey; };   // blak: the generated ground material, blakKey: what its vertex colour was made from

    // A clutter model in the map. key = its text when placed, batch = the import it came with
    struct Put { int layer = 0; uint64_t cell = 0, key = 0; int batch = 0; std::string guid, clip; };     // clip = its clip brush, "" for none
    std::vector<Put> g_put; std::vector<std::string> g_retired, g_retiredClips;      // retired = replaced ones, which Radiant's undo can bring back
    int g_rule = 0; bool g_scanDue = true, g_showObjects = false;      // the selected rule, and whether the map's objects must be looked at again
    int g_batch = 0, g_model = 0;           // the selected model of the selected clutter layer

    st::Terrain g_t;
    std::vector<float> g_alpha;             // the selected blend layer as it shows now
    bool g_overDirty = false; ULONGLONG g_overAt = 0, g_scanAt = 0;
    std::vector<float> g_h;                 // heights now
    std::vector<float> g_pushed;            // z of every patch point in the map, 81 per patch in the patch's own order
    bool g_pushDirty = false;
    std::vector<Build> g_builds;
    int  g_active = -1;                     // index into g_builds, -1 = nothing in the map
    st::PatchTemplate g_fmt;
    std::string g_material;
    size_t g_fxPlaced = 0;      // FX the last clutter update placed
    ModToolsWidget g_clipFit = nullptr;
    struct PlacedProbe { std::string guid; st::Probe p; };
    std::vector<PlacedProbe> g_probes;      // reflection probes this plugin placed (a probe moved or resized by hand is kept by Place again)
    double g_probeSpacing = 2048; int g_probeQuality = 1;      // Low, Medium, High = resolution 1x, 2x, 4x
    ModToolsWidget g_probeSpace = nullptr, g_probeQual = nullptr;
    bool g_fitSpacing = true; // Blakintosh: raise the tess spacing so Blakintosh's bullet collision stays under BO3's vertex limit
    std::string g_spacingNote; // what the last Blakintosh build did about the tess spacing, for the status line
    bool g_blak = false;      // one tessellated surface: blend layers become the ground's vertex colour (Blakintosh Shaders)
    bool g_flip = false, g_live = true, g_wire = false, g_sculpt = false, g_editMask = false;
    bool g_evalDirty = true, g_touched = false, g_treeDirty = true, g_layerDirty = true, g_sizeDirty = true;
    double g_evalMs = 0; ULONGLONG g_evalAt = 0, g_pollAt = 0;
    int  g_sel = 0, g_failed = 0, g_cursorTile = 0;
    std::vector<st::Terrain> g_undo, g_redo;
    std::string g_lastUndo; ULONGLONG g_lastUndoAt = 0;

    int  g_mode = st::BR_Raise;
    double g_size = 768, g_soft = 0.7, g_strength = 0.5, g_value = 256, g_gap = 0.75; bool g_spin = false;
    st::Image g_stamp; std::string g_stampName;
    bool g_haveClone = false; double g_clone[2] = {};

    struct View { bool ok = false; float eye[3], f[3], r[3], u[3], cx, cy, sx, sy; } g_view;
    HWND g_cam = nullptr;
    bool g_hover = false; double g_hit[3] = {};
    // A spline point being dragged. ground = the terrain as it was, so the road moving under the cursor does not pull the point along
    struct KnotDrag { bool on = false, moved = false; int layer = 0; double off[2] = {}, lift = 0; std::vector<float> ground, below; } g_drag;
    int g_knot = -1;                        // the selected point of the selected spline layer
    struct Stroke { bool on = false, mask = false, paint = false, invert = false; int layer = 0; std::vector<float> below, start; double target = 0, cdx = 0, cdy = 0, stamp[2] = {}; int stamps = 0; ULONGLONG last = 0; } g_stroke;

    ModToolsPane g_pane = nullptr;
    struct Row { ModToolsWidget label, slider, edit; } g_row[st::kParams], g_opacity, g_bSize, g_bSoft, g_bStrength, g_bValue, g_bGap, g_mrow[st::kModelParams], g_knotRow, g_rrow[st::kRuleParams + 1];
    ModToolsWidget g_tree, g_addType, g_name, g_blend, g_imgBtn, g_layerMat, g_layerPick, g_models, g_modelName, g_modelAdd, g_modelSel, g_modelDel, g_modelKeep, g_follow, g_splineRoad, g_splineRiver, g_splinePath, g_knotDel, g_knotDrop, g_knotEven, g_splineHelp, g_chkSpin, g_rules, g_ruleType, g_ruleAdd, g_ruleUp, g_ruleDown, g_ruleDel, g_ruleOp, g_ruleInvert, g_ruleRef, g_ruleHead, g_biomeList, g_biomeName, g_scan, g_chkObjects, g_status, g_format, g_matEdit, g_tilesEdit, g_spaceEdit, g_org[3], g_sizeInfo, g_preset, g_modeBox, g_target, g_stampBtn,
        g_chkSculpt, g_chkLive, g_chkWire, g_chkFlip, g_chkBlak, g_chkFit, g_help;

    const ModToolsUiApi* U() { return rp::host->ui; }
    void Status(const std::string& s) { if (g_status) U()->SetLabelText(g_status, s.c_str()); }
    std::string Num(double v) { char b[48]; snprintf(b, sizeof b, std::fabs(v) >= 100 ? "%.0f" : std::fabs(v) >= 10 ? "%.1f" : "%.2f", v); std::string s = b; if (s.find('.') != std::string::npos) { while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back(); } return s; }
    bool ParseNum(const std::string& s, double& v) { char* e = nullptr; v = std::strtod(s.c_str(), &e); return e != s.c_str() && std::isfinite(v); }
    Layer* Sel() { return g_t.Find(g_sel); }
    int BiomeId() { Layer* l = Sel(); return !l ? 0 : l->type == st::LT_Biome ? l->id : l->group; }      // the biome that is selected, or whose layer is
    bool PaneOpen() { return g_pane && rp::host->PaneVisible(rp::self, g_pane); }
    std::wstring Wide(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0); std::wstring w(n > 0 ? n : 1, L'\0'); if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n); w.resize(wcslen(w.c_str())); return w; }
    std::string Utf8(const std::wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr); std::string s(n > 0 ? n : 1, '\0'); if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr); s.resize(strlen(s.c_str())); return s; }

    bool ReadFile_(const std::wstring& path, std::string& out)
    {
        FILE* f = _wfopen(path.c_str(), L"rb"); if (!f) return false;
        out.clear(); char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0 && out.size() < 600u * 1024 * 1024) out.append(b, n);
        fclose(f); return true;
    }
    bool WriteFile_(const std::wstring& path, const std::string& s)      // to a temporary first, so a crash never leaves half a file
    {
        std::wstring tmp = path + L".tmp"; FILE* f = _wfopen(tmp.c_str(), L"wb"); if (!f) return false;
        bool ok = fwrite(s.data(), 1, s.size(), f) == s.size(); ok = fclose(f) == 0 && ok;
        return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    }

    void Later() { g_overDirty = true; g_overAt = GetTickCount64() + 300; }      // blend patches are replaced once things are still
    void Changed() { g_evalDirty = true; g_touched = true; Later(); }
    // what: edits with the same name within a second share one undo step (dragging a slider)
    void PushUndo(const std::string& what)
    {
        ULONGLONG now = GetTickCount64();
        bool join = !what.empty() && what == g_lastUndo && now - g_lastUndoAt < 1000;
        g_lastUndo = what; g_lastUndoAt = now; g_redo.clear();
        if (rp::host->MarkMapModified) rp::host->MarkMapModified(rp::self);      // so Radiant asks to save, which also saves the terrain
        if (join) return;
        g_undo.push_back(g_t); if (g_undo.size() > 20) g_undo.erase(g_undo.begin());
    }
    void Swap(std::vector<st::Terrain>& from, std::vector<st::Terrain>& to, const char* none)
    {
        if (g_stroke.on || g_drag.on) return;
        if (from.empty()) { Status(none); return; }
        to.push_back(std::move(g_t)); g_t = std::move(from.back()); from.pop_back(); g_lastUndo.clear();
        if (!Sel() && !g_t.layers.empty()) g_sel = g_t.layers.back().id;
        g_treeDirty = g_layerDirty = g_sizeDirty = true; Changed();
    }
    void OnUndo(void*) { Swap(g_undo, g_redo, "Nothing to undo in the terrain."); }
    void OnRedo(void*) { Swap(g_redo, g_undo, "Nothing to redo in the terrain."); }

    // ---------------------------------------------------------------- the patches in the map
    bool Present(const Build& b)
    {
        for (size_t i : { size_t(0), b.guids.size() / 2, b.guids.size() - 1 }) if (!rp::host->PatchGrid(rp::self, b.guids[i].c_str(), nullptr, nullptr, nullptr, 0)) return false;
        return true;
    }
    const int kQ = st::kTileQuads + 1, kPts = kQ * kQ;
    void ReadBack(const Build& b)      // what the map really has, so only true differences are written
    {
        g_pushed.assign(b.guids.size() * kPts, 1e9f); std::vector<float> p(kPts * 3);
        for (size_t k = 0; k < b.guids.size(); ++k)
        {
            int r = 0, c = 0; if (rp::host->PatchGrid(rp::self, b.guids[k].c_str(), &r, &c, p.data(), kPts) != kPts || r != kQ) continue;
            for (int i = 0; i < kPts; ++i) g_pushed[k * kPts + i] = p[i * 3 + 2];
        }
        g_pushDirty = true;
    }
    void FindActive()
    {
        int found = -1;
        for (size_t i = g_builds.size(); i-- > 0 && found < 0;) if (Present(g_builds[i])) found = static_cast<int>(i);
        if (found != g_active) { g_active = found; g_failed = 0; if (found >= 0) ReadBack(g_builds[found]); }
    }
    // the map's patches have this terrain's size and place, so their points can be moved without a rebuild
    bool Fits()
    {
        if (g_active < 0) return false;
        const Build& b = g_builds[g_active];
        return b.tiles == g_t.tiles && b.spacing == g_t.spacing && b.origin[0] == g_t.origin[0] && b.origin[1] == g_t.origin[1] && b.material == g_material && b.flip == g_flip;
    }
    // the newest of a tile's patches that is in the map (Radiant's undo can bring an older one back)
    std::string Live(const std::vector<std::string>& list) { for (size_t i = list.size(); i-- > 0;) if (rp::host->PatchGrid(rp::self, list[i].c_str(), nullptr, nullptr, nullptr, 0)) return list[i]; return std::string(); }
    void PushTiles(double budgetMs)
    {
        if (!g_pushDirty || !g_live || !g_touched || !Fits() || rp::host->PrefabDepth(rp::self) > 0) return;
        const Build& b = g_builds[g_active]; const int total = b.tiles * b.tiles;
        if (g_pushed.size() != size_t(total) * kPts) return;
        LARGE_INTEGER f, a, now; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
        std::vector<float> xyz(kPts * 3); g_failed = 0;
        for (int c = 0; c < total; ++c)
        {
            const int k = (g_cursorTile + c) % total; float* had = &g_pushed[size_t(k) * kPts];
            st::TilePoints(g_t, g_h, k % b.tiles, k / b.tiles, b.along, xyz.data());
            bool differs = false; for (int i = 0; i < kPts && !differs; ++i) differs = std::fabs(xyz[i * 3 + 2] - had[i]) > 0.01f;
            if (!differs) continue;
            if (!rp::host->PatchSetGrid(rp::self, b.guids[k].c_str(), kQ, kQ, xyz.data(), kPts)) ++g_failed;
            for (auto& o : b.overs) if (!o.guids[k].empty()) { std::string g = Live(o.guids[k]); if (!g.empty() && !rp::host->PatchSetGrid(rp::self, g.c_str(), kQ, kQ, xyz.data(), kPts)) ++g_failed; }
            for (int i = 0; i < kPts; ++i) had[i] = xyz[i * 3 + 2];      // a refused patch is not tried again until it changes
            QueryPerformanceCounter(&now);
            if ((now.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart > budgetMs) return;      // the rest next tick
        }
        g_pushDirty = false;
        if (g_failed) Status("Radiant refused " + std::to_string(g_failed) + " patches. Press Build in map to put them right.");
    }

    std::string Lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32); return s; }
    void ScanObjects();
    // The blend layers that can be in the map, bottom first. why = what keeps one out
    // Layers with the same material share one, so two biomes with the same rock do not need two of the five
    // With g_blak the first three go into `absorbed` instead: they become the ground's vertex colour, not patches
    std::vector<st::Blend> Blends(std::string& why, std::vector<st::Blend>* absorbed = nullptr)
    {
        std::vector<st::Blend> out;
        for (auto& l : g_t.layers)
        {
            if (l.type != st::LT_Material || !g_t.Shows(l) || l.opacity <= 0) continue;
            if (!st::GoodMaterial(l.material)) { why = "Give " + l.name + " a material: type its name, or select something that has it and press Use selected."; continue; }
            if (Lower(l.material) == Lower(g_material)) { why = l.name + " uses the same material as the ground, so it is left out."; continue; }
            st::Blend b; b.layerId = l.id; b.material = l.material; b.texSize = l.p[6]; st::MaterialAlpha(g_t, l, g_h, b.alpha); st::MaterialColor(g_t, l, g_h, b.rgb); bool shows = false; for (float v : b.alpha) if (v * 255 >= 0.5f) { shows = true; break; } if (!shows) continue;
            bool shared = false; for (auto& o : out) if (Lower(o.material) == Lower(b.material)) { for (size_t i = 0; i < o.alpha.size(); ++i) o.alpha[i] += (1 - o.alpha[i]) * b.alpha[i]; shared = true; break; }
            if (shared) continue;
            if (out.size() == size_t(st::kMaxBlends)) { why = "Only five blend materials can show at once, so " + l.name + " is left out."; continue; }
            out.push_back(std::move(b));
        }
        if (g_blak)
        {
            const size_t take = std::min<size_t>(3, out.size());
            if (absorbed) absorbed->assign(std::make_move_iterator(out.begin()), std::make_move_iterator(out.begin() + take));
            out.erase(out.begin(), out.begin() + take);
            if (!out.empty() && why.empty()) why = "Blakintosh's blend materials take 3 layers, so the other " + std::to_string(out.size()) + " stay as blend patches on top.";
        }
        for (size_t i = 0; i < out.size(); ++i) out[i].sort = st::BlendSort(static_cast<int>(i), static_cast<int>(out.size()));
        return out;
    }
    std::string BlakKey(const std::vector<st::Blend>& layers)      // what the ground's vertex colour depends on
    {
        uint64_t c = 1469598103934665603ull; for (auto& l : layers) { for (char ch : Lower(l.material)) { c ^= static_cast<unsigned char>(ch); c *= 1099511628211ull; } for (float v : l.alpha) { c ^= static_cast<uint64_t>(v * 255 + 0.5f); c *= 1099511628211ull; } }
        return std::to_string(layers.size()) + "|" + std::to_string(c);
    }
    bool BlakMaterial(const std::vector<st::Blend>& layers, std::string& name, std::string& why);      // in st_workspace.inc
    std::string RawTessIn(const std::string& groundName, const std::vector<st::Blend>& layers);         // in st_workspace.inc
    std::string g_tessWarned;     // the tess material the user chose to build without the Blakintosh option anyway
    std::string KeyOf(const st::Blend& b)
    {
        uint64_t c = 1469598103934665603ull; for (float v : b.rgb) { c ^= static_cast<uint64_t>(v * 255 + 0.5f); c *= 1099511628211ull; }      // the colour graph: a new tint sends the layer again
        return Lower(b.material) + "|" + b.sort + "|" + Num(b.texSize) + (b.rgb.empty() ? "" : "|" + std::to_string(c));
    }
    // What an import left selected: which patch is which. All of it is known by material and place
    bool ReadImported(std::vector<st::Found>& out)
    {
        std::vector<ModToolsBrush> brushes; for (ModToolsBrushInst i : rp::SelectedBrushInsts()) if (ModToolsBrush b = rp::BrushOfInst(i)) brushes.push_back(b);
        std::string text; ModToolsEntity w = brushes.empty() ? nullptr : rp::host->BrushOwner(rp::self, brushes[0]); if (!w || !rp::WriteEntityTextWith(w, brushes, text)) return false;
        std::vector<std::string> mine; for (auto& m : rp::GetSelection()) mine.push_back(Lower(m.brushGuid)); std::sort(mine.begin(), mine.end());
        std::vector<st::Found> all; st::ReadPatches(text, all); out.clear();
        for (auto& f : all) if (std::binary_search(mine.begin(), mine.end(), Lower(f.guid))) out.push_back(std::move(f));
        return out.size() == mine.size();
    }
    int TileAt(const Build& b, const st::Found& f)      // the first point is the tile's lower left corner in both point orders
    {
        const double w = st::kTileQuads * b.spacing; int x = static_cast<int>(std::floor((f.x - b.origin[0]) / w + 0.5)), y = static_cast<int>(std::floor((f.y - b.origin[1]) / w + 0.5));
        return x < 0 || y < 0 || x >= b.tiles || y >= b.tiles ? -1 : y * b.tiles + x;
    }
    std::vector<std::string> AllGuids() { std::vector<std::string> v; for (auto& b : g_builds) { v.insert(v.end(), b.guids.begin(), b.guids.end()); for (auto& o : b.overs) for (auto& g : o.guids) v.insert(v.end(), g.begin(), g.end()); } return v; }
    std::vector<ModToolsBrush> Handles(const std::vector<std::string>& guids) { std::vector<ModToolsBrush> v; for (ModToolsBrush b : rp::FindBrushesByGuid(guids)) if (b) v.push_back(b); return v; }

    // ---------------------------------------------------------------- clutter: models in the map
    // Their brushes, for deleting. Radiant hides selected brushes from this, so deselect first
    std::vector<ModToolsBrush> ModelBrushes(const std::vector<std::string>& guids)
    { std::vector<ModToolsBrush> v; for (ModToolsEntity e : rp::FindEntitiesByGuid(guids)) if (e) rp::ForEachEntityBrush(e, [&](ModToolsBrush b) { v.push_back(b); }); return v; }
    void Retire(const std::string& g) { g_retired.push_back(g); if (g_retired.size() > 6000) g_retired.erase(g_retired.begin(), g_retired.begin() + 2000); }
    void RetireClip(const std::string& g) { if (g.empty()) return; g_retiredClips.push_back(g); if (g_retiredClips.size() > 6000) g_retiredClips.erase(g_retiredClips.begin(), g_retiredClips.begin() + 2000); }
    template <typename F> void EachState(F fn) { fn(g_t); for (auto& t : g_undo) fn(t); for (auto& t : g_redo) fn(t); }      // facts about the map, which undo must not take back
    bool HasModel(ModToolsEntity e, const st::Spot& s, const std::string& model)
    {
        std::string t; if (!e || !rp::WriteEntityText(e, t)) return false; auto keys = rp::ParseKeys(t); double p[3] = {}; std::istringstream in(rp::FindKey(keys, "origin")); in >> p[0] >> p[1] >> p[2];
        const std::string what = rp::FindKey(keys, "classname") == "fx" ? rp::FindKey(keys, "fxdef") : rp::FindKey(keys, "model");
        return Lower(what) == Lower(model) && std::fabs(p[0] - s.pos[0]) < 1 && std::fabs(p[1] - s.pos[1]) < 1 && std::fabs(p[2] - s.pos[2]) < 1;
    }
    // Compares what the clutter layers want with what is in the map and changes only the difference, as one undo step. Returns a line for the user
    std::string SyncClutter(bool always)
    {
        bool any = !g_put.empty(); for (auto& l : g_t.layers) any = any || st::Scatters(l.type); if (!any) return "";
        if ((!g_live || !g_touched) && !always) return "";
        if (!Fits() || rp::host->PrefabDepth(rp::self) > 0) return "";
        if (g_scanDue && g_t.UsesObjects()) ScanObjects();
        std::vector<std::string> ids; for (auto& p : g_put) ids.push_back(p.guid); const size_t mine = ids.size(); ids.insert(ids.end(), g_retired.begin(), g_retired.end());
        const std::vector<ModToolsEntity> there = rp::FindEntitiesByGuid(ids);
        // one that is gone while others of its import are still there was deleted by hand: leave its place empty. A whole missing import was undone
        std::unordered_set<int> alive; for (size_t i = 0; i < mine; ++i) if (there[i]) alive.insert(g_put[i].batch);
        std::unordered_map<int, std::vector<uint64_t>> emptied; std::vector<Put> had; std::vector<std::string> drop;
        std::vector<std::string> dropClips;      // clip brushes to take out: of models deleted by hand, replaced, or brought back by undo
        for (size_t i = 0; i < mine; ++i) { if (there[i]) had.push_back(g_put[i]); else { if (alive.count(g_put[i].batch)) emptied[g_put[i].layer].push_back(g_put[i].cell); if (!g_put[i].clip.empty()) dropClips.push_back(g_put[i].clip); } }
        if (!emptied.empty()) EachState([&](st::Terrain& t) { for (auto& e : emptied) if (Layer* l = t.Find(e.first)) l->skip.insert(l->skip.end(), e.second.begin(), e.second.end()); });
        for (size_t i = mine; i < ids.size(); ++i) if (there[i]) drop.push_back(ids[i]);
        dropClips.insert(dropClips.end(), g_retiredClips.begin(), g_retiredClips.end());

        std::vector<st::Spot> spots; int cut = 0; st::Scatter(g_t, g_h, spots, &cut); size_t fxCount = 0;
        struct New { const st::Spot* s; std::string model, text, guid, clip, clipGuid; uint64_t key; double cw = 0, ch = 0; }; std::vector<New> add; std::unordered_map<uint64_t, std::vector<size_t>> have;
        for (size_t i = 0; i < had.size(); ++i) have[had[i].key ^ uint64_t(had[i].layer) * 0x9E3779B97F4A7C15ull].push_back(i);
        std::vector<char> kept(had.size(), 0); std::vector<Put> next; LARGE_INTEGER q; QueryPerformanceCounter(&q);
        for (auto& s : spots)
        {
            Layer* sl = g_t.Find(s.layer); const bool fx = sl->type == st::LT_FX; const st::Model* md = sl->FindModel(s.model); if (fx) ++fxCount;
            New n; n.s = &s; n.model = md->name; n.text = fx ? st::FxText(s, *md) : st::SpotText(s, n.model, md->p[st::MP_Bake] >= 0.5); n.key = st::TextKey(n.text + st::ClipText(s, md->p[st::MP_ClipWidth], md->p[st::MP_ClipHeight], st::kClipMaterial, ""));
            auto it = have.find(n.key ^ uint64_t(s.layer) * 0x9E3779B97F4A7C15ull); if (it != have.end() && !it->second.empty()) { const size_t i = it->second.back(); it->second.pop_back(); kept[i] = 1; next.push_back(had[i]); next.back().cell = s.cell; continue; }
            n.guid = st::TileGuid(static_cast<uint64_t>(q.QuadPart), 500000 + static_cast<int>(add.size()) * 2);
            n.cw = fx ? 0 : md->p[st::MP_ClipWidth]; n.ch = md->p[st::MP_ClipHeight];
            if (n.cw > 0) { n.clipGuid = st::TileGuid(static_cast<uint64_t>(q.QuadPart), 500001 + static_cast<int>(add.size()) * 2); n.clip = st::ClipText(s, md->p[st::MP_ClipWidth], md->p[st::MP_ClipHeight], st::kClipMaterial, n.clipGuid); if (n.clip.empty()) n.clipGuid.clear(); }
            add.push_back(std::move(n));
        }
        for (size_t i = 0; i < had.size(); ++i) if (!kept[i]) { drop.push_back(had[i].guid); if (!had[i].clip.empty()) dropClips.push_back(had[i].clip); }
        std::vector<ModToolsBrush> clipGone = Handles(dropClips);      // only the ones still in the map
        g_fxPlaced = fxCount; const size_t nModels = spots.size() - fxCount;
        std::string count = std::to_string(nModels) + (nModels == 1 ? " model" : " models") + (fxCount ? " and " + std::to_string(fxCount) + " FX" : "") + " placed." + (cut ? " " + std::to_string(cut) + " more were left out because of " + (fxCount ? "Most models or Most FX." : "Most models.") : "");
        if (fxCount > size_t(st::kFxBudget)) count += " That is a lot of FX (over " + std::to_string(st::kFxBudget) + "): each plays all the time, so thin them out with Most FX or Spacing.";
        if (add.empty() && drop.empty() && clipGone.empty()) { g_put = std::move(next); g_retiredClips.clear(); for (auto& c : dropClips) RetireClip(c); return !spots.empty() && (always || cut) ? count : ""; }

        std::unordered_set<std::string> dropping; for (auto& d : drop) dropping.insert(Lower(d));
        std::vector<ModToolsBrushInst> back; for (auto i : rp::SelectedBrushInsts()) { ModToolsBrush b = rp::BrushOfInst(i); ModToolsEntity e = b ? rp::host->BrushOwner(rp::self, b) : nullptr; if (e && !dropping.count(Lower(rp::EntityGuid(e)))) back.push_back(i); }
        rp::host->DeselectAll(rp::self); std::vector<ModToolsBrush> gone = ModelBrushes(drop); clipGone = Handles(dropClips); gone.insert(gone.end(), clipGone.begin(), clipGone.end()); const char* label = "Place terrain clutter";
        rp::host->BeginUndo(rp::self, label); bool ok = gone.empty() || rp::host->DeleteBrushes(rp::self, gone.data(), gone.size(), label) != 0;
        for (size_t at = 0; ok && at < add.size(); at += 400)      // in parts: naming the new ones takes longer the more arrive at once
        {
            const size_t end = std::min(add.size(), at + 400); std::string text = "{\n\"classname\" \"worldspawn\"\n"; std::vector<const char*> names; std::vector<size_t> none(end - at, 0);
            for (size_t i = at; i < end; ++i) text += add[i].clip;       // clip brushes go in the world
            text += "}\n";
            for (size_t i = at; i < end; ++i) { text += add[i].text; names.push_back(add[i].guid.c_str()); }
            rp::host->DeselectAll(rp::self); const char* nothing = nullptr;
            ok = rp::host->ImportMapText(rp::self, text.c_str(), label) != 0;
            // Radiant gives imported brushes fresh GUIDs: learn each clip's by the box it is (the import leaves them selected)
            if (ok)
            {
                ModToolsEntity world = rp::host->WorldEntity(rp::self); std::vector<char> used(end - at, 0);
                for (ModToolsBrushInst inst : rp::SelectedBrushInsts())
                {
                    ModToolsBrush b = rp::BrushOfInst(inst); float lo[3], hi[3]; if (!b || rp::host->BrushOwner(rp::self, b) != world || !rp::BrushBounds(b, lo, hi)) continue;
                    for (size_t k = at; k < end; ++k)
                    {
                        double wl[3], wh[3]; if (used[k - at] || add[k].clipGuid.empty() || !st::ClipBox(*add[k].s, add[k].cw, add[k].ch, wl, wh)) continue;
                        bool same = true; for (int a = 0; a < 3; ++a) same = same && std::fabs(lo[a] - wl[a]) < 1.01 && std::fabs(hi[a] - wh[a]) < 1.01;
                        if (same) { const std::string g = rp::BrushGuid(b); if (!g.empty()) add[k].clipGuid = g; used[k - at] = 1; break; }
                    }
                }
            }
            ok = ok && rp::host->RestampImportedEntities(rp::self, names.data(), names.size(), &nothing, none.data()) == names.size();
        }
        rp::host->EndUndo(rp::self); rp::host->DeselectAll(rp::self);
        for (auto& d : drop) Retire(d); g_retiredClips.clear(); for (auto& c : dropClips) RetireClip(c); ++g_batch;
        std::vector<std::string> fresh, clips; for (auto& n : add) { fresh.push_back(n.guid); if (!n.clipGuid.empty()) clips.push_back(n.clipGuid); Put p; p.layer = n.s->layer; p.cell = n.s->cell; p.key = n.key; p.batch = g_batch; p.guid = n.guid; p.clip = n.clipGuid; next.push_back(std::move(p)); }
        const size_t clipsSeen = Handles(clips).size();
        const std::vector<ModToolsEntity> found = rp::FindEntitiesByGuid(fresh); size_t seen = 0; for (auto e : found) seen += e != nullptr;
        if (ok && !add.empty()) for (size_t i : { size_t(0), add.size() / 2, add.size() - 1 }) ok = ok && HasModel(found[i], *add[i].s, add[i].model);      // each is the one it should be
        if (!back.empty()) rp::host->SelectBrushInsts(rp::self, back.data(), back.size());
        g_put = std::move(next); rp::host->MarkMapModified(rp::self); rp::host->RequestRedraw(rp::self, MODTOOLS_VIEW_3D | MODTOOLS_VIEW_2D);
        rp::Log("clutter: %zu models wanted, %zu new, %zu found, %zu old ones removed, %zu of %zu clips found", spots.size(), add.size(), seen, gone.size(), clipsSeen, clips.size());
        if (!ok || seen != add.size() || clipsSeen != clips.size()) { g_live = false; U()->SetChecked(g_chkLive, 0); return "The models did not arrive as expected (" + std::to_string(seen) + " of " + std::to_string(add.size()) + "), so live updates were switched off. Press Ctrl+Z in Radiant and report it on the Super Terrain GitHub page."; }
        return count;
    }

    // ---------------------------------------------------------------- what stands in the map: brushes, models and prefabs
    std::string g_found;
    std::unordered_map<std::string, std::vector<st::Foot>> g_prefabs;      // outlines inside a prefab file, read once per scan
    const std::vector<st::Foot>& PrefabOutlines(const std::string& model, int depth)
    {
        const std::string key = Lower(model); auto it = g_prefabs.find(key); if (it != g_prefabs.end()) return it->second;
        g_prefabs[key]; std::vector<st::Foot> all; std::string text; std::wstring path = Wide(model); for (wchar_t& c : path) if (c == L'/') c = L'\\';
        if (depth < 6 && path.find(L"..") == std::wstring::npos && rp::host->RadiantRoot)
        {
            std::wstring root = rp::host->RadiantRoot(rp::self); if (!root.empty() && root.back() != L'\\') root += L'\\';
            if (ReadFile_(root + L"map_source\\" + path, text)) { std::vector<st::PrefabRef> in; st::BrushOutlines(text, all, &in); for (auto& r : in) { const std::vector<st::Foot> sub = PrefabOutlines(r.model, depth + 1); st::PlaceOutlines(sub, r, all); } }
        }
        return g_prefabs[key] = std::move(all);
    }
    void ScanObjects()
    {
        g_scanDue = false; const ModToolsHostApi* h = rp::host; ModToolsEntity world = h->WorldEntity(rp::self); if (!world || h->PrefabDepth(rp::self) > 0) { g_scanDue = true; return; }
        std::vector<st::Foot> list; std::unordered_set<std::string> mine; for (auto& g : g_put) mine.insert(Lower(g.guid)); for (auto& g : g_retired) mine.insert(Lower(g));
        // selected things are missing from Radiant's lists, so they are handed over separately
        std::unordered_map<ModToolsEntity, std::vector<ModToolsBrush>> picked; for (auto i : rp::SelectedBrushInsts()) if (ModToolsBrush b = rp::BrushOfInst(i)) if (ModToolsEntity e = h->BrushOwner(rp::self, b)) picked[e].push_back(b);
        auto textOf = [&](ModToolsEntity e, std::string& t) { auto it = picked.find(e); return it == picked.end() ? rp::WriteEntityText(e, t) : rp::WriteEntityTextWith(e, it->second, t); };
        std::string text; size_t brushes = 0, models = 0, prefabs = 0; if (textOf(world, text)) st::BrushOutlines(text, list);
        std::vector<ModToolsEntity> all; h->ForEachEntity(rp::self, [](ModToolsEntity e, void* u) { static_cast<std::vector<ModToolsEntity>*>(u)->push_back(e); }, &all);
        brushes = list.size(); g_prefabs.clear();
        for (ModToolsEntity e : all)
        {
            if (!e || e == world || mine.count(Lower(rp::EntityGuid(e))) || !textOf(e, text)) continue;
            const auto keys = rp::ParseKeys(text); const std::string cls = rp::FindKey(keys, "classname");
            if (cls == "script_brushmodel" || cls.compare(0, 5, "func_") == 0) { const size_t n = list.size(); st::BrushOutlines(text, list); brushes += list.size() - n; continue; }
            const bool prefab = cls == "misc_prefab"; if (!prefab && cls != "misc_model" && cls != "script_model") continue;
            st::PrefabRef ref; ref.model = rp::FindKey(keys, "model"); std::istringstream(rp::FindKey(keys, "origin")) >> ref.origin[0] >> ref.origin[1] >> ref.origin[2]; std::istringstream(rp::FindKey(keys, "angles")) >> ref.angles[0] >> ref.angles[1] >> ref.angles[2];
            if (prefab) { const std::vector<st::Foot>& in = PrefabOutlines(ref.model, 0); if (!in.empty()) { st::PlaceOutlines(in, ref, list); ++prefabs; continue; } }
            std::vector<ModToolsBrush> own; auto it = picked.find(e); if (it != picked.end()) own = it->second; else rp::ForEachEntityBrush(e, [&](ModToolsBrush b) { own.push_back(b); });
            float lo[3], hi[3]; if (own.empty() || !h->BrushBounds(rp::self, own[0], lo, hi)) continue; const double a[3] = { lo[0], lo[1], lo[2] }, b[3] = { hi[0], hi[1], hi[2] }; if (prefab && std::max(b[0] - a[0], b[1] - a[1]) > 512) continue;      // a big prefab without brushes says nothing about where its things are
            st::Foot f; if (st::ModelOutline(a, b, ref.angles[1], ref.model, f)) { list.push_back(std::move(f)); ++(prefab ? prefabs : models); }
        }
        g_prefabs.clear(); rp::Log("objects: %zu outlines from %zu brushes, %zu models, %zu prefabs", list.size(), brushes, models, prefabs);
        g_found = std::to_string(brushes) + " brushes, " + std::to_string(models) + " models and " + std::to_string(prefabs) + " prefabs"; st::SetObjects(std::move(list));
    }
    void OnScan(void*) { if (g_stroke.on || g_drag.on) return; if (rp::host->PrefabDepth(rp::self) > 0) { Status("Leave the prefab first."); return; } ScanObjects(); if (g_scanDue) { Status("Open a map first."); return; } g_touched = true; g_layerDirty = true; Later(); Status("Found " + g_found + " in the map."); }

    void OnBuild(void*)
    {
        if (g_stroke.on || g_drag.on) return;
        if (rp::host->PrefabDepth(rp::self) > 0) { Status("Leave the prefab first."); return; }
        if (!rp::host->WorldEntity(rp::self)) { Status("Open a map first."); return; }
        if (!g_fmt.ok) { Status("First select one flat terrain patch and press Learn from selected patch."); return; }
        if (g_t.UsesObjects()) ScanObjects();
        st::Evaluate(g_t, g_h); g_evalDirty = false;
        LARGE_INTEGER q; QueryPerformanceCounter(&q);
        std::string text, err, why; std::vector<st::Blend> absorbed; std::vector<st::Blend> blends = Blends(why, &absorbed);
        std::string groundMat = g_material; st::Blend groundColour; const st::Blend* gc = nullptr;
        if (!g_blak)
        {
            const std::string raw = RawTessIn(g_material.empty() ? g_fmt.material : g_material, blends);
            if (!raw.empty() && Lower(raw) != Lower(g_tessWarned))
            {
                g_tessWarned = raw;
                Status(raw + " is a tessellated material. Built without \"One tessellated surface (Blakintosh Shaders)\" it shows streaks in game. Tick that box under Patches, or press Build in map again to build anyway.");
                return;
            }
        }
        if (g_blak)
        {
            std::string bwhy; if (!BlakMaterial(absorbed, groundMat, bwhy)) { Status(bwhy); return; }
            std::vector<const st::Blend*> ptrs; for (auto& a : absorbed) ptrs.push_back(&a);
            groundColour = st::BlakGround(g_t, ptrs); gc = &groundColour;
        }
        if (!st::BuildMapText(g_t, g_h, g_fmt, groundMat, g_flip, static_cast<uint64_t>(q.QuadPart), text, err, &blends, gc)) { Status(err); return; }
        Build b; b.tiles = g_t.tiles; b.spacing = g_t.spacing; b.material = g_material; b.flip = g_flip; b.along = g_fmt.rowsAlongY != g_flip;
        if (g_blak) { b.blak = groundMat; b.blakKey = BlakKey(absorbed); }
        for (int i = 0; i < 3; ++i) b.origin[i] = g_t.origin[i];
        const size_t tiles = size_t(b.tiles) * b.tiles; size_t expected = tiles; b.guids.resize(tiles);
        for (auto& l : blends)
        {
            Over o; o.layerId = l.layerId; o.key = KeyOf(l); o.guids.resize(tiles); o.alpha.resize(tiles * kPts);
            for (size_t k = 0; k < tiles; ++k) if (st::TileAlpha(g_t, l, static_cast<int>(k) % b.tiles, static_cast<int>(k) / b.tiles, b.along, &o.alpha[k * kPts])) ++expected;
            b.overs.push_back(std::move(o));
        }
        rp::host->DeselectAll(rp::self); std::vector<ModToolsBrush> gone = Handles(AllGuids());
        rp::host->BeginUndo(rp::self, "Build super terrain");
        bool ok = gone.empty() || rp::host->DeleteBrushes(rp::self, gone.data(), gone.size(), "Build super terrain");
        std::vector<st::Found> made; if (ok) ok = rp::host->ImportMapText(rp::self, text.c_str(), "Build super terrain") != 0 && ReadImported(made);      // the import leaves its patches selected
        rp::host->EndUndo(rp::self);
        size_t matched = 0; const std::string ground = Lower(groundMat.empty() ? g_fmt.material : groundMat);
        for (auto& m : made)
        {
            const int k = TileAt(b, m); if (k < 0) continue;
            if (m.material == ground) { if (b.guids[k].empty()) { b.guids[k] = m.guid; ++matched; } continue; }
            for (size_t i = 0; i < blends.size(); ++i) if (Lower(blends[i].material) == m.material && b.overs[i].guids[k].empty()) { b.overs[i].guids[k].push_back(m.guid); ++matched; break; }
        }
        rp::host->DeselectAll(rp::self);
        rp::host->RequestRedraw(rp::self, MODTOOLS_VIEW_3D | MODTOOLS_VIEW_2D);
        rp::Log("build: %zu patches sent (%zu blend layers), %zu read back, %zu matched, %zu old ones removed", expected, blends.size(), made.size(), matched, gone.size());
        if (!ok || matched != expected || made.size() != matched)
        { Status("The build did not finish as expected (" + std::to_string(matched) + " of " + std::to_string(expected) + " patches). Press Ctrl+Z in Radiant and report it on the Super Terrain GitHub page."); g_active = -1; return; }
        g_builds.push_back(std::move(b)); if (g_builds.size() > 12) g_builds.erase(g_builds.begin());
        g_active = static_cast<int>(g_builds.size()) - 1; g_failed = 0; ReadBack(g_builds[g_active]); g_touched = true; g_overDirty = false; const std::string models = SyncClutter(true);
        const std::string blakNote = g_blak ? "The ground uses " + groundMat + (absorbed.empty() ? "" : " with " + std::to_string(absorbed.size()) + (absorbed.size() == 1 ? " layer" : " layers") + " in its vertex colour") + ". " + g_spacingNote + "If Radiant shows it as missing, press Update asset database in the Workspace. " : "";
        Status("Built " + std::to_string(matched) + " patches" + (blends.empty() ? "" : " with " + std::to_string(blends.size()) + (blends.size() == 1 ? " blend layer" : " blend layers")) + ". " + blakNote + (models.empty() ? "" : models + " ") + (why.empty() ? "Changes now show up in the map as you make them." : why));
    }

    // Vertex alpha cannot be changed in place, so blend patches whose alpha changed are swapped for new ones, all in one undo step
    void SyncOvers()
    {
        g_overDirty = false;
        if (!g_live || !g_touched || !g_fmt.ok || !Fits() || rp::host->PrefabDepth(rp::self) > 0) return;
        if (g_scanDue && g_t.UsesObjects()) ScanObjects();
        Build& b = g_builds[g_active]; std::string why; std::vector<st::Blend> absorbed; std::vector<st::Blend> blends = Blends(why, &absorbed); const size_t tiles = size_t(b.tiles) * b.tiles;
        // vertex colour cannot be changed in place, and swapping every ground patch on each dab would be slow
        if (g_blak != !b.blak.empty()) { Status(g_blak ? "Press Build in map to make the tessellated ground." : "Press Build in map to go back to blend patches."); return; }      // nothing is swapped until then
        if (g_blak && BlakKey(absorbed) != b.blakKey) why = "The tessellated ground's painted layers changed. Press Build in map to update them.";
        std::vector<std::string> drop; std::vector<Over> next; std::string text = "{\n\"classname\" \"worldspawn\"\n"; size_t sent = 0;
        LARGE_INTEGER q; QueryPerformanceCounter(&q); std::vector<uint8_t> al(kPts);
        for (auto& l : blends)
        {
            Over o; for (auto& had : b.overs) if (had.layerId == l.layerId) o = had;
            const std::string key = KeyOf(l); const bool same = o.key == key; o.layerId = l.layerId; o.key = key; o.guids.resize(tiles); o.alpha.resize(tiles * kPts);
            for (size_t k = 0; k < tiles; ++k)
            {
                const int tx = static_cast<int>(k) % b.tiles, ty = static_cast<int>(k) / b.tiles; const bool shows = st::TileAlpha(g_t, l, tx, ty, b.along, al.data());
                const std::string live = Live(o.guids[k]);
                if (same && shows == !live.empty() && (!shows || std::equal(al.begin(), al.end(), o.alpha.begin() + k * kPts))) continue;
                drop.insert(drop.end(), o.guids[k].begin(), o.guids[k].end()); std::copy(al.begin(), al.end(), o.alpha.begin() + k * kPts);
                if (shows) { text += "// brush " + std::to_string(sent) + "\n" + st::TileText(g_t, g_h, tx, ty, g_fmt, l.material, b.flip, st::TileGuid(static_cast<uint64_t>(q.QuadPart), static_cast<int>(sent)), &l); ++sent; }
            }
            next.push_back(std::move(o));
        }
        for (auto& had : b.overs) { bool kept = false; for (auto& o : next) kept = kept || o.layerId == had.layerId; if (!kept) for (auto& g : had.guids) drop.insert(drop.end(), g.begin(), g.end()); }
        // what the user has selected comes back afterwards, unless it is one of the patches being replaced
        std::vector<ModToolsBrushInst> keep = rp::SelectedBrushInsts(); std::vector<std::string> keepGuids; for (auto i : keep) { ModToolsBrush x = rp::BrushOfInst(i); keepGuids.push_back(x ? Lower(rp::BrushGuid(x)) : ""); }
        std::vector<ModToolsBrush> gone; if (!drop.empty() || sent) { rp::host->DeselectAll(rp::self); gone = Handles(drop); }
        if (gone.empty() && !sent) { if (!drop.empty() && !keep.empty()) rp::host->SelectBrushInsts(rp::self, keep.data(), keep.size()); b.overs = std::move(next); if (!why.empty()) Status(why); return; }
        rp::host->BeginUndo(rp::self, "Paint terrain material"); bool ok = gone.empty() || rp::host->DeleteBrushes(rp::self, gone.data(), gone.size(), "Paint terrain material") != 0;
        std::vector<st::Found> made; if (ok && sent) ok = rp::host->ImportMapText(rp::self, (text + "}\n").c_str(), "Paint terrain material") != 0 && ReadImported(made);
        rp::host->EndUndo(rp::self); rp::host->DeselectAll(rp::self);
        size_t matched = 0;
        for (auto& m : made) { const int k = TileAt(b, m); if (k < 0) continue; for (size_t i = 0; i < blends.size(); ++i) if (Lower(blends[i].material) == m.material) { auto& g = next[i].guids[k]; g.push_back(m.guid); if (g.size() > 8) g.erase(g.begin()); ++matched; break; } }
        std::vector<std::string> low; for (auto& d : drop) low.push_back(Lower(d)); std::vector<ModToolsBrushInst> back; for (size_t i = 0; i < keep.size(); ++i) if (std::find(low.begin(), low.end(), keepGuids[i]) == low.end()) back.push_back(keep[i]);
        if (!back.empty()) rp::host->SelectBrushInsts(rp::self, back.data(), back.size());
        b.overs = std::move(next); rp::host->MarkMapModified(rp::self); rp::host->RequestRedraw(rp::self, MODTOOLS_VIEW_3D | MODTOOLS_VIEW_2D);
        rp::Log("blend: %zu patches sent, %zu matched, %zu old ones removed", sent, matched, gone.size());
        if (!ok || matched != sent) { g_live = false; U()->SetChecked(g_chkLive, 0); Status("The blend patches did not arrive as expected (" + std::to_string(matched) + " of " + std::to_string(sent) + "), so live updates were switched off. Press Build in map, and report it on the Super Terrain GitHub page."); }
        else if (!why.empty()) Status(why);
    }
    // ---------------------------------------------------------------- reflection probes
    // The placed probes still in the map: untouched ones (as placed) and ones changed by hand, with their current box
    void ProbesInMap(std::vector<PlacedProbe>& untouched, std::vector<PlacedProbe>& edited)
    {
        std::vector<std::string> ids; for (auto& p : g_probes) ids.push_back(p.guid); const std::vector<ModToolsEntity> there = rp::FindEntitiesByGuid(ids);
        for (size_t i = 0; i < g_probes.size(); ++i)
        {
            std::string t; st::Probe now; if (!there[i] || !rp::WriteEntityText(there[i], t)) continue;      // deleted by hand: forgotten
            if (!st::ProbeFromText(t, now)) { edited.push_back(g_probes[i]); continue; }
            if (st::SameProbe(now, g_probes[i].p)) untouched.push_back(g_probes[i]); else { PlacedProbe e = g_probes[i]; e.p = now; edited.push_back(e); }
        }
    }
    void OnProbeSpacing(void*, int) { double v; if (ParseNum(rp::EditText(g_probeSpace), v) && v >= 256 && v <= 16384) { g_probeSpacing = v; g_touched = true; } }
    void OnProbeQuality(void*, int v) { g_probeQuality = std::clamp(v, 0, 2); g_touched = true; }
    void OnPlaceProbes(void*)
    {
        if (g_stroke.on || g_drag.on) return;
        if (rp::host->PrefabDepth(rp::self) > 0) { Status("Leave the prefab first."); return; }
        if (!rp::host->WorldEntity(rp::self)) { Status("Open a map first."); return; }
        OnProbeSpacing(nullptr, 0); if (g_evalDirty) { st::Evaluate(g_t, g_h); g_evalDirty = false; }
        std::vector<PlacedProbe> untouched, edited; ProbesInMap(untouched, edited);
        std::vector<st::Probe> want = st::ProbeLayout(g_t, g_h, g_probeSpacing, 1024), add;
        for (auto& p : want) { bool covered = false; for (auto& e : edited) covered = covered || st::InProbe(e.p, p.origin); if (!covered) add.push_back(p); }      // where you moved or resized one, yours stays
        const std::string res = st::kProbeQualities[std::clamp(g_probeQuality, 0, 2)];
        std::vector<std::string> drop; for (auto& u : untouched) drop.push_back(u.guid);
        rp::host->DeselectAll(rp::self); std::vector<ModToolsBrush> gone = ModelBrushes(drop); const char* label = "Place reflection probes";
        LARGE_INTEGER q; QueryPerformanceCounter(&q); std::string text = "{\n\"classname\" \"worldspawn\"\n}\n"; std::vector<std::string> guids; std::vector<const char*> names;
        for (size_t i = 0; i < add.size(); ++i) { text += st::ProbeText(add[i], res); guids.push_back(st::TileGuid(static_cast<uint64_t>(q.QuadPart), 700000 + static_cast<int>(i))); }
        for (auto& g : guids) names.push_back(g.c_str()); std::vector<size_t> none(names.size(), 0); const char* nothing = nullptr;
        rp::host->BeginUndo(rp::self, label);
        bool ok = gone.empty() || rp::host->DeleteBrushes(rp::self, gone.data(), gone.size(), label) != 0;
        if (ok && !add.empty()) ok = rp::host->ImportMapText(rp::self, text.c_str(), label) != 0 && rp::host->RestampImportedEntities(rp::self, names.data(), names.size(), &nothing, none.data()) == names.size();
        rp::host->EndUndo(rp::self); rp::host->DeselectAll(rp::self);
        size_t seen = 0; for (auto e : rp::FindEntitiesByGuid(guids)) seen += e != nullptr;
        std::vector<PlacedProbe> next = edited; for (size_t i = 0; i < add.size(); ++i) next.push_back({ guids[i], add[i] });
        g_probes = std::move(next); g_touched = true; rp::host->MarkMapModified(rp::self); rp::host->RequestRedraw(rp::self, MODTOOLS_VIEW_3D | MODTOOLS_VIEW_2D);
        rp::Log("probes: %zu placed, %zu found, %zu replaced, %zu edited by hand kept", add.size(), seen, untouched.size(), edited.size());
        if (!ok || seen != add.size()) { Status("The reflection probes did not arrive as expected (" + std::to_string(seen) + " of " + std::to_string(add.size()) + "). Press Ctrl+Z in Radiant and report it on the Super Terrain GitHub page."); return; }
        Status("Placed " + std::to_string(add.size()) + " reflection probes, about " + Num(g_probeSpacing) + " units apart" + (edited.empty() ? "" : ", and kept " + std::to_string(edited.size()) + " you changed by hand") + ". Move or resize any in Radiant; Place again only replaces the ones you have not touched. Bake lighting to see them.");
    }
    void OnRemoveProbes(void*)
    {
        if (g_stroke.on || rp::host->PrefabDepth(rp::self) > 0) return;
        std::vector<std::string> ids; for (auto& p : g_probes) ids.push_back(p.guid);
        rp::host->DeselectAll(rp::self); std::vector<ModToolsBrush> gone = ModelBrushes(ids);
        if (gone.empty()) { g_probes.clear(); Status("There are no reflection probes from Super Terrain in the map."); return; }
        const bool ok = rp::host->DeleteBrushes(rp::self, gone.data(), gone.size(), "Remove reflection probes") != 0;
        if (ok) { g_probes.clear(); g_touched = true; rp::host->MarkMapModified(rp::self); rp::host->RequestRedraw(rp::self, MODTOOLS_VIEW_3D | MODTOOLS_VIEW_2D); }
        Status(ok ? "Removed " + std::to_string(gone.size()) + " reflection probes placed by Super Terrain, including any you changed." : "Radiant could not remove the reflection probes.");
    }

    void OnRemove(void*)
    {
        if (g_stroke.on || rp::host->PrefabDepth(rp::self) > 0) return;
        rp::host->DeselectAll(rp::self); std::vector<ModToolsBrush> gone = Handles(AllGuids());
        std::vector<std::string> models = g_retired, clips = g_retiredClips; for (auto& p : g_put) { models.push_back(p.guid); if (!p.clip.empty()) clips.push_back(p.clip); } for (ModToolsBrush b : ModelBrushes(models)) gone.push_back(b); for (ModToolsBrush b : Handles(clips)) gone.push_back(b);
        if (gone.empty()) { Status("There are no terrain patches in the map."); return; }
        bool ok = rp::host->DeleteBrushes(rp::self, gone.data(), gone.size(), "Remove super terrain") != 0;
        if (ok) { for (auto& p : g_put) { Retire(p.guid); RetireClip(p.clip); } g_put.clear(); }
        g_active = -1; Status(ok ? "Removed the patches and clutter. The terrain itself is kept here." : "Radiant could not remove the patches.");
    }

    // ---------------------------------------------------------------- learning the patch format
    void ShowFormat()
    {
        if (!g_format) return;
        U()->SetLabelText(g_format, g_fmt.ok ? "Patch format: learned" : "Patch format: <b>not learned yet</b>. Make one flat terrain patch in the top view, select it, then press the button.");
    }
    void OnLearn(void*)
    {
        std::string err = "Select one flat terrain patch first.";
        for (ModToolsBrushInst inst : rp::SelectedBrushInsts())
        {
            ModToolsBrush b = rp::BrushOfInst(inst); if (!b) continue;
            ModToolsEntity e = rp::host->BrushOwner(rp::self, b); std::string text, raw; if (!e || !rp::WriteEntityTextWith(e, { b }, text)) continue;
            st::PatchTemplate t; if (!st::LearnPatch(text, rp::BrushGuid(b), t, err, &raw)) continue;
            std::wstring dir = rp::PluginDir() + L"\\";
            WriteFile_(dir + (t.hasColor ? L"sample_painted.txt" : L"sample_patch.txt"), raw);      // painted samples are what the materials stage needs
            if (t.hasColor || !t.sort.empty()) { Status("That is a blend patch. Learn from the ground patch instead. For this one, add a Blend Material layer and press Use selected."); return; }
            g_fmt = t; bool saved = WriteFile_(dir + L"patch_format.txt", st::SaveTemplate(t));
            g_material = t.material; U()->SetEditText(g_matEdit, g_material.c_str()); ShowFormat();
            Status(std::string("Learned the patch format from ") + std::to_string(t.rows) + " x " + std::to_string(t.cols) + " points of " + t.material + "." + (saved ? "" : " It could not be saved, so it must be learned again next time."));
            return;
        }
        Status(err);
    }

    void OnUseSelected(void*)
    {
        const int id = g_sel; Layer* l = Sel(); if (!l || l->type != st::LT_Material) return;
        for (ModToolsBrushInst inst : rp::SelectedBrushInsts())
        {
            ModToolsBrush b = rp::BrushOfInst(inst); ModToolsEntity e = b ? rp::host->BrushOwner(rp::self, b) : nullptr; std::string text; if (!e || !rp::WriteEntityTextWith(e, { b }, text)) continue;
            std::string m = st::MaterialOf(text, rp::BrushGuid(b)); if (m.empty()) continue;
            PushUndo(""); l = g_t.Find(id); l->material = m; g_layerDirty = true; Changed(); Status(l->name + " now uses " + m + "."); return;
        }
        Status("Select a patch or brush that has the material first.");
    }
    void OnLayerMat(void*, int) { Layer* l = Sel(); if (!l || l->type != st::LT_Material) return; std::string s = rp::EditText(g_layerMat); if (s == l->material) return; if (!s.empty() && !st::GoodMaterial(s)) { Status("A material name has no spaces or symbols."); g_layerDirty = true; return; } PushUndo(""); l->material = s; Changed(); }

    // ---------------------------------------------------------------- saving beside the map
    std::string SaveText()
    {
        std::string s = "SuperTerrainProject 1\nmaterial " + g_material + "\nflip " + (g_flip ? "1" : "0") + "\nblak " + (g_blak ? "1" : "0") + "\nfitspacing " + (g_fitSpacing ? "1" : "0") + "\n"; char b[256];
        for (auto& m : g_builds)
        {
            snprintf(b, sizeof b, "build %d %.10g %.10g %.10g %.10g %d %d ", m.tiles, m.spacing, m.origin[0], m.origin[1], m.origin[2], m.along ? 1 : 0, m.flip ? 1 : 0);
            s += b + (m.material.empty() ? std::string("-") : m.material); for (auto& g : m.guids) s += " " + g; s += "\n";
            for (auto& o : m.overs) { std::string l; for (size_t k = 0; k < o.guids.size(); ++k) if (!o.guids[k].empty()) l += " " + std::to_string(k) + " " + o.guids[k].back(); if (!l.empty()) s += "over " + std::to_string(o.layerId) + l + "\n"; }
        }
        if (!g_put.empty()) { s += "clutter"; for (auto& p : g_put) s += " " + std::to_string(p.layer) + " " + std::to_string(p.cell) + " " + std::to_string(p.key) + " " + p.guid; s += "\n"; }
        { std::string c; for (auto& p : g_put) if (!p.clip.empty()) c += " " + p.guid + " " + p.clip; if (!c.empty()) s += "clips" + c + "\n"; }      // which clip brush goes with which model
        snprintf(b, sizeof b, "probespacing %.10g %d\n", g_probeSpacing, g_probeQuality); s += b;
        for (auto& p : g_probes) { s += "probe " + p.guid; for (const double* v : { p.p.origin, p.p.lo, p.p.hi, p.p.blend }) for (int a = 0; a < 3; ++a) { snprintf(b, sizeof b, " %.10g", v[a]); s += b; } s += "\n"; }
        return s + "---\n" + st::SaveTerrain(g_t);
    }
    bool LoadText(const std::string& s, std::string& err)
    {
        std::istringstream in(s); std::string l; err = "The terrain file is damaged or from a newer version.";
        if (!std::getline(in, l) || l != "SuperTerrainProject 1") return false;
        std::string mat; bool flip = false, blak = false, fit = true; std::vector<PlacedProbe> probes; double probeSpacing = 2048; int probeQuality = 1; std::vector<Build> builds; std::vector<Put> put;
        while (std::getline(in, l) && l != "---")
        {
            std::istringstream r(l); std::string tag; r >> tag;
            if (tag == "material") r >> mat; else if (tag == "flip") { int v = 0; r >> v; flip = v != 0; } else if (tag == "blak") { int v = 0; r >> v; blak = v != 0; } else if (tag == "fitspacing") { int v = 1; r >> v; fit = v != 0; }
            else if (tag == "build")
            {
                Build b; int along = 0, f = 0; if (!(r >> b.tiles >> b.spacing >> b.origin[0] >> b.origin[1] >> b.origin[2] >> along >> f >> b.material) || b.tiles < 1 || b.tiles > st::kMaxTiles) return false;
                b.along = along != 0; b.flip = f != 0; if (b.material == "-") b.material.clear();
                std::string g; while (r >> g) b.guids.push_back(g); if (b.guids.size() != size_t(b.tiles) * b.tiles) return false; builds.push_back(std::move(b));
            }
            else if (tag == "clutter") { Put p; while (r >> p.layer >> p.cell >> p.key >> p.guid) put.push_back(p); }
            else if (tag == "probespacing") { r >> probeSpacing >> probeQuality; probeSpacing = std::clamp(probeSpacing, 256.0, 16384.0); probeQuality = std::clamp(probeQuality, 0, 2); }
            else if (tag == "probe") { PlacedProbe p; bool ok = static_cast<bool>(r >> p.guid); for (double* v : { p.p.origin, p.p.lo, p.p.hi, p.p.blend }) for (int a = 0; a < 3; ++a) ok = ok && static_cast<bool>(r >> v[a]); if (ok) probes.push_back(p); }
            else if (tag == "clips") { std::string m, c; while (r >> m >> c) for (auto& p : put) if (p.guid == m) p.clip = c; }
            else if (tag == "over" && !builds.empty())      // key and alpha stay unknown: the first change refreshes them
            {
                Build& b = builds.back(); Over o; o.guids.resize(b.guids.size()); o.alpha.resize(b.guids.size() * kPts); size_t k; std::string g; if (!(r >> o.layerId)) return false;
                while (r >> k >> g) { if (k >= o.guids.size()) return false; o.guids[k].push_back(g); } b.overs.push_back(std::move(o));
            }
        }
        size_t at = s.find("\n---\n"); st::Terrain t; if (at == std::string::npos || !st::LoadTerrain(s.substr(at + 5), t, err)) return false;
        g_t = std::move(t); g_material = mat; g_flip = flip; g_blak = blak; g_fitSpacing = fit; g_probes = std::move(probes); g_probeSpacing = probeSpacing; g_probeQuality = probeQuality; g_builds = std::move(builds); g_put = std::move(put); return true;
    }
    bool LoadPicture(const std::wstring& path, st::Image& im, std::string& err)
    {
        std::string bytes; if (!ReadFile_(path, bytes)) { err = "The picture could not be opened."; return false; }
        if (!(bytes.compare(0, 4, "\x89PNG") == 0 ? st::DecodePng(bytes, im, err) : st::DecodeRaw16(bytes, im, err))) return false;
        st::Shrink(im, 1025); return true;
    }
    std::wstring ProjectPath(const std::wstring& map) { return map + L".superterrain"; }
    void ResetView() { g_undo.clear(); g_redo.clear(); g_lastUndo.clear(); g_stroke = Stroke(); g_drag = KnotDrag(); g_knot = -1; g_haveClone = false; g_sel = g_t.layers.empty() ? 0 : g_t.layers.back().id; g_treeDirty = g_layerDirty = g_sizeDirty = true; g_evalDirty = true; g_touched = false; g_active = -1; g_pollAt = 0; g_pushDirty = false; }

    void ListBiomes(const std::string& pick);
    void OnMapLoaded(const wchar_t* path)
    {
        std::string s, err; g_builds.clear(); g_put.clear(); g_retired.clear(); g_retiredClips.clear(); g_batch = 0; g_model = 0; g_rule = 0; g_scanDue = true; st::SetObjects({}); g_t = st::NewTerrain(); g_flip = false; g_material = g_fmt.material; std::string msg = "New terrain. Shape it, then press Build in map.";
        if (path && *path && ReadFile_(ProjectPath(path), s))
        {
            if (LoadText(s, err))
            {
                msg = "Loaded this map's terrain.";
                for (auto& l : g_t.layers) if (l.type == st::LT_Image && !l.imagePath.empty()) if (!LoadPicture(Wide(l.imagePath), l.image, err)) msg = "Loaded this map's terrain, but not the heightmap " + l.imagePath + ". Pick it again before editing.";
            }
            else
            {
                CopyFileW(ProjectPath(path).c_str(), (ProjectPath(path) + L".bad").c_str(), FALSE);      // saving the map must not destroy it
                msg = err + " A copy was kept as .superterrain.bad.";
            }
        }
        ResetView(); ListBiomes(""); Status(msg);
    }
    void SaveBeside(const std::wstring& map)
    {
        bool fresh = g_builds.empty() && !g_touched && GetFileAttributesW(ProjectPath(map).c_str()) == INVALID_FILE_ATTRIBUTES;
        if (fresh) return;      // never used in this map: leave no file
        if (WriteFile_(ProjectPath(map), SaveText())) Status("Saved the terrain with the map."); else Status("The terrain file could not be written beside the map.");
    }
    void OnMapSaved(const wchar_t* path, int autosave, int selectedOnly) { if (path && *path && !autosave && !selectedOnly && rp::host->PrefabDepth(rp::self) == 0) SaveBeside(path); }

    // ---------------------------------------------------------------- looking at and painting in the 3D view
    // From the drawn frame: where three known points land on the screen gives the way from a pixel back to a ray
    void CaptureView(const ModToolsDrawContext* c)
    {
        g_view.ok = false;
        const float d = 0.01745329f, yaw = c->cam.angles[1] * d; float w = float(c->width), h = float(c->height);
        for (float sign : { 1.0f, -1.0f })      // the pitch sign is found, not assumed
        {
            View v; const float p = c->cam.angles[0] * d * sign, cp = cosf(p), sp = sinf(p);
            v.f[0] = cp * cosf(yaw); v.f[1] = cp * sinf(yaw); v.f[2] = sp; v.r[0] = sinf(yaw); v.r[1] = -cosf(yaw); v.r[2] = 0;
            v.u[0] = -sp * cosf(yaw); v.u[1] = -sp * sinf(yaw); v.u[2] = cp;
            float a[3], b[3], e[3], x1, y1, x2, y2; for (int i = 0; i < 3; ++i) { v.eye[i] = c->cam.origin[i]; a[i] = v.eye[i] + v.f[i] * 1000; b[i] = a[i] + v.r[i] * 100; e[i] = a[i] + v.u[i] * 100; }
            if (!rp::host->Project(rp::self, a, &v.cx, &v.cy) || !rp::host->Project(rp::self, b, &x1, &y1) || !rp::host->Project(rp::self, e, &x2, &y2)) continue;
            v.sx = (x1 - v.cx) / 100; v.sy = (y2 - v.cy) / 100;
            if (std::fabs(v.cx - w / 2) > w * 0.05f + 4 || std::fabs(v.cy - h / 2) > h * 0.05f + 4 || std::fabs(v.sx) < 1e-5f || std::fabs(v.sy) < 1e-5f) continue;
            v.ok = true; g_view = v; return;
        }
    }
    bool Pick(int px, int py, double hit[3], const std::vector<float>* ground = nullptr)
    {
        const std::vector<float>& h = ground ? *ground : g_h; if (!g_view.ok || h.size() != size_t(g_t.N()) * g_t.N()) return false;
        const double a = (px - g_view.cx) / g_view.sx, b = (py - g_view.cy) / g_view.sy; double o[3], d[3], len = 0;
        for (int i = 0; i < 3; ++i) { o[i] = g_view.eye[i]; d[i] = g_view.f[i] * 1000 + g_view.r[i] * a + g_view.u[i] * b; len += d[i] * d[i]; }
        len = std::sqrt(len); for (double& v : d) v /= len;
        return st::RayHit(g_t, h, o, d, hit);
    }
    // where a point of the map is on the 3D view, the way Pick sees it
    bool OnScreen(const double p[3], double& x, double& y)
    {
        if (!g_view.ok) return false; double a = 0, b = 0, z = 0; for (int i = 0; i < 3; ++i) { const double q = p[i] - g_view.eye[i]; z += q * g_view.f[i]; a += q * g_view.r[i]; b += q * g_view.u[i]; }
        if (z < 1) return false; x = g_view.cx + a / z * 1000 * g_view.sx; y = g_view.cy + b / z * 1000 * g_view.sy; return true;
    }
    bool SculptReady() { return g_sculpt && PaneOpen() && rp::host->PrefabDepth(rp::self) == 0 && !rp::host->IsReloading(rp::self); }
    double GX(const double* p) { return (p[0] - g_t.origin[0]) / g_t.spacing; }
    double GY(const double* p) { return (p[1] - g_t.origin[1]) / g_t.spacing; }

    void Dab(double dt)
    {
        Layer* l = g_t.Find(g_stroke.layer); if (!l) return;
        const int n = g_t.N(); const size_t count = size_t(n) * n;
        std::vector<float>& field = g_stroke.mask ? l->mask : l->content; if (field.size() != count) return;
        st::Dab d; d.mode = g_mode; d.gx = GX(g_hit); d.gy = GY(g_hit); d.radius = g_size / 2 / g_t.spacing; d.softness = g_soft; d.strength = g_strength; d.dt = dt; d.invert = g_stroke.invert;
        d.value = g_mode == st::BR_Flatten ? g_stroke.target : g_stroke.mask ? (g_value > 1 ? 1 : g_value) : g_mode == st::BR_Set ? g_value - g_t.origin[2] : g_value;
        d.unit = g_t.spacing; d.cdx = g_stroke.cdx; d.cdy = g_stroke.cdy; d.source = &g_stroke.start; d.stamp = &g_stamp; d.turn = g_spin ? std::fmod(g_stroke.stamps * 2.39996 + g_hit[0] * 0.013 + g_hit[1] * 0.029, 6.283185307) : 0;
        if (g_stroke.paint)      // works on what shows, the layer stores the difference to its rules
        {
            d.lo = 0; d.hi = 1; d.value = g_mode == st::BR_Flatten ? g_stroke.target : std::max(0.0, std::min(1.0, g_value));
            std::vector<float> now(count); for (size_t i = 0; i < count; ++i) now[i] = std::max(0.0f, std::min(1.0f, g_stroke.below[i] + l->content[i]));
            st::Rect r = st::ApplyDab(now, n, d); if (r.Empty()) return;
            for (int y = r.y0; y <= r.y1; ++y) for (int x = r.x0; x <= r.x1; ++x) { size_t i = size_t(y) * n + x; l->content[i] = now[i] - g_stroke.below[i]; if (g_alpha.size() == count) g_alpha[i] = now[i] * static_cast<float>(l->opacity); }
            g_touched = true; Later(); return;
        }
        if (g_stroke.mask) { d.lo = 0; d.hi = 1; st::ApplyDab(field, n, d); Changed(); return; }
        // the brush works on the ground as it stands at this layer, and the layer stores the difference
        std::vector<float> work(count); for (size_t i = 0; i < count; ++i) work[i] = g_stroke.below[i] + field[i];
        st::Rect r = st::ApplyDab(work, n, d); if (r.Empty()) return;
        for (int y = r.y0; y <= r.y1; ++y) for (int x = r.x0; x <= r.x1; ++x)
        {
            size_t i = size_t(y) * n + x; float now = work[i] - g_stroke.below[i];
            g_h[i] += (now - field[i]) * static_cast<float>(l->opacity) * (l->mask.size() == count ? l->mask[i] : 1.0f); field[i] = now;
        }
        g_touched = g_pushDirty = true;
        int tx = static_cast<int>(d.gx) / st::kTileQuads, ty = static_cast<int>(d.gy) / st::kTileQuads;
        g_cursorTile = std::max(0, std::min(g_t.tiles - 1, ty)) * g_t.tiles + std::max(0, std::min(g_t.tiles - 1, tx));
    }
    // dragging a stamp: another one each time the cursor has moved far enough from the last
    void DragStamp()
    {
        const double to[3] = { g_hit[0], g_hit[1], g_hit[2] }, gap = std::max(g_t.spacing, g_size * g_gap);
        for (int i = 0; i < 64; ++i)
        {
            const double dx = to[0] - g_stroke.stamp[0], dy = to[1] - g_stroke.stamp[1], len = std::sqrt(dx * dx + dy * dy); if (len < gap) break;
            for (int k = 0; k < 2; ++k) g_hit[k] = g_stroke.stamp[k] += (k ? dy : dx) * gap / len;
            ++g_stroke.stamps; Dab(1);
        }
        std::copy(to, to + 3, g_hit);
    }
    void EndStroke()
    {
        if (g_drag.on) { g_drag = KnotDrag(); g_evalDirty = true; g_evalAt = 0; Later(); g_layerDirty = true; if (GetCapture() == g_cam) ReleaseCapture(); }
        if (!g_stroke.on) return;
        const bool paint = g_stroke.paint; g_stroke = Stroke(); Later(); if (paint) g_overAt = 0; else { g_evalDirty = true; g_evalAt = 0; }      // layers above (erosion, smooth) catch up now
        if (GetCapture() == g_cam) ReleaseCapture();
    }
    // ---------------------------------------------------------------- spline points in the 3D view
    Layer* Spline() { Layer* l = Sel(); return l && l->type == st::LT_Spline ? l : nullptr; }
    void WorldOf(double x, double y, double z, double p[3]) { p[0] = x + g_t.origin[0]; p[1] = y + g_t.origin[1]; p[2] = z + g_t.origin[2]; }
    // the knot under the cursor, else -1
    int KnotAt(const Layer& l, int px, int py)
    {
        int best = -1; double near2 = 14 * 14; for (size_t i = 0; i < l.knots.size(); ++i) { double w[3], x, y; WorldOf(l.knots[i].x, l.knots[i].y, l.knots[i].z, w); if (!OnScreen(w, x, y)) continue; const double d = (x - px) * (x - px) + (y - py) * (y - py); if (d < near2) { near2 = d; best = static_cast<int>(i); } }
        return best;
    }
    // the knot the curve under the cursor comes after, with the place on the curve, else -1
    int CurveAt(const Layer& l, int px, int py, st::Knot& at)
    {
        std::vector<st::CurvePt> c; st::SplineCurve(l, 24, c); if (c.size() < 2) return -1; int best = -1; double near2 = 9 * 9;
        for (auto& k : c) { double w[3], x, y; WorldOf(k.x, k.y, k.z, w); if (!OnScreen(w, x, y)) continue; const double d = (x - px) * (x - px) + (y - py) * (y - py); if (d < near2) { near2 = d; best = k.seg; at.x = k.x; at.y = k.y; at.z = k.z; } }
        return best;
    }
    double Below(const std::vector<float>& h, double x, double y) { return st::HeightAt(h, g_t.N(), x / g_t.spacing, y / g_t.spacing); }
    bool BeginKnot(int px, int py, bool shift)
    {
        const int id = g_sel; Layer* l = Spline(); if (!l) return false; if (!l->on || l->opacity < 0.01) { Status("This layer is switched off or fully see-through."); return true; }
        const int hit = KnotAt(*l, px, py);
        if (shift) { if (hit < 0) return g_hover; PushUndo(""); l = g_t.Find(id); l->knots.erase(l->knots.begin() + hit); g_knot = std::min(hit, static_cast<int>(l->knots.size()) - 1); g_layerDirty = true; Changed(); Status("Deleted the point."); return true; }
        st::Knot on; const int seg = hit < 0 ? CurveAt(*l, px, py, on) : -1; if (hit < 0 && seg < 0 && !g_hover) return false;
        if (hit < 0 && l->knots.size() >= 200) { Status("A spline holds up to 200 points. Add another Spline layer to go on."); return true; }
        KnotDrag d; d.ground = g_h; st::Evaluate(g_t, d.below, g_t.IndexOf(id));
        if (hit >= 0) g_knot = hit;
        else
        {
            PushUndo(""); d.moved = true; l = g_t.Find(id); const int n = static_cast<int>(l->knots.size());
            if (seg >= 0) { g_knot = seg + 1; l->knots.insert(l->knots.begin() + g_knot, on); }
            else { st::Knot k; k.x = g_hit[0] - g_t.origin[0]; k.y = g_hit[1] - g_t.origin[1]; k.z = Below(d.below, k.x, k.y); const bool front = g_knot == 0 && n > 1; l->knots.insert(front ? l->knots.begin() : l->knots.end(), k); g_knot = front ? 0 : n; }
            Changed();
        }
        const st::Knot& k = l->knots[size_t(g_knot)]; d.on = true; d.layer = id; d.lift = k.z - Below(d.below, k.x, k.y); double p[3]; if (Pick(px, py, p, &d.ground)) { d.off[0] = k.x - (p[0] - g_t.origin[0]); d.off[1] = k.y - (p[1] - g_t.origin[1]); }
        g_drag = std::move(d); g_layerDirty = true; return true;
    }
    void DragKnot(int px, int py)
    {
        Layer* l = g_t.Find(g_drag.layer); double p[3]; if (!l || g_knot < 0 || g_knot >= static_cast<int>(l->knots.size()) || !Pick(px, py, p, &g_drag.ground)) return;
        const double x = std::max(0.0, std::min(g_t.Size(), p[0] - g_t.origin[0] + g_drag.off[0])), y = std::max(0.0, std::min(g_t.Size(), p[1] - g_t.origin[1] + g_drag.off[1])); const st::Knot& was = l->knots[size_t(g_knot)];
        if (std::fabs(x - was.x) + std::fabs(y - was.y) < (g_drag.moved ? 0.5 : 4)) return;      // a click that only selects does not move it
        if (!g_drag.moved) { PushUndo(""); g_drag.moved = true; l = g_t.Find(g_drag.layer); }
        st::Knot& k = l->knots[size_t(g_knot)]; k.x = x; k.y = y; k.z = Below(g_drag.below, x, y) + g_drag.lift; Changed();      // keeps its height above the ground it is on
    }
    void DrawSpline(const Layer& l, bool cam)
    {
        std::vector<st::CurvePt> c; st::SplineCurve(l, std::max(32.0, l.p[st::SP_Width] / 8), c); const double hw = l.p[st::SP_Width] / 2; auto pt = [&](double x, double y, double z, float p[3]) { double w[3]; WorldOf(x, y, z + 4, w); for (int i = 0; i < 3; ++i) p[i] = float(w[i]); };
        float a[3], b[3], e[2][3], f[2][3];
        for (size_t i = 0; i < c.size() && c.size() > 1; ++i)
        {
            const st::CurvePt& p = c[i ? i - 1 : 0], & q = c[std::min(i + 1, c.size() - 1)]; const double dx = q.x - p.x, dy = q.y - p.y, len = std::max(1e-6, std::hypot(dx, dy)); pt(c[i].x, c[i].y, c[i].z, b);
            for (int s = 0; s < 2; ++s) { const double o = s ? hw : -hw; pt(c[i].x - dy / len * o, c[i].y + dx / len * o, c[i].z, f[s]); if (i) rp::host->DrawWorldLine(rp::self, e[s], f[s], 0xA05090F0u); std::copy(f[s], f[s] + 3, e[s]); }
            if (i) rp::host->DrawWorldLine(rp::self, a, b, 0xFF3070FFu); std::copy(b, b + 3, a);
        }
        for (size_t i = 0; i < l.knots.size(); ++i)      // a box that stays about the same size on screen
        {
            const st::Knot& k = l.knots[i]; double w[3], r = 24; WorldOf(k.x, k.y, k.z, w); if (cam) { double z = 0; for (int q = 0; q < 3; ++q) z += (w[q] - g_view.eye[q]) * g_view.f[q]; r = std::max(4.0, z * 0.007); }
            const uint32_t col = static_cast<int>(i) == g_knot ? 0xFFFFE040u : 0xFFFF40E0u; float v[8][3]; for (int q = 0; q < 8; ++q) { v[q][0] = float(w[0] + (q & 1 ? r : -r)); v[q][1] = float(w[1] + (q & 2 ? r : -r)); v[q][2] = float(w[2] + (q & 4 ? r : -r)); }
            for (int q = 0; q < 8; ++q) for (int bit = 1; bit < 8; bit <<= 1) if (!(q & bit)) rp::host->DrawWorldLine(rp::self, v[q], v[q | bit], col);
        }
    }

    bool BeginStroke(bool shift, bool alt)
    {
        if (!g_hover) return false;
        if (alt)      // pick up a height, or the place to clone from
        {
            if (g_mode == st::BR_Clone) { g_haveClone = true; g_clone[0] = GX(g_hit); g_clone[1] = GY(g_hit); Status("Clone source set. Now paint somewhere else."); }
            else { g_value = std::floor(g_hit[2] + 0.5); g_layerDirty = true; Status("Picked height " + Num(g_value) + "."); }
            return true;
        }
        Layer* l = Sel();
        if (!l) { Status("Pick a layer first."); return true; }
        if (!g_t.Shows(*l) || l->opacity < 0.01) { Status("This layer or its biome is switched off or fully see-through."); return true; }
        const bool paint = st::Paints(l->type);
        if (!paint && !g_editMask && l->type != st::LT_Paint) { Status("Only Paint Height, Blend Material, Clutter and Biome layers can be painted, and Spline layers drawn. Add one, or switch to Edit alpha to mask this layer."); return true; }
        if ((paint || g_editMask) && (g_mode == st::BR_Clone || g_mode == st::BR_Stamp)) { Status("Clone and Stamp work on height only. Use Raise / lower to paint."); return true; }
        if (g_mode == st::BR_Clone && !g_haveClone) { Status("Hold Alt and click the place to copy from first."); return true; }
        if (g_mode == st::BR_Stamp && g_stamp.Empty()) { Status("Pick a stamp picture first."); return true; }
        PushUndo(""); Stroke s; s.on = true; s.paint = paint; s.mask = !paint && g_editMask; s.invert = shift; s.layer = l->id; s.last = GetTickCount64();
        const size_t count = size_t(g_t.N()) * g_t.N();
        if (s.paint) { if (l->content.size() != count) l->content.assign(count, 0.0f); st::MaterialRules(g_t, *l, g_h, s.below); st::MaterialAlpha(g_t, *l, g_h, g_alpha); s.target = st::HeightAt(g_alpha, g_t.N(), GX(g_hit), GY(g_hit)); }
        else if (s.mask) { if (l->mask.size() != count) l->mask.assign(count, 1.0f); s.target = st::HeightAt(l->mask, g_t.N(), GX(g_hit), GY(g_hit)); }
        else
        {
            st::Evaluate(g_t, s.below, g_t.IndexOf(l->id)); s.start = s.below; for (size_t i = 0; i < count; ++i) s.start[i] += l->content[i];
            s.target = st::HeightAt(s.start, g_t.N(), GX(g_hit), GY(g_hit)); s.cdx = g_clone[0] - GX(g_hit); s.cdy = g_clone[1] - GY(g_hit);
        }
        s.stamp[0] = g_hit[0]; s.stamp[1] = g_hit[1]; g_stroke = std::move(s); Dab(g_mode == st::BR_Stamp ? 1 : 0.016); return true;
    }

    LRESULT CALLBACK CamProc(HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR)
    {
        try
        {
            const bool ready = SculptReady();
            if (ready && (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK))
            {
                g_hover = Pick(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), g_hit);
                if (Spline() && !g_editMask) { if (BeginKnot(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), (wp & MK_SHIFT) != 0)) { if (g_drag.on) SetCapture(w); return 0; } }
                else if (BeginStroke((wp & MK_SHIFT) != 0, GetKeyState(VK_MENU) < 0)) { if (g_stroke.on) SetCapture(w); return 0; }
            }
            if (g_drag.on && m == WM_MOUSEMOVE) { DragKnot(GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0; }
            if (g_drag.on && m == WM_LBUTTONUP) { EndStroke(); return 0; }
            if (g_stroke.on && m == WM_MOUSEMOVE) { double p[3]; g_hover = Pick(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), p); if (g_hover) std::copy(p, p + 3, g_hit); return 0; }
            if (g_stroke.on && m == WM_LBUTTONUP) { EndStroke(); return 0; }
            if (m == WM_CAPTURECHANGED || m == WM_CANCELMODE || m == WM_KILLFOCUS) EndStroke();
            if (m == WM_NCDESTROY) { EndStroke(); RemoveWindowSubclass(w, CamProc, id); if (g_cam == w) g_cam = nullptr; }
        }
        catch (...) { g_stroke = Stroke(); g_drag = KnotDrag(); g_sculpt = false; rp::Log("the 3D brush failed and was switched off"); }
        return DefSubclassProc(w, m, wp, lp);
    }
    void Detach() { EndStroke(); if (g_cam && IsWindow(g_cam)) RemoveWindowSubclass(g_cam, CamProc, kSubclass); g_cam = nullptr; }
    void Attach()
    {
        HWND now = static_cast<HWND>(rp::host->CamWindow(rp::self)); if (now == g_cam) return;
        Detach(); if (now && IsWindow(now) && SetWindowSubclass(now, CamProc, kSubclass, 0)) g_cam = now;
    }

    void Ground(double x, double y, float p[3]) { p[0] = float(x); p[1] = float(y); p[2] = float(g_t.origin[2] + st::HeightAt(g_h, g_t.N(), (x - g_t.origin[0]) / g_t.spacing, (y - g_t.origin[1]) / g_t.spacing) + 2); }
    void Ring(double radius, uint32_t argb)
    {
        float a[3], b[3]; bool had = false; const double size = g_t.Size();
        for (int i = 0; i <= 64; ++i)
        {
            double t = i * 6.283185307 / 64, x = g_hit[0] + cos(t) * radius, y = g_hit[1] + sin(t) * radius;
            bool in = x >= g_t.origin[0] && y >= g_t.origin[1] && x <= g_t.origin[0] + size && y <= g_t.origin[1] + size;
            if (in) { Ground(x, y, b); if (had) rp::host->DrawWorldLine(rp::self, a, b, argb); std::copy(b, b + 3, a); } had = in;
        }
    }
    void OnDraw(const ModToolsDrawContext* c)
    {
        if (!c) return;
        if (c->view == 1) CaptureView(c);
        if (!PaneOpen() || rp::host->PrefabDepth(rp::self) > 0 || g_h.size() != size_t(g_t.N()) * g_t.N()) return;
        const double x0 = g_t.origin[0], y0 = g_t.origin[1], size = g_t.Size(); float a[3], b[3];
        const bool wire = c->view == 1 && (g_wire || g_active < 0 || !Fits()); const int cells = wire ? 48 : 32;
        for (int k = 0; k <= cells; k += wire ? 1 : cells) for (int i = 0; i < cells; ++i) for (int way = 0; way < 2; ++way)
        {
            double s = size * k / cells, p = size * i / cells, q = size * (i + 1) / cells;
            Ground(x0 + (way ? s : p), y0 + (way ? p : s), a); Ground(x0 + (way ? s : q), y0 + (way ? q : s), b);
            rp::host->DrawWorldLine(rp::self, a, b, k == 0 || k == cells ? 0xFFE8A0FFu : 0x8090C8D8u);
        }
        Layer* l = Sel(); if (l && l->type == st::LT_Spline && !l->knots.empty() && (c->view != 1 || g_view.ok)) DrawSpline(*l, c->view == 1);
        if (c->view != 1) return;
        if (l && st::Paints(l->type) && g_alpha.size() == g_h.size() && (g_stroke.paint || g_active < 0 || !Fits()))      // while painting, and before there are patches
        {
            const int m = 64; const double q = double(g_t.N() - 1) / m;
            for (int y = 0; y < m; ++y) for (int x = 0; x < m; ++x)
            {
                float v = st::HeightAt(g_alpha, g_t.N(), (x + .5) * q, (y + .5) * q); if (v < 0.02f) continue; uint32_t col = uint32_t(30 + v * 130) << 24 | 0x30E070u; float p[4][3];
                for (int k = 0; k < 4; ++k) Ground(x0 + size * (x + (k & 1)) / m, y0 + size * (y + (k >> 1)) / m, p[k]);
                rp::host->DrawWorldTriangle(rp::self, p[0], p[1], p[2], col); rp::host->DrawWorldTriangle(rp::self, p[2], p[1], p[3], col);
            }
        }
        else if (g_editMask && l && rp::Has(&rp::host->DrawWorldTriangle) && rp::host->DrawWorldTriangle)      // green = this layer shows, red = hidden
        {
            const int m = 48; const bool has = l->mask.size() == g_h.size();
            for (int y = 0; y < m; ++y) for (int x = 0; x < m; ++x)
            {
                float v = has ? st::HeightAt(l->mask, g_t.N(), (x + .5) * (g_t.N() - 1) / m, (y + .5) * (g_t.N() - 1) / m) : 1.0f;
                uint32_t col = 0x60000000u | uint32_t((1 - v) * 255) << 16 | uint32_t(v * 200) << 8; float p[4][3];
                for (int q = 0; q < 4; ++q) Ground(x0 + size * (x + (q & 1)) / m, y0 + size * (y + (q >> 1)) / m, p[q]);
                rp::host->DrawWorldTriangle(rp::self, p[0], p[1], p[2], col); rp::host->DrawWorldTriangle(rp::self, p[2], p[1], p[3], col);
            }
        }
        if (g_showObjects && l && st::Paints(l->type))      // what counts as an object, at most as many lines as stay quick
        {
            int left = 6000; for (auto& f : st::Objects())
            {
                const size_t n = f.o.size(); bool in = false; for (auto& q : f.o) in = in || (q.first > x0 && q.second > y0 && q.first < x0 + size && q.second < y0 + size); if (!in || n < 3) continue; if ((left -= static_cast<int>(n)) < 0) break;
                for (size_t i = 0; i < n; ++i) { const auto& q = f.o[i], & e = f.o[(i + 1) % n]; float u[3] = { float(q.first), float(q.second), float(f.z1 + 1) }, v[3] = { float(e.first), float(e.second), float(f.z1 + 1) }; rp::host->DrawWorldLine(rp::self, u, v, 0xFFFF8030u); }
            }
        }
        if (SculptReady() && g_hover && (!l || l->type != st::LT_Spline || g_editMask)) { Ring(g_size / 2, 0xFF40E8E0u); Ring(g_size / 2 * (1 - g_soft), 0xA040E8E0u); }
    }

    // ---------------------------------------------------------------- the panel
    int ToSlider(double v, double lo, double hi) { double t = (v - lo) / (hi - lo) * 1000; return static_cast<int>(std::floor((t < 0 ? 0 : t > 1000 ? 1000 : t) + 0.5)); }
    void ShowRow(Row& r, double v, double lo, double hi) { U()->SliderSetValue(r.slider, ToSlider(v, lo, hi)); U()->SetEditText(r.edit, Num(v).c_str()); }
    // Widgets report changes the code makes too. A slider that already stands where the value is says nothing new
    bool SliderNew(double& v, int pos, double lo, double hi) { if (pos == ToSlider(v, lo, hi)) return false; v = lo + (hi - lo) * pos / 1000; return true; }

    struct BrushVal { double* v; double lo, hi; Row* r; };
    BrushVal g_bv[5] = { { &g_size, kMinBrush, kMaxBrush, &g_bSize }, { &g_soft, 0, 1, &g_bSoft }, { &g_strength, 0, 1, &g_bStrength }, { &g_value, -4096, 4096, &g_bValue }, { &g_gap, 0.1, 4, &g_bGap } };
    void OnBrushSlider(void* u, int pos)
    {
        BrushVal& b = g_bv[reinterpret_cast<intptr_t>(u)];
        if (b.v == &g_size) { double root = std::sqrt((g_size - b.lo) / (b.hi - b.lo)); if (!SliderNew(root, pos, 0, 1)) return; g_size = b.lo + root * root * (b.hi - b.lo); }      // finer at the small end
        else if (!SliderNew(*b.v, pos, b.lo, b.hi)) return;
        U()->SetEditText(b.r->edit, Num(*b.v).c_str());
    }
    void ShowBrush() { for (auto& b : g_bv) { if (b.v == &g_size) { U()->SliderSetValue(b.r->slider, ToSlider(std::sqrt((g_size - b.lo) / (b.hi - b.lo)), 0, 1)); U()->SetEditText(b.r->edit, Num(g_size).c_str()); } else ShowRow(*b.r, *b.v, b.lo, b.hi); } }
    void OnBrushEdit(void* u, int)
    {
        BrushVal& b = g_bv[reinterpret_cast<intptr_t>(u)]; double v; std::string s = rp::EditText(b.r->edit);
        if (s == Num(*b.v)) return;
        if (ParseNum(s, v)) *b.v = std::max(b.lo, std::min(b.hi, v)); ShowBrush();
    }

    void OnParamSlider(void* u, int pos)
    {
        const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); Layer* l = Sel(); if (!l || i >= st::Type(l->type).params) return;
        const st::ParamDef& d = st::Type(l->type).p[i]; double v = l->p[i]; if (!SliderNew(v, pos, d.lo, d.hi)) return;
        if (d.whole) v = std::floor(v + 0.5); if (v == l->p[i]) return;
        PushUndo("param" + std::to_string(l->id) + "." + std::to_string(i)); l->p[i] = v; U()->SetEditText(g_row[i].edit, Num(v).c_str()); Changed();
    }
    void OnParamEdit(void* u, int)
    {
        const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); Layer* l = Sel(); if (!l || i >= st::Type(l->type).params) return;
        const st::ParamDef& d = st::Type(l->type).p[i]; double v; std::string s = rp::EditText(g_row[i].edit); if (s == Num(l->p[i])) return;
        if (ParseNum(s, v)) { v = std::max(d.lo, std::min(d.hi, d.whole ? std::floor(v + 0.5) : v)); PushUndo(""); l->p[i] = v; Changed(); } g_layerDirty = true;
    }
    void OnOpacitySlider(void*, int pos) { Layer* l = Sel(); if (!l) return; double v = l->opacity; if (!SliderNew(v, pos, 0, 1)) return; PushUndo("opacity" + std::to_string(l->id)); l->opacity = v; U()->SetEditText(g_opacity.edit, Num(v).c_str()); Changed(); }
    void OnOpacityEdit(void*, int) { Layer* l = Sel(); if (!l) return; double v; std::string s = rp::EditText(g_opacity.edit); if (s == Num(l->opacity)) return; if (ParseNum(s, v)) { PushUndo(""); l->opacity = std::max(0.0, std::min(1.0, v)); Changed(); } g_layerDirty = true; }
    void OnBlend(void*, int v) { Layer* l = Sel(); if (!l || v < 0 || v == l->blend || !st::Type(l->type).generator) return; PushUndo(""); l->blend = v; Changed(); }
    void OnName(void*, int) { Layer* l = Sel(); if (!l) return; std::string s = rp::EditText(g_name); if (s.empty() || s == l->name) return; PushUndo(""); l->name = s; g_treeDirty = true; }

    // ---------------------------------------------------------------- the models of a clutter layer
    bool g_filling = false;
    Layer* Clutter() { Layer* l = Sel(); return l && st::Scatters(l->type) ? l : nullptr; }
    st::Model* SelModel() { Layer* l = Clutter(); return l ? l->FindModel(g_model) : nullptr; }
    struct NewModel { std::string first; double second = 0, height = 0; };      // name, half its width, height above its origin (at size 1)
    void AddModels(const std::vector<NewModel>& list)
    {
        Layer* l = Clutter(); if (!l || g_stroke.on) return; std::vector<NewModel> add;
        for (auto& m : list) { bool known = false; for (auto& x : l->models) known = known || Lower(x.name) == Lower(m.first); for (auto& x : add) known = known || Lower(x.first) == Lower(m.first); if (!known) add.push_back(m); }
        if (add.empty()) { Status("This layer already has that model."); return; }
        PushUndo(""); l = Sel(); for (auto& m : add) g_model = l->AddModel(m.first, m.second, m.height).id;
        g_layerDirty = true; Changed(); Status("Added " + (add.size() == 1 ? add[0].first : std::to_string(add.size()) + (l->type == st::LT_FX ? " effects" : " models")) + ". Paint the ground to place it, or raise Auto cover." + (l->type == st::LT_FX ? " FX start sparse (about 1024 units apart, at most 48 a layer) because each one costs performance." : ""));
    }
    void OnModelSel(void*)
    {
        std::vector<NewModel> list; std::unordered_set<std::string> seen;
        for (auto& s : rp::GetSelection())
        {
            if (!seen.insert(s.entityGuid).second || seen.size() > 64) continue; auto e = rp::FindEntitiesByGuid({ s.entityGuid }); std::string t; if (e.empty() || !e[0] || e[0] == rp::host->WorldEntity(rp::self) || !rp::WriteEntityText(e[0], t)) continue;
            auto keys = rp::ParseKeys(t); const bool wantFx = Clutter() && Clutter()->type == st::LT_FX;
            if (wantFx) { const std::string f = rp::FindKey(keys, "fxdef"); if (rp::FindKey(keys, "classname") == "fx" && st::GoodMaterial(f)) list.push_back({ f, 0, 0 }); continue; }
            const std::string m = rp::FindKey(keys, "model"); if (rp::FindKey(keys, "classname") != "misc_model" || !st::GoodMaterial(m)) continue;
            double scale = 1; if (!ParseNum(rp::FindKey(keys, "modelscale"), scale) || scale <= 0) scale = 1;
            double org[3] = { 0, 0, s.mins[2] }; { std::istringstream o(rp::FindKey(keys, "origin")); o >> org[0] >> org[1] >> org[2]; }
            list.push_back({ m, std::max(s.maxs[0] - s.mins[0], s.maxs[1] - s.mins[1]) / 2 / scale, (s.maxs[2] - org[2]) / scale });      // its width gives fitting spacing, its height the clip's
        }
        if (list.empty()) { Status(Clutter() && Clutter()->type == st::LT_FX ? "Select one or more fx entities in the map first, or type an effect's name and press Add by name." : "Select one or more models in the map first. Place one with Radiant's own tools if you have none yet."); return; } AddModels(list);
    }
    void SetModel(st::Model& m, int i, double v);
    // The clip of the model picked in the list, fitted to a brush the user drew around one placed copy of it
    void OnClipFromBrush(void*)
    {
        st::Model* m = SelModel(); if (!m) { Status("Pick a model in the layer's list first."); return; }
        ModToolsEntity world = rp::host->WorldEntity(rp::self); ModToolsBrush brush = nullptr; double org[3] = {}, scale = 1; int models = 0, brushes = 0;
        for (ModToolsBrushInst inst : rp::SelectedBrushInsts())
        {
            ModToolsBrush b = rp::BrushOfInst(inst); if (!b) continue; ModToolsEntity e = rp::host->BrushOwner(rp::self, b);
            if (e == world) { brush = b; ++brushes; continue; }
            std::string t; if (!e || !rp::WriteEntityText(e, t)) continue; auto keys = rp::ParseKeys(t); if (rp::FindKey(keys, "classname") != "misc_model" || Lower(rp::FindKey(keys, "model")) != Lower(m->name)) continue;
            std::istringstream o(rp::FindKey(keys, "origin")); o >> org[0] >> org[1] >> org[2]; if (!ParseNum(rp::FindKey(keys, "modelscale"), scale) || scale <= 0) scale = 1; ++models;
        }
        if (brushes != 1 || models < 1) { Status("Select one placed " + m->name + " and one brush you drew around its base (any material), then press this again."); return; }
        float lo[3], hi[3]; if (!rp::BrushBounds(brush, lo, hi)) { Status("Radiant did not give the brush's size."); return; }
        const double w = std::floor(std::max(hi[0] - lo[0], hi[1] - lo[1]) / scale + 0.5), h = std::floor((hi[2] - org[2]) / scale + 0.5);
        if (w < 1 || h < 1) { Status("The brush has to stand around the model and reach above its base."); return; }
        PushUndo(""); m = SelModel(); SetModel(*m, st::MP_ClipWidth, std::min(512.0, w)); SetModel(*m, st::MP_ClipHeight, std::min(4096.0, h)); g_layerDirty = true; Changed();
        Status("Clip of " + m->name + " set to " + Num(m->p[st::MP_ClipWidth]) + " wide and " + Num(m->p[st::MP_ClipHeight]) + " high, at size 1. Every copy gets one scaled to its size. You can delete the brush you drew.");
    }
    void OnModelName(void*)
    {
        std::string s = rp::EditText(g_modelName); for (auto& c : s) if (c == '\\') c = '/'; if (s.size() > 4 && Lower(s.substr(s.size() - 4)) == ".efx") s.resize(s.size() - 4);
        if (!st::GoodMaterial(s)) { Status(Clutter() && Clutter()->type == st::LT_FX ? "Type an effect's name first, such as dirt/fx_dust_motes." : "Type a model's name first. It has no spaces."); return; }
        AddModels({ { s, 0, 0 } }); U()->SetEditText(g_modelName, "");
    }
    void OnModelDel(void*)
    {
        if (!SelModel() || g_stroke.on) { Status("Pick a model in the layer's list first."); return; } PushUndo(""); Layer* l = Sel(); for (size_t i = 0; i < l->models.size(); ++i) if (l->models[i].id == g_model) { l->models.erase(l->models.begin() + i); break; }
        g_model = l->models.empty() ? 0 : l->models.back().id; g_layerDirty = true; Changed();
    }
    void OnModelTree(void*, int what) { if (g_filling || what != 0) return; ModToolsTreeItem it = U()->TreeCurrent(g_models); const int id = it ? static_cast<int>(U()->TreeItemId(it)) : 0; if (id && id != g_model) { g_model = id; g_layerDirty = true; } }
    // a new spacing means new places, so the ones emptied by hand no longer point at anything
    void SetModel(st::Model& m, int i, double v) { m.p[i] = v; if (i == st::MP_Spacing) { auto& s = Sel()->skip; s.erase(std::remove_if(s.begin(), s.end(), [&](uint64_t c) { return static_cast<int>(c >> 40) == m.id; }), s.end()); } Changed(); }
    void OnModelSlider(void* u, int pos)
    {
        const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); st::Model* m = SelModel(); if (!m) return; const st::ParamDef& d = st::ModelDef(i); double v = m->p[i];
        if (i == st::MP_Spacing) { double root = std::sqrt((v - d.lo) / (d.hi - d.lo)); if (!SliderNew(root, pos, 0, 1)) return; v = std::floor(d.lo + root * root * (d.hi - d.lo) + 0.5); }
        else if (!SliderNew(v, pos, d.lo, d.hi)) return;
        if (v == m->p[i]) return;
        PushUndo("model" + std::to_string(g_sel) + "." + std::to_string(m->id) + "." + std::to_string(i)); SetModel(*m, i, v); U()->SetEditText(g_mrow[i].edit, Num(v).c_str());
    }
    void OnModelEdit(void* u, int)
    {
        const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); st::Model* m = SelModel(); if (!m) return; const st::ParamDef& d = st::ModelDef(i); double v; const std::string s = rp::EditText(g_mrow[i].edit); if (s == Num(m->p[i])) return;
        if (ParseNum(s, v)) { PushUndo(""); SetModel(*m, i, std::max(d.lo, std::min(d.hi, v))); } g_layerDirty = true;
    }
    std::string g_followFor; std::vector<std::pair<int, int>> g_followList;      // what each entry of the list means
    void OnFollow(void*, int v)
    {
        Layer* l = Sel(); if (g_filling || !l || (l->type != st::LT_Clutter && l->type != st::LT_Spline) || v < 0 || v >= static_cast<int>(g_followList.size())) return; const auto f = g_followList[size_t(v)]; if (l->followMode == f.second && (!f.second || l->follow == f.first)) return;
        PushUndo(""); l = Sel(); l->follow = f.first; l->followMode = f.second; Changed();
    }
    void FillFollow(const Layer& l)
    {
        const bool road = l.type == st::LT_Spline; g_followList.assign(1, { 0, 0 }); U()->ComboClear(g_follow); U()->ComboAdd(g_follow, road ? "No material along it" : "Grow anywhere"); int at = 0;
        for (auto& o : g_t.layers) if (o.type == st::LT_Material) for (int k = 1; k <= (road ? 1 : 2); ++k) { if (l.follow == o.id && l.followMode == k) at = static_cast<int>(g_followList.size()); g_followList.push_back({ o.id, k }); U()->ComboAdd(g_follow, ((road ? "Lay along it: " : k == 1 ? "Only on " : "Keep off ") + o.name).c_str()); }
        U()->ComboSetCurrent(g_follow, at);
    }
    // ---- spline settings
    void OnSplineKind(void* u)      // 0 road, 1 river, 2 path
    {
        static const double k[3][5] = { { 256, 256, 0, 0, 0 }, { 640, 320, 112, 0.7, 0 }, { 112, 96, 4, 0.5, 0.8 } }; Layer* l = Spline(); if (!l || g_drag.on) return; const int w = static_cast<int>(reinterpret_cast<intptr_t>(u));
        PushUndo(""); l = Sel(); for (int i = 0; i < 5; ++i) l->p[i] = k[w][i]; g_layerDirty = true; Changed();
    }
    st::Knot* SelKnot() { Layer* l = Spline(); return l && g_knot >= 0 && g_knot < static_cast<int>(l->knots.size()) ? &l->knots[size_t(g_knot)] : nullptr; }
    bool KnotReady() { if (SelKnot() && !g_drag.on) return true; Status("Click one of the spline's points in the 3D view first."); return false; }
    void OnKnotDel(void*) { if (!KnotReady()) return; PushUndo(""); Layer* l = Sel(); l->knots.erase(l->knots.begin() + g_knot); g_knot = std::min(g_knot, static_cast<int>(l->knots.size()) - 1); g_layerDirty = true; Changed(); }
    void OnKnotDrop(void*)
    {
        Layer* l = Spline(); if (!l || l->knots.empty() || g_drag.on) { Status("This spline has no points yet."); return; } PushUndo(""); std::vector<float> h; st::Evaluate(g_t, h, g_t.IndexOf(g_sel)); for (auto& k : Sel()->knots) k.z = Below(h, k.x, k.y); g_layerDirty = true; Changed(); Status("All points now sit on the ground below this layer.");
    }
    void OnKnotEven(void*)
    {
        Layer* l = Spline(); if (!l || l->knots.size() < 3 || g_drag.on) { Status("An even slope needs at least three points."); return; } PushUndo(""); st::EvenSlope(*Sel()); g_layerDirty = true; Changed(); Status("The points now climb or fall evenly from the first to the last.");
    }
    const double kKnotLo = -8192, kKnotHi = 8192;
    void OnKnotSlider(void*, int pos) { st::Knot* k = SelKnot(); if (!k || g_drag.on) return; double v = k->z; if (!SliderNew(v, pos, kKnotLo, kKnotHi)) return; PushUndo("knot" + std::to_string(g_sel) + "." + std::to_string(g_knot)); k = SelKnot(); k->z = std::floor(v + 0.5); U()->SetEditText(g_knotRow.edit, Num(k->z).c_str()); Changed(); }
    void OnKnotEdit(void*, int) { st::Knot* k = SelKnot(); if (!k || g_drag.on) return; double v; const std::string s = rp::EditText(g_knotRow.edit); if (s == Num(k->z)) return; if (ParseNum(s, v)) { PushUndo(""); SelKnot()->z = std::max(kKnotLo, std::min(kKnotHi, v)); Changed(); } g_layerDirty = true; }
    void ShowSpline()
    {
        Layer* l = Spline(); const bool on = l != nullptr; for (ModToolsWidget w : { g_splineRoad, g_splineRiver, g_splinePath, g_knotDel, g_knotDrop, g_knotEven, g_splineHelp }) U()->SetVisible(w, on);
        if (on) { g_filling = true; FillFollow(*l); g_filling = false; } st::Knot* k = SelKnot(); for (ModToolsWidget w : { g_knotRow.label, g_knotRow.slider, g_knotRow.edit }) U()->SetVisible(w, k != nullptr); if (k) ShowRow(g_knotRow, k->z, kKnotLo, kKnotHi);
    }
    void OnModelKeep(void*)
    {
        Layer* l = Clutter(); if (!l || g_stroke.on) return; const int id = l->id; size_t n = 0; for (auto& p : g_put) n += p.layer == id;
        if (!n) { Status("This layer has no models in the map yet."); return; }
        EachState([&](st::Terrain& t) { if (Layer* x = t.Find(id)) x->on = false; }); g_put.erase(std::remove_if(g_put.begin(), g_put.end(), [&](const Put& p) { return p.layer == id; }), g_put.end());
        rp::host->MarkMapModified(rp::self); g_treeDirty = true; Changed(); Status(std::to_string(n) + " models are now normal models that this tool leaves alone. The layer was switched off.");
    }
    void ShowClutter()
    {
        Layer* l = Clutter(); const bool on = l != nullptr; for (ModToolsWidget w : { g_models, g_modelName, g_modelAdd, g_modelSel, g_modelDel, g_modelKeep }) U()->SetVisible(w, on); U()->SetVisible(g_follow, on || Spline());
        const bool isFx = on && l->type == st::LT_FX; if (g_clipFit) U()->SetVisible(g_clipFit, on && !isFx);
        if (on && rp::HasUi(&U()->SetButtonText) && U()->SetButtonText) { U()->SetButtonText(g_modelSel, isFx ? "Add selected FX" : "Add selected models"); U()->SetButtonText(g_modelDel, isFx ? "Remove effect" : "Remove model"); U()->SetButtonText(g_modelKeep, isFx ? "Turn into normal FX" : "Turn into normal models"); }
        if (on) U()->SetPlaceholder(g_modelName, isFx ? "Or type an effect, such as dirt/fx_dust_motes" : "Or type a model's name");
        g_filling = true;
        if (on)
        {
            if (!SelModel()) g_model = l->models.empty() ? 0 : l->models[0].id;
            U()->TreeClear(g_models); ModToolsTreeItem cur = nullptr; for (auto& m : l->models) { ModToolsTreeItem it = U()->TreeAdd(g_models, nullptr, m.name.c_str()); U()->TreeSetItemId(it, m.id); if (m.id == g_model) cur = it; } if (cur) U()->TreeSetCurrent(g_models, cur);
            FillFollow(*l);
        }
        g_filling = false; st::Model* m = SelModel();
        for (int i = 0; i < st::kModelParams; ++i)
        {
            const bool fxl = l && l->type == st::LT_FX, fxOnly = i == st::MP_Delay || i == st::MP_TimeScale || i == st::MP_Outdoor, modelOnly = i == st::MP_SizeLo || i == st::MP_SizeHi || i == st::MP_ClipWidth || i == st::MP_ClipHeight || i == st::MP_Bake;
            Row& r = g_mrow[i]; const bool show = m != nullptr && (fxl ? !modelOnly : !fxOnly); for (ModToolsWidget w : { r.label, r.slider, r.edit }) U()->SetVisible(w, show); if (!show) continue; const st::ParamDef& d = st::ModelDef(i);
            if (i == st::MP_Spacing) { U()->SliderSetValue(r.slider, ToSlider(std::sqrt((m->p[i] - d.lo) / (d.hi - d.lo)), 0, 1)); U()->SetEditText(r.edit, Num(m->p[i]).c_str()); } else ShowRow(r, m->p[i], d.lo, d.hi);
        }
    }

    // ---------------------------------------------------------------- the rules of a material or clutter layer
    Layer* Ruled() { Layer* l = Sel(); return l && (l->type == st::LT_Material || st::Scatters(l->type)) ? l : nullptr; }
    std::string SubText(const std::string& t);
    st::Rule* SelRule() { Layer* l = Ruled(); if (l) for (auto& r : l->rules) if (r.id == g_rule) return &r; return nullptr; }
    std::vector<int> g_refList;
    std::string RuleText(const st::Rule& r) { const bool first = r.op == st::OP_Multiply; return std::string(st::RuleInfo(r.type).adjust || first ? "" : std::string(st::OpName(r.op)) + ": ") + (r.invert ? "Not " : "") + st::RuleInfo(r.type).name; }
    const st::ParamDef& RuleRowDef(const st::Rule& r, int i) { return i ? st::RuleInfo(r.type).p[i - 1] : st::StrengthDef(); }
    void ShowRules()
    {
        Layer* l = Ruled(); const bool on = l != nullptr;
        if (on) U()->SetLabelText(g_ruleHead, SubText(l->alphaGraph.Used() ? "Rules (switched off: this layer uses its Rules graph, in the Workspace)" : "Rules").c_str());
        for (ModToolsWidget w : { g_ruleHead, g_rules, g_ruleType, g_ruleAdd, g_ruleUp, g_ruleDown, g_ruleDel, g_scan, g_chkObjects }) U()->SetVisible(w, on); if (on && !SelRule()) g_rule = l->rules.empty() ? 0 : l->rules[0].id;
        st::Rule* r = SelRule(); g_filling = true;
        if (on) { U()->TreeClear(g_rules); ModToolsTreeItem cur = nullptr; for (auto& q : l->rules) { ModToolsTreeItem it = U()->TreeAdd(g_rules, nullptr, RuleText(q).c_str()); U()->TreeSetItemId(it, q.id); U()->TreeSetItemCheckable(it, 1); U()->TreeSetItemChecked(it, q.on); if (q.id == g_rule) cur = it; } if (cur) U()->TreeSetCurrent(g_rules, cur); }
        U()->SetVisible(g_ruleOp, r && !st::RuleInfo(r->type).adjust); U()->SetVisible(g_ruleInvert, r != nullptr); U()->SetVisible(g_ruleRef, r && r->type == st::RT_Layer);
        if (r)
        {
            U()->ComboSetCurrent(g_ruleOp, r->op); U()->SetChecked(g_ruleInvert, r->invert);
            if (r->type == st::RT_Layer) { g_refList.assign(1, 0); U()->ComboClear(g_ruleRef); U()->ComboAdd(g_ruleRef, "Choose a layer"); int at = 0; for (auto& o : g_t.layers) if (o.type == st::LT_Material && o.id != l->id) { if (o.id == r->ref) at = static_cast<int>(g_refList.size()); g_refList.push_back(o.id); U()->ComboAdd(g_ruleRef, o.name.c_str()); } U()->ComboSetCurrent(g_ruleRef, at); }
        }
        g_filling = false;
        for (int i = 0; i <= st::kRuleParams; ++i) { Row& w = g_rrow[i]; const bool v = r && i <= st::RuleInfo(r->type).params; for (ModToolsWidget x : { w.label, w.slider, w.edit }) U()->SetVisible(x, v); if (!v) continue; const st::ParamDef& d = RuleRowDef(*r, i); U()->SetLabelText(w.label, d.name); ShowRow(w, i ? r->p[i - 1] : r->amount, d.lo, d.hi); }
    }
    void OnRuleTree(void*, int what)
    {
        Layer* l = Ruled(); if (g_filling || !l) return;
        if (what == 0) { ModToolsTreeItem it = U()->TreeCurrent(g_rules); const int id = it ? static_cast<int>(U()->TreeItemId(it)) : 0; if (id && id != g_rule) { g_rule = id; g_layerDirty = true; } return; }
        if (what != 1) return;
        for (int i = 0, n = U()->TreeChildCount(g_rules, nullptr); i < n; ++i) { ModToolsTreeItem it = U()->TreeChild(g_rules, nullptr, i); const int id = static_cast<int>(U()->TreeItemId(it)); const bool on = U()->TreeItemChecked(it) != 0; for (size_t k = 0; k < l->rules.size(); ++k) if (l->rules[k].id == id && l->rules[k].on != on) { PushUndo(""); l = Sel(); l->rules[k].on = on; Changed(); } }
    }
    void OnRuleAdd(void*)
    {
        Layer* l = Ruled(); const int type = U()->ComboCurrent(g_ruleType); if (!l || type < 0 || type >= st::RT_Count || g_stroke.on) return; if (l->rules.size() >= size_t(st::kMaxRules)) { Status("A layer holds up to 16 rules."); return; }
        PushUndo(""); l = Sel(); size_t at = l->rules.size(); for (size_t i = 0; i < l->rules.size(); ++i) if (l->rules[i].id == g_rule) at = i + 1; st::Rule r = l->AddRule(type); l->rules.pop_back(); l->rules.insert(l->rules.begin() + at, r); g_rule = r.id; const bool raise = l->p[0] <= 0; if (raise) l->p[0] = 1;
        g_layerDirty = true; Changed(); const char* also = type == st::RT_Layer ? " Choose which layer it looks at." : ""; Status(std::string("Added ") + st::RuleInfo(type).name + "." + (raise ? " Auto cover was set to 1, because rules shape what it covers." : "") + also);
    }
    void MoveRule(int by) { Layer* l = Ruled(); if (!l || g_stroke.on) return; for (int i = 0, n = static_cast<int>(l->rules.size()); i < n; ++i) if (l->rules[size_t(i)].id == g_rule) { const int j = i + by; if (j < 0 || j >= n) return; PushUndo(""); l = Sel(); std::swap(l->rules[size_t(i)], l->rules[size_t(j)]); g_layerDirty = true; Changed(); return; } }
    void OnRuleUp(void*) { MoveRule(-1); }
    void OnRuleDown(void*) { MoveRule(1); }
    void OnRuleDel(void*) { Layer* l = Ruled(); if (!l || g_stroke.on || !SelRule()) { Status("Pick a rule in the list first."); return; } PushUndo(""); l = Sel(); for (size_t i = 0; i < l->rules.size(); ++i) if (l->rules[i].id == g_rule) { l->rules.erase(l->rules.begin() + i); g_rule = l->rules.empty() ? 0 : l->rules[std::min(i, l->rules.size() - 1)].id; break; } g_layerDirty = true; Changed(); }
    void OnRuleOp(void*, int v) { st::Rule* r = SelRule(); if (g_filling || !r || v < 0 || v >= st::OP_Count || v == r->op) return; PushUndo(""); SelRule()->op = v; g_layerDirty = true; Changed(); }
    void OnRuleInvert(void*, int v) { st::Rule* r = SelRule(); if (g_filling || !r || (v != 0) == r->invert) return; PushUndo(""); SelRule()->invert = v != 0; g_layerDirty = true; Changed(); }
    void OnRuleRef(void*, int v) { st::Rule* r = SelRule(); if (g_filling || !r || v < 0 || v >= static_cast<int>(g_refList.size()) || g_refList[size_t(v)] == r->ref) return; PushUndo(""); SelRule()->ref = g_refList[size_t(v)]; Changed(); }
    void SetRule(st::Rule& r, int i, double v) { (i ? r.p[i - 1] : r.amount) = v; Changed(); }
    void OnRuleSlider(void* u, int pos)
    {
        const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); st::Rule* r = SelRule(); if (g_filling || !r || i > st::RuleInfo(r->type).params) return; const st::ParamDef& d = RuleRowDef(*r, i); const double was = i ? r->p[i - 1] : r->amount; double v = was; if (!SliderNew(v, pos, d.lo, d.hi)) return; if (d.whole) v = std::floor(v + 0.5); if (v == was) return;
        PushUndo("rule" + std::to_string(g_sel) + "." + std::to_string(g_rule) + "." + std::to_string(i)); SetRule(*SelRule(), i, v); U()->SetEditText(g_rrow[i].edit, Num(v).c_str());
    }
    void OnRuleEdit(void* u, int)
    {
        const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); st::Rule* r = SelRule(); if (!r || i > st::RuleInfo(r->type).params) return; const st::ParamDef& d = RuleRowDef(*r, i); double v; const std::string s = rp::EditText(g_rrow[i].edit); if (s == Num(i ? r->p[i - 1] : r->amount)) return;
        if (ParseNum(s, v)) { PushUndo(""); SetRule(*SelRule(), i, std::max(d.lo, std::min(d.hi, d.whole ? std::floor(v + 0.5) : v))); } g_layerDirty = true;
    }
    void OnShowObjects(void*, int v) { g_showObjects = v != 0; if (g_showObjects && g_scanDue) ScanObjects(); }
    std::string RuleTip(int i) { st::Rule* r = SelRule(); if (!r || i > st::RuleInfo(r->type).params) return ""; const st::ParamDef& d = RuleRowDef(*r, i); return std::string(d.tip) + "\nRange: " + Num(d.lo) + " to " + Num(d.hi); }

    // ---------------------------------------------------------------- saved biomes: one file each in the plugin's own folder
    std::vector<std::string> g_biomeFiles; std::string g_replace;      // replace = the name Save was pressed for once already
    std::wstring BiomeDir() { return rp::PluginDir() + L"\\biomes"; }
    std::wstring BiomePath(const std::string& name) { return BiomeDir() + L"\\" + Wide(name) + L".stbiome"; }
    std::string FileName(const std::string& name) { std::string s; for (char c : name) s += (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_' ? c : '_'; while (!s.empty() && s.back() == ' ') s.pop_back(); while (!s.empty() && s[0] == ' ') s.erase(0, 1); return s.substr(0, 60); }
    void ListBiomes(const std::string& pick)
    {
        g_biomeFiles.clear(); WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((BiomeDir() + L"\\*.stbiome").c_str(), &f);
        if (h != INVALID_HANDLE_VALUE) { do { std::string n = Utf8(f.cFileName); if (n.size() > 8) g_biomeFiles.push_back(n.substr(0, n.size() - 8)); } while (FindNextFileW(h, &f)); FindClose(h); }
        std::sort(g_biomeFiles.begin(), g_biomeFiles.end(), [](const std::string& a, const std::string& b) { return Lower(a) < Lower(b); });
        U()->ComboClear(g_biomeList); if (g_biomeFiles.empty()) U()->ComboAdd(g_biomeList, "No saved biomes yet"); int at = 0; for (size_t i = 0; i < g_biomeFiles.size(); ++i) { U()->ComboAdd(g_biomeList, g_biomeFiles[i].c_str()); if (g_biomeFiles[i] == pick) at = static_cast<int>(i); } U()->ComboSetCurrent(g_biomeList, at);
    }
    bool ReadBiome(const std::string& name, st::Terrain& t, std::string& ground) { std::string s, err; if (!ReadFile_(BiomePath(name), s)) { Status("The biome file " + name + " could not be opened."); return false; } if (!st::LoadBiome(s, t, ground, err)) { Status(err); return false; } return true; }
    void OnBiomeAdd(void*)
    {
        const int i = U()->ComboCurrent(g_biomeList); if (g_stroke.on || g_drag.on) return; if (i < 0 || i >= static_cast<int>(g_biomeFiles.size())) { Status("There are no saved biomes yet. Set up some Blend Material and Clutter layers, type a name and press Save as biome."); return; }
        const std::string name = g_biomeFiles[size_t(i)]; st::Terrain b; std::string ground; if (!ReadBiome(name, b, ground)) return;
        PushUndo(""); const int id = st::AddBiome(g_t, b, g_sel); if (!id) return; g_sel = id; Sel()->source = name; std::string also; if (!ground.empty() && Lower(ground) != Lower(g_material)) { if (g_material.empty()) { g_material = ground; g_sizeDirty = true; } else also = " It was made on the ground material " + ground + ", and this terrain uses " + g_material + "."; }
        g_knot = -1; g_treeDirty = g_layerDirty = true; Changed(); Status("Added " + name + ". Tick Sculpt in 3D view and paint where it goes, or raise Auto cover." + also);
    }
    void OnBiomeSave(void*)
    {
        if (g_stroke.on || g_drag.on) return; int id = BiomeId(); Layer* had = id ? g_t.Find(id) : nullptr; std::string typed = rp::EditText(g_biomeName); if (typed.empty() && had) typed = had->name; const std::string name = FileName(typed); if (name.empty()) { Status("Type a name for the biome first."); return; }
        bool loose = false; for (auto& l : g_t.layers) loose = loose || ((l.type == st::LT_Material || st::Scatters(l.type)) && !l.group); if (!id && !loose) { Status("A biome needs at least one Blend Material, Clutter or FX layer. Add some first, or click the biome you want to save."); return; }
        if (GetFileAttributesW(BiomePath(name).c_str()) != INVALID_FILE_ATTRIBUTES && !(had && had->source == name) && g_replace != name) { g_replace = name; Status("There is already a biome called " + name + ". Press Save as biome again to replace it, or type another name."); return; }
        g_replace.clear(); PushUndo(""); if (!id) id = st::MakeBiome(g_t, name); int lost = 0; const std::string text = st::SaveBiome(st::BiomeOf(g_t, id, &lost), g_material); Layer* b = g_t.Find(id); b->name = typed; CreateDirectoryW(BiomeDir().c_str(), nullptr);
        if (!WriteFile_(BiomePath(name), text)) { Status("The biome file could not be written."); return; }
        b->source = name; std::string paint; for (auto& l : g_t.layers) if (l.group == id && l.p[0] <= 0) paint += (paint.empty() ? "" : ", ") + l.name;
        g_sel = id; ListBiomes(name); U()->SetEditText(g_biomeName, ""); g_treeDirty = g_layerDirty = true; Changed();
        Status("Saved the biome " + name + "." + (paint.empty() ? "" : " These only show where you paint them by hand, because their Auto cover is 0: " + paint + ".") + (lost ? " Links to layers outside the biome were left out." : ""));
    }
    void OnBiomeUpdate(void*)
    {
        const int id = BiomeId(); Layer* b = id ? g_t.Find(id) : nullptr; if (g_stroke.on || g_drag.on) return; if (!b) { Status("Click a biome in the layer list first."); return; } if (b->source.empty()) { Status("This biome has not been saved yet."); return; }
        const std::string name = b->source; st::Terrain f; std::string ground; if (!ReadBiome(name, f, ground)) return; PushUndo(""); st::UpdateBiome(g_t, id, f); g_sel = id; g_treeDirty = g_layerDirty = true; Changed(); Status("Updated from the file " + name + ". What you painted was kept.");
    }

    void FillTree()
    {
        U()->TreeClear(g_tree);
        const int keep = g_sel; ModToolsTreeItem cur = nullptr;
        ModToolsTreeItem biome = nullptr; const int open = BiomeId();
        for (size_t i = g_t.layers.size(); i-- > 0;)      // top layer first, like Photoshop. A biome's layers hang under it
        {
            const Layer& l = g_t.layers[i]; ModToolsTreeItem it = U()->TreeAdd(g_tree, l.group ? biome : nullptr, (l.type == st::LT_Biome ? "Biome: " + l.name : l.name).c_str()); if (l.type == st::LT_Biome) biome = it;
            U()->TreeSetItemId(it, l.id); U()->TreeSetItemCheckable(it, 1); U()->TreeSetItemChecked(it, l.on); if (l.id == keep) cur = it;
        }
        g_sel = keep; if (biome) for (int i = 0, n = U()->TreeChildCount(g_tree, nullptr); i < n; ++i) { ModToolsTreeItem it = U()->TreeChild(g_tree, nullptr, i); if (open && static_cast<int>(U()->TreeItemId(it)) == open && g_sel != open) U()->TreeSetExpanded(it, 1); }
        if (cur) U()->TreeSetCurrent(g_tree, cur);
    }
    void OnTree(void*, int what)
    {
        if (g_filling || g_treeDirty || g_stroke.on) return;
        if (what == 0) { ModToolsTreeItem it = U()->TreeCurrent(g_tree); int id = it ? static_cast<int>(U()->TreeItemId(it)) : 0; if (id && id != g_sel && !g_drag.on) { g_sel = id; g_knot = -1; g_layerDirty = true; } return; }
        if (what != 1) return;
        std::vector<ModToolsTreeItem> all; for (int i = 0, n = U()->TreeChildCount(g_tree, nullptr); i < n; ++i) { ModToolsTreeItem it = U()->TreeChild(g_tree, nullptr, i); all.push_back(it); for (int k = 0, m = U()->TreeChildCount(g_tree, it); k < m; ++k) all.push_back(U()->TreeChild(g_tree, it, k)); }
        for (ModToolsTreeItem it : all)
        {
            Layer* l = g_t.Find(static_cast<int>(U()->TreeItemId(it))); const bool on = U()->TreeItemChecked(it) != 0;
            if (l && l->on != on) { PushUndo(""); l = g_t.Find(static_cast<int>(U()->TreeItemId(it))); l->on = on; Changed(); }
        }
    }
    void OnAdd(void*)
    {
        int type = U()->ComboCurrent(g_addType); if (type < 0 || type >= st::LT_Count || g_stroke.on) return;
        const int biome = BiomeId(); PushUndo(""); const bool join = biome && (type == st::LT_Material || st::Scatters(type)); Layer& made = g_t.Add(type, biome && !join ? biome : g_sel); if (join) made.group = biome; g_sel = made.id; g_knot = -1; st::Tidy(g_t); g_treeDirty = g_layerDirty = true; Changed();
        if (type == st::LT_Material) Status("Choose the layer's material, then tick Sculpt in 3D view and drag to paint it. Shift erases.");
        if (type == st::LT_Spline) Status("Tick Sculpt in 3D view, then click the ground to place points. Drag a point to move it.");
        if (type == st::LT_Clutter) Status("Select a model in the map and press Add selected models. Then paint where it should go.");
        if (type == st::LT_FX) Status("Type an effect's name (its path under share\\raw\\fx, such as dirt/fx_dust_motes) and press Add by name, select fx in the map and press Add selected FX, or pick one on the Workspace's FX tab. Then paint where it should go.");
        if (type == st::LT_Image) Status("Press Pick heightmap to choose a PNG or 16-bit .raw picture.");
    }
    void Move(int by) { if (g_stroke.on) return; st::Terrain t = g_t; if (!st::MoveLayer(t, g_sel, by)) return; PushUndo(""); g_t = std::move(t); g_treeDirty = true; Changed(); }
    void OnUp(void*) { Move(1); }
    void OnDown(void*) { Move(-1); }
    void OnDelete(void*)
    {
        int i = g_t.IndexOf(g_sel); if (i < 0 || g_stroke.on) return; size_t left = 0; for (auto& l : g_t.layers) left += l.id != g_sel && l.group != g_sel; if (!left) { Status("A terrain needs at least one layer."); return; }
        PushUndo(""); st::RemoveLayer(g_t, g_sel); g_sel = g_t.layers[size_t(std::max(0, std::min(i, static_cast<int>(g_t.layers.size())) - 1))].id; g_treeDirty = g_layerDirty = true; Changed();
    }
    void OnDuplicate(void*) { int i = g_t.IndexOf(g_sel); if (i < 0 || g_stroke.on) return; PushUndo(""); if (g_t.layers[i].type == st::LT_Biome) { const std::string name = g_t.layers[i].name, file = g_t.layers[i].source; g_sel = st::AddBiome(g_t, st::BiomeOf(g_t, g_sel), g_sel); Sel()->name = name + " copy"; Sel()->source = file; g_treeDirty = g_layerDirty = true; Changed(); Status("Copied the biome. Paint where the copy goes."); return; } Layer l = g_t.layers[i]; l.id = g_t.nextId++; l.src = 0; l.name += " copy"; g_sel = l.id; g_t.layers.insert(g_t.layers.begin() + i + 1, std::move(l)); g_treeDirty = g_layerDirty = true; Changed(); }
    void OnClear(void*)
    {
        Layer* l = Sel(); if (!l || g_stroke.on) return; PushUndo(""); l = Sel();
        if (st::Paints(l->type)) { std::fill(l->content.begin(), l->content.end(), 0.0f); l->skip.clear(); Changed(); Status("Cleared the painting. Auto cover still applies."); return; }
        if (!g_editMask && l->type == st::LT_Spline) { l->knots.clear(); g_knot = -1; g_layerDirty = true; Changed(); Status("Cleared the points."); return; }
        if (g_editMask) l->mask.clear(); else if (l->type == st::LT_Paint) std::fill(l->content.begin(), l->content.end(), 0.0f); else { Status("This layer has no painted height. Switch to Edit alpha to clear its mask."); return; }
        Changed(); Status(g_editMask ? "Cleared the mask. The layer shows everywhere." : "Cleared the painted height.");
    }

    bool PickFile(const wchar_t* title, std::wstring& out)
    {
        wchar_t path[1024] = L""; OPENFILENAMEW o = {}; o.lStructSize = sizeof o; o.hwndOwner = static_cast<HWND>(rp::host->MainWindow(rp::self));
        o.lpstrFilter = L"Heightmaps (*.png;*.raw;*.r16)\0*.png;*.raw;*.r16\0All files\0*.*\0"; o.lpstrFile = path; o.nMaxFile = 1024; o.lpstrTitle = title; o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
        if (!GetOpenFileNameW(&o)) return false; out = path; return true;
    }
    void OnPickImage(void*)
    {
        const int id = g_sel; Layer* l = Sel(); if (!l || l->type != st::LT_Image) return; std::wstring path; std::string err; st::Image im;
        if (!PickFile(L"Pick a heightmap", path)) return; if (!LoadPicture(path, im, err)) { Status(err); return; }
        l = g_t.Find(id); if (!l) return; PushUndo(""); l = g_t.Find(id); l->image = std::move(im); l->imagePath = Utf8(path); Changed(); g_layerDirty = true; Status("Loaded " + l->imagePath + ".");
    }
    void OnPickStamp(void*)
    {
        std::wstring path; std::string err; st::Image im; if (!PickFile(L"Pick a stamp", path)) return; if (!LoadPicture(path, im, err)) { Status(err); return; }
        g_stamp = std::move(im); g_stampName = Utf8(path); g_mode = st::BR_Stamp; U()->ComboSetCurrent(g_modeBox, g_mode); Status("Stamp ready: " + g_stampName + ". Click the terrain to press it in, or drag for a row of them. Shift cuts it out.");
    }

    void OnSizeEdit(void*, int)
    {
        double tiles, space, o[3]; bool ok = ParseNum(rp::EditText(g_tilesEdit), tiles) && ParseNum(rp::EditText(g_spaceEdit), space); for (int i = 0; i < 3; ++i) ok = ok && ParseNum(rp::EditText(g_org[i]), o[i]);
        g_sizeDirty = true; if (!ok || g_stroke.on) return;
        int t = std::max(1, std::min(st::kMaxTiles, static_cast<int>(tiles))); space = std::max(8.0, std::min(1024.0, std::floor(space + 0.5))); for (double& v : o) v = std::max(-65536.0, std::min(65536.0, std::floor(v + 0.5)));
        if (t == g_t.tiles && space == g_t.spacing && o[0] == g_t.origin[0] && o[1] == g_t.origin[1] && o[2] == g_t.origin[2]) return;
        const double was = g_t.Size(); const bool moved = o[0] != g_t.origin[0] || o[1] != g_t.origin[1];
        PushUndo(""); st::Resample(g_t, t, space); std::copy(o, o + 3, g_t.origin);
        if (!moved) for (int i = 0; i < 2; ++i) g_t.origin[i] = std::floor(g_t.origin[i] + (was - g_t.Size()) / 2 + 0.5);      // a new size grows or shrinks around the middle
        Changed();
    }
    void Centre(double x, double y, double z) { if (g_stroke.on) return; PushUndo(""); double half = g_t.Size() / 2; g_t.origin[0] = std::floor(x - half + 0.5); g_t.origin[1] = std::floor(y - half + 0.5); g_t.origin[2] = std::floor(z + 0.5); g_sizeDirty = true; Changed(); }
    void OnCentreMap(void*) { Centre(0, 0, g_t.origin[2]); }
    void OnCentreSel(void*)
    {
        auto s = rp::GetSelection(); if (s.empty()) { Status("Select something to centre on first."); return; }
        float lo[3] = { 1e9f,1e9f,1e9f }, hi[3] = { -1e9f,-1e9f,-1e9f }; for (auto& b : s) for (int i = 0; i < 3; ++i) { lo[i] = std::min(lo[i], b.mins[i]); hi[i] = std::max(hi[i], b.maxs[i]); }
        Centre((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2]);
    }
    void OnNew(void*)
    {
        if (g_stroke.on) return; PushUndo(""); int kind = U()->ComboCurrent(g_preset); st::Terrain t = st::NewTerrain(); t.tiles = g_t.tiles; t.spacing = g_t.spacing; std::copy(g_t.origin, g_t.origin + 3, t.origin); t.layers.clear();
        t.Add(st::LT_Paint).name = "Default";
        if (kind == 1) { t.Add(st::LT_Noise); t.Add(st::LT_Distort).p[0] = 180; t.Add(st::LT_Smooth); }
        if (kind == 2) { t.Add(st::LT_Peaks); t.Add(st::LT_Distort); t.Add(st::LT_Erosion); }
        if (kind == 3) { Layer& a = t.Add(st::LT_Noise); a.p[0] = 700; a.p[1] = 4000; t.Add(st::LT_Levels).p[4] = 128; t.Add(st::LT_Smooth); }
        g_sel = t.Add(st::LT_Paint).id; g_t = std::move(t); g_treeDirty = g_layerDirty = g_sizeDirty = true; Changed(); Status("New terrain. Undo brings the old one back.");
    }
    void OnTarget(void*, int v) { g_editMask = v == 1; }
    void OnMode(void*, int v) { if (v >= 0 && v < st::BR_Count) g_mode = v; }
    void OnSculpt(void*, int v) { g_sculpt = v != 0; if (!g_sculpt) EndStroke(); }
    void OnLive(void*, int v) { g_live = v != 0; g_pushDirty = true; Later(); }
    void OnSpin(void*, int v) { g_spin = v != 0; }
    void OnWire(void*, int v) { g_wire = v != 0; }
    void OnFlip(void*, int v) { if (g_flip == (v != 0)) return; g_flip = v != 0; g_touched = true; }
    void OnFit(void*, int v) { if (g_fitSpacing == (v != 0)) return; g_fitSpacing = v != 0; g_touched = true; Status(g_fitSpacing ? "Build in map will raise the tess spacing when the terrain is too big for bullet collision." : "Build in map keeps the tess spacing as it is, and warns when bullet collision will not fit."); }
    void OnBlak(void*, int v) { if (g_blak == (v != 0)) return; g_blak = v != 0; g_touched = true; g_overDirty = true; Status(g_blak ? "Press Build in map. The ground gets one Blakintosh tessellation material, with the first 3 Blend Material layers painted into it. Needs Blakintosh Shaders' tessellation installed." : "Press Build in map to go back to blend patches."); }
    void OnMaterial(void*, int) { std::string s = rp::EditText(g_matEdit); if (s != g_material) { g_material = s; g_touched = true; } }
    void OnHotkey(void*) { if (!g_chkSculpt) return; g_sculpt = !g_sculpt; U()->SetChecked(g_chkSculpt, g_sculpt); if (g_sculpt && g_pane) rp::host->ShowPane(rp::self, g_pane, 1); if (!g_sculpt) EndStroke(); Status(g_sculpt ? "Sculpting is on." : "Sculpting is off."); }

    void ShowLayer()
    {
        Layer* l = Sel(); const int n = l ? st::Type(l->type).params : 0;
        for (int i = 0; i < st::kParams; ++i)
        {
            const bool on = i < n; U()->SetVisible(g_row[i].label, on); U()->SetVisible(g_row[i].slider, on); U()->SetVisible(g_row[i].edit, on); if (!on) continue;
            const st::ParamDef& d = st::Type(l->type).p[i]; U()->SetLabelText(g_row[i].label, d.name); ShowRow(g_row[i], l->p[i], d.lo, d.hi);
        }
        U()->SetEditText(g_name, l ? l->name.c_str() : ""); if (l) ShowRow(g_opacity, l->opacity, 0, 1);
        U()->SetVisible(g_blend, l && st::Type(l->type).generator); if (l) U()->ComboSetCurrent(g_blend, l->blend); U()->SetVisible(g_imgBtn, l && l->type == st::LT_Image); const bool mat = l && l->type == st::LT_Material; U()->SetVisible(g_layerMat, mat); U()->SetVisible(g_layerPick, mat); if (mat) U()->SetEditText(g_layerMat, l->material.c_str()); if (l && st::Paints(l->type)) st::MaterialAlpha(g_t, *l, g_h, g_alpha); ShowClutter(); ShowSpline(); ShowRules(); ShowBrush();
    }
    void ShowSize()
    {
        U()->SetEditText(g_tilesEdit, std::to_string(g_t.tiles).c_str()); U()->SetEditText(g_spaceEdit, Num(g_t.spacing).c_str());
        for (int i = 0; i < 3; ++i) U()->SetEditText(g_org[i], std::to_string(static_cast<long>(g_t.origin[i])).c_str());
        U()->SetLabelText(g_sizeInfo, (Num(g_t.Size()) + " x " + Num(g_t.Size()) + " units, " + std::to_string(g_t.tiles * g_t.tiles) + " patches, " + std::to_string(g_t.N() * g_t.N()) + " points").c_str());
        U()->SetEditText(g_matEdit, g_material.c_str()); U()->SetChecked(g_chkFlip, g_flip); if (g_chkBlak) U()->SetChecked(g_chkBlak, g_blak); if (g_chkFit) U()->SetChecked(g_chkFit, g_fitSpacing); if (g_probeSpace) U()->SetEditText(g_probeSpace, Num(g_probeSpacing).c_str()); if (g_probeQual) U()->ComboSetCurrent(g_probeQual, g_probeQuality);
    }

    // ---------------------------------------------------------------- hover tips
    // Our own small window instead of Qt's tooltips, because those wait less than a second and the delay is shared with all of Radiant
    const ULONGLONG kTipDelay = 1000;
    struct Tip { ModToolsWidget w; std::function<std::string()> text; };
    std::vector<Tip> g_tips; ModToolsWidget g_tipFilter = nullptr;
    struct { ModToolsWidget w = nullptr; ULONGLONG since = 0; bool shown = false, done = false; } g_over;
    // Drawn by us. Radiant runs version 5 of the Windows tooltip control, which crashed when asked for a tip's size
    HWND g_tipWnd = nullptr; HINSTANCE g_tipInst = nullptr; HFONT g_tipFont = nullptr; std::wstring g_tipText; bool g_tipsOff = false;
    const wchar_t* const kTipClass = L"SuperTerrainTip"; const int kTipPad = 7;

    LRESULT CALLBACK TipProc(HWND w, UINT m, WPARAM wp, LPARAM lp)
    {
        if (m == WM_NCHITTEST) return HTTRANSPARENT;      // the mouse goes through it
        if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (m == WM_ERASEBKGND) return 1;
        if (m != WM_PAINT) return DefWindowProcW(w, m, wp, lp);
        PAINTSTRUCT ps; HDC dc = BeginPaint(w, &ps); if (!dc) return 0;
        RECT r; GetClientRect(w, &r); HBRUSH back = CreateSolidBrush(RGB(38, 38, 38)), edge = CreateSolidBrush(RGB(110, 110, 110));
        FillRect(dc, &r, back); FrameRect(dc, &r, edge); DeleteObject(back); DeleteObject(edge);
        HGDIOBJ old = g_tipFont ? SelectObject(dc, g_tipFont) : nullptr; SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(232, 232, 232)); InflateRect(&r, -kTipPad, -kTipPad);
        DrawTextW(dc, g_tipText.c_str(), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX); if (old) SelectObject(dc, old);
        EndPaint(w, &ps); return 0;
    }
    void HideTip() { if (g_over.shown && g_tipWnd) ShowWindow(g_tipWnd, SW_HIDE); g_over.shown = false; }
    void DropTip()      // the window's code is in this DLL, so it has to be gone before the DLL is
    {
        HideTip(); g_over.w = nullptr; if (g_tipWnd && IsWindow(g_tipWnd)) DestroyWindow(g_tipWnd); g_tipWnd = nullptr;
        if (g_tipInst) UnregisterClassW(kTipClass, g_tipInst); g_tipInst = nullptr;
        if (g_tipFont) DeleteObject(g_tipFont); g_tipFont = nullptr;
    }
    void ShowTip(const std::string& text)
    {
        if (!g_tipInst)
        {
            HMODULE me = nullptr; if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&TipProc), &me) || !me) return;
            WNDCLASSEXW k = {}; k.cbSize = sizeof k; k.style = CS_DROPSHADOW; k.lpfnWndProc = TipProc; k.hInstance = me; k.lpszClassName = kTipClass; if (!RegisterClassExW(&k)) return;
            g_tipInst = me; NONCLIENTMETRICSW n = {}; n.cbSize = sizeof n; if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof n, &n, 0)) g_tipFont = CreateFontIndirectW(&n.lfMessageFont);
        }
        if (!g_tipWnd || !IsWindow(g_tipWnd)) g_tipWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kTipClass, L"", WS_POPUP, 0, 0, 10, 10, static_cast<HWND>(rp::host->MainWindow(rp::self)), nullptr, g_tipInst, nullptr);
        POINT p; if (!g_tipWnd || !GetCursorPos(&p)) return;
        g_tipText = Wide(text); HDC dc = GetDC(g_tipWnd); if (!dc) return;
        RECT r = { 0, 0, 340, 0 }; HGDIOBJ old = g_tipFont ? SelectObject(dc, g_tipFont) : nullptr; DrawTextW(dc, g_tipText.c_str(), -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT); if (old) SelectObject(dc, old); ReleaseDC(g_tipWnd, dc);
        const int tw = r.right - r.left + 2 * kTipPad, th = r.bottom - r.top + 2 * kTipPad;
        int x = p.x + 14, y = p.y + 22; MONITORINFO mi = {}; mi.cbSize = sizeof mi;
        if (GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi)) { if (x + tw > mi.rcWork.right) x = std::max<int>(mi.rcWork.left, mi.rcWork.right - tw); if (y + th > mi.rcWork.bottom) y = p.y - th - 8; }
        SetWindowPos(g_tipWnd, HWND_TOPMOST, x, y, tw, th, SWP_NOACTIVATE | SWP_SHOWWINDOW); InvalidateRect(g_tipWnd, nullptr, TRUE); g_over.shown = true;
    }
    int OnHover(void*, ModToolsWidget w, int type)      // QEvent: 2 press, 6 key, 10 enter, 11 leave, 18 hide, 31 wheel, 110 Qt's own tooltip
    {
        if (type == 10) { HideTip(); g_over.w = w; g_over.since = GetTickCount64(); g_over.done = false; }
        else if ((type == 11 || type == 18) && w == g_over.w) { HideTip(); g_over.w = nullptr; }
        else if (type == 2 || type == 6 || type == 31) { HideTip(); g_over.done = true; }      // busy with it: no tip until the cursor comes back
        return type == 110 ? 1 : 0;
    }
    void TickTip(bool open)
    {
        if (!g_over.w) return;
        if (!open) { HideTip(); g_over.w = nullptr; return; }
        if (g_over.shown || g_over.done || GetTickCount64() - g_over.since < kTipDelay) return;
        g_over.done = true; for (auto& t : g_tips) if (t.w == g_over.w) { std::string s = t.text(); if (!s.empty()) ShowTip(s); break; }
    }
    // A tip is never worth losing the plugin for: if one fails, tips go off and everything else carries on
    void TickTipSafe(bool open)
    {
        if (g_tipsOff) return;
#ifdef _MSC_VER
        __try { TickTip(open); }
        __except (1) { g_tipsOff = true; }
#else
        TickTip(open);
#endif
        if (g_tipsOff) rp::host->Log(rp::self, "hover tips failed and were switched off");
    }
    void SetTip(ModToolsWidget w, std::function<std::string()> text) { if (!w) return; if (g_tipFilter) U()->InstallFilter(w, g_tipFilter); g_tips.push_back({ w, std::move(text) }); }
    void SetTip(ModToolsWidget w, const char* text) { std::string s = text; SetTip(w, [s] { return s; }); }
    std::string ParamTip(int i) { Layer* l = Sel(); if (!l || i >= st::Type(l->type).params) return ""; const st::ParamDef& d = st::Type(l->type).p[i]; return std::string(d.tip) + "\nRange: " + Num(d.lo) + " to " + Num(d.hi); }

    ModToolsWidget Btn(ModToolsWidget root, const char* text, ModToolsCallback fn, const char* tip) { ModToolsWidget b = U()->PushButton(text, root); SetTip(b, tip); rp::host->OnClicked(rp::self, b, fn, nullptr); return b; }
    Row MakeRow(ModToolsWidget root, ModToolsWidget grid, int at, const char* text, ModToolsValueFn slide, ModToolsValueFn edit, intptr_t u, std::function<std::string()> tip)
    {
        Row r; r.label = U()->Label(text, root); r.slider = U()->Slider(1, 0, 1000, root); r.edit = U()->LineEdit("", root); U()->SetMaximumWidth(r.edit, 64);
        U()->GridAddWidget(grid, r.label, at, 0); U()->GridAddWidget(grid, r.slider, at, 1); U()->GridAddWidget(grid, r.edit, at, 2); U()->GridColumnStretch(grid, 1, 1);
        rp::host->OnChanged(rp::self, r.slider, slide, reinterpret_cast<void*>(u)); rp::host->OnChanged(rp::self, r.edit, edit, reinterpret_cast<void*>(u)); for (ModToolsWidget w : { r.label, r.slider, r.edit }) SetTip(w, tip); return r;
    }
#include "st_qtx.inc"

    // ---- sections: each heading starts an outlined card, and what follows goes into it until the next heading.
    // g_cardPage: a card's own layout -> the page layout it sits in, so the next heading lands on the page, not inside the card
    std::unordered_map<ModToolsWidget, ModToolsWidget> g_cardPage;
    ModToolsWidget PageOf(ModToolsWidget box) { auto it = g_cardPage.find(box); return it == g_cardPage.end() ? box : it->second; }
    void Head(ModToolsWidget root, ModToolsWidget& box, const char* t, const char* tip)
    {
        const ModToolsUiApi* ui = U(); const ModToolsWidget page = PageOf(box); qx::Init();
        ModToolsWidget card = ui->Widget(root), cb = ui->VBox(card); ui->LayoutMargins(cb, 7, 6, 7, 8); ui->LayoutSpacing(cb, 5);
        // without style sheets the heading still stands out: a filled bar drawn by the label's rich text
        const std::string text = qx::styles ? std::string(t) : std::string("<table width=\"100%\" cellpadding=\"4\" cellspacing=\"0\" bgcolor=\"#3d5370\"><tr><td><b><font color=\"#f2f5f9\">") + t + "</font></b></td></tr></table>";
        ModToolsWidget l = ui->Label(text.c_str(), card); SetTip(l, tip);
        qx::Style(card, "stCard", qx::kCardCss, true); qx::Style(l, "stHead", qx::kHeadCss, true);
        ui->BoxAddWidget(cb, l, 0); ui->BoxAddWidget(page, card, 0); g_cardPage[cb] = page; box = cb;
    }
    std::string SubText(const std::string& t) { qx::Init(); return qx::styles ? t : "<b><font color=\"#b9c7da\">" + t + "</font></b>"; }
    // a smaller heading inside a card, such as Rules under Layers
    ModToolsWidget SubHead(ModToolsWidget root, const char* t)
    {
        ModToolsWidget l = U()->Label(SubText(t).c_str(), root);
        qx::Style(l, "stSub", qx::kSubCss); return l;
    }

    // ---- the mouse wheel. Over a slider or a drop down it scrolls the panel instead of changing the value,
    // unless that control was clicked first. Qt's event filter gets no wheel delta, so a message hook keeps the last one.
    int g_wheelDelta = -120; ModToolsWidget g_wheelFilter = nullptr, g_armed = nullptr; std::vector<ModToolsWidget> g_scrolls, g_guarded;
#ifdef _WIN32
    HHOOK g_wheelHook = nullptr;
    LRESULT CALLBACK WheelHook(int code, WPARAM wp, LPARAM lp)
    {
        if (code >= 0 && lp) { const MSG* m = reinterpret_cast<const MSG*>(lp); if (m->message == WM_MOUSEWHEEL && GET_WHEEL_DELTA_WPARAM(m->wParam)) g_wheelDelta = GET_WHEEL_DELTA_WPARAM(m->wParam); }
        return CallNextHookEx(g_wheelHook, code, wp, lp);
    }
#endif
    void Scrolls(ModToolsWidget sa) { if (sa) g_scrolls.push_back(sa); }
    // the scroll area's own vertical bar. Depth first, the bars of lists inside the page come before it, so it is the last one
    ModToolsWidget VBar(ModToolsWidget sa)
    {
        if (ModToolsWidget v = qx::VerticalBar(sa)) return v;
        const ModToolsUiApi* ui = U(); if (!rp::HasUi(&ui->FindChild) || !ui->FindChild) return nullptr;
        ModToolsWidget last = nullptr; for (int i = 0; i < 400; ++i) { ModToolsWidget b = ui->FindChild(sa, "QScrollBar", i); if (!b) break; last = b; } return last;
    }
    void ScrollPanel(int delta)
    {
        const ModToolsUiApi* ui = U(); if (!rp::HasUi(&ui->CursorInside) || !ui->CursorInside || !ui->SliderValue || !ui->SliderSetValue) return;
        for (ModToolsWidget sa : g_scrolls) if (ui->CursorInside(sa)) { if (ModToolsWidget v = VBar(sa)) ui->SliderSetValue(v, ui->SliderValue(v) - delta * 60 / 120); return; }
    }
    // QEvent: 2 press, 4 double click, 9 focus out, 11 leave, 31 wheel. Not focus in: Qt gives a drop down focus on a wheel turn
    int OnWheelGuard(void*, ModToolsWidget w, int type)
    {
        if (type == 2 || type == 4) { g_armed = w; return 0; }
        if (type == 9 || type == 11) { if (g_armed == w) g_armed = nullptr; return 0; }
        if (type != 31 || w == g_armed) return 0;
        ScrollPanel(g_wheelDelta); return 1;
    }
    void Guard(ModToolsWidget w) { if (w && g_wheelFilter && std::find(g_guarded.begin(), g_guarded.end(), w) == g_guarded.end()) { U()->InstallFilter(w, g_wheelFilter); g_guarded.push_back(w); } }
    void GuardAll(ModToolsWidget root)
    {
        const ModToolsUiApi* ui = U(); if (!g_wheelFilter || !root || !rp::HasUi(&ui->FindChild) || !ui->FindChild) return;
        for (const char* cls : { "QSlider", "QComboBox", "QAbstractSpinBox" }) for (int i = 0; i < 2000; ++i) { ModToolsWidget w = ui->FindChild(root, cls, i); if (!w) break; Guard(w); }
    }
    void RowOf(ModToolsWidget box, std::initializer_list<ModToolsWidget> w, int stretch = 1) { ModToolsWidget h = U()->HBox(); U()->LayoutMargins(h, 0, 0, 0, 0); U()->LayoutSpacing(h, 4); for (auto x : w) U()->BoxAddWidget(h, x, stretch); U()->BoxAddLayout(box, h, 0); }
    ModToolsWidget Check(ModToolsWidget root, const char* t, bool on, ModToolsValueFn fn, const char* tip) { ModToolsWidget c = U()->CheckBox(t, root); SetTip(c, tip); U()->SetChecked(c, on); rp::host->OnChanged(rp::self, c, fn, nullptr); return c; }

#include "st_workspace.inc"

    int OnLoad()
    {
        const ModToolsHostApi* h = rp::host; const ModToolsUiApi* ui = U();
        if (!ui || !rp::HasUi(&ui->ScrollArea) || !ui->ScrollArea || !rp::Has(&h->PatchSetGrid) || !h->PatchSetGrid || !h->PatchGrid || !h->WriteEntityTextWith || !h->BrushOfInst || !h->FindBrushesByGuid || !h->BeginUndo || !h->EndUndo || !h->OnChanged || !h->FindEntitiesByGuid || !h->RestampImportedEntities || !h->WriteEntityText || !h->ForEachEntityBrush || !h->ForEachEntity || !h->BrushBounds || !ui->ComboClear || !ui->TreeSetExpanded)
        { rp::Log("this MTPlugins is too old for SuperTerrain, 1.1.3 or newer is needed"); return 0; }
        std::string s; if (ReadFile_(rp::PluginDir() + L"\\patch_format.txt", s) && st::LoadTemplate(s, g_fmt)) g_material = g_fmt.material;
        g_t = st::NewTerrain(); g_sel = g_t.layers.back().id;

        g_tipFilter = h->MakeEventFilter && ui->InstallFilter ? h->MakeEventFilter(rp::self, OnHover, nullptr) : nullptr;
        g_wheelFilter = h->MakeEventFilter && ui->InstallFilter ? h->MakeEventFilter(rp::self, OnWheelGuard, nullptr) : nullptr;
#ifdef _WIN32
        if (g_wheelFilter && !g_wheelHook) g_wheelHook = SetWindowsHookExW(WH_GETMESSAGE, WheelHook, nullptr, GetCurrentThreadId());
#endif
        ModToolsWidget root = ui->Widget(nullptr), box = ui->VBox(root); ui->LayoutMargins(box, 8, 8, 8, 8); ui->LayoutSpacing(box, 5);
        g_status = ui->Label("Shape the terrain, then press Build in map.", root); ui->SetWordWrap(g_status, 1); ui->BoxAddWidget(box, g_status, 0);
        RowOf(box, { Btn(root, "Build in map", OnBuild, "Writes the terrain into your map as patches. Pressing it again replaces the old ones."), Btn(root, "Undo", OnUndo, "Takes back the last change to the terrain: a brush stroke, a slider or a layer. Use this instead of Ctrl+Z."), Btn(root, "Redo", OnRedo, "Brings back what Undo just took away.") });
        g_chkSculpt = Check(root, "Sculpt in 3D view", false, OnSculpt, "Turns the brush on. Drag on the ground in the 3D view to sculpt or paint. Turn it off to select things as usual.\nShortcut: Ctrl+Shift+T"); g_chkLive = Check(root, "Update map live", true, OnLive, "Changes show up in the map as you make them. Turn it off if Radiant feels slow, then press Build in map when you are done."); g_chkWire = Check(root, "Wireframe", false, OnWire, "Draws lines over the terrain so its shape is easier to see."); RowOf(box, { g_chkSculpt, g_chkLive, g_chkWire });

        Head(root, box, "Layers", "The terrain is a stack. Each layer changes everything below it in the list. Untick one to switch it off. Open a biome to see the layers inside it."); g_tree = ui->TreeWidget(1, root); ui->SetMinimumHeight(g_tree, 150); ui->SetMaximumHeight(g_tree, 220); ui->BoxAddWidget(box, g_tree, 0); SetTip(g_tree, [] { Layer* l = Sel(); return std::string("Click a layer to edit it. Untick it to switch it off.") + (l ? "\n\nSelected: " + l->name + "\n" + st::Type(l->type).about : ""); }); h->OnChanged(rp::self, g_tree, OnTree, nullptr);
        g_addType = ui->ComboBox(root); for (int i = 0; i < st::LT_Count; ++i) ui->ComboAdd(g_addType, st::Type(i).name); SetTip(g_addType, [] { const st::TypeDef& t = st::Type(U()->ComboCurrent(g_addType)); return std::string("The kind of layer to add.\n\n") + t.name + ": " + t.about; }); RowOf(box, { g_addType, Btn(root, "Add layer", OnAdd, "Adds the kind of layer chosen on the left, just above the selected one.") });
        RowOf(box, { Btn(root, "Up", OnUp, "Moves the selected layer up, so it changes more of what is below it."), Btn(root, "Down", OnDown, "Moves the selected layer down, so more layers act on top of it."), Btn(root, "Copy", OnDuplicate, "Makes a second copy of the selected layer."), Btn(root, "Delete", OnDelete, "Deletes the selected layer. Undo brings it back.") });
        g_name = ui->LineEdit("", root); ui->SetPlaceholder(g_name, "Layer name"); SetTip(g_name, "The layer's name. Type a new one and press Enter."); h->OnChanged(rp::self, g_name, OnName, nullptr); ui->BoxAddWidget(box, g_name, 0);
        g_blend = ui->ComboBox(root); ui->ComboAdd(g_blend, "Additive"); ui->ComboAdd(g_blend, "Override"); SetTip(g_blend, "Additive adds this layer to the ground below.\nOverride replaces the ground below with it."); h->OnChanged(rp::self, g_blend, OnBlend, nullptr); ui->BoxAddWidget(box, g_blend, 0);
        g_imgBtn = Btn(root, "Pick heightmap...", OnPickImage, "Chooses the picture for this layer: a PNG, or a square 16-bit .raw or .r16 file. 16-bit gives smoother ground."); ui->BoxAddWidget(box, g_imgBtn, 0);
        g_layerMat = ui->LineEdit("", root); ui->SetPlaceholder(g_layerMat, "Blend material, for example one ending in _blend or _reveal"); SetTip(g_layerMat, "The material this layer lays over the ground. Use one made for blending, such as a name ending in _blend or _reveal. Each layer needs a different one."); h->OnChanged(rp::self, g_layerMat, OnLayerMat, nullptr); ui->BoxAddWidget(box, g_layerMat, 0);
        g_layerPick = Btn(root, "Use selected patch's material", OnUseSelected, "Fills in the name for you. First select a patch or brush in Radiant that has the material you want."); ui->BoxAddWidget(box, g_layerPick, 0);
        ModToolsWidget grid = ui->Grid(); ui->LayoutMargins(grid, 0, 0, 0, 0); ui->LayoutSpacing(grid, 4); g_opacity = MakeRow(root, grid, 0, "Opacity", OnOpacitySlider, OnOpacityEdit, 0, [] { return std::string("How strong the selected layer is. 1 is full, 0.5 is half, 0 is off."); });
        for (int i = 0; i < st::kParams; ++i) g_row[i] = MakeRow(root, grid, i + 1, "", OnParamSlider, OnParamEdit, i, [i] { return ParamTip(i); }); ui->BoxAddLayout(box, grid, 0);
        g_follow = ui->ComboBox(root); SetTip(g_follow, [] { return std::string(Spline() ? "The Blend Material layer laid along this spline, such as asphalt on a road. Add a Blend Material layer first, then choose it here." : "Ties this clutter to a Blend Material layer.\nOnly on: it grows where that material shows, such as grass on a grass layer.\nKeep off: it stays away from it, such as no grass on a road."); }); h->OnChanged(rp::self, g_follow, OnFollow, nullptr); ui->BoxAddWidget(box, g_follow, 0);
        auto kind = [&](const char* text, intptr_t k, const char* tip) { ModToolsWidget b = ui->PushButton(text, root); SetTip(b, tip); rp::host->OnClicked(rp::self, b, OnSplineKind, reinterpret_cast<void*>(k)); return b; };
        g_splineRoad = kind("Road", 0, "Sets the sliders for a flat road with gentle sides."); g_splineRiver = kind("River", 1, "Sets the sliders for a wide river bed dug into the ground."); g_splinePath = kind("Path", 2, "Sets the sliders for a narrow footpath that keeps the ground's bumps."); RowOf(box, { g_splineRoad, g_splineRiver, g_splinePath });
        g_splineHelp = ui->Label("Click the ground to add points, or on the line to add one in between. Drag moves, Shift+click deletes.", root); ui->SetWordWrap(g_splineHelp, 1); ui->BoxAddWidget(box, g_splineHelp, 0);
        ModToolsWidget kg = ui->Grid(); ui->LayoutMargins(kg, 0, 0, 0, 0); ui->LayoutSpacing(kg, 4); g_knotRow = MakeRow(root, kg, 0, "Point height", OnKnotSlider, OnKnotEdit, 0, [] { return std::string("The height of the selected point, measured from the terrain's base. The road passes through it."); }); ui->BoxAddLayout(box, kg, 0);
        g_knotDel = Btn(root, "Delete point", OnKnotDel, "Deletes the selected point, the yellow one. The curve closes up."); g_knotDrop = Btn(root, "Drop to ground", OnKnotDrop, "Puts every point back on the ground, for after you changed the layers below."); g_knotEven = Btn(root, "Even slope", OnKnotEven, "Makes the spline climb or fall steadily from its first point to its last. Good for roads and rivers."); RowOf(box, { g_knotDel, g_knotDrop, g_knotEven });
        g_models = ui->TreeWidget(1, root); ui->SetMinimumHeight(g_models, 70); ui->SetMaximumHeight(g_models, 110); SetTip(g_models, "The models this layer scatters. Click one to change its settings below."); h->OnChanged(rp::self, g_models, OnModelTree, nullptr); ui->BoxAddWidget(box, g_models, 0);
        g_modelSel = Btn(root, "Add selected models", OnModelSel, "Adds every kind of model you have selected in the map. Its size sets a fitting spacing."); g_modelDel = Btn(root, "Remove model", OnModelDel, "Takes the model picked in the list out of this layer, and its copies out of the map."); RowOf(box, { g_modelSel, g_modelDel });
        g_modelName = ui->LineEdit("", root); ui->SetPlaceholder(g_modelName, "Or type a model's name"); SetTip(g_modelName, "The model's name as it is in the Asset Property Editor. Then press Add by name."); g_modelAdd = Btn(root, "Add by name", OnModelName, "Adds the model typed on the left. Check its spacing, because its size is not known this way."); RowOf(box, { g_modelName, g_modelAdd });
        ModToolsWidget mg = ui->Grid(); ui->LayoutMargins(mg, 0, 0, 0, 0); ui->LayoutSpacing(mg, 4);
        for (int i = 0; i < st::kModelParams; ++i) g_mrow[i] = MakeRow(root, mg, i, st::ModelDef(i).name, OnModelSlider, OnModelEdit, i, [i] { const st::ParamDef& d = st::ModelDef(i); return std::string(d.tip) + "\nRange: " + Num(d.lo) + " to " + Num(d.hi); }); ui->BoxAddLayout(box, mg, 0); ui->BoxAddWidget(box, g_clipFit = Btn(root, "Fit clip to selected brush", OnClipFromBrush, "Draw a brush around the trunk or base of one placed copy of the picked model, select both, and press this. Clip width and Clip height are set from that brush for every copy."), 0);
        g_modelKeep = Btn(root, "Turn into normal models", OnModelKeep, "Lets go of this layer's models so you can move them freely. The tool no longer changes them, and the layer is switched off. This cannot be undone here."); ui->BoxAddWidget(box, g_modelKeep, 0);

        g_ruleHead = SubHead(root, "Rules"); SetTip(g_ruleHead, "Rules decide where Auto cover puts this layer. They work from the top of the list down, each changing the result so far. What you paint by hand comes on top."); ui->BoxAddWidget(box, g_ruleHead, 0);
        g_ruleType = ui->ComboBox(root); for (int i = 0; i < st::RT_Count; ++i) ui->ComboAdd(g_ruleType, st::RuleInfo(i).name); SetTip(g_ruleType, [] { const st::RuleDef& d = st::RuleInfo(U()->ComboCurrent(g_ruleType)); return std::string("The kind of rule to add.\n\n") + d.name + ": " + d.about; }); g_ruleAdd = Btn(root, "Add rule", OnRuleAdd, "Adds the rule chosen on the left, just below the selected one."); RowOf(box, { g_ruleType, g_ruleAdd });
        g_rules = ui->TreeWidget(1, root); ui->SetMinimumHeight(g_rules, 70); ui->SetMaximumHeight(g_rules, 120); SetTip(g_rules, [] { st::Rule* r = SelRule(); return std::string("This layer's rules, worked out from top to bottom. Untick one to switch it off.") + (r ? std::string("\n\nSelected: ") + st::RuleInfo(r->type).name + "\n" + st::RuleInfo(r->type).about : ""); }); h->OnChanged(rp::self, g_rules, OnRuleTree, nullptr); ui->BoxAddWidget(box, g_rules, 0);
        g_ruleUp = Btn(root, "Rule up", OnRuleUp, "Moves the selected rule up, so it is worked out earlier."); g_ruleDown = Btn(root, "Rule down", OnRuleDown, "Moves the selected rule down, so it is worked out later."); g_ruleDel = Btn(root, "Delete rule", OnRuleDel, "Deletes the selected rule. Undo brings it back."); RowOf(box, { g_ruleUp, g_ruleDown, g_ruleDel });
        g_ruleOp = ui->ComboBox(root); for (int i = 0; i < st::OP_Count; ++i) ui->ComboAdd(g_ruleOp, st::OpName(i)); SetTip(g_ruleOp, "How the rule joins the ones above it.\nMultiply: only where both agree.\nAdd: this as well.\nSubtract: take this away.\nLighten: whichever is stronger.\nDarken: whichever is weaker."); h->OnChanged(rp::self, g_ruleOp, OnRuleOp, nullptr); g_ruleInvert = Check(root, "Invert", false, OnRuleInvert, "Turns the rule around, so it shows everywhere it did not before."); RowOf(box, { g_ruleOp, g_ruleInvert });
        g_ruleRef = ui->ComboBox(root); SetTip(g_ruleRef, "The Blend Material layer this rule looks at."); h->OnChanged(rp::self, g_ruleRef, OnRuleRef, nullptr); ui->BoxAddWidget(box, g_ruleRef, 0);
        ModToolsWidget rg = ui->Grid(); ui->LayoutMargins(rg, 0, 0, 0, 0); ui->LayoutSpacing(rg, 4); for (int i = 0; i <= st::kRuleParams; ++i) g_rrow[i] = MakeRow(root, rg, i, "", OnRuleSlider, OnRuleEdit, i, [i] { return RuleTip(i); }); ui->BoxAddLayout(box, rg, 0);
        g_scan = Btn(root, "Update objects", OnScan, "Looks at the buildings, models and prefabs in the map again. Press it after moving them. Build in map does it too."); g_chkObjects = Check(root, "Show objects", false, OnShowObjects, "Draws an orange outline around everything the tool counts as an object."); RowOf(box, { g_scan, g_chkObjects });

        Head(root, box, "Biomes", "Saved sets of materials and clutter, with their rules. Paint one on, and its layers sort out the details.");
        g_biomeList = ui->ComboBox(root); SetTip(g_biomeList, "Your saved biomes. They are files in the plugin's biomes folder, so you can copy them to another PC."); RowOf(box, { g_biomeList, Btn(root, "Add biome", OnBiomeAdd, "Adds the biome chosen on the left to this terrain. It shows nothing until you paint it or raise its Auto cover.") });
        g_biomeName = ui->LineEdit("", root); ui->SetPlaceholder(g_biomeName, "Biome name"); SetTip(g_biomeName, "A name for the biome you are saving, such as Pine forest."); RowOf(box, { g_biomeName, Btn(root, "Save as biome", OnBiomeSave, "Saves your Blend Material and Clutter layers as one biome and groups them in the list. If a biome is selected, it saves that one again.") });
        ui->BoxAddWidget(box, Btn(root, "Update from file", OnBiomeUpdate, "Gives the selected biome the settings from its file again, after you changed and saved it in another map. What you painted stays."), 0);

        Head(root, box, "Brush", "Settings for sculpting and painting in the 3D view. Tick Sculpt in 3D view to use the brush."); g_target = ui->ComboBox(root); ui->ComboAdd(g_target, "Edit height"); ui->ComboAdd(g_target, "Edit alpha"); SetTip(g_target, "What the brush changes.\nEdit height sculpts a Paint Height layer.\nEdit alpha hides or shows parts of the selected layer: Shift hides, dragging brings it back."); h->OnChanged(rp::self, g_target, OnTarget, nullptr);
        g_modeBox = ui->ComboBox(root); for (int i = 0; i < st::BR_Count; ++i) ui->ComboAdd(g_modeBox, st::BrushName(i)); h->OnChanged(rp::self, g_modeBox, OnMode, nullptr); SetTip(g_modeBox, [] { return std::string("What the brush does when you drag.\n\n") + st::BrushName(g_mode) + ": " + st::BrushAbout(g_mode); }); RowOf(box, { g_target, g_modeBox });
        ModToolsWidget bg = ui->Grid(); ui->LayoutMargins(bg, 0, 0, 0, 0); ui->LayoutSpacing(bg, 4);
        g_bSize = MakeRow(root, bg, 0, "Size", OnBrushSlider, OnBrushEdit, 0, [] { return std::string("How wide the brush is, in units. It is the outer ring in the 3D view."); }); g_bSoft = MakeRow(root, bg, 1, "Softness", OnBrushSlider, OnBrushEdit, 1, [] { return std::string("How gently the brush fades toward its edge. 0 is a hard edge, 1 fades all the way from the middle. The inner ring shows where the fade begins."); }); g_bStrength = MakeRow(root, bg, 2, "Strength", OnBrushSlider, OnBrushEdit, 2, [] { return std::string("How fast the brush works. Low is good for small corrections, high for big shapes."); }); g_bValue = MakeRow(root, bg, 3, "Set / stamp height", OnBrushSlider, OnBrushEdit, 3, [] { return std::string("The height the Set height brush pulls to, and how tall a stamp is, in units. Alt+click the ground to pick its height. For alpha and blend materials use 0 to 1."); }); g_bGap = MakeRow(root, bg, 4, "Stamp gap", OnBrushSlider, OnBrushEdit, 4, [] { return std::string("How far apart stamps are when you drag, in brush widths. 1 sets them side by side, lower overlaps them."); }); ui->BoxAddLayout(box, bg, 0);
        g_chkSpin = Check(root, "Turn stamps at random", false, OnSpin, "Gives every stamp a different direction, so a row of them does not look copied."); ui->BoxAddWidget(box, g_chkSpin, 0);
        g_stampBtn = Btn(root, "Pick stamp...", OnPickStamp, "Chooses a black and white picture for the Stamp brush, such as a crater or a rock shape."); RowOf(box, { g_stampBtn, Btn(root, "Clear layer", OnClear, "Wipes what you painted on the selected layer. With Edit alpha chosen it clears the mask instead. Undo brings it back.") });
        g_help = ui->Label("Drag to sculpt or paint, Shift lowers or erases. Alt+click picks a height, or the source for Clone. Ctrl+Shift+T switches sculpting on and off.", root); ui->SetWordWrap(g_help, 1); ui->BoxAddWidget(box, g_help, 0);

        Head(root, box, "Lighting", "Reflection probes for the terrain, and how clutter takes part in the light bake (Bake lighting on each clutter model).");
        { ModToolsWidget l = ui->Label("Probe spacing", root); g_probeSpace = ui->LineEdit(Num(g_probeSpacing).c_str(), root); const char* tip = "Roughly how far apart the probe boxes are, in units (256 to 16384). 2048 puts 16 on an 8192 terrain. Fewer is a faster bake; more gives local light and reflections.";
          SetTip(l, tip); SetTip(g_probeSpace, tip); h->OnChanged(rp::self, g_probeSpace, OnProbeSpacing, nullptr);
          g_probeQual = ui->ComboBox(root); for (const char* q : { "Low (1x)", "Medium (2x)", "High (4x)" }) ui->ComboAdd(g_probeQual, q); ui->ComboSetCurrent(g_probeQual, g_probeQuality); SetTip(g_probeQual, "How many light samples each probe box bakes (its resolution). Higher looks smoother and bakes slower. Medium suits most terrain."); h->OnChanged(rp::self, g_probeQual, OnProbeQuality, nullptr);
          RowOf(box, { l, g_probeSpace, g_probeQual }); }
        RowOf(box, { Btn(root, "Place reflection probes", OnPlaceProbes, "Tiles the terrain with reflection probe boxes, each from below its ground to 1024 units over its highest point, fading into its neighbours. Probes you moved or resized are kept."),
                     Btn(root, "Remove probes", OnRemoveProbes, "Takes out every reflection probe Super Terrain placed, including ones you changed by hand.") });
        Head(root, box, "Size and place", "How big the terrain is and where it sits in the map."); g_preset = ui->ComboBox(root); for (const char* p : { "Flat", "Rolling hills", "Mountains", "Terraces" }) ui->ComboAdd(g_preset, p); SetTip(g_preset, "The starting shape for New terrain. You can change everything afterwards.\nFlat, Rolling hills, Mountains or Terraces."); RowOf(box, { g_preset, Btn(root, "New terrain", OnNew, "Starts over with the shape chosen on the left. Your current layers are replaced, and Undo brings them back.") });
        ModToolsWidget sg = ui->Grid(); ui->LayoutMargins(sg, 0, 0, 0, 0); ui->LayoutSpacing(sg, 4); auto field = [&](const char* t, int r, int c, const char* tip) { ModToolsWidget e = ui->LineEdit("", root), l = ui->Label(t, root); SetTip(e, tip); SetTip(l, tip); ui->GridAddWidget(sg, l, r, c * 2); ui->GridAddWidget(sg, e, r, c * 2 + 1); rp::host->OnChanged(rp::self, e, OnSizeEdit, nullptr); return e; };
        g_tilesEdit = field("Patches a side", 0, 0, "How many patches wide and long the terrain is, 1 to 32. 16 makes 256 patches. Start small: more patches are slower."); g_spaceEdit = field("Point spacing", 0, 1, "Units between terrain points. Smaller gives finer detail on a smaller terrain. 64 is a good start."); g_org[0] = field("Corner X", 1, 0, "Where the terrain's lower left corner is in the map, left to right."); g_org[1] = field("Corner Y", 1, 1, "Where the terrain's lower left corner is in the map, bottom to top in the top view."); g_org[2] = field("Base height", 2, 0, "The height of flat ground in the map. Every layer is measured from here."); ui->BoxAddLayout(box, sg, 0);
        g_sizeInfo = ui->Label("", root); SetTip(g_sizeInfo, "The terrain's full size. Blend materials add more patches on top, only where they show."); ui->SetWordWrap(g_sizeInfo, 1); ui->BoxAddWidget(box, g_sizeInfo, 0); RowOf(box, { Btn(root, "Centre on map", OnCentreMap, "Moves the terrain so its middle is at the centre of the map."), Btn(root, "Centre on selection", OnCentreSel, "Moves the terrain so it is centred on what you have selected, level with its bottom.") });

        Head(root, box, "Patches", "How the terrain is written into the map."); g_format = ui->Label("", root); SetTip(g_format, "The plugin copies the exact patch format your Radiant uses from a patch you made. This only has to be done once."); ui->SetWordWrap(g_format, 1); ui->BoxAddWidget(box, g_format, 0); ui->BoxAddWidget(box, Btn(root, "Learn from selected patch", OnLearn, "Select one small, flat terrain patch, then press this. It learns the format, the material and the texture size from it."), 0);
        g_matEdit = ui->LineEdit(g_material.c_str(), root); ui->SetPlaceholder(g_matEdit, "Ground material"); SetTip(g_matEdit, "The material on the ground itself, under any blend layers. Press Build in map after changing it."); h->OnChanged(rp::self, g_matEdit, OnMaterial, nullptr); ui->BoxAddWidget(box, g_matEdit, 0);
        g_chkBlak = Check(root, "One tessellated surface (Blakintosh Shaders)", false, OnBlak, "One Blakintosh Shaders tessellation material for the ground, with the first 3 Blend Material layers painted into it as vertex colour instead of patches on top.\nNeeds Blakintosh Shaders' tessellation installed, and _tess copies of the materials (Material editor)."); ui->BoxAddWidget(box, g_chkBlak, 0);
        g_chkFit = Check(root, "Fit tess spacing to the collision limit", g_fitSpacing, OnFit, "Build in map raises the tess spacing (cg10_x) when the terrain is too big for Blakintosh's bullet collision (BO3 allows 262144 collision vertices; past that bullets hit the flat surface).\nA higher spacing you set is kept. Untick to keep a finer one; Build in map then warns."); ui->BoxAddWidget(box, g_chkFit, 0);
        g_chkFlip = Check(root, "Flip facing (if it is only visible from below)", false, OnFlip, "Turns the ground over. Use it if you can only see the terrain from underneath, then press Build in map."); ui->BoxAddWidget(box, g_chkFlip, 0); ui->BoxAddWidget(box, Btn(root, "Remove patches from map", OnRemove, "Takes the terrain and its clutter out of the map. The layers stay here, so Build in map puts it back."), 0); ui->BoxAddStretch(box, 1);

        box = PageOf(box); ui->BoxAddStretch(box, 1);
        ModToolsWidget outer = ui->Widget(nullptr), ob = ui->VBox(outer), sa = ui->ScrollArea(root, outer); ui->LayoutMargins(ob, 0, 0, 0, 0); ui->BoxAddWidget(ob, sa, 1); Scrolls(sa); GuardAll(root);
        g_pane = h->CreatePane(rp::self, "Super Terrain", outer, 380, 760); if (!g_pane) { rp::Log("the panel could not be created"); return 0; }
        if (ModToolsWidget menu = h->AddMenu(rp::self, "Super Terrain")) { h->AddMenuAction(rp::self, menu, h->PaneToggleAction(rp::self, g_pane)); h->AddMenuItem(rp::self, menu, "Sculpt on/off (Ctrl+Shift+T)", OnHotkey, nullptr); h->AddMenuItem(rp::self, menu, "Build in map", OnBuild, nullptr); }
        ws::Build(); if (ws::pane) if (ModToolsWidget menu = h->AddMenu(rp::self, "Super Terrain")) { h->AddMenuAction(rp::self, menu, h->PaneToggleAction(rp::self, ws::pane)); if (rp::Has(&h->ShowPane) && h->ShowPane) h->AddMenuItem(rp::self, menu, "FX painting (Workspace)", ws::fx_::OnMenu, nullptr); }
        h->RegisterHotkey(rp::self, 'T', MODTOOLS_MOD_CTRL | MODTOOLS_MOD_SHIFT, OnHotkey, nullptr); ShowFormat(); return 1;
    }
    void OnUnload() { ws::Unload(); Detach(); DropTip();
#ifdef _WIN32
        if (g_wheelHook) UnhookWindowsHookEx(g_wheelHook); g_wheelHook = nullptr;
#endif
        if (g_wheelFilter && U()->RemoveFilter) for (ModToolsWidget w : g_guarded) U()->RemoveFilter(w, g_wheelFilter);
        g_wheelFilter = g_armed = nullptr; g_scrolls.clear(); g_guarded.clear(); g_cardPage.clear();
        if (g_tipFilter) for (auto& t : g_tips) U()->RemoveFilter(t.w, g_tipFilter);
        g_tips.clear(); g_tipFilter = nullptr; g_pane = nullptr; g_status = g_chkSculpt = g_format = nullptr; }

    void OnTick()
    {
        if (rp::host->IsReloading(rp::self)) return;
        const ULONGLONG now = GetTickCount64(); const bool open = PaneOpen();
        TickTipSafe(open || ws::Open()); ws::Tick();
        if (open) Attach(); else if (g_cam) Detach();
        if (open && g_treeDirty) { g_filling = true; FillTree(); g_filling = false; g_treeDirty = false; if (Clutter() || Spline() || Ruled()) g_layerDirty = true; }
        if (open && g_layerDirty) { g_layerDirty = false; ShowLayer(); }
        if (open && g_sizeDirty) { g_sizeDirty = false; ShowSize(); }
        if (g_drag.on) { if (GetKeyState(VK_LBUTTON) >= 0 || !SculptReady()) EndStroke(); }
        else if (g_stroke.on)
        {
            if (GetKeyState(VK_LBUTTON) >= 0 || !SculptReady()) EndStroke();
            else if (now - g_stroke.last >= 15) { double dt = std::min<ULONGLONG>(now - g_stroke.last, 100) / 1000.0; g_stroke.last = now; if (g_hover) { if (g_mode == st::BR_Stamp) DragStamp(); else Dab(dt); } }
        }
        else if (SculptReady() && g_cam)
        {
            POINT p; g_hover = false;
            if (GetCursorPos(&p)) { HWND under = WindowFromPoint(p); if ((under == g_cam || IsChild(g_cam, under)) && ScreenToClient(g_cam, &p)) g_hover = Pick(p.x, p.y, g_hit); }
        }
        // height strokes update g_h themselves; a full pass rests twice as long as it takes, so slider drags stay smooth
        if (g_evalDirty && !(g_stroke.on && !g_stroke.mask) && (open || g_h.empty()) && now >= g_evalAt)
        {
            LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); st::Evaluate(g_t, g_h); QueryPerformanceCounter(&b);
            g_evalMs = (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart; g_evalAt = GetTickCount64() + static_cast<ULONGLONG>(g_evalMs * 2) + 10; g_evalDirty = false; g_pushDirty = true; if (Layer* l = Sel()) if (st::Paints(l->type)) st::MaterialAlpha(g_t, *l, g_h, g_alpha); rp::host->RequestRedraw(rp::self, MODTOOLS_VIEW_2D);
        }
        if (now >= g_pollAt) { g_pollAt = now + 1000; if (rp::host->PrefabDepth(rp::self) == 0 && !g_builds.empty() && !g_stroke.on && !g_drag.on) FindActive(); }
        if (!g_evalDirty) PushTiles(8);
        if (open && g_scanDue && !g_stroke.on && !g_drag.on && now >= g_scanAt && g_t.UsesObjects() && rp::host->PrefabDepth(rp::self) == 0) { g_scanAt = now + 2000; ScanObjects(); g_layerDirty = true; }
        if (g_overDirty && now >= g_overAt && !g_evalDirty && !g_stroke.on && !g_drag.on && !g_pushDirty && open) { SyncOvers(); const std::string s = SyncClutter(false); if (!s.empty()) Status(s); }
    }
    void OnMapLoading(const wchar_t*) { EndStroke(); g_active = -1; g_builds.clear(); g_put.clear(); g_retired.clear(); g_retiredClips.clear(); g_touched = false; }
    void OnScope() { EndStroke(); }
    void OnSettings() { if (g_pane) rp::host->ShowPane(rp::self, g_pane, 1); }
}

extern "C" MODTOOLS_PLUGIN_EXPORT const ModToolsPluginApi* ModToolsPluginEntry(ModToolsPlugin* self, const ModToolsHostApi* host)
{
    rp::Bind(self, host);
    static ModToolsPluginApi api = {};
    api.size = sizeof api; api.apiVersion = MODTOOLS_PLUGIN_API_VERSION;
    api.name = "SuperTerrain"; api.displayName = "Super Terrain"; api.version = "1.0.16"; api.author = "JustinFilly";
    api.description = "Layered terrain with sculpting, splines, blend materials, scattered models and biomes painted in the 3D view, written into the map as patches and models. The Workspace makes and tunes tessellation materials.";
    api.apps = MODTOOLS_APP_RADIANT;
    api.OnLoad = OnLoad; api.OnUnload = OnUnload; api.OnTick = OnTick; api.OnDraw = OnDraw; api.OnSettings = OnSettings;
    api.OnMapLoading = OnMapLoading; api.OnMapLoaded = OnMapLoaded; api.OnMapSaved = OnMapSaved; api.OnBeforeScopeChange = OnScope;
    return &api;
}
