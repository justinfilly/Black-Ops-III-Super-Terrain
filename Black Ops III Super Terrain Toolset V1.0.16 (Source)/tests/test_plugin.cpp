// Runs the real plugin source against a simulated Radiant: panel, map with patches, undo, camera and mouse.
#include "windows.h"
#include "../SuperTerrain.cpp"
#include <unistd.h>
#include <map>
#include <functional>
#include <set>
#include <list>
static int fails = 0; static std::string dir8; static std::wstring plug, map_;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s   [status: %s]\n", __LINE__, #c, g_status ? W(g_status)->text.c_str() : ""); ++fails; } } while (0)

struct Wid { std::string kind, text; int val = 0; bool vis = true; std::vector<std::string> items; std::vector<Wid*> kids; long long id = 0; Wid* cur = nullptr; ModToolsValueFn fn = nullptr; ModToolsCallback click = nullptr; void* u = nullptr; };
static std::vector<Wid*> all; static Wid* W(void* p) { return (Wid*)p; }
static void* Mk(const char* k, const char* t = "") { auto* w = new Wid; w->kind = k; w->text = t ? t : ""; all.push_back(w); return w; }
static void Emit(Wid* w, int v) { if (w->fn) w->fn(w->u, v); }
static void SetV(void* p, int v) { if (W(p)->val != v) { W(p)->val = v; Emit(W(p), v); } }
static Wid* Button(const char* t) { for (auto* w : all) if (w->kind == "button" && w->text == t) return w; printf("no button %s\n", t); exit(1); }
static void Click(const char* t) { Button(t)->click(Button(t)->u); }
static void Type_(void* w, const char* t) { W(w)->text = t; Emit(W(w), 0); }

static ModToolsEventFilterFn hover = nullptr, wheelFn = nullptr; static std::set<void*> filtered;
struct Patch { std::string guid; bool sel = false; int rows = 0, cols = 0; std::vector<float> p; std::string mat, contents, sort; std::vector<int> a, col; std::string ent, text; };   // a: alpha of a blend patch (-1 on the ground), col: r g b a of every point that had a colour
static std::list<Patch> world, undoWorld; static int sets = 0, refuse = 0, depth = 0, opens = 0, marks = 0; static int nextGuid = 1; static float camA[3] = { -35, 90, 0 }, camO[3] = { 0, -6000, 5000 }; static float pitchSign = 1;
static std::string sampleText; static bool sampleSel = false; static int lines_ = 0, tris = 0; static bool paneVis = true; static bool inDraw = false;
static Patch* Fnd(const char* g) { for (auto& p : world) if (p.guid == g) return &p; return nullptr; }

static std::string worldBrushes; static int imported = 0, badStamp = 0;
static int Import(const char* text)
{
    if (strncmp(text, "{\n\"classname\" \"worldspawn\"\n", 26)) { printf("bad worldspawn\n"); ++fails; }
    for (auto& p : world) p.sel = false; size_t mark = world.size();      // brushes of this import go before its entities, which Restamp finds at the end
    auto nextEnt = [](const char* from) -> const char* { const char* a = strstr(from, "{\n\"classname\" \"misc_model\""); const char* b = strstr(from, "{\n\"classname\" \"reflection_probe\""); const char* c = strstr(from, "{\n\"classname\" \"fx\""); const char* r = !a ? b : !b ? a : std::min(a, b); return !r ? c : !c ? r : std::min(r, c); };
    { const char* m = nextEnt(text); while (m) { const char* e = strstr(m, "\n}\n"); Patch p; float o[3] = {}; char g[40]; snprintf(g, sizeof g, "{%08X-2222-4111-8111-111111111111}", nextGuid++); p.guid = g; snprintf(g, sizeof g, "{%08X-3333-4111-8111-111111111111}", nextGuid++); p.ent = g; p.text = std::string(m, e + 3); if (sscanf(strstr(m, "\"origin\""), "\"origin\" \"%f %f %f\"", o, o + 1, o + 2) != 3) { printf("bad model\n"); ++fails; } p.p.assign(o, o + 3); p.a.push_back(-1); p.mat = p.text.find("reflection_probe") != std::string::npos ? "probe" : p.text.find("\"classname\" \"fx\"") != std::string::npos ? "fx" : "#"; p.sel = true; world.push_back(p); ++imported; m = nextEnt(e); } }
    const char* firstModel = nextEnt(text);
    std::istringstream in(firstModel ? std::string(text, firstModel) : std::string(text)); std::string l; Patch cur; bool mesh = false; std::vector<Patch> made; int inner = 0; std::string lastGuid; Patch brush; bool inBrush = false;
    while (std::getline(in, l)) { float x, y, z; int r, c; size_t b = l.find_first_not_of(' '); if (b == std::string::npos) continue; l = l.substr(b);
        if (!mesh && l.rfind("guid \"", 0) == 0) { lastGuid = l.substr(6, l.size() - 7); continue; }
        if (!mesh && l.rfind("( ", 0) == 0) { float q[9]; char m[128]; if (sscanf(l.c_str(), "( %f %f %f ) ( %f %f %f ) ( %f %f %f ) %127s", q, q + 1, q + 2, q + 3, q + 4, q + 5, q + 6, q + 7, q + 8, m) == 10) { if (!inBrush) { brush = Patch(); char g[40]; snprintf(g, sizeof g, "{%08X-4444-4111-8111-111111111111}", nextGuid++); brush.guid = g; brush.sel = true; brush.a.push_back(-1); inBrush = true; } brush.mat = std::string("brush:") + m; brush.p.insert(brush.p.end(), q, q + 9); } continue; }
        if (!mesh && inBrush && l == "}") { auto at = world.begin(); std::advance(at, mark++); world.insert(at, brush); inBrush = false; continue; }
        if (l == "mesh") { cur = Patch(); mesh = true; inner = 0; } else if (mesh && inner == 1 && l != "{") { cur.mat = l; ++inner; } else if (mesh && l.rfind("toolFlags", 0) == 0) inner = 1; else if (mesh && l.rfind("contents", 0) == 0) cur.contents = l; else if (mesh && l.rfind("decalLayerSort", 0) == 0) cur.sort = l.substr(15);
        else if (mesh && sscanf(l.c_str(), "v %f %f %f", &x, &y, &z) == 3) { cur.p.push_back(x); cur.p.push_back(y); cur.p.push_back(z); int al = -1, cr = 0, cg = 0, cb = 0; if (sscanf(l.c_str(), "v %*f %*f %*f c %d %d %d %d", &cr, &cg, &cb, &al) == 4) { cur.col.push_back(cr); cur.col.push_back(cg); cur.col.push_back(cb); cur.col.push_back(al); } else al = -1; cur.a.push_back(al); } else if (mesh && !cur.rows && sscanf(l.c_str(), "%d %d", &r, &c) == 2) { cur.rows = r; cur.cols = c; }
        else if (mesh && l == "}") { if (cur.sort.empty()) cur.a.assign(cur.a.size(), -1); char g[40]; snprintf(g, sizeof g, "{%08X-1111-4111-8111-111111111111}", nextGuid++); cur.guid = g; cur.sel = true; made.push_back(cur); mesh = false; } }
    for (size_t i = made.size(); i-- > 0;) world.push_back(made[i]);      // deliberately backwards: the plugin must not rely on order
    return 1;
}

static ModToolsHostApi H = {}; static ModToolsUiApi UI = {};
static void MockLog(ModToolsPlugin*, const char* f, ...) { va_list a; va_start(a, f); printf("  log: "); vprintf(f, a); printf("\n"); va_end(a); }
static void Mock()
{
    UI.size = sizeof UI; H.size = sizeof H; H.ui = &UI; H.hostVersion = 0x10103;
    UI.Widget = [](void*) { return Mk("widget"); }; UI.Label = [](const char* t, void*) { return Mk("label", t); }; UI.LineEdit = [](const char* t, void*) { return Mk("edit", t); }; UI.PushButton = [](const char* t, void*) { return Mk("button", t); }; UI.CheckBox = [](const char* t, void*) { return Mk("check", t); };
    UI.VBox = [](void*) { return Mk("box"); }; UI.HBox = []() { return Mk("box"); }; UI.Grid = []() { return Mk("grid"); }; UI.BoxAddWidget = [](void* b, void* w, int) { if (!b || !w) ++fails; }; UI.BoxAddLayout = [](void*, void*, int) {}; UI.BoxAddStretch = [](void*, int) {};
    UI.GridAddWidget = [](void*, void*, int, int) {}; UI.GridColumnStretch = [](void*, int, int) {}; UI.LayoutMargins = [](void*, int, int, int, int) {}; UI.LayoutSpacing = [](void*, int) {}; UI.SetLabelText = [](void* w, const char* t) { W(w)->text = t; }; UI.SetWordWrap = [](void*, int) {};
    UI.SetEditText = [](void* w, const char* t) { W(w)->text = t; }; UI.EditText = [](void* w, char* o, size_t c) -> size_t { snprintf(o, c, "%s", W(w)->text.c_str()); return W(w)->text.size(); }; UI.SetPlaceholder = [](void*, const char*) {}; UI.SetChecked = [](void* w, int v) { SetV(w, v); };
    UI.SetVisible = [](void* w, int v) { W(w)->vis = v; }; UI.SetMinimumHeight = UI.SetMaximumHeight = [](void*, int) {}; UI.SetMaximumWidth = [](void*, int) {}; UI.SetToolTip = [](void*, const char*) {};
    UI.Slider = [](int, int, int, void*) { return Mk("slider"); }; UI.SliderSetValue = [](void* w, int v) { SetV(w, v); }; UI.ComboBox = [](void*) { return Mk("combo"); }; UI.ComboAdd = [](void* w, const char* t) { W(w)->items.push_back(t); }; UI.ComboCurrent = [](void* w) { return W(w)->val; }; UI.ComboSetCurrent = [](void* w, int v) { SetV(w, v); };
    UI.TreeWidget = [](int, void*) { return Mk("tree"); }; UI.TreeClear = [](void* t) { W(t)->kids.clear(); W(t)->cur = nullptr; Emit(W(t), 0); }; UI.TreeAdd = [](void* t, void* p, const char* s) { void* i = Mk("item", s); W(p ? p : t)->kids.push_back(W(i)); return i; }; UI.TreeSetExpanded = [](void* i, int v) { W(i)->vis = v != 2; W(i)->items.assign(v ? 1 : 0, "open"); };
    UI.TreeChildCount = [](void* t, void* p) { return (int)W(p ? p : t)->kids.size(); }; UI.TreeChild = [](void* t, void* p, int i) { return (void*)W(p ? p : t)->kids[i]; }; UI.TreeCurrent = [](void* t) { return (void*)W(t)->cur; }; UI.TreeSetCurrent = [](void* t, void* i) { W(t)->cur = W(i); Emit(W(t), 0); };
    UI.TreeSetItemId = [](void* i, int64_t v) { W(i)->id = v; }; UI.TreeItemId = [](void* i) -> int64_t { return W(i)->id; }; UI.TreeSetItemCheckable = [](void*, int) {}; UI.TreeSetItemChecked = [](void* i, int v) { W(i)->val = v; }; UI.TreeItemChecked = [](void* i) { return W(i)->val; }; UI.ScrollArea = [](void*, void*) { return Mk("scroll"); };
    UI.TabWidget = [](void*) { return Mk("tabs"); }; UI.TabAdd = [](void* t, void* p, const char* n) { W(t)->items.push_back(n); W(t)->kids.push_back(W(p)); return (int)W(t)->items.size() - 1; };
    UI.TreeItemText = [](void* i, int, char* o, size_t c) -> size_t { snprintf(o, c, "%s", W(i)->text.c_str()); return W(i)->text.size(); };
    H.PluginDir = [](ModToolsPlugin*) { return plug.c_str(); }; H.Log = MockLog;
    H.PrefabDepth = [](ModToolsPlugin*) { return depth; }; H.IsReloading = [](ModToolsPlugin*) { return 0; }; H.CamWindow = [](ModToolsPlugin*) { return win::cam; }; H.MainWindow = [](ModToolsPlugin*) { return (void*)1; }; H.WorldEntity = [](ModToolsPlugin*) { return (void*)5; }; H.MarkMapModified = [](ModToolsPlugin*) { ++marks; };
    H.MakeEventFilter = [](ModToolsPlugin*, ModToolsEventFilterFn f, void*) { if (f == OnHover) { hover = f; return (void*)0x55; } if (f == OnWheelGuard) { wheelFn = f; return (void*)0x56; } return (void*)0x57; };
    UI.FindChild = [](void* root, const char* cls, int i) -> void* { std::string k = !strcmp(cls, "QSlider") ? "slider" : !strcmp(cls, "QComboBox") ? "combo" : !strcmp(cls, "QScrollBar") ? "scrollbar" : ""; if (k.empty() || !root) return nullptr; int n = 0; for (auto* w : all) if (w->kind == k && n++ == i) return w; return nullptr; };
    UI.CursorInside = [](void* w) { return (int)(W(w)->kind == "scroll"); }; UI.SliderValue = [](void* w) { return W(w)->val; };
    UI.Splitter = [](int, void*) { return Mk("splitter"); }; UI.SplitterAdd = [](void*, void*, int) {}; UI.SetMinimumSize = [](void*, int, int) {}; UI.TabCurrent = [](void* t) { return W(t)->val; }; UI.TabSetCurrent = [](void* t, int i) { W(t)->val = i; }; UI.InstallFilter = [](void* w, void*) { filtered.insert(w); }; UI.RemoveFilter = [](void* w, void*) { filtered.erase(w); };
    H.OnClicked = [](ModToolsPlugin*, void* w, ModToolsCallback f, void* u) { W(w)->click = f; W(w)->u = u; return 1; }; H.OnChanged = [](ModToolsPlugin*, void* w, ModToolsValueFn f, void* u) { W(w)->fn = f; W(w)->u = u; return 1; };
    H.CreatePane = [](ModToolsPlugin*, const char*, void*, int, int) { return (void*)9; }; H.PaneVisible = [](ModToolsPlugin*, void*) { return (int)paneVis; }; H.ShowPane = [](ModToolsPlugin*, void*, int) {}; H.PaneToggleAction = [](ModToolsPlugin*, void*) { return (void*)8; }; H.AddMenu = [](ModToolsPlugin*, const char*) { return (void*)7; }; H.AddMenuAction = [](ModToolsPlugin*, void*, void*) {}; H.AddMenuItem = [](ModToolsPlugin*, void*, const char*, ModToolsCallback, void*) { return (void*)6; }; H.RegisterHotkey = [](ModToolsPlugin*, int, int, ModToolsCallback, void*) { return 1; };
    H.RequestRedraw = [](ModToolsPlugin*, unsigned) {}; H.DrawWorldLine = [](ModToolsPlugin*, const float*, const float*, uint32_t) { if (!inDraw) ++fails; ++lines_; }; H.DrawWorldTriangle = [](ModToolsPlugin*, const float*, const float*, const float*, uint32_t) { ++tris; };
    H.Project = [](ModToolsPlugin*, const float* p, float* sx, float* sy) { if (!inDraw) { printf("Project outside OnDraw\n"); ++fails; } double d = .017453292, P = camA[0] * d * pitchSign, Y = camA[1] * d; double f[3] = { cos(P) * cos(Y), cos(P) * sin(Y), sin(P) }, r[3] = { sin(Y), -cos(Y), 0 }, u[3] = { -sin(P) * cos(Y), -sin(P) * sin(Y), cos(P) }, x = 0, y = 0, z = 0; for (int i = 0; i < 3; ++i) { double q = p[i] - camO[i]; z += q * f[i]; x += q * r[i]; y += q * u[i]; } if (z < 1) return 0; *sx = float(640 + x / z * 700); *sy = float(360 - y / z * 700); return 1; };
    H.DeselectAll = [](ModToolsPlugin*) { for (auto& p : world) p.sel = false; sampleSel = false; }; H.BeginUndo = [](ModToolsPlugin*, const char*) { ++opens; undoWorld = world; }; H.EndUndo = [](ModToolsPlugin*) { --opens; }; H.ImportMapText = [](ModToolsPlugin*, const char* t, const char*) { return Import(t); };
    H.DeleteBrushes = [](ModToolsPlugin*, void* const* b, size_t n, const char*) { std::set<std::string> g; for (size_t i = 0; i < n; ++i) g.insert(((Patch*)b[i])->guid); world.remove_if([&](Patch& p) { return g.count(p.guid) > 0; }); return 1; };
    H.FindBrushesByGuid = [](ModToolsPlugin*, const char* const* g, size_t n, void** o) -> size_t { for (size_t i = 0; i < n; ++i) { Patch* p = Fnd(g[i]); o[i] = p && !p->sel ? p : nullptr; } return n; };
    H.GetSelection = [](ModToolsPlugin*, ModToolsSelectedBrush* o, size_t cap) -> size_t { size_t n = 0; for (auto& p : world) if (p.sel) { if (n < cap) { strcpy(o[n].brushGuid, p.guid.c_str()); strcpy(o[n].entityGuid, p.ent.empty() ? "{AAAAAAAA-0000-4000-8000-000000000001}" : p.ent.c_str()); for (int a = 0; a < 3; ++a) { o[n].mins[a] = 1e9; o[n].maxs[a] = -1e9; } for (size_t i = 0; i < p.p.size(); ++i) { o[n].mins[i % 3] = std::min(o[n].mins[i % 3], p.p[i] - (p.ent.empty() ? 1 : 40)); o[n].maxs[i % 3] = std::max(o[n].maxs[i % 3], p.p[i] + (p.ent.empty() ? 1 : 40)); } } ++n; } return n; };
    H.SelectedBrushInsts = [](ModToolsPlugin*, void** o, size_t cap) -> size_t { if (sampleSel) { if (cap) o[0] = (void*)3; return 1; } size_t n = 0; for (auto& p : world) if (p.sel) { if (n < cap) o[n] = &p; ++n; } return n; }; H.BrushOfInst = [](ModToolsPlugin*, void* i) { return i; }; H.BrushOwner = [](ModToolsPlugin*, void* b) { return b != (void*)3 && !((Patch*)b)->ent.empty() ? b : (void*)5; };
    H.FindEntitiesByGuid = [](ModToolsPlugin*, const char* const* g, size_t n, void** o) -> size_t { std::map<std::string, Patch*> at; for (auto& p : world) if (!p.ent.empty()) at[p.ent] = &p; for (size_t i = 0; i < n; ++i) { auto it = at.find(g[i]); o[i] = it == at.end() ? nullptr : it->second; } return n; };
    H.ForEachEntity = [](ModToolsPlugin*, ModToolsEntityFn f, void* u) { f((void*)5, u); for (auto& p : world) if (!p.ent.empty()) f(&p, u); };
    H.BrushBounds = [](ModToolsPlugin*, void* b, float* lo, float* hi) { Patch* p = (Patch*)b; if (p->mat.rfind("brush:", 0) == 0) { for (int i = 0; i < 3; ++i) { lo[i] = 1e9f; hi[i] = -1e9f; } for (size_t i = 0; i < p->p.size(); ++i) { lo[i % 3] = std::min(lo[i % 3], p->p[i]); hi[i % 3] = std::max(hi[i % 3], p->p[i]); } return 1; } for (int i = 0; i < 3; ++i) { lo[i] = p->p[i] - 40; hi[i] = p->p[i] + 40; } return 1; }; H.RadiantRoot = [](ModToolsPlugin*) { static std::wstring r; r = map_ + L"/"; return r.c_str(); };
    H.EntityGuid = [](ModToolsPlugin*, void* e, char o[40]) { strcpy(o, e == (void*)5 ? "{AAAAAAAA-0000-4000-8000-000000000001}" : ((Patch*)e)->ent.c_str()); return 1; };
    H.ForEachEntityBrush = [](ModToolsPlugin*, void* e, ModToolsBrushFn f, void* u) { if (!((Patch*)e)->sel) f(e, u); };      // selected ones are unlinked
    H.WriteEntityText = [](ModToolsPlugin*, void* e) { if (e == (void*)5) return strdup(("{\n\"classname\" \"worldspawn\"\n" + worldBrushes + "}\n").c_str()); Patch* p = (Patch*)e; return strdup(("{\nguid \"" + p->ent + "\"\n" + p->text.substr(2)).c_str()); };
    H.RestampImportedEntities = [](ModToolsPlugin*, const char* const* g, size_t n, const char* const*, const size_t* c) -> size_t { if (world.size() < n) return 0; auto it = world.end(); for (size_t i = n; i-- > 0;) { --it; if (it->ent.empty() || c[i]) return 0; it->ent = g[badStamp ? n - 1 - i : i]; } return n; };
    UI.ComboClear = [](void* w) { W(w)->items.clear(); W(w)->val = -1; Emit(W(w), -1); };
    H.SelectBrushInsts = [](ModToolsPlugin*, void* const* o, size_t n) { for (size_t i = 0; i < n; ++i) ((Patch*)o[i])->sel = true; };
    H.BrushGuid = [](ModToolsPlugin*, void* b, char o[40]) { strcpy(o, b == (void*)3 ? "{BBBBBBBB-0000-4000-8000-000000000002}" : ((Patch*)b)->guid.c_str()); return 1; }; H.FreeString = [](ModToolsPlugin*, char* s) { free(s); };
    H.WriteEntityTextWith = [](ModToolsPlugin* self, void* e, void* const* b, size_t) { if (e != (void*)5) return H.WriteEntityText(self, e); if (b[0] == (void*)3) return strdup(sampleText.c_str()); std::string s = "{\nguid \"{AAAAAAAA-0000-4000-8000-000000000001}\"\n\"classname\" \"worldspawn\"\n"; char l[200]; for (auto& p : world) if (p.ent.empty()) { s += " {\n  guid \"" + p.guid + "\"\n  mesh\n  {\n   " + (p.contents.empty() ? "" : p.contents + "\n   ") + "toolFlags;\n   " + p.mat + "\n   lightmap_gray\n   9 9 16 8\n"; for (size_t i = 0; i < p.p.size(); i += 3) { snprintf(l, sizeof l, "v %g %g %g t 0 0 0 0\n", p.p[i], p.p[i + 1], p.p[i + 2]); s += l; } s += "  }\n }\n"; } return strdup((s + "}\n").c_str()); };
    H.PatchGrid = [](ModToolsPlugin*, const char* g, int* r, int* c, float* x, int cap) { Patch* p = Fnd(g); if (!p || !p->ent.empty()) return 0; if (r) *r = p->rows; if (c) *c = p->cols; if (x) memcpy(x, p->p.data(), std::min<size_t>(cap * 3, p->p.size()) * 4); return p->rows * p->cols; };
    H.PatchSetGrid = [](ModToolsPlugin*, const char* g, int r, int c, const float* x, int n) { if (refuse) return 0; Patch* p = Fnd(g); if (!p || r * c != n) return 0; p->rows = r; p->cols = c; p->p.assign(x, x + n * 3); ++sets; return 1; };
}
static const ModToolsPluginApi* A;
static void Frame(int n = 1) { while (n--) { win::clock += 20; ModToolsDrawContext c = {}; c.view = 1; c.width = 1280; c.height = 720; for (int i = 0; i < 3; ++i) { c.cam.origin[i] = camO[i]; c.cam.angles[i] = camA[i]; } inDraw = true; A->OnDraw(&c); c.view = 2; A->OnDraw(&c); inDraw = false; A->OnTick(); } }
static LRESULT Mouse(UINT m, int x, int y, WPARAM w = 0) { win::cursor = { x, y }; if (m == WM_LBUTTONDOWN) win::lmb = true; if (m == WM_LBUTTONUP) win::lmb = false; return win::proc(win::cam, m, w, (y << 16) | x, 0, 0); }
static void Drag(int x0, int y0, int x1, int y1, int steps, WPARAM w = 0) { Mouse(WM_LBUTTONDOWN, x0, y0, w); for (int i = 1; i <= steps; ++i) { Mouse(WM_MOUSEMOVE, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, w); Frame(); } Mouse(WM_LBUTTONUP, x1, y1, w); Frame(30); }
// every patch point in the map must equal the terrain, and points at the same place must be the same height
static bool MapMatches() { std::map<std::pair<float, float>, float> at; const int n = g_t.N(); for (auto& p : world) if (p.a[0] < 0 && p.ent.empty() && p.rows > 0) for (size_t i = 0; i < p.p.size(); i += 3) { float want = g_h[size_t(std::lround((p.p[i + 1] - g_t.origin[1]) / g_t.spacing)) * n + std::lround((p.p[i] - g_t.origin[0]) / g_t.spacing)] + g_t.origin[2]; if (std::fabs(want - p.p[i + 2]) > 0.07f) return false; auto k = std::make_pair(p.p[i], p.p[i + 1]); if (at.count(k) && at[k] != p.p[i + 2]) return false; at[k] = p.p[i + 2]; } return at.size() == g_h.size(); }
// blend patches: right alpha, on the ground, nothing missing, doubled or solid
static bool BlendsMatch(std::vector<std::pair<int, std::string>> want) { const int n = g_t.N(); size_t patches = 0, need = 0; for (auto& w : want) { Layer* l = g_t.Find(w.first); std::vector<float> a; st::MaterialAlpha(g_t, *l, g_h, a); std::set<std::pair<float, float>> tiles; for (auto& p : world) if (p.mat == l->material) { ++patches; if (p.sort != "\"" + w.second + "\"" || p.contents != "contents nonColliding;") return false; if (!tiles.insert({ p.p[0], p.p[1] }).second) return false; for (size_t i = 0; i < p.a.size(); ++i) { size_t k = size_t(std::lround((p.p[i * 3 + 1] - g_t.origin[1]) / g_t.spacing)) * n + std::lround((p.p[i * 3] - g_t.origin[0]) / g_t.spacing); if (std::abs(p.a[i] - a[k] * 255) > 0.51 || std::fabs(p.p[i * 3 + 2] - g_h[k] - g_t.origin[2]) > 0.07f) return false; } } for (int ty = 0; ty < g_t.tiles; ++ty) for (int tx = 0; tx < g_t.tiles; ++tx) { bool any = false; for (int y = 0; y < 9; ++y) for (int x = 0; x < 9; ++x) any |= a[size_t(ty * 8 + y) * n + tx * 8 + x] * 255 >= 0.5f; need += any; } } size_t over = 0; for (auto& p : world) over += p.a[0] >= 0; return patches == need && over == need; }
// the models in the map are exactly the ones the layers ask for, each once, on the ground, and the plugin knows them all
static size_t Clips() { size_t n = 0; for (auto& p : world) n += p.mat == "brush:clip"; return n; }
static bool ClipsMatch() { size_t want = 0; for (auto& p : g_put) if (!p.clip.empty()) { ++want; if (!Fnd(p.clip.c_str())) return false; } return Clips() == want; }
static size_t Models() { size_t n = 0; for (auto& p : world) n += !p.ent.empty(); return n; }
static bool ClutterMatches() { std::vector<st::Spot> s; st::Scatter(g_t, g_h, s); std::multiset<std::string> want, have; for (auto& x : s) { const st::Model* md = g_t.Find(x.layer)->FindModel(x.model); want.insert(g_t.Find(x.layer)->type == st::LT_FX ? st::FxText(x, *md) : st::SpotText(x, md->name, md->p[st::MP_Bake] >= 0.5)); if (std::fabs(x.pos[2] + g_t.Find(x.layer)->FindModel(x.model)->p[st::MP_Sink] * x.scale - g_t.origin[2] - st::HeightAt(g_h, g_t.N(), (x.pos[0] - g_t.origin[0]) / g_t.spacing, (x.pos[1] - g_t.origin[1]) / g_t.spacing)) > 1) return false; } for (auto& p : world) if (!p.ent.empty() && (p.mat == "#" || p.mat == "fx")) have.insert(p.text); return want == have && g_put.size() == want.size(); }
static float Mx() { return *std::max_element(g_h.begin(), g_h.end()); }


// ---- workspace helpers: a tiny RGB PNG writer, file reading, waiting for the background job
static std::string PngRGB(int w, int h, const std::vector<float>& r, const std::vector<float>& g, const std::vector<float>& b)
{
    st::Image grey; grey.w = w * 3; grey.h = h; for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { size_t i = (size_t)y * w + x; grey.px.push_back(r[i]); grey.px.push_back(g[i]); grey.px.push_back(b[i]); }
    std::string png = stm::EncodePngGray8(grey);      // same bytes per row; fix the header to RGB and its CRC
    auto be = [&](size_t at, uint32_t v) { for (int k = 0; k < 4; ++k) png[at + k] = char(v >> (24 - 8 * k)); };
    be(16, (uint32_t)w); png[25] = 2;
    uint32_t c = 0xFFFFFFFFu; for (size_t i = 12; i < 29; ++i) { c ^= (uint8_t)png[i]; for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; } be(29, c ^ 0xFFFFFFFFu);
    return png;
}
static std::string Slurp(const std::string& p) { std::string s; FILE* f = fopen(p.c_str(), "rb"); if (!f) return s; char b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n); fclose(f); return s; }
static void Put_(const std::string& p, const std::string& s) { FILE* f = fopen(p.c_str(), "wb"); fwrite(s.data(), 1, s.size(), f); fclose(f); }
static void Wait() { for (int i = 0; i < 20000 && ws::working; ++i) { Frame(1); usleep(500); } Frame(1); }
static Wid* Item(void* tree, const std::string& start) { for (auto* k : W(tree)->kids) if (k->text.compare(0, start.size(), start) == 0) return k; return nullptr; }

int main(int argc, char** argv)
{
    const std::string argv1 = argc > 1 ? argv[1] : "";   // a PNG heightmap
char tmp[] = "/tmp/stXXXXXX"; if (!mkdtemp(tmp)) return 1; dir8 = tmp; plug.assign(dir8.begin(), dir8.end()); plug += L"/plugin"; map_.assign(dir8.begin(), dir8.end());
    Mock(); A = ModToolsPluginEntry((ModToolsPlugin*)1, &H); CHECK(A->OnLoad() == 1); A->OnMapLoaded((map_ + L"/a.map").c_str()); Frame(5);
    CHECK(g_view.ok); CHECK(lines_ > 1000);
    Click("Build in map"); CHECK(world.empty() && W(g_status)->text.find("Learn") != std::string::npos);
    Click("Learn from selected patch"); CHECK(!g_fmt.ok);
    { std::string s = "{\nguid \"{AAAAAAAA-0000-4000-8000-000000000001}\"\n\"classname\" \"worldspawn\"\n {\n  guid \"{BBBBBBBB-0000-4000-8000-000000000002}\"\n  mesh\n  {\n   toolFlags splitGeo;\n   t7_test_dirt\n   lightmap_gray\n   2 2 16 8\n"; for (int r = 0; r < 2; ++r) { s += "(\n"; for (int c = 0; c < 2; ++c) { char b[99]; snprintf(b, 99, "v %d %d 0 t %d %d 0 0\n", r * 64, c * 64, r * 512, -c * 512); s += b; } s += ")\n"; } sampleText = s + "}\n}\n}\n"; }
    sampleSel = true; Click("Learn from selected patch"); CHECK(g_fmt.ok && g_material == "t7_test_dirt");
    SetV(g_preset, 2); Click("New terrain"); Frame(20); CHECK(Mx() > 300);
    Click("Build in map"); CHECK(world.size() == 256 && opens == 0); Frame(80); CHECK(MapMatches()); CHECK(sets == 0);   // a fresh build needs no corrections
    for (auto& p : world) if (p.sel || p.mat != "t7_test_dirt") { CHECK(!"patch state"); break; }
    // slider edit flows to the map, one undo step
    size_t u = g_undo.size(); int peaks = g_t.layers[1].id; g_sel = peaks; g_layerDirty = true; Frame(2); CHECK(W(g_row[0].label)->text == "Height" && W(g_row[0].slider)->vis && !W(g_row[5].slider)->vis);
    for (int v = 200; v < 260; v += 10) { SetV(g_row[0].slider, v); Frame(2); } Frame(100); CHECK(g_undo.size() == u + 1); CHECK(sets > 0 && MapMatches()); float tall = Mx(); Click("Undo"); Frame(100); CHECK(Mx() != tall && MapMatches()); Click("Redo"); Frame(100); CHECK(Mx() == tall && MapMatches());
    Type_(g_row[0].edit, "999999"); Frame(100); CHECK(g_t.Find(peaks)->p[0] == 8192); Type_(g_row[0].edit, "junk"); Frame(3); CHECK(g_t.Find(peaks)->p[0] == 8192 && W(g_row[0].edit)->text == "8192"); Click("Undo"); Frame(100);
    // sculpting: refused on a peaks layer, works on paint; clicks pass through when off
    CHECK(Mouse(WM_LBUTTONDOWN, 640, 360) == 999); win::lmb = false; SetV(g_chkSculpt, 1); Frame(3); CHECK(g_hover); CHECK(Mouse(WM_LBUTTONDOWN, 640, 360) == 0 && !g_stroke.on); win::lmb = false;
    g_sel = g_t.layers.back().id; g_layerDirty = true; Frame(3); auto before = g_h; u = g_undo.size(); Drag(600, 380, 700, 360, 40); CHECK(g_h != before && g_undo.size() == u + 1 && MapMatches()); { float up = 0; for (size_t i = 0; i < g_h.size(); ++i) up = std::max(up, g_h[i] - before[i]); printf("  stroke raised the ground by %.0f units\n", up); CHECK(up > 20); }
    Click("Undo"); Frame(100); CHECK(g_h == before && MapMatches()); Drag(640, 360, 640, 360, 20, MK_SHIFT); { float dn = 0; for (size_t i = 0; i < g_h.size(); ++i) dn = std::min(dn, g_h[i] - before[i]); CHECK(dn < -20); } Click("Undo"); Frame(100);
    // painting below an erosion layer ends equal to a full calculation
    g_sel = g_t.layers[0].id; Drag(640, 360, 660, 350, 10); { std::vector<float> full; st::Evaluate(g_t, full); CHECK(full == g_h && MapMatches()); }
    for (int m = 0; m < st::BR_Count; ++m) { SetV(g_modeBox, m); g_sel = g_t.layers.back().id; if (m == st::BR_Clone) { Drag(640, 360, 640, 360, 3); CHECK(W(g_status)->text.find("Alt") != std::string::npos); win::alt = true; Mouse(WM_LBUTTONDOWN, 500, 400); win::lmb = false; win::alt = false; } if (m == st::BR_Stamp) { g_stamp.w = g_stamp.h = 1; g_stamp.px = { 1 }; } auto b4 = g_h; Drag(640, 360, 660, 360, 10); if (g_h == b4) { printf("brush %s did nothing\n", st::BrushName(m)); ++fails; } CHECK(MapMatches()); }
    win::alt = true; SetV(g_modeBox, st::BR_Set); Mouse(WM_LBUTTONDOWN, 640, 360); win::lmb = win::alt = false; CHECK(g_value == std::floor(g_hit[2] + 0.5));
    // alpha
    SetV(g_modeBox, 0); SetV(g_target, 1); g_sel = peaks; tris = 0; before = g_h; Drag(640, 360, 640, 360, 40, MK_SHIFT); CHECK(g_h != before && MapMatches() && tris > 0 && g_t.Find(peaks)->mask.size() == g_h.size()); Click("Clear layer"); Frame(100); CHECK(g_h == before && MapMatches()); SetV(g_target, 0);
    // layers: check box, order, copy, delete, name
    { Wid* it = W(g_tree)->kids[0]; CHECK((int)it->id == g_t.layers.back().id); Wid* pk = nullptr; for (auto* k : W(g_tree)->kids) if (k->id == peaks) pk = k; pk->val = 0; Emit(W(g_tree), 1); Frame(100); CHECK(!g_t.Find(peaks)->on && MapMatches()); Click("Undo"); Frame(100); }
    { size_t n = g_t.layers.size(); g_sel = peaks; SetV(g_addType, st::LT_Noise); Click("Add layer"); Frame(3); CHECK(g_t.layers.size() == n + 1 && g_t.IndexOf(g_sel) == g_t.IndexOf(peaks) + 1); Click("Up"); Click("Copy"); Click("Delete"); Click("Delete"); Frame(100); CHECK(g_t.layers.size() == n && MapMatches()); Type_(g_name, "Cliffs"); Frame(2); CHECK(Sel()->name == "Cliffs"); }
    // Radiant undo of a rebuild brings old patches back; the plugin follows them and never leaves doubles
    auto keep = world; Click("Build in map"); Frame(100); CHECK(world.size() == 256 && MapMatches()); world = undoWorld; Frame(160); CHECK(MapMatches()); Click("Build in map"); Frame(60); CHECK(world.size() == 256);
    // a user-selected patch is still updated; refusal is reported and does not loop
    world.front().sel = true; g_sel = g_t.layers.back().id; Drag(400, 420, 900, 420, 40); CHECK(MapMatches()); world.front().sel = false; refuse = 1; Drag(640, 360, 640, 360, 10); CHECK(W(g_status)->text.find("refused") != std::string::npos); refuse = 0; Click("Build in map"); Frame(60); CHECK(MapMatches());
    // ---- blend layers
    {
        SetV(g_modeBox, 0); SetV(g_target, 0); SetV(g_addType, st::LT_Material); Click("Add layer"); Frame(40); int m1 = g_sel; CHECK(W(g_layerMat)->vis && W(g_status)->text.find("material") != std::string::npos); CHECK(world.size() == 256);
        Type_(g_layerMat, "bad name"); Frame(2); CHECK(g_t.Find(m1)->material.empty()); Type_(g_layerMat, "T7_Mud_blend"); Frame(40); CHECK(world.size() == 256);
        Drag(600, 380, 700, 360, 20); Frame(60); CHECK(world.size() > 256 && world.size() < 300 && BlendsMatch({ { m1, "Debris (top)" } }) && MapMatches() && opens == 0); for (auto& p : world) if (p.sel) CHECK(!"left selected");
        size_t before1 = world.size(); std::set<std::string> ids; for (auto& p : world) ids.insert(p.guid); world.front().sel = true; std::string keep1 = world.front().guid; Drag(400, 420, 420, 420, 5); Frame(60); size_t same = 0; for (auto& p : world) { same += ids.count(p.guid); if (p.guid == keep1) CHECK(p.sel); } CHECK(BlendsMatch({ { m1, "Debris (top)" } }) && same >= 250 && world.size() >= before1); world.front().sel = false;
        // second layer: each gets its own sort level, the first moves down
        SetV(g_addType, st::LT_Material); Click("Add layer"); int m2 = g_sel; Frame(2); Type_(g_layerMat, "T7_test_dirt"); Drag(640, 370, 660, 370, 5); Frame(60); CHECK(W(g_status)->text.find("same material as the ground") != std::string::npos); Click("Undo"); Frame(60); Type_(g_layerMat, "moss_reveal"); Drag(640, 370, 760, 350, 20); Frame(60); CHECK(BlendsMatch({ { m1, "Damage - New" }, { m2, "Debris (top)" } }) && MapMatches());
        // erase, undo, sculpting under the blends, rules, a full rebuild
        Drag(640, 370, 640, 370, 60, MK_SHIFT); Frame(60); CHECK(BlendsMatch({ { m1, "Damage - New" }, { m2, "Debris (top)" } })); Click("Undo"); Frame(60); CHECK(BlendsMatch({ { m1, "Damage - New" }, { m2, "Debris (top)" } }));
        int top = 0; for (auto& l : g_t.layers) if (l.type == st::LT_Paint) top = l.id; g_sel = top; Drag(640, 370, 660, 370, 20); Frame(80); CHECK(MapMatches() && BlendsMatch({ { m1, "Damage - New" }, { m2, "Debris (top)" } }));
        g_sel = m2; g_layerDirty = true; Frame(2); Type_(g_row[0].edit, "1"); Type_(g_row[1].edit, "30"); Frame(80); CHECK(world.size() > 300 && BlendsMatch({ { m1, "Damage - New" }, { m2, "Debris (top)" } }));
        Click("Build in map"); Frame(60); CHECK(opens == 0 && MapMatches() && BlendsMatch({ { m1, "Damage - New" }, { m2, "Debris (top)" } })); size_t full = world.size();
        // Radiant's undo, then more painting: no doubles
        Drag(500, 400, 520, 400, 10); Frame(60); world = undoWorld; Frame(60); Drag(500, 400, 560, 400, 10); Frame(60); CHECK(BlendsMatch({ { m1, "Damage - New" }, { m2, "Debris (top)" } }) && world.size() >= full);
        // save and reopen
        A->OnMapSaved((map_ + L"/blend.map").c_str(), 0, 0); A->OnMapLoading(L"x"); A->OnMapLoaded((map_ + L"/blend.map").c_str()); sets = 0; size_t w0 = world.size(); Frame(80); CHECK(world.size() == w0 && sets == 0 && g_t.Find(m2)->material == "moss_reveal"); g_sel = m1; Drag(640, 370, 660, 370, 10); Frame(60); CHECK(BlendsMatch({ { m1, "Damage - New" }, { m2, "Debris (top)" } }) && MapMatches());
        // switched off and removed
        g_t.Find(m1)->on = false; Changed(); Frame(60); CHECK(BlendsMatch({ { m2, "Debris (top)" } })); g_sel = m1; Click("Delete"); g_sel = m2; Click("Delete"); Frame(80); CHECK(world.size() == 256 && MapMatches());
        sampleText.insert(sampleText.find("}\n}\n}"), "decalLayerSort \"Water\"\n"); sampleSel = true; Click("Learn from selected patch"); CHECK(W(g_status)->text.find("blend patch") != std::string::npos && g_material == "t7_test_dirt"); sampleSel = false;
    }
    // ---- clutter
    {
        SetV(g_target, 0); SetV(g_modeBox, 0); SetV(g_addType, st::LT_Clutter); Click("Add layer"); int c1 = g_sel; Frame(40); CHECK(W(g_models)->vis && W(g_follow)->vis && !W(g_mrow[0].slider)->vis && Models() == 0);
        Click("Add selected models"); CHECK(Sel()->models.empty() && W(g_status)->text.find("Select one") != std::string::npos); W(g_modelName)->text = "bad name"; Click("Add by name"); CHECK(Sel()->models.empty());
        // two kinds picked from the map: the size comes from their bounds, the sample models stay untouched
        for (int i = 0; i < 3; ++i) { Patch p; p.guid = "{0000000" + std::to_string(i) + "-9999-4111-8111-111111111111}"; p.ent = "{0000000" + std::to_string(i) + "-8888-4111-8111-111111111111}"; p.mat = "user"; p.text = std::string("{\n\"classname\" \"misc_model\"\n\"model\" \"") + (i == 1 ? "t7_rock" : "t7_tree") + "\"\n\"origin\" \"0 0 0\"\n\"modelscale\" \"2\"\n}\n"; p.p = { 0, 0, 0 }; p.a = { -1 }; p.sel = true; world.push_back(p); }
        Click("Add selected models"); Frame(30); CHECK(Sel()->models.size() == 2 && Sel()->models[0].p[st::MP_Spacing] == 50 && Sel()->models[0].p[st::MP_Room] == 12 && Sel()->models[0].p[st::MP_ClipHeight] == 20 && Sel()->models[0].p[st::MP_ClipWidth] == 0 && W(g_mrow[0].slider)->vis && W(g_models)->kids.size() == 2); for (auto& p : world) p.sel = false;
        W(g_modelName)->text = "T7_ROCK"; Click("Add by name"); CHECK(Sel()->models.size() == 2);
        Type_(g_mrow[st::MP_Spacing].edit, "60"); g_model = Sel()->models[0].id; g_layerDirty = true; Frame(2); Type_(g_mrow[st::MP_Spacing].edit, "90"); CHECK(Sel()->models[0].p[0] == 90 && Sel()->models[1].p[0] == 60);
        Drag(600, 380, 760, 360, 30); Frame(60); const size_t painted = Models() - 3; printf("  painting placed %zu models\n", painted); CHECK(painted > 10 && ClutterMatches() && opens == 0 && MapMatches()); for (auto& p : world) if (p.sel) CHECK(!"left selected");
        // clip brushes: one in the middle of each model of a kind with a Clip width, sized with it, replaced when it changes, gone with it
        {
            CHECK(Clips() == 0); const int m0 = Sel()->models[0].id; g_model = m0; g_layerDirty = true; Frame(2); const size_t models0 = Models();
            Type_(g_mrow[st::MP_ClipWidth].edit, "32"); Frame(60); std::vector<st::Spot> sp; st::Scatter(g_t, g_h, sp); size_t want = 0; for (auto& x : sp) want += x.model == m0;
            printf("  clip brushes: %zu for %zu models\n", Clips(), want); CHECK(want > 0 && Clips() == want && ClipsMatch() && ClutterMatches() && Models() == models0);
            auto sized = [&](double width) { size_t ok = 0; for (auto& x : sp) { if (x.model != m0) continue; for (auto& p : world) { if (p.mat != "brush:clip") continue; float lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f }; for (size_t i = 0; i < p.p.size(); ++i) { lo[i % 3] = std::min(lo[i % 3], p.p[i]); hi[i % 3] = std::max(hi[i % 3], p.p[i]); }
                if (std::fabs((lo[0] + hi[0]) / 2 - x.pos[0]) < 1 && std::fabs((lo[1] + hi[1]) / 2 - x.pos[1]) < 1) { if (std::fabs(hi[0] - lo[0] - width * x.scale) < 1.01 && std::fabs(hi[2] - (x.pos[2] + 20 * x.scale)) < 1.01 && lo[2] < x.pos[2] - 15) ++ok; break; } } } return ok; };
            CHECK(sized(32) == want);
            Type_(g_mrow[st::MP_ClipWidth].edit, "48"); Frame(60); CHECK(Clips() == want && ClipsMatch() && sized(48) == want && ClutterMatches());
            Type_(g_mrow[st::MP_ClipWidth].edit, "0"); Frame(60); CHECK(Clips() == 0 && ClipsMatch() && ClutterMatches());
            Type_(g_mrow[st::MP_ClipWidth].edit, "32"); Frame(60); CHECK(Clips() == want && ClipsMatch());
            // bake lighting 0: the same models, left out of the baked shadows and probes ("static" "0"); back to 1
            { auto stat = [&](const char* v) { size_t n = 0; for (auto& p : world) if (p.mat == "#" && p.text.find(Sel()->models[0].name) != std::string::npos && p.text.find(std::string("\"static\" \"") + v + "\"") != std::string::npos) ++n; return n; };
              const size_t on = stat("1"); CHECK(on > 0 && stat("0") == 0); Type_(g_mrow[st::MP_Bake].edit, "0"); Frame(60); CHECK(stat("0") == on && stat("1") == 0 && Clips() == want && ClipsMatch() && ClutterMatches());
              Type_(g_mrow[st::MP_Bake].edit, "1"); Frame(60); CHECK(stat("1") == on && ClutterMatches()); }
            // a model deleted by hand takes its clip with it
            { auto it = world.begin(); while (it != world.end() && !(it->mat == "#" && it->text.find(Sel()->models[0].name) != std::string::npos)) ++it; CHECK(it != world.end()); if (it != world.end()) { world.erase(it); Changed(); Frame(60); CHECK(Clips() == want - 1 && ClipsMatch()); } }
            // fitted to a brush drawn around one placed copy
            { Patch* model = nullptr; for (auto& p : world) if (p.mat == "#" && p.text.find(Sel()->models[0].name) != std::string::npos) { model = &p; break; } CHECK(model);
              if (model) { float o[3] = { model->p[0], model->p[1], model->p[2] }; double sc = 1; const size_t k = model->text.find("\"modelscale\" \""); if (k != std::string::npos) sc = atof(model->text.c_str() + k + 14);
                Patch drawn; drawn.guid = "{DDDDDDDD-0000-4000-8000-000000000001}"; drawn.mat = "brush:caulk"; drawn.a = { -1 }; drawn.sel = true; drawn.p = { o[0] - float(20 * sc), o[1] - float(20 * sc), o[2] - 30, o[0] + float(20 * sc), o[1] + float(20 * sc), o[2] + float(70 * sc) }; world.push_back(drawn); model->sel = true;
                Click("Fit clip to selected brush"); printf("  fit: %s (%g x %g)\n", W(g_status)->text.c_str(), Sel()->models[0].p[st::MP_ClipWidth], Sel()->models[0].p[st::MP_ClipHeight]); Frame(60); CHECK(Sel()->models[0].p[st::MP_ClipWidth] == 40 && Sel()->models[0].p[st::MP_ClipHeight] == 70 && Clips() == want - 1 && ClipsMatch());
                for (auto& p : world) p.sel = false; world.remove_if([](Patch& p) { return p.guid == "{DDDDDDDD-0000-4000-8000-000000000001}"; });
                Click("Fit clip to selected brush"); CHECK(W(g_status)->text.find("Select one placed") != std::string::npos); }
              Type_(g_mrow[st::MP_ClipHeight].edit, "20"); Type_(g_mrow[st::MP_ClipWidth].edit, "32"); EachState([](st::Terrain& t) { for (auto& l : t.layers) l.skip.clear(); }); Changed(); Frame(60); CHECK(ClipsMatch() && ClutterMatches()); }
            // the faces point outwards, as Radiant writes them: every face's far corner is inside the box
            for (auto& p : world) if (p.mat == "brush:clip") { CHECK(p.p.size() == 54); float c[3] = {}; for (size_t i = 0; i < p.p.size(); ++i) c[i % 3] += p.p[i] / 18; for (size_t f = 0; f < 6; ++f) { const float* q = &p.p[f * 9]; float a[3], b2[3], n[3]; for (int k = 0; k < 3; ++k) { a[k] = q[6 + k] - q[k]; b2[k] = q[3 + k] - q[k]; } n[0] = a[1] * b2[2] - a[2] * b2[1]; n[1] = a[2] * b2[0] - a[0] * b2[2]; n[2] = a[0] * b2[1] - a[1] * b2[0]; CHECK(n[0] * (q[0] - c[0]) + n[1] * (q[1] - c[1]) + n[2] * (q[2] - c[2]) > 0); } break; }
        }
        // painting elsewhere leaves these alone, sculpting replaces only what moved
        std::set<std::string> ids; for (auto& p : world) if (!p.ent.empty()) ids.insert(p.ent); Drag(400, 420, 420, 420, 15); Frame(60); size_t same = 0; for (auto& p : world) same += ids.count(p.ent); CHECK(ClutterMatches() && same == painted + 3);
        int top = 0; for (auto& l : g_t.layers) if (l.type == st::LT_Paint) top = l.id; g_sel = top; imported = 0; g_size = 600; Drag(700, 367, 720, 367, 30); Frame(80); printf("  sculpting under them replaced %d of %zu\n", imported, Models() - 3); CHECK(ClutterMatches() && MapMatches() && imported > 0 && imported < int(Models()) - 3); g_size = 768;
        // deleted by hand: stays away, survives undo in the panel; the user's own selection survives
        g_sel = c1; g_layerDirty = true; Frame(2); { size_t n0 = Models(); auto it = world.begin(); while (it->mat != "#") ++it; std::string gone = it->text; world.erase(it); for (auto& p : world) if (p.mat == "user") p.sel = true; Drag(800, 330, 810, 330, 10); Frame(60); bool back = false; for (auto& p : world) { back |= p.text == gone; if (p.mat == "user") CHECK(p.sel); p.sel = false; } CHECK(!back && g_t.Find(c1)->skip.size() == 1 && ClutterMatches() && Models() >= n0 - 1); Click("Undo"); Frame(60); CHECK(g_t.Find(c1)->skip.size() == 1 && ClutterMatches()); }
        // Radiant's undo takes a whole import back: the next change puts it right, nothing doubled, nothing marked as emptied
        Drag(500, 400, 520, 400, 10); Frame(60); world = undoWorld; Drag(520, 400, 540, 400, 10); Frame(60); CHECK(ClutterMatches() && g_t.Find(c1)->skip.size() == 1);
        { g_sel = top; Drag(640, 370, 650, 370, 20); Frame(80); world = undoWorld; Frame(60); g_sel = c1; Drag(520, 400, 560, 400, 10); Frame(60); CHECK(ClutterMatches() && g_t.Find(c1)->skip.size() == 1 && MapMatches()); CHECK(ClipsMatch()); }
        // auto cover, limit, leaning, sink, tiers
        Type_(g_row[0].edit, "1"); Type_(g_row[2].edit, "90"); Type_(g_row[7].edit, "200"); Frame(80); CHECK(Models() == 203 && ClutterMatches() && W(g_status)->text.find("left out") != std::string::npos); Type_(g_mrow[st::MP_Lean].edit, "1"); Type_(g_mrow[st::MP_Sink].edit, "8"); Frame(80); CHECK(ClutterMatches()); Type_(g_row[7].edit, "900"); Frame(80); CHECK(Models() == 903 && ClutterMatches());
        // tied to a blend material
        SetV(g_addType, st::LT_Material); Click("Add layer"); int m1 = g_sel; Frame(3); Type_(g_layerMat, "t7_grass_blend"); Drag(600, 380, 700, 360, 30); Frame(60); g_sel = c1; g_layerDirty = true; Frame(3); CHECK(W(g_follow)->items.size() == 3); size_t free = Models(); SetV(g_follow, 1); Frame(60); size_t only = Models(); CHECK(g_t.Find(c1)->follow == m1 && g_t.Find(c1)->followMode == 1 && only < free && only > 3 && ClutterMatches()); SetV(g_follow, 2); Frame(60); CHECK(g_t.Find(c1)->followMode == 2 && ClutterMatches()); SetV(g_follow, 1); Frame(60);
        // rebuild, save and reopen: nothing is placed twice
        imported = 0; Click("Build in map"); Frame(60); CHECK(imported == 0 && ClutterMatches() && W(g_status)->text.find("models placed") != std::string::npos); A->OnMapSaved((map_ + L"/clutter.map").c_str(), 0, 0); { Wid* st8 = W(g_status); (void)st8; } A->OnMapLoading(L"x"); A->OnMapLoaded((map_ + L"/clutter.map").c_str()); Frame(80); CHECK(imported == 0 && g_put.size() == Models() - 3); g_sel = c1; imported = 0; size_t all0 = Models(); Drag(600, 370, 640, 370, 5); Frame(60); printf("  after reopening, one stroke placed %d new of %zu\n", imported, all0); CHECK(ClutterMatches() && imported < int(all0) / 2 && g_t.Find(c1)->skip.size() == 1 && g_t.Find(c1)->followMode == 1);
        // live off: nothing moves until a build
        SetV(g_chkLive, 0); imported = 0; Drag(700, 350, 760, 350, 10); Frame(60); CHECK(imported == 0); SetV(g_chkLive, 1); Frame(60); CHECK(ClutterMatches());
        // a wrong arrival is noticed and stops live updates
        badStamp = 1; g_sel = top; Drag(640, 370, 660, 370, 30); Frame(80); CHECK(!g_live && W(g_status)->text.find("as expected") != std::string::npos); badStamp = 0; SetV(g_chkLive, 1); g_t.Find(c1)->on = false; Changed(); Frame(80); CHECK(Models() == 3); g_t.Find(c1)->on = true; Changed(); Frame(80); CHECK(ClutterMatches() && Models() > 3);
        // remove a kind, remove from the map, let go of them
        g_sel = c1; g_layerDirty = true; Frame(3); Click("Remove model"); Frame(60); CHECK(g_t.Find(c1)->models.size() == 1 && ClutterMatches()); Click("Remove patches from map"); Frame(3); CHECK(world.size() == 3 && g_put.empty()); Click("Build in map"); Frame(60); CHECK(ClutterMatches() && MapMatches());
        size_t kept = Models(); Click("Turn into normal models"); Frame(60); CHECK(Models() == kept && g_put.empty() && !g_t.Find(c1)->on); Click("Undo"); Frame(60); CHECK(Models() == kept); for (int id : { c1, m1 }) if (g_t.Find(id)) { g_sel = id; Click("Delete"); } Frame(80); CHECK(Models() == kept); world.remove_if([](Patch& p) { return !p.ent.empty(); }); CHECK(world.size() == 256 && MapMatches());
        // stamps: a click makes one, a drag a row with even gaps
        g_sel = top; SetV(g_modeBox, st::BR_Stamp); g_stamp.w = g_stamp.h = 1; g_stamp.px = { 1 }; g_size = 400; g_gap = 1; auto rise = [&](const std::vector<float>& b4) { size_t n = 0; for (size_t i = 0; i < g_h.size(); ++i) n += g_h[i] > b4[i] + 1; return n; }; for (size_t i = g_t.layers.size(); i-- > 0;) if (g_t.layers[i].type != st::LT_Paint) g_t.layers.erase(g_t.layers.begin() + i); Changed(); Frame(60); g_sel = g_t.layers.back().id; auto b4 = g_h; Drag(640, 400, 641, 400, 5); size_t one = rise(b4); Click("Undo"); Frame(60); CHECK(g_h == b4); Drag(400, 400, 880, 400, 3); size_t many = rise(b4); printf("  stamp: click %zu points, drag %zu points\n", one, many); CHECK(one > 5 && many >= one * 3 && MapMatches()); Click("Undo"); Frame(60); CHECK(g_h == b4); SetV(g_chkSpin, 1); Drag(400, 400, 880, 400, 3); CHECK(g_h != b4 && MapMatches()); SetV(g_chkSpin, 0); g_size = 768; SetV(g_modeBox, 0);
    }
    // ---- splines
    {
        const std::string undone = SaveText().substr(0, 0); (void)undone; size_t n0 = g_t.layers.size(); SetV(g_addType, st::LT_Material); Click("Add layer"); const int road = g_sel; Frame(3); Type_(g_layerMat, "asphalt_blend"); SetV(g_addType, st::LT_Clutter); Click("Add layer"); const int bush = g_sel; Frame(3); W(g_modelName)->text = "t7_bush"; Click("Add by name"); Type_(g_row[0].edit, "1"); Type_(g_row[2].edit, "90"); Type_(g_mrow[0].edit, "100"); Type_(g_row[7].edit, "8000"); Frame(80); const size_t bushes = Models(); CHECK(bushes > 500);
        g_sel = g_t.layers[0].id; for (auto& l : g_t.layers) if (l.type == st::LT_Paint) g_sel = l.id; SetV(g_addType, st::LT_Spline); Click("Add layer"); const int sp = g_sel; Frame(10); CHECK(W(g_splineRoad)->vis && W(g_follow)->vis && !W(g_models)->vis && !W(g_knotRow.slider)->vis && W(g_follow)->items.size() == 2); CHECK(Spline());
        auto K = [&]() -> std::vector<st::Knot>& { return g_t.Find(sp)->knots; }; auto clickAt = [&](int x, int y, WPARAM w = 0) { Mouse(WM_LBUTTONDOWN, x, y, w); Frame(2); Mouse(WM_LBUTTONUP, x, y, w); Frame(50); }; auto scr = [&](const st::Knot& k, int& x, int& y) { double w[3], a, b; WorldOf(k.x, k.y, k.z, w); CHECK(OnScreen(w, a, b)); x = int(std::lround(a)); y = int(std::lround(b)); };
        auto flat = g_h; clickAt(480, 400); CHECK(K().size() == 1 && g_knot == 0 && !g_drag.on && W(g_knotRow.slider)->vis); clickAt(640, 330); clickAt(800, 400); CHECK(K().size() == 3 && g_knot == 2); CHECK(std::fabs(K()[1].z - st::HeightAt(flat, g_t.N(), K()[1].x / g_t.spacing, K()[1].y / g_t.spacing)) < 1);
        Frame(80); CHECK(g_h != flat && MapMatches() && ClutterMatches() && Models() < bushes); for (auto& k : K()) CHECK(std::fabs(st::HeightAt(g_h, g_t.N(), k.x / g_t.spacing, k.y / g_t.spacing) - k.z) < 30);
        // the curve on screen is where the knot is: OnScreen and Pick agree
        { int x, y; double p[3]; st::Knot g = K()[1]; scr(g, x, y); CHECK(Pick(x, y, p) && std::hypot(p[0] - g_t.origin[0] - g.x, p[1] - g_t.origin[1] - g.y) < 60); }
        SetV(g_follow, 1); Frame(80); CHECK(g_t.Find(sp)->follow == road && BlendsMatch({ { road, "Debris (top)" } })); { size_t b = 0; for (auto& p : world) b += p.mat == "asphalt_blend"; printf("  road of 3 points: %zu blend patches, %zu of %zu bushes left\n", b, Models(), bushes); CHECK(b > 5); }
        // drag a point: one undo step, ground, material and clutter follow
        { int x, y; scr(K()[1], x, y); auto was = K()[1]; size_t u = g_undo.size(); Drag(x, y, x + 60, y + 20, 20); Frame(80); CHECK(K().size() == 3 && g_undo.size() == u + 1 && std::hypot(K()[1].x - was.x, K()[1].y - was.y) > 100 && !g_drag.on); CHECK(MapMatches() && ClutterMatches() && BlendsMatch({ { road, "Debris (top)" } })); int x2, y2; scr(K()[1], x2, y2); printf("  dragged by 60,20 pixels, the point moved %d,%d\n", x2 - x, y2 - y); CHECK(std::abs(x2 - x - 60) < 12 && std::abs(y2 - y - 20) < 12); Click("Undo"); Frame(80); CHECK(std::fabs(K()[1].x - was.x) < 0.01 && MapMatches()); }
        // a click on a point only selects it, on the line it inserts, Shift deletes
        { int x, y; scr(K()[0], x, y); auto was = K(); clickAt(x, y); CHECK(g_knot == 0 && K().size() == 3 && K()[0].x == was[0].x); std::vector<st::CurvePt> c; st::SplineCurve(*g_t.Find(sp), 24, c); st::Knot m; for (auto& q : c) if (q.seg == 1) { m.x = q.x; m.y = q.y; m.z = q.z; if (&q - &c[0] > int(c.size() * 3 / 4)) break; } scr(m, x, y); clickAt(x, y); CHECK(K().size() == 4 && g_knot == 2); scr(K()[2], x, y); clickAt(x, y, MK_SHIFT); CHECK(K().size() == 3); }
        g_knot = 0; clickAt(440, 420); CHECK(K().size() == 4 && g_knot == 0); Click("Delete point"); Frame(50); CHECK(K().size() == 3);
        // heights, presets, loop
        g_knot = 1; g_layerDirty = true; Frame(2); double z = K()[1].z; Type_(g_knotRow.edit, Num(z + 300).c_str()); Frame(80); CHECK(K()[1].z > z + 298 && MapMatches()); Click("Drop to ground"); Frame(80); CHECK(std::fabs(K()[1].z - z) < 1.01); Click("Even slope"); Frame(80); CHECK(MapMatches() && ((K()[1].z >= K()[0].z && K()[1].z <= K()[2].z) || (K()[1].z <= K()[0].z && K()[1].z >= K()[2].z)));
        Click("River"); Frame(80); CHECK(g_t.Find(sp)->p[st::SP_Depth] == 112 && MapMatches() && ClutterMatches()); Click("Path"); Click("Road"); Frame(80); CHECK(MapMatches()); Type_(g_row[8].edit, "1"); Frame(80); CHECK(MapMatches() && ClutterMatches()); Type_(g_row[8].edit, "0");
        // alpha, save, reopen, build again, drawn in both views
        SetV(g_target, 1); Drag(640, 345, 640, 345, 20, MK_SHIFT); CHECK(K().size() == 3 && g_t.Find(sp)->mask.size() == g_h.size()); SetV(g_target, 0); Frame(60); A->OnMapSaved((map_ + L"/spline.map").c_str(), 0, 0); auto h0 = g_h; imported = 0; A->OnMapLoading(L"x"); A->OnMapLoaded((map_ + L"/spline.map").c_str()); Frame(80); CHECK(K().size() == 3 && imported == 0 && g_t.Find(sp)->followMode == 1); { double off = 0; for (size_t i = 0; i < h0.size(); ++i) off = std::max(off, double(std::fabs(h0[i] - g_h[i]))); CHECK(off < 0.01); } Click("Build in map"); Frame(60); CHECK(MapMatches() && ClutterMatches() && BlendsMatch({ { road, "Debris (top)" } })); g_sel = bush; lines_ = 0; Frame(1); int without = lines_; g_sel = sp; lines_ = 0; Frame(1); CHECK(lines_ > without + 100);
        // closing the panel in the middle of a drag is safe
        { int x, y; g_layerDirty = true; Frame(2); scr(K()[2], x, y); Mouse(WM_LBUTTONDOWN, x, y); CHECK(g_drag.on); Click("Undo"); Click("Build in map"); CHECK(g_drag.on); paneVis = false; Frame(2); CHECK(!g_drag.on); paneVis = true; win::lmb = false; Frame(3); } Click("Clear layer"); Frame(60); CHECK(K().empty() && MapMatches()); clickAt(640, 360); CHECK(K().size() == 1 && MapMatches()); Click("Delete point"); Frame(3); CHECK(K().empty() && !W(g_knotRow.slider)->vis);
        for (int id : { sp, road, bush }) { g_sel = id; Click("Delete"); } Frame(80); CHECK(g_t.layers.size() == n0 && world.size() == 256 && MapMatches());
    }
    // ---- rules and objects
    {
        auto cube = [](double x0, double y0, double z0, double x1, double y1, double z1) { char s[1200]; const char* m = "brick"; snprintf(s, sizeof s, "{\n guid \"{X}\"\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64 64 0 0\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64 64\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64\n ( %g %g %g ) ( %g %g %g ) ( %g %g %g ) %s 64\n}\n", x0, y0, z1, x0, y1, z1, x1, y1, z1, m, x0, y0, z0, x1, y0, z0, x1, y1, z0, m, x0, y0, z0, x0, y0, z1, x1, y0, z1, m, x0, y1, z0, x1, y1, z0, x1, y1, z1, m, x0, y0, z0, x0, y1, z0, x0, y1, z1, m, x1, y0, z0, x1, y0, z1, x1, y1, z1, m); return std::string(s); };
        auto inside = [&](double x0, double y0, double x1, double y1) { size_t n = 0; for (auto& p : world) if (p.mat == "#") n += p.p[0] > x0 && p.p[0] < x1 && p.p[1] > y0 && p.p[1] < y1; return n; };
        for (auto& l : g_t.layers) if (l.type == st::LT_Paint) g_sel = l.id; SetV(g_addType, st::LT_Clutter); Click("Add layer"); const int bush = g_sel; Frame(3); W(g_modelName)->text = "t7_bush"; Click("Add by name"); Type_(g_row[0].edit, "1"); Type_(g_row[2].edit, "90"); Type_(g_mrow[0].edit, "90"); Type_(g_row[7].edit, "8000"); Frame(80); const size_t all0 = Models(); CHECK(inside(0, 0, 800, 600) > 20 && inside(1000, 1000, 1300, 1300) > 3 && inside(-2000, -2000, -1700, -1600) > 3);
        // a building of brushes, a prop and a prefab with a prefab in it arrive; nothing changes until asked
        worldBrushes = cube(0, 0, -4000, 800, 600, 4000); std::string sys = "mkdir -p " + dir8 + "/map_source"; CHECK(system(sys.c_str()) == 0); auto file = [&](const char* n, const std::string& s) { FILE* f = fopen((dir8 + "/" + n).c_str(), "w"); fputs(("{\n\"classname\" \"worldspawn\"\n" + s).c_str(), f); fclose(f); };
        // (this stand-in has no backslash folders, so the file's own name holds them)
        file("\\map_source\\pre\\a.map", "}\n{\n\"classname\" \"misc_prefab\"\n\"model\" \"pre/b.map\"\n\"origin\" \"0 0 0\"\n\"angles\" \"0 90 0\"\n}\n"); file("\\map_source\\pre\\b.map", cube(0, 0, -4000, 400, 300, 4000) + "}\n");
        auto ent = [&](int i, const std::string& text, float x, float y) { Patch p; p.guid = "{0000000" + std::to_string(i) + "-9999-4111-8111-111111111111}"; p.ent = "{0000000" + std::to_string(i) + "-8888-4111-8111-111111111111}"; p.mat = "user"; p.text = "{\n" + text; p.p = { x, y, st::HeightAt(g_h, g_t.N(), (x - g_t.origin[0]) / g_t.spacing, (y - g_t.origin[1]) / g_t.spacing) + float(g_t.origin[2]) }; p.a = { -1 }; world.push_back(p); };
        ent(1, "\"classname\" \"misc_prefab\"\n\"model\" \"pre/a.map\"\n\"origin\" \"-1700 -2000 0\"\n}\n", -1700, -2000); ent(2, "\"classname\" \"misc_model\"\n\"model\" \"p7_crate\"\n\"origin\" \"1150 1150 0\"\n}\n", 1150, 1150); ent(3, "\"classname\" \"trigger_use\"\n}\n", 3000, 3000); Frame(80); CHECK(Models() == all0 + 3);
        Click("Update objects"); Frame(80); printf("  %s; clutter %zu to %zu\n", W(g_status)->text.c_str(), all0, Models() - 3); CHECK(g_found == "1 brushes, 1 models and 1 prefabs" && st::Objects().size() == 3 && ClutterMatches() && inside(0, 0, 800, 600) == 0 && inside(-2000, -2000, -1700, -1600) == 0 && inside(1112, 1112, 1188, 1188) == 0 && Models() > all0 * 0.9);
        // selected things count too, and stay selected
        for (auto& p : world) if (p.mat == "user") p.sel = true; Click("Update objects"); CHECK(st::Objects().size() == 3); for (auto& p : world) { if (p.mat == "user") CHECK(p.sel); p.sel = false; }
        lines_ = 0; Frame(1); int plain = lines_; SetV(g_chkObjects, 1); lines_ = 0; Frame(1); CHECK(lines_ == plain + 12); SetV(g_chkObjects, 0);
        // rules: first one raises Auto cover, list, order, ops, undo
        SetV(g_addType, st::LT_Material); Click("Add layer"); const int dirt = g_sel; Frame(3); Type_(g_layerMat, "dirt_blend"); CHECK(W(g_rules)->vis && !W(g_ruleOp)->vis && !W(g_rrow[0].slider)->vis); SetV(g_ruleType, st::RT_Object); Click("Add rule"); Frame(80); CHECK(Sel()->p[0] == 1 && Sel()->rules.size() == 1 && W(g_status)->text.size() > 0 && BlendsMatch({ { dirt, "Debris (top)" } }) && W(g_rrow[1].slider)->vis && !W(g_rrow[2].slider)->vis); { size_t b = 0; for (auto& p : world) b += p.mat == "dirt_blend"; printf("  dirt around objects: %zu patches\n", b); CHECK(b > 2 && b < 40); }
        size_t u = g_undo.size(); SetV(g_ruleType, st::RT_Noise); Click("Add rule"); CHECK(Sel()->rules.size() == 2 && g_undo.size() == u + 1 && SelRule()->type == st::RT_Noise); Frame(3); CHECK(W(g_rules)->kids.size() == 2 && W(g_rules)->kids[0]->text == "Near objects"); SetV(g_ruleOp, st::OP_Subtract); Frame(3); CHECK(SelRule()->op == st::OP_Subtract && W(g_rules)->kids[1]->text == "Subtract: Noise"); SetV(g_ruleInvert, 1); Frame(3); CHECK(SelRule()->invert && W(g_rules)->kids[1]->text == "Subtract: Not Noise"); Type_(g_rrow[1].edit, "300"); CHECK(SelRule()->p[0] == 300); SetV(g_rrow[0].slider, 500); CHECK(std::fabs(SelRule()->amount - 0.5) < 0.01); Click("Rule up"); Frame(3); CHECK(Sel()->rules[0].type == st::RT_Noise); Click("Undo"); Frame(80); CHECK(Sel()->rules[1].type == st::RT_Noise && BlendsMatch({ { dirt, "Debris (top)" } }));
        { Wid* k = W(g_rules)->kids[1]; k->val = 0; Emit(W(g_rules), 1); Frame(80); CHECK(!Sel()->rules[1].on && BlendsMatch({ { dirt, "Debris (top)" } })); W(g_rules)->cur = W(g_rules)->kids[0]; Emit(W(g_rules), 0); Frame(3); CHECK(SelRule()->type == st::RT_Object); }
        // near a layer, on the clutter
        g_sel = bush; g_layerDirty = true; Frame(2); SetV(g_ruleType, st::RT_Layer); Click("Add rule"); Frame(3); CHECK(W(g_ruleRef)->vis && W(g_ruleRef)->items.size() == 2); SetV(g_ruleRef, 1); Frame(80); CHECK(SelRule()->ref == dirt && ClutterMatches() && Models() < all0 / 2); size_t few = Models();
        // save and reopen: objects are found again before anything is placed
        A->OnMapSaved((map_ + L"/rules.map").c_str(), 0, 0); imported = 0; A->OnMapLoading(L"x"); A->OnMapLoaded((map_ + L"/rules.map").c_str()); CHECK(st::Objects().empty()); Frame(120); CHECK(st::Objects().size() == 3 && imported == 0 && Models() == few && Sel()); g_sel = dirt; Frame(3); Click("Build in map"); Frame(80); CHECK(imported == 0 && ClutterMatches() && BlendsMatch({ { dirt, "Debris (top)" } }) && MapMatches());
        for (int i = 0; i < 3; ++i) if (!Sel()->rules.empty()) Click("Delete rule"); CHECK(Sel()->rules.empty()); for (int id : { dirt, bush }) { g_sel = id; Click("Delete"); } Frame(80); world.remove_if([](Patch& p) { return !p.ent.empty(); }); worldBrushes.clear(); CHECK(world.size() == 256 && MapMatches());
    }
    // ---- biomes
    {
        auto file = [&](const char* n) { std::string s; return ReadFile_(BiomePath(n), s) ? s : std::string(); }; auto mats = [&](const char* m) { size_t k = 0; for (auto& p : world) k += p.mat == m; return k; };
        for (auto& l : g_t.layers) if (l.type == st::LT_Paint) g_sel = l.id; const size_t base = g_t.layers.size(); g_layerDirty = true; Frame(2); Click("Add biome"); CHECK(W(g_status)->text.find("no saved biomes") != std::string::npos); W(g_biomeName)->text = "Pines"; Click("Save as biome"); CHECK(W(g_status)->text.find("at least one") != std::string::npos);
        auto add = [&](int type) { SetV(g_addType, type); Click("Add layer"); Frame(3); return g_sel; }; const int rock = add(st::LT_Material); Type_(g_layerMat, "rock_blend"); SetV(g_ruleType, st::RT_Peaks); Click("Add rule"); Frame(3); const int grass = add(st::LT_Clutter); W(g_modelName)->text = "t7_grass"; Click("Add by name"); Type_(g_row[0].edit, "0.8"); Type_(g_row[2].edit, "90"); Type_(g_mrow[0].edit, "120"); Type_(g_row[9].edit, "0"); Type_(g_row[7].edit, "5000"); Frame(80); const size_t whole = Models(), rocks = mats("rock_blend"); CHECK(whole > 300 && rocks > 5);
        // saving groups them and changes nothing on the ground
        W(g_biomeName)->text = ""; Click("Save as biome"); CHECK(W(g_status)->text.find("name") != std::string::npos); W(g_biomeName)->text = "Pine forest / A"; imported = 0; Click("Save as biome"); const int b1 = g_sel; Frame(80); CHECK(imported == 0 && Models() == whole && mats("rock_blend") == rocks && ClutterMatches() && g_t.Find(b1)->type == st::LT_Biome && g_t.Find(rock)->group == b1 && file("Pine forest _ A").size() > 200 && W(g_biomeList)->items.size() == 1 && W(g_rules)->vis == false);
        { Wid* top = nullptr; for (auto* k : W(g_tree)->kids) if (k->id == b1) top = k; CHECK(top && top->kids.size() == 2 && top->text == "Biome: Pine forest / A" && W(g_tree)->kids.size() == base + 1); top->kids[0]->val = 0; Emit(W(g_tree), 1); Frame(80); CHECK(!g_t.Find(grass)->on && Models() == 0); Click("Undo"); Frame(80); CHECK(Models() == whole); }
        // erase part of it; a second one from the file shares the material and shows only where painted
        g_sel = b1; g_layerDirty = true; Frame(2); Drag(640, 370, 700, 370, 60, MK_SHIFT); Frame(80); const size_t less = Models(); CHECK(less < whole && ClutterMatches()); Click("Add biome"); const int b2 = g_sel; Frame(80); CHECK(b2 != b1 && Models() == less && g_t.layers.size() == base + 6); Drag(640, 370, 700, 370, 60); Frame(80); printf("  biome: %zu models, %zu after erasing, %zu with a second biome there\n", whole, less, Models()); CHECK(Models() > less && ClutterMatches() && mats("rock_blend") > 0); { std::set<std::pair<float, float>> at; bool twice = false; for (auto& p : world) if (p.mat == "rock_blend") twice |= !at.insert({ p.p[0], p.p[1] }).second; CHECK(!twice); std::string why; CHECK(Blends(why).size() == 1 && why.empty()); }
        // a layer added inside joins the biome, others stay out; order keys move inside; deleting the biome takes all along
        const int mud = add(st::LT_Material); CHECK(g_t.Find(mud)->group == b2); Type_(g_layerMat, "mud_blend"); const int flat = add(st::LT_Smooth); CHECK(g_t.Find(flat)->group == 0 && g_t.IndexOf(flat) > g_t.IndexOf(b2)); Click("Delete"); g_sel = mud; Click("Down"); CHECK(g_t.Find(mud)->group == b2); { size_t n = g_t.layers.size(); Click("Copy"); CHECK(g_t.layers.size() == n + 1 && Sel()->group == b2); Click("Delete"); g_sel = b2; Click("Copy"); Frame(3); CHECK(g_t.layers.size() == n + 4 && Sel()->type == st::LT_Biome && Sel()->source == "Pine forest _ A"); Click("Delete"); CHECK(g_t.layers.size() == n); } g_sel = b2; for (int i = 0; i < 9; ++i) Click("Down"); for (int i = 0; i < 9; ++i) Click("Up"); CHECK(g_t.Find(mud)->group == b2);
        // change it, save again under its name, and bring the first one up to date
        g_sel = b2; W(g_biomeName)->text = "Pine forest _ A"; Click("Save as biome"); CHECK(W(g_status)->text.find("Saved") != std::string::npos && W(g_status)->text.find("Blend Material") != std::string::npos); g_sel = b1; auto zone = g_t.Find(b1)->content; Click("Update from file"); Frame(80); { int n = 0; for (auto& l : g_t.layers) n += l.group == b1; CHECK(n == 3 && g_t.Find(b1)->content == zone && g_t.Find(grass) && ClutterMatches()); }
        g_sel = flat; for (auto& l : g_t.layers) if (l.type == st::LT_Paint) g_sel = l.id; add(st::LT_Clutter); W(g_biomeName)->text = "Pine forest _ A"; const std::string old = file("Pine forest _ A"); Click("Save as biome"); CHECK(W(g_status)->text.find("already") != std::string::npos && file("Pine forest _ A") == old && Sel()->group == 0); Click("Delete");
        // save the map, reopen, use the biome in another map
        g_sel = b1; Frame(3); imported = 0; A->OnMapSaved((map_ + L"/bio.map").c_str(), 0, 0); const size_t now = Models(); A->OnMapLoading(L"x"); A->OnMapLoaded((map_ + L"/bio.map").c_str()); Frame(80); CHECK(imported == 0 && Models() == now && g_t.Find(b1) && g_t.Find(b1)->source == "Pine forest _ A" && W(g_biomeList)->items.size() == 1); auto keepTerrain = g_t; auto keepPut = g_put; auto keepBuilds = g_builds; A->OnMapLoaded((map_ + L"/fresh.map").c_str()); Frame(5); Click("Add biome"); Frame(5); CHECK(g_t.layers.size() == 5 && Sel()->type == st::LT_Biome && Sel()->p[0] == 0); { FILE* f = fopen((dir8 + "/plugin\\biomes\\Broken.stbiome").c_str(), "w"); fputs("junk", f); fclose(f); } ListBiomes("Broken"); CHECK(W(g_biomeList)->items.size() == 2); size_t n5 = g_t.layers.size(); Click("Add biome"); CHECK(g_t.layers.size() == n5 && W(g_status)->text.find("damaged") != std::string::npos);
        A->OnMapLoaded((map_ + L"/bio.map").c_str()); Frame(80); (void)keepTerrain; (void)keepPut; (void)keepBuilds; for (int id : { b1, b2 }) { g_sel = id; Click("Delete"); } Frame(100); CHECK(g_t.layers.size() == base && world.size() == 256 && MapMatches());
    }
    // size change waits for a build
    sets = 0; Type_(g_tilesEdit, "8"); Frame(60); CHECK(g_t.tiles == 8 && sets == 0 && world.size() == 256); Click("Build in map"); Frame(60); CHECK(world.size() == 64 && MapMatches()); Type_(g_org[2], "128"); Frame(100); CHECK(MapMatches()); SetV(g_chkFlip, 1); Click("Build in map"); Frame(60); CHECK(MapMatches()); 
    // heightmap
    g_sel = g_t.layers.back().id; SetV(g_addType, st::LT_Image); Click("Add layer"); Frame(3); CHECK(W(g_imgBtn)->vis); before = g_h; win::pick = std::wstring(argv1.begin(), argv1.end()); Click("Pick heightmap..."); Frame(100); CHECK(g_h != before && MapMatches());
    // prefab: nothing is touched
    depth = 1; sets = 0; CHECK(Mouse(WM_LBUTTONDOWN, 640, 360) == 999); win::lmb = false; Click("Build in map"); Frame(20); CHECK(sets == 0 && W(g_status)->text.find("prefab") != std::string::npos); depth = 0;
    // save, reopen: same terrain, map not modified by loading, still editable
    A->OnMapSaved((map_ + L"/a.map").c_str(), 0, 0); before = g_h; int m0 = marks; A->OnMapLoading((map_ + L"/a.map").c_str()); A->OnMapLoaded((map_ + L"/a.map").c_str()); sets = 0; Frame(120); CHECK(g_h == before && sets == 0 && marks == m0 && g_active >= 0 && Fits()); g_sel = g_t.layers[g_t.layers.size() - 2].id; Drag(640, 360, 640, 360, 10); CHECK(sets > 0 && MapMatches()); CHECK(g_flip && W(g_chkFlip)->val == 1);
    { FILE* f = fopen((dir8 + "/b.map.superterrain").c_str(), "w"); fputs("rubbish", f); fclose(f); A->OnMapLoaded((map_ + L"/b.map").c_str()); Frame(5); CHECK(access((dir8 + "/b.map.superterrain.bad").c_str(), F_OK) == 0); CHECK(W(g_status)->text.find("damaged") != std::string::npos); A->OnMapLoaded((map_ + L"/c.map").c_str()); Frame(3); A->OnMapSaved((map_ + L"/c.map").c_str(), 0, 0); CHECK(access((dir8 + "/c.map.superterrain").c_str(), F_OK) != 0); }
    // ---- hover tips: every control has one, after a full second, never sooner, gone on leave or click
    {
        int n = 0; for (auto* w : all) { if (w->kind != "button" && w->kind != "check" && w->kind != "slider" && w->kind != "edit" && w->kind != "combo" && w->kind != "tree") continue; bool has = false; for (auto& t : g_tips) has |= t.w == w; if (!has || !filtered.count(w)) { printf("no tip: %s '%s'\n", w->kind.c_str(), w->text.c_str()); ++fails; } ++n; } printf("  %d controls have tips\n", n); CHECK(n > 80);
        for (auto& t : g_tips) { std::string s = t.text(); bool row = false; for (auto& r : g_row) row |= t.w == r.label || t.w == r.slider || t.w == r.edit; for (auto& r : g_rrow) row |= t.w == r.label || t.w == r.slider || t.w == r.edit; for (auto& r : ws::gt::prow) row |= t.w == r.label || t.w == r.slider || t.w == r.edit; if ((s.size() < 15 || s.size() > 330) && !row) { printf("tip length %zu: %s\n", s.size(), s.c_str()); ++fails; } }
        for (int k = 0; k < st::LT_Count; ++k) { CHECK(std::string(st::Type(k).about).size() > 15); for (int i = 0; i < st::Type(k).params; ++i) CHECK(std::string(st::Type(k).p[i].tip).size() > 15); } for (int k = 0; k < st::BR_Count; ++k) CHECK(std::string(st::BrushAbout(k)).size() > 15); for (int k = 0; k < st::RT_Count; ++k) for (int i = 0; i < st::RuleInfo(k).params; ++i) CHECK(std::string(st::RuleInfo(k).p[i].tip).size() > 15); for (int i = 0; i < st::kModelParams; ++i) CHECK(std::string(st::ModelDef(i).tip).size() > 15);
        win::cursor = { 1900, 1030 }; CHECK(hover(nullptr, g_bSoft.label, 10) == 0); Frame(49); CHECK(!win::tipOn); Frame(2); CHECK(win::tipOn && win::tip.find("edge") != std::string::npos && win::tipX + 300 <= 1920 && win::tipY + 60 <= 1040); Frame(100); CHECK(win::tipOn);
        hover(nullptr, g_bSoft.label, 11); CHECK(!win::tipOn); Frame(100); CHECK(!win::tipOn); hover(nullptr, g_bSize.slider, 10); Frame(20); hover(nullptr, g_bSize.slider, 2); Frame(100); CHECK(!win::tipOn); CHECK(hover(nullptr, g_bSize.slider, 110) == 1);
        hover(nullptr, g_bSize.slider, 11); g_sel = g_t.layers.back().id; SetV(g_modeBox, st::BR_Clay); hover(nullptr, g_modeBox, 10); Frame(60); CHECK(win::tipOn && win::tip.find("Clay") != std::string::npos); paneVis = false; Frame(1); CHECK(!win::tipOn); paneVis = true; win::cursor = { 640, 360 }; Frame(3);
    }

    // ---- Workspace: material editor. The game folder is the test folder; its GDTs must never change.
    {
        CHECK(ws::pane && W(ws::status));
        const std::string pack = dir8 + "/texture_assets/pack"; system(("mkdir -p '" + pack + "' '" + dir8 + "/source_data'").c_str());
        const int n = 64; std::vector<float> H, R, G, B, AO;
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) H.push_back(float(std::sin(2 * M_PI * x / n) * std::cos(2 * M_PI * 2 * y / n)));
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)
        {
            auto h = [&](int xx, int yy) { return H[((yy + n) % n) * n + (xx + n) % n] * 6.0; };
            double dx = (h(x + 1, y) - h(x - 1, y)) / 2, dy = (h(x, y + 1) - h(x, y - 1)) / 2, l = std::sqrt(dx * dx + dy * dy + 1);
            R.push_back(float((-dx / l + 1) / 2)); G.push_back(float((dy / l + 1) / 2)); B.push_back(float(1 / l)); AO.push_back(1.0f);
        }
        Put_(pack + "/a_n.png", PngRGB(n, n, R, G, B)); st::Image ao; ao.w = ao.h = n; ao.px = AO; Put_(pack + "/a_o.png", stm::EncodePngGray8(ao)); Put_(pack + "/a_c.png", stm::EncodePngGray8(ao));
        const std::string gdt = "{\r\n"
            "\t\"mw4_test_a\" ( \"material.gdf\" )\r\n\t{\r\n\t\t\"materialCategory\" \"Geometry Plus\"\r\n\t\t\"materialType\" \"lit_plus\"\r\n\t\t\"colorMap\" \"i_a_c\"\r\n\t\t\"normalMap\" \"i_a_n\"\r\n\t\t\"occMap\" \"i_a_o\"\r\n\t\t\"alphaRevealMap\" \"\"\r\n\t\t\"colorMap01\" \"\"\r\n\t\t\"cg00_x\" \"0\"\r\n\t\t\"usage\" \"terrain\"\r\n\t}\r\n"
            "\t\"mw4_test_a_blend\" [ \"mw4_test_a\" ]\r\n\t{\r\n\t\t\"materialCategory\" \"Decal\"\r\n\t\t\"materialType\" \"lit_decal_reveal_plus\"\r\n\t\t\"alphaRevealMap\" \"i_a_o\"\r\n\t}\r\n"
            "\t\"mw4_fence\" ( \"material.gdf\" )\r\n\t{\r\n\t\t\"materialType\" \"lit_alphatest_plus\"\r\n\t\t\"colorMap\" \"i_a_c\"\r\n\t}\r\n"
            "\t\"t7_other\" ( \"material.gdf\" )\r\n\t{\r\n\t\t\"materialType\" \"lit_plus\"\r\n\t}\r\n"
            "\t\"i_a_c\" ( \"image.gdf\" )\r\n\t{\r\n\t\t\"baseImage\" \"texture_assets\\\\pack\\\\a_c.png\"\r\n\t\t\"semantic\" \"diffuseMap\"\r\n\t}\r\n"
            "\t\"i_a_n\" ( \"image.gdf\" )\r\n\t{\r\n\t\t\"baseImage\" \"texture_assets\\\\pack\\\\a_n.png\"\r\n\t\t\"semantic\" \"normalMap\"\r\n\t}\r\n"
            "\t\"i_a_o\" ( \"image.gdf\" )\r\n\t{\r\n\t\t\"baseImage\" \"texture_assets\\\\pack\\\\a_o.png\"\r\n\t\t\"semantic\" \"occlusionMap\"\r\n\t}\r\n}\r\n";
        Put_(pack + "/mine.gdt", gdt);
        const std::string orig[] = { Slurp(pack + "/mine.gdt"), Slurp(pack + "/a_n.png"), Slurp(pack + "/a_o.png"), Slurp(pack + "/a_c.png") };
        auto untouched = [&] { return Slurp(pack + "/mine.gdt") == orig[0] && Slurp(pack + "/a_n.png") == orig[1] && Slurp(pack + "/a_o.png") == orig[2] && Slurp(pack + "/a_c.png") == orig[3]; };
        const std::string book = dir8 + "/source_data/tess_materials.gdt";

        Click("Make _tess versions of ticked"); CHECK(W(ws::status)->text.find("Find") != std::string::npos);
        Click("Find materials"); Wait(); CHECK(W(ws::found)->kids.size() == 3 && W(ws::status)->text.find("Found 3") != std::string::npos);
        CHECK(Item(ws::found, "mw4_fence") && Item(ws::found, "mw4_fence")->val == 0 && Item(ws::found, "mw4_test_a ")->val == 1 && Item(ws::found, "mw4_test_a_blend")->val == 1);
        Click("Make _tess versions of ticked"); CHECK(W(ws::status)->text.find("Made 2") != std::string::npos && untouched()); Wait();
        std::vector<stm::Entry> e; std::string err; CHECK(stm::ParseGdt(Slurp(book), e, err) && e.size() == 4);
        { stm::Library l; l.Add("b", e); const stm::Entry* a = l.Find("mw4_test_a_tess"); const stm::Entry* b = l.Find("mw4_test_a_blend_tess");
          CHECK(a && a->Get("materialType") == "lit_tess_st" && a->Get("alphaRevealMap") == "i_mw4_test_a_tess_h" && a->Get("usage") == "terrain" && a->Get("normalMap") == "i_a_n");
          CHECK(b && b->Get("materialType") == "lit_decal_reveal_parallax" && b->Get("colorMap01") == "i_mw4_test_a_blend_tess_h" && b->Get("alphaRevealMap") == "i_a_o" && b->Get("normalMap") == "i_a_n" && !b->derived);
          CHECK(l.Find("i_mw4_test_a_tess_h") && stm::Unescape(l.Find("i_mw4_test_a_tess_h")->Get("baseImage")) == "texture_assets\\pack\\a_o.png"); }
        CHECK(W(ws::found)->kids.size() == 3 && Item(ws::found, "mw4_test_a ")->val == 0 && Item(ws::found, "mw4_test_a ")->text.find("already") != std::string::npos);
        CHECK(W(ws::list)->kids.size() == 2);
        // edit, save with a backup
        UI.TreeSetCurrent(ws::list, Item(ws::list, "mw4_test_a_tess")); CHECK(ws::sel == "mw4_test_a_tess" && W(ws::rows[ws::R_Offset].slider)->vis && !W(ws::rows[ws::R_Fade].slider)->vis);
        Type_(ws::rows[ws::R_Depth].edit, "5"); CHECK(ws::dirty && W(ws::unsaved)->text.find("Unsaved") != std::string::npos); Click("Save");
        CHECK(Slurp(book).find("\"cg00_x\" \"5\"") != std::string::npos && access((book + ".bak").c_str(), F_OK) == 0 && !ws::dirty);
        Type_(ws::rows[ws::R_Depth].edit, "99999"); CHECK(stm::ReadSettings(*ws::Selected()).depth == 32);
        // someone changed the file in APE: refuse, then reload
        const std::string mine = Slurp(book); Put_(book, mine + " "); Click("Save"); CHECK(W(ws::status)->text.find("outside") != std::string::npos && Slurp(book) == mine + " ");
        Put_(book, mine); Click("Reload"); CHECK(!ws::dirty && stm::ReadSettings(*ws::Find("mw4_test_a_tess")).depth == 5);
        // a height map from the normal map
        UI.TreeSetCurrent(ws::list, Item(ws::list, "mw4_test_a_tess")); SetV(ws::sourceBox, stm::HS_Normal); CHECK(W(ws::rows[ws::R_Detail].slider)->vis); Type_(ws::rows[ws::R_AoMix].edit, "0");
        Click("Preview"); Wait(); CHECK(W(ws::preview)->text.find("<img src=\"file:///") != std::string::npos && W(ws::status)->text.find("Preview") != std::string::npos);
        CHECK(access((dir8 + "/texture_assets/super_terrain").c_str(), F_OK) != 0);      // a preview writes nothing in the game folder
        Click("Save height map"); Wait(); const std::string hp = dir8 + "/texture_assets/super_terrain/tess_heights/mw4_test_a_tess_h.png";
        { st::Image got; CHECK(st::DecodePng(Slurp(hp), got, err) && got.w == n); double ma = 0, mb = 0, ab = 0, aa = 0, bb = 0; for (int i = 0; i < n * n; ++i) { ma += got.px[i]; mb += H[i]; } ma /= n * n; mb /= n * n;
          for (int i = 0; i < n * n; ++i) { ab += (got.px[i] - ma) * (H[i] - mb); aa += (got.px[i] - ma) * (got.px[i] - ma); bb += (H[i] - mb) * (H[i] - mb); } printf("  workspace height map matches the real surface: %.3f\n", ab / std::sqrt(aa * bb)); CHECK(ab / std::sqrt(aa * bb) > 0.95); }
        CHECK(stm::ParseGdt(Slurp(book), e, err)); { stm::Library l; l.Add("b", e); CHECK(stm::Unescape(l.Find("i_mw4_test_a_tess_h")->Get("baseImage")) == "texture_assets\\super_terrain\\tess_heights\\mw4_test_a_tess_h.png" && l.Find("mw4_test_a_tess")->Get("cg00_x") == "5"); }
        // a decal: parallax rows; it cannot be the ground
        UI.TreeSetCurrent(ws::list, Item(ws::list, "mw4_test_a_blend_tess")); CHECK(!W(ws::rows[ws::R_Offset].slider)->vis && W(ws::rows[ws::R_Fade].slider)->vis); Click("Use as ground material"); CHECK(g_material != "mw4_test_a_blend_tess");
        UI.TreeSetCurrent(ws::list, Item(ws::list, "mw4_test_a_tess")); Click("Use as ground material"); CHECK(g_material == "mw4_test_a_tess" && W(g_matEdit)->text == "mw4_test_a_tess");
        Type_(ws::filter, "blend"); CHECK(W(ws::list)->kids.size() == 1); Type_(ws::filter, "");
        // making again keeps the settings; a damaged book is never overwritten
        Click("Find materials"); Wait(); for (auto* k : W(ws::found)->kids) k->val = 1; Click("Make _tess versions of ticked"); CHECK(stm::ParseGdt(Slurp(book), e, err) && e.size() == 4 && Slurp(book).find("\"cg00_x\" \"5\"") != std::string::npos);
        // a copy whose occlusion picture no GDT defines (some stock materials name one): making again clears it
        { std::string b = Slurp(book); const size_t at = b.find("\"occMap\" \"i_a_o\""); CHECK(at != std::string::npos); b.replace(at, 17, "\"occMap\" \"i_gone_o\""); Put_(book, b); Click("Reload");
          Click("Find materials"); Wait(); for (auto* k : W(ws::found)->kids) k->val = 1; Click("Make _tess versions of ticked"); printf("  missing AO: %s\n", W(ws::status)->text.c_str());
          CHECK(W(ws::status)->text.find("i_gone_o") != std::string::npos && Slurp(book).find("i_gone_o") == std::string::npos && stm::ParseGdt(Slurp(book), e, err) && e.size() == 4 && Slurp(book).find("\"cg00_x\" \"5\"") != std::string::npos && untouched()); }
        // ---- base materials library: save the picked material as a preset, list it by group, use it, survive a reload
        {
            UI.TreeSetCurrent(ws::list, Item(ws::list, "mw4_test_a_tess")); ws::lib_::OnSave(nullptr); CHECK(W(ws::lib_::say)->text.find("name") != std::string::npos);
            Type_(ws::lib_::nameEdit, "Wet mud!"); Type_(ws::lib_::groupEdit, "Rain"); Type_(ws::lib_::notesEdit, "for puddles"); ws::lib_::OnSave(nullptr);
            CHECK(ws::Find("bm_wet_mud_tess") && Slurp(book).find("\"bm_wet_mud_tess\"") != std::string::npos && untouched());
            CHECK(ws::lib_::all.size() == 1 && ws::lib_::all[0].group == "Rain" && ws::lib_::all[0].base == "mw4_test_a_tess" && ws::lib_::all[0].depth == 5 && ws::lib_::Picked());
            CHECK(W(ws::lib_::tree)->kids.size() == 1 && W(ws::lib_::tree)->kids[0]->text == "Rain" && W(ws::lib_::tree)->kids[0]->kids.size() == 1);
            Type_(ws::lib_::nameEdit, "Snow drift"); Type_(ws::lib_::groupEdit, "Winter"); ws::lib_::OnSave(nullptr); CHECK(ws::lib_::all.size() == 2 && W(ws::lib_::tree)->kids.size() == 2);
            UI.TreeSetCurrent(ws::lib_::tree, W(ws::lib_::tree)->kids[0]->kids[0]); CHECK(ws::lib_::Picked() && ws::lib_::Picked()->name == "Wet mud!" && W(ws::lib_::details)->text.find("for puddles") != std::string::npos);
            ws::lib_::OnGround(nullptr); CHECK(g_material == "bm_wet_mud_tess" && W(g_matEdit)->text == "bm_wet_mud_tess");
            ws::lib_::all.clear(); ws::lib_::OnRefresh(nullptr); CHECK(ws::lib_::all.size() == 2 && ws::lib_::all[0].notes == "for puddles");
            ws::lib_::picked = 1; ws::lib_::OnDelete(nullptr); CHECK(ws::lib_::all.size() == 1 && ws::Find("bm_snow_drift_tess"));
            printf("  base materials: saved 2, %zu left after deleting one\n", ws::lib_::all.size());
        }
        const std::string good = Slurp(book); Put_(book, "broken {"); Click("Make _tess versions of ticked"); CHECK(Slurp(book) == "broken {" && W(ws::status)->text.find("could not be read") != std::string::npos);
        UI.TreeSetCurrent(ws::list, Item(ws::list, "mw4_test_a_tess")); Click("Save"); CHECK(Slurp(book) == "broken {");
        CHECK(untouched());
        for (int i = 0; i < 3; ++i) { Click("Find materials"); } Wait(); CHECK(!ws::working);
        Put_(book, good); Click("Reload"); CHECK(ws::bookLoaded && ws::Find("mw4_test_a_tess"));
    }
    // ---- the wheel over a slider or drop down scrolls the panel instead, until that control is clicked
    {
        CHECK(wheelFn && filtered.count(g_row[0].slider) && filtered.count(g_modeBox));
        const int before = W(g_row[0].slider)->val; g_wheelDelta = -120;
        CHECK(wheelFn(nullptr, g_row[0].slider, 31) == 1 && W(g_row[0].slider)->val == before);
        Wid* bar = nullptr; for (auto* w : all) if (w->kind == "scrollbar") bar = w; CHECK(!bar);       // the mock has none: nothing to scroll, but still swallowed
        CHECK(wheelFn(nullptr, g_row[0].slider, 2) == 0 && wheelFn(nullptr, g_row[0].slider, 31) == 0);     // clicked: the slider gets the wheel
        CHECK(wheelFn(nullptr, g_row[0].slider, 11) == 0 && wheelFn(nullptr, g_row[0].slider, 31) == 1);    // left: guarded again
        CHECK(wheelFn(nullptr, g_modeBox, 2) == 0 && wheelFn(nullptr, g_modeBox, 9) == 0 && wheelFn(nullptr, g_modeBox, 31) == 1);
        void* sb = Mk("scrollbar"); W(sb)->val = 300; CHECK(wheelFn(nullptr, g_modeBox, 31) == 1 && W(sb)->val == 360); g_wheelDelta = 240; wheelFn(nullptr, g_modeBox, 31); CHECK(W(sb)->val == 240); W(sb)->kind = "gone";
        // the sections are cards: every heading got its own box, and the panel's page holds them
        CHECK(g_cardPage.size() >= 9); for (auto& c : g_cardPage) CHECK(g_cardPage.count(c.second) == 0);
        printf("  wheel guard on %zu controls, %zu section cards\n", g_guarded.size(), g_cardPage.size());
    }
    // ---- rules graph: build one on a Blend Material layer, it drives Auto cover and tints, Undo takes it back
    {
        SetV(g_addType, st::LT_Material); Click("Add layer"); Type_(g_layerMat, "graph_test_blend"); Frame(5);
        Layer* m = Sel(); if (m && m->type != st::LT_Material) m = nullptr; if (m) { m->p[0] = 1; g_evalDirty = true; Frame(5); }
        CHECK(m); if (m) {
        const int id = m->id; g_sel = id; g_layerDirty = true; Frame(3); Frame(3); CHECK(ws::gt::Target() && ws::gt::Target()->id == id && ws::gt::layerId == id);
        std::vector<float> a0; st::MaterialAlpha(g_t, *g_t.Find(id), g_h, a0); size_t u0 = g_undo.size();
        ws::gt::OnExample(nullptr); Frame(3); Layer* l = g_t.Find(id); CHECK(l->alphaGraph.Used() && l->alphaGraph.nodes.size() >= 4 && g_undo.size() == u0 + 1);
        if (W(g_ruleHead)->text.find("Rules graph") == std::string::npos) printf("  rule head: %s\n", W(g_ruleHead)->text.c_str()); CHECK(W(g_ruleHead)->text.find("Rules graph") != std::string::npos);
        std::vector<float> a1; st::MaterialAlpha(g_t, *l, g_h, a1); CHECK(a1 != a0);
        // canvas: double-click with a palette pick adds a node there, drag moves it, wheel zooms
        Wid* noise = nullptr; std::function<void(Wid*)> look = [&](Wid* w) { for (auto* k : w->kids) { if (k->text.rfind("Noise", 0) == 0 && k->id) noise = k; look(k); } }; look(W(ws::gt::palette)); CHECK(noise);
        if (noise) { UI.TreeSetCurrent(ws::gt::palette, noise); const size_t n0 = l->alphaGraph.nodes.size(); ws::gt::CanvasAt(4, 40, 330, 0, 0); l = g_t.Find(id); CHECK(l->alphaGraph.nodes.size() == n0 + 1 && ws::gt::cv.selected);
          const st::GNode* nn = l->alphaGraph.Find(ws::gt::cv.selected); const double x0 = nn ? nn->x : 0; const double z0 = ws::gt::cv.zoom;
          ws::gt::CanvasAt(2, 40, 330 - 5, 0, 0); ws::gt::CanvasAt(5, 90, 330 - 5, 0, 0); ws::gt::CanvasAt(3, 90, 330 - 5, 0, 0); l = g_t.Find(id); nn = l->alphaGraph.Find(ws::gt::cv.selected); CHECK(nn && nn->x > x0);
          ws::gt::CanvasAt(31, 200, 200, 0, 1); CHECK(ws::gt::cv.zoom != z0);
          ws::gt::OnDelete(nullptr); l = g_t.Find(id); CHECK(l->alphaGraph.nodes.size() == n0); }
        // switched off: the Rules list counts again
        SetV(ws::gt::chkOn, 0); l = g_t.Find(id); CHECK(!l->alphaGraph.Used()); { std::vector<float> a2; st::MaterialAlpha(g_t, *l, g_h, a2); CHECK(a2 == a0); } SetV(ws::gt::chkOn, 1); CHECK(g_t.Find(id)->alphaGraph.Used());
        // colour graph tints the blend patches through their vertex colour
        SetV(ws::gt::modeBox, 1); CHECK(ws::gt::colour); ws::gt::OnExample(nullptr); Frame(120); l = g_t.Find(id); CHECK(l->colorGraph.Used());
        { std::vector<float> rgb; CHECK(st::MaterialColor(g_t, *l, g_h, rgb) && rgb.size() == g_h.size() * 3); std::string why; bool tinted = false; for (auto& b : Blends(why)) if (b.layerId == id) { tinted = b.rgb.size() == g_h.size() * 3; const std::string text = st::TileText(g_t, g_h, 0, 0, g_fmt, b.material, false, "{00000000-0000-4000-8000-000000000000}", &b); auto count = [&](const char* k) { size_t n = 0; for (size_t at = text.find(k); at != std::string::npos; at = text.find(k, at + 1)) ++n; return n; }; tinted = tinted && count(" c ") > count(" c 255 255 255 "); } if (!tinted) { for (auto& b : Blends(why)) if (b.layerId == id) { printf("  rgb %zu of %zu, first %g %g %g\n", b.rgb.size(), g_h.size() * 3, b.rgb.empty() ? -1.f : b.rgb[0], b.rgb.size() > 1 ? b.rgb[1] : -1.f, b.rgb.size() > 2 ? b.rgb[2] : -1.f); const std::string text = st::TileText(g_t, g_h, 0, 0, g_fmt, b.material, false, "{00000000-0000-4000-8000-000000000000}", &b); printf("%s\n", text.substr(0, 600).c_str()); } printf("  material '%s' why %s blends %zu\n", l->material.c_str(), why.c_str(), Blends(why).size()); } CHECK(tinted); }
        // saved with the map and back
        const std::string saved = st::SaveTerrain(g_t); st::Terrain back; std::string err; CHECK(st::LoadTerrain(saved, back, err) && back.Find(id) && back.Find(id)->alphaGraph.nodes.size() == l->alphaGraph.nodes.size() && back.Find(id)->colorGraph.Used());
        Click("Undo"); Click("Undo"); Frame(5); // colour example, alpha on again
        while (g_undo.size() > u0) Click("Undo"); Frame(100); CHECK(g_t.Find(id)->alphaGraph.nodes.empty()); CHECK(g_t.Find(id)->colorGraph.nodes.empty());
        SetV(ws::gt::modeBox, 0);
        printf("  rules graph on %s: built, edited on the canvas, saved, undone\n", g_t.Find(id)->name.c_str()); }
    }
    // the other pitch convention
    pitchSign = -1; camA[0] = 35; Frame(3); CHECK(g_view.ok && g_hover);
    // ---- one tessellated surface (Blakintosh Shaders): the blend layer becomes the ground's vertex colour, the material goes in tess_materials.gdt
    {
        const std::string book = dir8 + "/source_data/tess_materials.gdt";
        std::vector<stm::Entry> e0; std::string err; const bool haveBook = stm::ParseGdt(Slurp(book), e0, err); CHECK(haveBook);
        const std::string oldMat = g_material; std::vector<std::pair<int, bool>> was; for (auto& l : g_t.layers) if (l.type == st::LT_Material) { was.push_back({ l.id, l.on }); l.on = false; }
        SetV(g_addType, st::LT_Material); Click("Add layer"); Type_(g_layerMat, "mw4_test_a_blend"); Frame(5); Layer* m = Sel(); CHECK(m && m->type == st::LT_Material);
        Type_(g_matEdit, "mw4_test_a"); if (m) { g_sel = m->id; Drag(600, 380, 700, 360, 10); Frame(60); }
        auto groundOk = [&](const std::string& mat) { const int n = g_t.N(); size_t pts = 0; for (auto& p : world) if (p.mat == mat) for (size_t i = 0; i < p.p.size(); i += 3) { ++pts; const float want = g_h[size_t(std::lround((p.p[i + 1] - g_t.origin[1]) / g_t.spacing)) * n + std::lround((p.p[i] - g_t.origin[0]) / g_t.spacing)] + g_t.origin[2]; if (std::fabs(want - p.p[i + 2]) > 0.07f) return false; } return pts == size_t(g_t.tiles) * g_t.tiles * 81; };
        SetV(g_chkBlak, 1); CHECK(g_blak); const size_t before = world.size(); Frame(60); CHECK(world.size() == before);     // nothing swapped until Build
        Click("Build in map"); Frame(60);
        std::vector<stm::Entry> e; CHECK(stm::ParseGdt(Slurp(book), e, err)); const stm::Entry* bl = nullptr; for (auto& x : e) if (x.name.rfind("st_blak_mw4_test_a_", 0) == 0) bl = &x;
        CHECK(bl && e.size() == e0.size() + 1); printf("  blak: %s\n", W(g_status)->text.c_str());
        if (bl)
        {
            CHECK(bl->Get("materialType") == "lit_advanced_fullspec_blend2_tess" && bl->Get("colorMap08") == "i_mw4_test_a_tess_h" && bl->Get("colorMap13") == "i_mw4_test_a_blend_tess_h" && bl->Get("colorMap10") == "i_a_n" && bl->Get("colorMap00").empty() && bl->Get("normalMap") == "i_a_n" && bl->Get("cg11_w") == "1" && bl->Get("cg10_y") == "5");
            size_t ground = 0, overs = 0, white = 0, painted = 0; for (auto& p : world) { if (p.mat == bl->name) { ++ground; CHECK(p.sort.empty() && p.contents.find("nonColliding") == std::string::npos && p.col.size() == p.p.size() / 3 * 4); for (size_t i = 0; i < p.col.size(); i += 4) { CHECK(p.col[i + 1] == 255 && p.col[i + 2] == 255 && p.col[i + 3] == 255); (p.col[i] == 255 ? white : painted)++; } } if (p.mat == "mw4_test_a_blend") ++overs; }
            printf("  blak ground: %zu patches, %zu points painted, %zu not\n", ground, painted, white); CHECK(ground == size_t(g_t.tiles) * g_t.tiles && overs == 0 && painted > 0 && white > 0 && groundOk(bl->name));
            // heights still follow live; a paint change asks for a Build; a second build reuses the material
            Drag(500, 380, 560, 360, 10); Frame(60); CHECK(W(g_status)->text.find("Build in map") != std::string::npos);
            g_sel = g_t.layers.front().id; Drag(600, 380, 700, 360, 10); Frame(60); CHECK(groundOk(bl->name));      // sculpting still moves the tessellated ground live
            Click("Build in map"); Frame(60); std::vector<stm::Entry> e2; CHECK(stm::ParseGdt(Slurp(book), e2, err) && e2.size() == e.size());
            // tess spacing: raised to fit bullet collision; a finer one is kept and warned about when Fit is off; a coarser one is kept
            auto setSpacing = [&](const char* from, const char* to) { std::string t = Slurp(book); const std::string a = std::string("\"cg10_x\" \"") + from + "\"", b = std::string("\"cg10_x\" \"") + to + "\""; const size_t at = t.find(a); CHECK(at != std::string::npos); if (at != std::string::npos) t.replace(at, a.size(), b); Put_(book, t); };
            CHECK(Slurp(book).find("\"cg10_x\" \"20\"") != std::string::npos);
            setSpacing("20", "8"); SetV(g_chkFit, 0); CHECK(!g_fitSpacing); Click("Build in map"); Frame(60); printf("  fit off: %s\n", W(g_status)->text.c_str()); CHECK(W(g_status)->text.find("Warning") != std::string::npos && Slurp(book).find("\"cg10_x\" \"8\"") != std::string::npos);
            SetV(g_chkFit, 1); Click("Build in map"); Frame(60); CHECK(W(g_status)->text.find("raised from 8 to 20") != std::string::npos && Slurp(book).find("\"cg10_x\" \"20\"") != std::string::npos);
            setSpacing("20", "40"); Click("Build in map"); Frame(60); CHECK(W(g_status)->text.find("raised") == std::string::npos && W(g_status)->text.find("Warning") == std::string::npos && Slurp(book).find("\"cg10_x\" \"40\"") != std::string::npos);
            CHECK(SaveText().find("fitspacing 1") != std::string::npos);
        }
        // no _tess copy: refused in plain words, nothing written
        const std::string bytes = Slurp(book); Type_(g_matEdit, "t7_other"); Click("Build in map"); Frame(5); CHECK(W(g_status)->text.find("_tess copy") != std::string::npos && Slurp(book) == bytes);
        // a tess copy built without the Blakintosh option: warned once, built on the second press
        SetV(g_chkBlak, 0); Type_(g_matEdit, "mw4_test_a_tess"); { const size_t n0 = world.size(); Click("Build in map"); Frame(5); CHECK(W(g_status)->text.find("streaks") != std::string::npos && world.size() == n0); printf("  raw tess: %s\n", W(g_status)->text.c_str());
          Click("Build in map"); Frame(60); size_t g = 0; for (auto& p : world) g += p.mat == "mw4_test_a_tess"; CHECK(g == size_t(g_t.tiles) * g_t.tiles && W(g_status)->text.find("streaks") == std::string::npos); }
        // back to blend patches
        SetV(g_chkBlak, 0); Type_(g_matEdit, oldMat.c_str()); Click("Build in map"); Frame(60); if (W(g_status)->text.find("streaks") != std::string::npos) { Click("Build in map"); Frame(60); } size_t overs = 0; for (auto& p : world) overs += p.mat == "mw4_test_a_blend"; CHECK(overs > 0 && groundOk(oldMat));
        if (m) { g_sel = m->id; g_layerDirty = true; Frame(3); Click("Delete"); Frame(3); } for (auto& w : was) if (Layer* l = g_t.Find(w.first)) l->on = w.second;
    }
    // ---- reflection probes: tiled over the terrain; one moved by hand is kept by Place again; saved with the terrain; removed
    {
        auto probes = [] { std::vector<Patch*> v; for (auto& p : world) if (p.mat == "probe") v.push_back(&p); return v; };
        Type_(g_probeSpace, "2048"); SetV(g_probeQual, 2); Click("Place reflection probes"); Frame(5); printf("  probes: %s\n", W(g_status)->text.c_str());
        const size_t want = st::ProbeLayout(g_t, g_h, 2048, 1024).size(); CHECK(want > 0 && probes().size() == want && g_probes.size() == want);
        bool good = true; for (auto* p : probes()) { st::Probe pr; std::string res; good = good && st::ProbeFromText(p->text, pr, &res) && res == "4x" && st::InProbe(pr, pr.origin); } CHECK(good);
        Click("Place reflection probes"); Frame(5); CHECK(probes().size() == want && g_probes.size() == want);      // again: replaced, not doubled
        { Patch* p = probes()[0]; const size_t at = p->text.find("\"origin\" \""); CHECK(at != std::string::npos); p->text.insert(at + 11, "1"); }      // moved by hand (1 put in front of its x)
        Click("Place reflection probes"); Frame(5); CHECK(probes().size() == g_probes.size() && probes().size() >= want && probes().size() <= want + 1 && W(g_status)->text.find("kept 1") != std::string::npos);
        CHECK(SaveText().find("probespacing 2048 2") != std::string::npos && SaveText().find("\nprobe {") != std::string::npos);
        { std::string err; const std::string t = SaveText(); const auto before = g_probes.size(); CHECK(LoadText(t, err) && g_probes.size() == before && g_probeQuality == 2); }
        world.remove_if([](Patch& p) { return p.mat == "probe" && p.text.find("\"origin\" \"1") == std::string::npos; }); Click("Remove probes"); Frame(3); CHECK(probes().empty() && g_probes.empty());      // also the hand-changed one
        Click("Remove probes"); CHECK(W(g_status)->text.find("no reflection probes") != std::string::npos);
    }
    // ---- FX: found in share\raw\fx, a new FX layer, placed as fx entities, kept sparse, presets for any map
    {
        for (const char* f : { "dirt/fx_dust_motes", "dirt/fx_dust_wind", "nature/leaves/fx_leaves_fall" }) { std::string path = dir8 + "/share/raw/fx/" + f + ".efx"; std::string d = path.substr(0, path.rfind('/')); system(("mkdir -p '" + d + "'").c_str()); Put_(path, "efx"); }
        Put_(dir8 + "/share/raw/fx/dirt/readme.txt", "not an effect");
        Click("Find FX"); Wait(); CHECK(ws::fx_::all.size() == 3 && ws::fx_::all[0] == "dirt/fx_dust_motes");
        Type_(ws::fx_::filterEdit, "leaves"); CHECK(W(ws::fx_::list)->kids.size() == 1); Type_(ws::fx_::filterEdit, "");
        ws::fx_::picked = "dirt/fx_dust_wind"; const size_t layers0 = g_t.layers.size(); Click("New FX layer with it"); Frame(3); CHECK(g_t.layers.size() == layers0 + 1 && Sel() && Sel()->type == st::LT_FX && Sel()->models.size() == 1);
        Layer* fl = Sel(); const int fid = fl->id; CHECK(fl->models[0].p[st::MP_Spacing] == 1024 && fl->p[7] == 48 && W(g_mrow[st::MP_Delay].label)->vis && !W(g_mrow[st::MP_ClipWidth].label)->vis && !W(g_mrow[st::MP_SizeLo].label)->vis);
        ws::fx_::picked = "dirt/fx_dust_motes"; Click("Add to selected FX layer"); CHECK(g_t.Find(fid)->models.size() == 2);
        g_t.Find(fid)->p[0] = 1; g_t.Find(fid)->p[5] = 0; Changed(); Frame(60);
        size_t fxn = 0; bool keys = true; for (auto& p : world) if (p.mat == "fx") { ++fxn; keys = keys && p.text.find("\"fxdef\" \"dirt/") != std::string::npos && p.text.find("\"delay\"") != std::string::npos && p.text.find("modelscale") == std::string::npos; }
        printf("  fx: %zu placed (%s)\n", fxn, W(g_status)->text.c_str()); CHECK(fxn > 0 && fxn <= 96 && keys && ClutterMatches() && g_fxPlaced == fxn && Clips() == 0);
        CHECK(W(ws::fx_::budget)->text.find(std::to_string(fxn) + " FX") != std::string::npos);
        // settings: time scale and outdoor reach the entities
        g_sel = fid; g_model = g_t.Find(fid)->models[0].id; g_layerDirty = true; Frame(2); Type_(g_mrow[st::MP_TimeScale].edit, "2"); Type_(g_mrow[st::MP_Outdoor].edit, "1"); Frame(60);
        size_t scaled = 0; for (auto& p : world) if (p.mat == "fx" && p.text.find("fx_dust_wind") != std::string::npos) scaled += p.text.find("\"timescale\" \"2\"") != std::string::npos && p.text.find("\"outdoor\" \"1\"") != std::string::npos; CHECK(scaled > 0 && ClutterMatches());
        // presets
        Type_(ws::fx_::presetName, "Windy dust"); Click("Save picked FX"); CHECK(ws::fx_::presets.size() == 1 && ws::fx_::presets[0].fx == "dirt/fx_dust_wind" && ws::fx_::presets[0].p[st::MP_TimeScale] == 2);
        { st::Model* m = g_t.Find(fid)->FindModel(g_model); m->p[st::MP_TimeScale] = 1; } ws::fx_::pickedPreset = 0; Click("Use on selected FX layer"); CHECK(g_t.Find(fid)->FindModel(g_model)->p[st::MP_TimeScale] == 2);
        ws::fx_::LoadPresets(); CHECK(ws::fx_::presets.size() == 1); ws::fx_::pickedPreset = 0; Click("Delete FX preset"); CHECK(ws::fx_::presets.empty());
        // saved with the terrain, and part of a biome
        { std::string err; const std::string t = SaveText(); CHECK(LoadText(t, err) && g_t.Find(fid) && g_t.Find(fid)->type == st::LT_FX && g_t.Find(fid)->models.size() == 2); }
        g_t.Find(fid)->on = false; Changed(); Frame(60); size_t left = 0; for (auto& p : world) left += p.mat == "fx"; CHECK(left == 0 && ClutterMatches());
    }
    Click("Remove patches from map"); paneVis = false; Frame(3); CHECK(win::proc == nullptr); A->OnUnload(); CHECK(filtered.empty() && !win::tipProc && !win::tipWnd && win::objects == 0 && win::dcs == 0 && !win::painted.empty());
    printf(fails ? "%d FAILED\n" : "plugin: all passed\n", fails); return fails != 0;
}
