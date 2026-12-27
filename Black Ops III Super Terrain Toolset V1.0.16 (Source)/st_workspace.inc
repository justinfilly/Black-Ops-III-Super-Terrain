// The Workspace: a second pane with bigger tools in tabs. Included by SuperTerrain.cpp inside its namespace, so it
// shares the panel's helpers (Btn, SetTip, Status...). First tab: the Material editor for tessellation materials.
//
// What it may write, and nothing else:
//   source_data\tess_materials.gdt               (a copy of the previous version is kept as tess_materials.gdt.bak)
//   texture_assets\super_terrain\tess_heights\   (height pictures it makes)
//   the plugin's own folder                      (preview pictures)
// Every other GDT and picture is only read.

namespace ws
{
    namespace fs = std::filesystem;

    // ---- state
    ModToolsPane pane = nullptr;
    ModToolsWidget status = nullptr, prefix = nullptr, scope = nullptr, found = nullptr, filter = nullptr, list = nullptr, title = nullptr, info = nullptr,
        sourceBox = nullptr, sizeBox = nullptr, chkInvert = nullptr, chkFlip = nullptr, preview = nullptr, unsaved = nullptr, btnMake = nullptr;
    enum { R_Depth, R_Offset, R_World, R_Fade, R_Cavity, R_Contrast, R_Smooth, R_Detail, R_AoMix, R_Count };
    struct RowDef { const char* name; double lo, hi; const char* tip; };
    const RowDef kRows[R_Count] = {
        { "Max depth", 0, 32, "How far the height map moves the surface, in world units. 2 to 4 suits ground; bricks and cobbles look good at 1 to 3." },
        { "Height offset", 0, 1, "Where the surface sits. 1 carves the dark parts down, so the top stays level with the collision and players do not sink into it. 0 raises the bright parts up instead." },
        { "World projection", 0, 2048, "0 follows the texture's UVs, which suits terrain patches. Above 0 the height map is laid from above, this many units per repeat, which closes gaps between brush faces." },
        { "Fade distance", 0, 20000, "Decals only: the parallax relief fades out beyond this distance, which saves performance. 0 keeps it at every distance." },
        { "Cavity", 0, 1, "Decals only: darkens the bottom of holes, so the relief reads better." },
        { "Contrast", 0.25, 4, "Makes the height map's highs higher and lows lower. 1 leaves it as it is." },
        { "Smoothing", 0, 0.02, "Softens the height map, so the tessellated surface has fewer sharp spikes." },
        { "Fine detail", 0, 1, "Only when the height comes from the normal map. Low keeps big shapes such as stones, high keeps small grain and cracks." },
        { "Occlusion mix", 0, 1, "Only when the height comes from the normal map. Darkens the cracks using the occlusion map, which usually makes the relief read better." } };
    Row rows[R_Count];

    stm::Library lib;                       // GDTs read by Find materials and picture lookups
    std::vector<std::string> foundNames;    // materials Find materials found, in file order
    std::vector<stm::Entry> book;           // tess_materials.gdt as it is in memory
    std::string bookOnDisk;                 // its text when last read or written, to notice changes made elsewhere
    bool bookLoaded = false, dirty = false, filling = false;
    std::string sel;                        // the selected tess material's name
    stm::HeightOptions hopt;
    int previewN = 0; std::wstring previewFile;
    std::unordered_map<std::string, std::string> imagePaths;   // image asset -> picture file relative to the game folder (plain)

    // one background job at a time; `then` runs on the main thread when it is done
    std::thread worker; std::atomic<bool> working{ false }, finished{ false }; std::function<void()> then;
    std::string jobName;

    const ModToolsUiApi* UI() { return rp::host->ui; }
    bool Open() { return pane && rp::host->PaneVisible(rp::self, pane); }
    void Say(const std::string& s) { if (status) UI()->SetLabelText(status, s.c_str()); }
    fs::path Root() { const wchar_t* r = rp::host->RadiantRoot ? rp::host->RadiantRoot(rp::self) : nullptr; fs::path p = r ? fs::path(std::wstring(r)) : fs::path(); while (!p.empty() && !p.has_filename() && p.has_relative_path()) p = p.parent_path(); return p; }
    fs::path BookPath() { return Root() / L"source_data" / L"tess_materials.gdt"; }
    fs::path HeightDir() { return Root() / L"texture_assets" / L"super_terrain" / L"tess_heights"; }
    std::string Rel(const fs::path& p) { std::string s = Utf8(p.lexically_relative(Root()).wstring()); for (auto& c : s) if (c == '/') c = '\\'; return s; }
    fs::path Abs(const std::string& rel) { std::string s = rel; for (auto& c : s) if (c == '\\') c = '/'; return Root() / fs::path(Wide(s)); }
    std::string Lower(std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }

    bool Run(const char* name, std::function<void()> work, std::function<void()> after)
    {
        if (working) { Say(std::string("Still busy: ") + jobName + ". Wait for it to finish."); return false; }
        if (worker.joinable()) worker.join();
        jobName = name; then = std::move(after); working = true; finished = false;
        worker = std::thread([w = std::move(work)] { w(); finished = true; });
        Say(std::string(name) + "..."); return true;
    }
    void TickJob() { if (working && finished) { worker.join(); working = false; finished = false; auto t = std::move(then); then = nullptr; if (t) t(); } }

    // ---- reading GDTs
    std::vector<fs::path> GdtFiles(const std::vector<std::wstring>& folders)
    {
        std::vector<fs::path> r; std::error_code ec;
        for (auto& f : folders)
        {
            const fs::path dir = Root() / f; if (!fs::is_directory(dir, ec)) continue;
            for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec))
            {
                if (ec) { ec.clear(); continue; }
                const fs::path& p = it->path(); if (Lower(Utf8(p.extension().wstring())) != ".gdt") continue;
                if (Lower(Utf8(p.filename().wstring())) == "tess_materials.gdt") continue;      // our own file is the book, never a source
                r.push_back(p);
            }
        }
        std::sort(r.begin(), r.end()); return r;
    }
    std::vector<std::wstring> Scope(int i)
    {
        switch (i) { case 0: return { L"texture_assets" }; case 1: return { L"source_data" }; case 2: return { L"model_export" }; default: return { L"texture_assets", L"source_data", L"model_export" }; }
    }
    // Reads the GDTs that mention `needle`, or every GDT when it is empty. Runs on the worker.
    int ReadInto(stm::Library& into, const std::vector<fs::path>& files, const std::vector<std::string>& needles, std::set<std::string>& done)
    {
        int n = 0;
        for (auto& p : files)
        {
            const std::string key = Utf8(p.wstring()); if (done.count(key)) continue;
            std::string text; if (!ReadFile_(p.wstring(), text)) continue;
            bool hit = needles.empty(); for (auto& s : needles) if (!hit && text.find(s) != std::string::npos) hit = true;
            if (!hit) continue;
            std::vector<stm::Entry> e; std::string err; if (!stm::ParseGdt(text, e, err)) continue;
            done.insert(key); into.Add(Rel(p), std::move(e)); ++n;
        }
        return n;
    }
    // Finds the image assets named, in the folders asked for, and remembers their picture files. Runs on the worker.
    void LookUpImages(stm::Library& in, std::vector<std::string> names, int scopeIndex)
    {
        names.erase(std::remove_if(names.begin(), names.end(), [&](const std::string& n) { return n.empty() || n[0] == '$' || in.Find(n); }), names.end());
        if (!names.empty())
        {
            std::vector<std::string> needles; for (auto& n : names) needles.push_back("\"" + n + "\" ( \"image.gdf\"");
            std::set<std::string> done; for (auto& f : in.files) done.insert(Utf8((Root() / Wide(f.first)).wstring()));
            ReadInto(in, GdtFiles(Scope(scopeIndex)), needles, done);
        }
    }

    // ---- the book: tess_materials.gdt
    bool LoadBook(std::string& why)
    {
        std::string text; book.clear(); bookOnDisk.clear(); bookLoaded = true; dirty = false;
        if (!ReadFile_(BookPath().wstring(), text)) { why = "tess_materials.gdt does not exist yet."; return true; }
        std::vector<stm::Entry> e; std::string err;
        if (!stm::ParseGdt(text, e, err)) { bookLoaded = false; why = "tess_materials.gdt could not be read (" + err + "). Nothing will be written to it until that is fixed."; return false; }
        book = std::move(e); bookOnDisk = text; why.clear(); return true;
    }
    bool SaveBook(std::string& why)
    {
        if (!bookLoaded) { why = "tess_materials.gdt was not read correctly, so it is not written."; return false; }
        const fs::path path = BookPath(); if (!stm::IsWritableGdt(Rel(path))) { why = "Refused to write anywhere but source_data\\tess_materials.gdt."; return false; }
        std::string now; const bool exists = ReadFile_(path.wstring(), now);
        if (exists && now != bookOnDisk) { why = "tess_materials.gdt was changed outside the workshop, for example in APE. Press Reload first, so those changes are not lost."; return false; }
        std::error_code ec; fs::create_directories(path.parent_path(), ec);
        if (exists && !WriteFile_((path.wstring() + L".bak"), now)) { why = "The backup tess_materials.gdt.bak could not be written, so nothing was changed."; return false; }
        const std::string text = stm::WriteGdt(book);
        if (!WriteFile_(path.wstring(), text)) { why = "tess_materials.gdt could not be written. Is it open or read-only?"; return false; }
        bookOnDisk = text; dirty = false; why.clear(); return true;
    }
    stm::Entry* Find(const std::string& name) { for (auto& e : book) if (e.name == name) return &e; return nullptr; }
    stm::Entry* Selected() { return sel.empty() ? nullptr : Find(sel); }
    stm::Entry* HeightOf(const stm::Entry& m) { return Find(stm::HeightImageOf(m)); }

    // ---- showing things
    void FillList()
    {
        filling = true; UI()->TreeClear(list);
        const std::string f = Lower(rp::EditText(filter)); ModToolsTreeItem pick = nullptr; int shown = 0;
        for (auto& e : book)
        {
            if (!e.IsMaterial() || (!f.empty() && Lower(e.name).find(f) == std::string::npos)) continue;
            ModToolsTreeItem it = UI()->TreeAdd(list, nullptr, e.name.c_str()); UI()->TreeSetItemId(it, ++shown); if (e.name == sel) pick = it;
        }
        if (pick) UI()->TreeSetCurrent(list, pick);
        filling = false;
    }
    void SetRow(int i, double v, bool show)
    {
        Row& r = rows[i]; for (ModToolsWidget w : { r.label, r.slider, r.edit }) UI()->SetVisible(w, show); if (!show) return;
        const RowDef& d = kRows[i]; filling = true;
        UI()->SliderSetValue(r.slider, static_cast<int>(std::lround((v - d.lo) / (d.hi - d.lo) * 1000))); UI()->SetEditText(r.edit, Num(v).c_str()); filling = false;
    }
    void ShowPreview(const std::wstring& file)
    {
        if (!preview) return;
        if (file.empty()) { UI()->SetLabelText(preview, ""); return; }
        std::string u = Utf8(file); for (auto& c : u) if (c == '\\') c = '/';
        UI()->SetLabelText(preview, ("<img src=\"file:///" + u + "\" width=\"220\" height=\"220\">").c_str());
    }
    void ShowSelected()
    {
        stm::Entry* m = Selected(); const bool on = m != nullptr; const stm::TessKind k = on ? stm::KindOf(*m) : stm::TK_None;
        for (ModToolsWidget w : { info, sourceBox, sizeBox, chkInvert, chkFlip }) UI()->SetVisible(w, on);
        UI()->SetLabelText(title, on ? ("<b>" + m->name + "</b>").c_str() : "Pick a material in the list to edit it.");
        UI()->SetLabelText(unsaved, dirty ? "<span style=\"color:#e0b040\">Unsaved changes. Press Save.</span>" : "");
        if (!on) { for (int i = 0; i < R_Count; ++i) SetRow(i, 0, false); ShowPreview(L""); return; }
        const stm::TessSettings s = stm::ReadSettings(*m); const bool tess = k == stm::TK_Tess;
        SetRow(R_Depth, s.depth, true); SetRow(R_Offset, s.offset, tess); SetRow(R_World, s.worldSize, tess); SetRow(R_Fade, s.fade, !tess); SetRow(R_Cavity, s.cavity, !tess);
        SetRow(R_Contrast, hopt.contrast, true); SetRow(R_Smooth, hopt.smooth, true); SetRow(R_Detail, hopt.detail, hopt.source == stm::HS_Normal); SetRow(R_AoMix, hopt.aoMix, hopt.source == stm::HS_Normal);
        UI()->SetVisible(chkFlip, hopt.source == stm::HS_Normal);
        const stm::Entry* h = HeightOf(*m); const std::string pic = h ? stm::Unescape(h->Get("baseImage")) : "";
        UI()->SetLabelText(info, (std::string(stm::KindName(k)) + (tess ? ", tessellated in game" : ", parallax decal") + "\nHeight picture: " + (pic.empty() ? "none" : pic)).c_str());
    }

    // ---- Find materials and make copies
    void ShowFound(int& can, int& have)
    {
        filling = true; UI()->TreeClear(found); can = have = 0;
        for (size_t i = 0; i < foundNames.size(); ++i)
        {
            stm::Entry e; std::string err; lib.Resolve(foundNames[i], e, err);
            const stm::TessKind k = stm::KindFor(e.Get("materialType")); const bool exists = Find(stm::TessName(foundNames[i])) != nullptr;
            std::string text = foundNames[i] + (k == stm::TK_None ? "   (cannot be made)" : exists ? "   (already made)" : std::string("   -> ") + stm::KindName(k));
            ModToolsTreeItem it = UI()->TreeAdd(found, nullptr, text.c_str()); UI()->TreeSetItemId(it, static_cast<int64_t>(i) + 1);
            UI()->TreeSetItemCheckable(it, 1); UI()->TreeSetItemChecked(it, k != stm::TK_None && !exists);
            can += k != stm::TK_None && !exists; have += exists;
        }
        filling = false;
    }
    void OnFind(void*)
    {
        std::string pre = rp::EditText(prefix); if (pre.empty()) { Say("Type the start of the names to look for, such as mw4_."); return; }
        const int sc = UI()->ComboCurrent(scope);
        auto out = std::make_shared<std::pair<stm::Library, std::vector<std::string>>>(); auto count = std::make_shared<int>(0);
        Run("Looking for materials", [out, count, pre, sc] {
            std::set<std::string> done; *count = ReadInto(out->first, GdtFiles(Scope(sc)), { "\"" + pre }, done);
            out->second = out->first.Materials(pre);
            std::vector<std::string> images; stm::Entry e; std::string err;
            for (auto& n : out->second) if (out->first.Resolve(n, e, err)) for (const char* s : { "occMap", "cosinePowerMap", "colorMap" }) images.push_back(e.Get(s));
            LookUpImages(out->first, images, sc);
        }, [out, count, pre] {
            lib = std::move(out->first); foundNames = std::move(out->second);
            int can = 0, have = 0; ShowFound(can, have);
            Say("Found " + std::to_string(foundNames.size()) + " materials starting with " + pre + " in " + std::to_string(*count) + " GDTs. " + std::to_string(can) + " ticked to make" + (have ? ", " + std::to_string(have) + " made before" : "") + ". The GDTs were only read.");
        });
    }
    void OnMake(void*)
    {
        if (foundNames.empty()) { Say("Press Find materials first."); return; }
        std::string why; if (!LoadBook(why)) { Say(why); return; }
        std::vector<stm::Entry> resolved; resolved.reserve(foundNames.size());
        for (int i = 0, n = UI()->TreeChildCount(found, nullptr); i < n; ++i)
        {
            ModToolsTreeItem it = UI()->TreeChild(found, nullptr, i); if (!UI()->TreeItemChecked(it)) continue;
            const int64_t id = UI()->TreeItemId(it); if (id < 1 || id > static_cast<int64_t>(foundNames.size())) continue;
            stm::Entry e; std::string err; if (lib.Resolve(foundNames[id - 1], e, err)) resolved.push_back(std::move(e));
        }
        if (resolved.empty()) { Say("Nothing is ticked."); return; }
        std::vector<const stm::Entry*> ptrs; for (auto& e : resolved) ptrs.push_back(&e);
        const stm::Entry* tmpl = nullptr; for (auto& f : lib.files) for (auto& e : f.second) if (!tmpl && e.IsImage() && e.Get("semantic") == "revealMap") tmpl = &e;
        const stm::AddReport r = stm::AddTessCopies(book, ptrs, [](const std::string& n) { return lib.Find(n); }, tmpl);
        int fixed = 0; for (auto& e : book) if (e.IsMaterial()) fixed += stm::FixSlots(e, [](const std::string& n) { return lib.Find(n); });
        // An occlusion picture that no GDT defines fails the build with a blank image (some stock materials name one
        // that was never shipped). Occlusion is optional, so the tess copy goes without it. Every GDT is searched first.
        std::vector<stm::Entry*> copies; std::vector<std::string> occ;
        for (auto& o : resolved) if (stm::Entry* c = Find(stm::TessName(o.name))) { const std::string& v = c->Get("occMap"); if (!v.empty() && v[0] != '$' && !Find(v) && !lib.Find(v)) { copies.push_back(c); occ.push_back(v); } }
        if (!occ.empty()) LookUpImages(lib, occ, 3);
        std::string noOcc; int occCleared = 0;
        for (auto* c : copies) { const std::string v = c->Get("occMap"); if (Find(v) || lib.Find(v)) continue; c->Set("occMap", ""); ++occCleared; if (noOcc.empty()) noOcc = v; rp::Log("tess: %s named %s for occlusion, which no GDT defines; cleared", c->name.c_str(), v.c_str()); }
        fixed += occCleared;
        if ((r.added || fixed) && !SaveBook(why)) { Say(why); LoadBook(why); return; }
        std::string s = "Made " + std::to_string(r.added) + " tessellation materials in source_data\\tess_materials.gdt."; if (r.kept) s += " " + std::to_string(r.kept) + " were there already and kept their settings.";
        if (fixed > occCleared) s += " Repaired " + std::to_string(fixed - occCleared) + " texture slots that held the wrong kind of image.";
        if (occCleared) s += " Cleared the Ambient Occlusion Map on " + std::to_string(occCleared) + (occCleared == 1 ? " copy" : " copies") + " because no GDT defines its picture (" + noOcc + ").";
        if (r.refused) s += " " + std::to_string(r.refused) + " could not be made, for example " + r.notes.front() + ".";
        Say(s + (r.added || fixed ? " Press Update asset database, then they show up in Radiant." : "")); FillList(); ShowSelected();
        int can = 0, have = 0; ShowFound(can, have);      // made ones are now marked and unticked
    }

    // ---- editing
    void OnList(void*, int)
    {
        if (filling) return; ModToolsTreeItem it = UI()->TreeCurrent(list); if (!it) return;
        char b[512]; UI()->TreeItemText(it, 0, b, sizeof b); sel = b; ShowSelected();
        if (stm::Entry* m = Selected()) if (stm::Entry* h = HeightOf(*m)) { const fs::path p = Abs(stm::Unescape(h->Get("baseImage"))); std::error_code ec; ShowPreview(Lower(Utf8(p.extension().wstring())) == ".png" && fs::exists(p, ec) ? p.wstring() : L""); }
    }
    void OnFilter(void*, int) { FillList(); }
    void SetValue(int i, double v)
    {
        const RowDef& d = kRows[i]; v = std::clamp(v, d.lo, d.hi);
        if (i >= R_Contrast) { (i == R_Contrast ? hopt.contrast : i == R_Smooth ? hopt.smooth : i == R_Detail ? hopt.detail : hopt.aoMix) = v; ShowSelected(); return; }
        stm::Entry* m = Selected(); if (!m) return;
        stm::TessSettings s = stm::ReadSettings(*m); (i == R_Depth ? s.depth : i == R_Offset ? s.offset : i == R_World ? s.worldSize : i == R_Fade ? s.fade : s.cavity) = v;
        stm::WriteSettings(*m, s); dirty = true; ShowSelected();
    }
    void OnRowSlider(void* u, int v) { if (filling) return; const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); const RowDef& d = kRows[i]; SetValue(i, d.lo + (d.hi - d.lo) * v / 1000.0); }
    void OnRowEdit(void* u, int) { if (filling) return; const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); double v; if (ParseNum(rp::EditText(rows[i].edit), v)) SetValue(i, v); }
    void OnSource(void*, int v) { if (filling) return; hopt.source = std::clamp(v, 0, stm::HS_Count - 1); ShowSelected(); }
    void OnSize(void*, int v) { if (filling) return; hopt.maxSide = 512 << std::clamp(v, 0, 3); }
    void OnInvert(void*, int v) { if (!filling) hopt.invert = v != 0; }
    void OnFlip(void*, int v) { if (!filling) hopt.flipGreen = v != 0; }
    void OnSave(void*) { std::string why; if (!Selected() && !dirty) { Say("Nothing to save."); return; } if (SaveBook(why)) Say("Saved source_data\\tess_materials.gdt. The old version is in tess_materials.gdt.bak."); else Say(why); ShowSelected(); }
    void OnReload(void*) { std::string why; LoadBook(why); Say(why.empty() ? "Read source_data\\tess_materials.gdt again. Unsaved changes were dropped." : why); FillList(); ShowSelected(); }

    // Builds the height picture for the selected material. save = write it and point the material at it.
    void MakeHeight(bool save)
    {
        stm::Entry* m = Selected(); if (!m) { Say("Pick a material in the list first."); return; }
        const std::string name = m->name; const stm::HeightOptions o = hopt;
        std::vector<std::string> want = { m->Get("occMap"), m->Get("cosinePowerMap"), m->Get("colorMap"), m->Get("normalMap") };
        for (auto it = want.begin(); it != want.end();) { if (imagePaths.count(*it)) it = want.erase(it); else ++it; }
        auto paths = std::make_shared<std::unordered_map<std::string, std::string>>(imagePaths);
        auto result = std::make_shared<st::Image>(); auto err = std::make_shared<std::string>();
        const std::string occ = m->Get("occMap"), gloss = m->Get("cosinePowerMap"), colour = m->Get("colorMap"), normal = m->Get("normalMap");
        const int sc = scope ? UI()->ComboCurrent(scope) : 3;
        auto libCopy = std::make_shared<stm::Library>(lib);
        Run(save ? "Making the height map" : "Making a preview", [=] {
            if (!want.empty()) { LookUpImages(*libCopy, want, sc); for (auto& n : want) if (const stm::Entry* e = libCopy->Find(n)) (*paths)[n] = stm::Unescape(e->Get("baseImage")); }
            auto load = [&](const std::string& asset, int channel, st::Image& im) -> bool {
                auto it = paths->find(asset); if (asset.empty() || it == paths->end() || it->second.empty()) { *err = "The material has no picture for that source."; return false; }
                if (Lower(Utf8(fs::path(Wide(it->second)).extension().wstring())) != ".png") { *err = it->second + " is not a PNG, and only PNG pictures can be processed here."; return false; }
                std::string bytes; if (!ReadFile_(Abs(it->second).wstring(), bytes)) { *err = "Could not open " + it->second + "."; return false; }
                return st::DecodePng(bytes, im, *err, channel);
            };
            st::Image h;
            if (o.source == stm::HS_Normal)
            {
                st::Image r, g; if (!load(normal, 0, r) || !load(normal, 1, g)) return;
                const int side = std::max(r.w, r.h); if (side > o.maxSide) { const double f = double(o.maxSide) / side; stm::ResizeTo(r, std::max(1, int(r.w * f)), std::max(1, int(r.h * f))); stm::ResizeTo(g, r.w, r.h); }
                if (!stm::HeightFromNormals(r, g, o.flipGreen, o.detail, h, *err)) return;
                stm::HeightOptions lv; stm::Finish(h, lv);      // levels first, so the occlusion mix works on 0..1
                st::Image ao; std::string ignore;
                if (o.aoMix > 0 && load(occ, -1, ao)) { stm::ResizeTo(ao, h.w, h.h); for (size_t i = 0; i < h.px.size(); ++i) h.px[i] *= float(1 - o.aoMix + o.aoMix * ao.px[i]); }
                err->clear();
            }
            else if (!load(o.source == stm::HS_Occlusion ? occ : o.source == stm::HS_Gloss ? gloss : colour, -1, h)) return;
            const int side = std::max(h.w, h.h); if (side > o.maxSide) { const double f = double(o.maxSide) / side; stm::ResizeTo(h, std::max(1, int(h.w * f)), std::max(1, int(h.h * f))); }
            stm::Finish(h, o); *result = std::move(h);
        }, [=] {
            for (auto& p : *paths) imagePaths[p.first] = p.second;
            if (result->Empty()) { Say(err->empty() ? "The height map could not be made." : *err); return; }
            // preview: a small copy in the plugin's folder, a new name each time so Qt does not show an old one
            st::Image small = *result; stm::ResizeTo(small, 220, 220);
            const std::wstring dir = rp::PluginDir() + L"\\preview"; std::error_code ec; fs::create_directories(fs::path(dir), ec);
            if (!previewFile.empty()) fs::remove(fs::path(previewFile), ec);
            previewFile = dir + L"\\height_" + std::to_wstring(++previewN) + L".png";
            if (WriteFile_(previewFile, stm::EncodePngGray8(small))) ShowPreview(previewFile);
            if (!save) { Say("Preview made: " + std::to_string(result->w) + " x " + std::to_string(result->h) + ". Bright is the surface, dark is carved. Press Save height map to use it."); return; }
            stm::Entry* mm = Find(name); if (!mm) { Say("That material is no longer in the list."); return; }
            fs::create_directories(HeightDir(), ec);
            const fs::path file = HeightDir() / Wide(name + "_h.png");
            if (!WriteFile_(file.wstring(), stm::EncodePngGray8(*result))) { Say("Could not write " + Rel(file) + "."); return; }
            const std::string img = stm::HeightImageName(name); stm::Entry* h = Find(img);
            const stm::Entry* tmpl = nullptr; for (auto& e : book) if (!tmpl && e.IsImage()) tmpl = &e;
            if (h) h->Set("baseImage", stm::Escape(Rel(file))); else book.push_back(stm::HeightImage(img, Rel(file), tmpl));
            if (stm::KindOf(*mm) == stm::TK_Tess) mm->Set("alphaRevealMap", img); else mm->Set("colorMap01", img);
            std::string why; if (SaveBook(why)) Say("Saved the height map as " + Rel(file) + " and pointed " + name + " at it. Update the asset database to see it in Radiant."); else { dirty = true; Say(why); }
            ShowSelected();
        });
    }
    void OnPreview(void*) { MakeHeight(false); }
    void OnMakeHeight(void*) { MakeHeight(true); }
    void OnUseGround(void*)
    {
        stm::Entry* m = Selected(); if (!m) { Say("Pick a material in the list first."); return; }
        if (stm::KindOf(*m) != stm::TK_Tess) { Say("Only lit_tess materials can be the ground. Decal versions go on Blend Material layers."); return; }
        if (g_matEdit) { U()->SetEditText(g_matEdit, m->name.c_str()); OnMaterial(nullptr, 0); }
        Say(m->name + " is now the terrain's ground material. Press Build in map on the Super Terrain panel.");
    }
    void OnUpdateDb(void*)
    {
#ifdef _WIN32
        const std::wstring exe = (Root() / L"gdtdb" / L"gdtdb.exe").wstring(); std::wstring cmd = L"\"" + exe + L"\" /update";
        STARTUPINFOW si = {}; si.cb = sizeof si; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE; PROCESS_INFORMATION pi = {};
        if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, (Root() / L"gdtdb").wstring().c_str(), &si, &pi)) { Say("gdtdb.exe could not be started. Restarting Radiant from the launcher does the same."); return; }
        CloseHandle(pi.hThread); HANDLE proc = pi.hProcess;
        Run("Updating the asset database", [proc] { WaitForSingleObject(proc, 10 * 60 * 1000); CloseHandle(proc); }, [] { Say("Asset database updated. New materials appear in Radiant's texture browser; reopen it or restart Radiant if they do not."); });
#else
        Say("Updating the asset database only works on Windows.");
#endif
    }

    // ======================================================================== Rules graph tab
    // Edits the alpha or colour graph of the layer picked in the Super Terrain panel. The graph lives in that layer, so it
    // is saved with the map, goes into biomes, and Undo on the panel takes graph edits back too.
    namespace gt
    {
        ModToolsWidget page = nullptr, canvas = nullptr, canvasFilter = nullptr, palette = nullptr, modeBox = nullptr, chkOn = nullptr, layerLabel = nullptr, about = nullptr, msg = nullptr,
            chkInvert = nullptr, refBox = nullptr, propTitle = nullptr, btnDel = nullptr;
        Row prow[st::kNodeParams];
        stg::Canvas cv; bool colour = false; int layerId = -1; bool colourShown = false;
        std::unordered_map<int, stg::Thumb> thumbs; bool thumbsDirty = true, redraw = true, filling = false; ULONGLONG evalAt = 0;
        std::vector<int> refIds; int tabIndex = -1; ModToolsWidget tabs = nullptr; ModToolsWidget filter = nullptr;
        std::vector<uint32_t> pixels;

        Layer* Target() { return Ruled(); }
        st::Graph* G() { Layer* l = Target(); return l ? (colour ? &l->colorGraph : &l->alphaGraph) : nullptr; }
        st::GNode* Node() { st::Graph* g = G(); return g ? g->Find(cv.selected) : nullptr; }
        bool Visible() { return Open() && tabs && UI()->TabCurrent(tabs) == tabIndex; }
        void Say_(const std::string& s) { if (msg) UI()->SetLabelText(msg, s.c_str()); }
        std::string Title()
        {
            Layer* l = Target(); if (!l) return "";
            return (l->name.empty() ? std::string("Layer") : l->name) + (l->type == st::LT_Material && !l->material.empty() ? " (" + l->material + ")" : "") + (colour ? ":  Material Color Rules" : ":  Material Alpha Rules");
        }
        void Draw()
        {
            redraw = false; if (!canvas) return; int w = 0, h = 0;
            if (!qx::Size(canvas, w, h)) { UI()->SetLabelText(canvas, "The node canvas could not start here (see RadiantPlugins.log). The palette and properties still work."); return; }
            st::Graph* g = G(); st::Graph none; if (!g) { cv.selected = 0; }
            if (stg::RenderCanvas(cv, g ? *g : none, w, h, thumbs, g ? Title() : "Pick a Blend Material or Clutter layer in the Super Terrain panel.", pixels)) qx::Show(canvas, pixels.data(), w, h);
        }
        void Thumbs()
        {
            thumbsDirty = false; thumbs.clear(); Layer* l = Target(); st::Graph* g = G(); if (!l || !g || g_h.size() != size_t(g_t.N()) * g_t.N()) return;
            std::unordered_map<int, st::NodeField> all; st::NodeField f; st::EvalGraph(g_t, *l, *g, g_h, f, &all);
            for (auto& a : all) thumbs[a.first] = stg::MakeThumb(a.second, g_t.N(), 96);
            redraw = true;
        }
        void SetParamRow(int i, const st::ParamDef* d, double v)
        {
            Row& r = prow[i]; for (ModToolsWidget w : { r.label, r.slider, r.edit }) UI()->SetVisible(w, d != nullptr); if (!d) return;
            UI()->SetLabelText(r.label, d->name); UI()->SliderSetValue(r.slider, static_cast<int>(std::lround((v - d->lo) / (d->hi - d->lo) * 1000))); UI()->SetEditText(r.edit, Num(v).c_str());
        }
        void ShowProps()
        {
            filling = true; st::GNode* n = Node(); const st::NodeDef* d = n ? &st::NodeInfo(n->type) : nullptr;
            UI()->SetLabelText(propTitle, d ? ("<b>" + std::string(d->name) + "</b>").c_str() : "Click a node to change its settings.");
            UI()->SetLabelText(about, d ? d->about : "Drag from a node's output (right) to another node's input (left) to link them. Drag a link off an input to remove it. Drag empty space to move around, and use the wheel to zoom.");
            for (int i = 0; i < st::kNodeParams; ++i) SetParamRow(i, d && i < d->params ? &d->p[i] : nullptr, n ? n->p[i] : 0);
            const bool canInvert = d && d->out != st::NK_None; UI()->SetVisible(chkInvert, canInvert); if (canInvert) UI()->SetChecked(chkInvert, n->invert);
            UI()->SetVisible(btnDel, n != nullptr);
            const bool ref = n && n->type == st::NT_NearLayer; UI()->SetVisible(refBox, ref);
            if (ref) { refIds.assign(1, 0); UI()->ComboClear(refBox); UI()->ComboAdd(refBox, "Choose a layer"); int at = 0; Layer* me = Target(); for (auto& o : g_t.layers) if (o.type == st::LT_Material && (!me || o.id != me->id)) { if (o.id == n->ref) at = static_cast<int>(refIds.size()); refIds.push_back(o.id); UI()->ComboAdd(refBox, o.name.c_str()); } UI()->ComboSetCurrent(refBox, at); }
            filling = false;
        }
        void ShowLayer()
        {
            Layer* l = Target(); filling = true;
            std::string t = l ? "<b>" + (l->name.empty() ? std::string("Layer") : l->name) + "</b>" : "Pick a Blend Material or Clutter layer in the Super Terrain panel.";
            if (l && colour && l->type != st::LT_Material) t += "<br>Color rules only work on Blend Material layers.";
            UI()->SetLabelText(layerLabel, t.c_str());
            st::Graph* g = G(); UI()->SetVisible(chkOn, g != nullptr); if (g) UI()->SetChecked(chkOn, g->on);
            filling = false;
            if (g && !g->nodes.empty()) { int w = 0, h = 0; if (qx::Size(canvas, w, h)) cv.Frame(*g, w, h); }
            if (g && !g->Find(cv.selected)) cv.selected = 0;
            ShowProps(); thumbsDirty = true; redraw = true;
        }
        void FillPalette()
        {
            if (!palette) return; filling = true; UI()->TreeClear(palette); const std::string f = Lower(filter ? rp::EditText(filter) : std::string());
            for (auto& grp : stg::Palette(colour))
            {
                ModToolsTreeItem top = nullptr;
                for (int t : grp.second)
                {
                    if (!f.empty() && Lower(st::NodeInfo(t).name).find(f) == std::string::npos && Lower(grp.first).find(f) == std::string::npos) continue;
                    if (!top) top = UI()->TreeAdd(palette, nullptr, grp.first.c_str());
                    ModToolsTreeItem it = UI()->TreeAdd(palette, top, st::NodeInfo(t).name); UI()->TreeSetItemId(it, t + 1);
                }
                if (top) UI()->TreeSetExpanded(top, 1);
            }
            filling = false;
        }
        // an edit to the graph. The graph was already changed; `before` is how it was, for Undo
        void Commit(const st::Graph& before, bool rework)
        {
            Layer* l = Target(); st::Graph* g = G(); if (!l || !g) return;
            st::Graph after = *g; *g = before; PushUndo(rework ? "" : "graph" + std::to_string(l->id)); l = Target(); g = G(); if (!g) return; *g = after;
            if (rework) { Changed(); g_layerDirty = true; thumbsDirty = true; evalAt = 0; }
            ShowProps(); redraw = true;
        }
        void SameNodes(const st::Graph& a, const st::Graph& b, bool& same, bool& moved)
        {
            same = a.nodes.size() == b.nodes.size(); moved = false;
            for (auto& n : a.nodes) { const st::GNode* m = b.Find(n.id); if (!m) { same = false; continue; } if (m->x != n.x || m->y != n.y) moved = true; if (m->type != n.type || m->ref != n.ref || m->invert != n.invert || !std::equal(n.in, n.in + st::kNodeInputs, m->in) || !std::equal(n.p, n.p + st::kNodeParams, m->p)) same = false; }
        }
        // the mouse on the canvas, in its own pixels. type: 2 press, 3 release, 5 move, 4 double click, 31 wheel
        st::Graph pressed; bool down = false;
        int CanvasAt(int type, double x, double y, int button, double wheelSteps)
        {
            st::Graph* g = G(); if (!g) return 0;
            switch (type)
            {
            case 2: pressed = *g; down = true; if (cv.Press(*g, x, y, button)) { /* a link was picked up: kept for the release */ } ShowProps(); redraw = true; Say_(cv.message); return 1;
            case 5: if (!down) return 0; cv.Move(*g, x, y); redraw = true; return 1;
            case 3:
            {
                if (!down) return 0; down = false; cv.Release(*g, x, y); Say_(cv.message);
                bool same = true, moved = false; SameNodes(pressed, *g, same, moved);
                if (!same) Commit(pressed, true); else if (moved) Commit(pressed, false); else { ShowProps(); redraw = true; }
                return 1;
            }
            case 4:
            {
                const stg::Hit h = cv.HitTest(*g, x, y); if (h.part != stg::P_None) return 1;
                ModToolsTreeItem it = UI()->TreeCurrent(palette); const int t = it ? static_cast<int>(UI()->TreeItemId(it)) - 1 : -1;
                if (t < 0) { Say_("Pick a node in the list on the left first, then double-click the canvas to put it there."); return 1; }
                const st::Graph before = *g; st::GNode& n = st::AddNode(*g, t, cv.GX(x) - stg::Canvas::kW / 2, cv.GY(y) - 12); cv.selected = n.id; Commit(before, true); return 1;
            }
            case 31: cv.Wheel(x, y, wheelSteps); redraw = true; return 1;
            }
            return 0;
        }
        int OnCanvas(void*, ModToolsWidget, int type)
        {
            if (type == 14 || type == 17) { redraw = true; return 0; }     // resize, show
            if (type != 2 && type != 3 && type != 4 && type != 5 && type != 31) return 0;
            int x = 0, y = 0; if (!qx::Cursor(canvas, x, y)) return 0;
            const int button = (GetKeyState(VK_LBUTTON) & 0x8000) ? 0 : (GetKeyState(VK_MBUTTON) & 0x8000) ? 1 : (GetKeyState(VK_RBUTTON) & 0x8000) ? 2 : 0;
            return CanvasAt(type, x, y, button, g_wheelDelta / 120.0);
        }
        void Add(int type)
        {
            st::Graph* g = G(); if (!g) { Say_("Pick a Blend Material or Clutter layer in the Super Terrain panel first."); return; }
            const st::Graph before = *g; int w = 600, h = 400; qx::Size(canvas, w, h);
            const st::GNode* from = g->Find(cv.selected); double x = cv.GX(w / 2.0) - stg::Canvas::kW / 2, y = cv.GY(h / 2.0) - 40;
            if (from) { x = from->x + stg::Canvas::kW + 60; y = from->y; }
            const int fromId = from ? from->id : 0; st::GNode& n = st::AddNode(*g, type, x, y); const int id = n.id;
            if (fromId && st::NodeInfo(type).inputs > 0) st::Connect(*g, fromId, id, 0);      // after the selected node
            cv.selected = id; Commit(before, true);
            Say_(std::string(st::NodeInfo(type).name) + " added" + (fromId && st::NodeInfo(type).inputs > 0 && g->Find(id) && g->Find(id)->in[0] == fromId ? ", reading the node that was selected." : "."));
        }
        void OnAdd(void*) { ModToolsTreeItem it = UI()->TreeCurrent(palette); const int t = it ? static_cast<int>(UI()->TreeItemId(it)) - 1 : -1; if (t < 0) { Say_("Pick a node in the list first, such as Slope or Noise."); return; } Add(t); }
        void OnFilter(void*, int) { FillPalette(); }
        void OnDelete(void*) { st::Graph* g = G(); st::GNode* n = Node(); if (!g || !n) return; const st::Graph before = *g; st::RemoveNode(*g, n->id); cv.selected = 0; Commit(before, true); }
        void OnExample(void*)
        {
            st::Graph* g = G(); if (!g) { Say_("Pick a Blend Material or Clutter layer in the Super Terrain panel first."); return; }
            const st::Graph before = *g; *g = st::StarterGraph(colour); cv.Arrange(*g); int w = 600, h = 400; qx::Size(canvas, w, h); cv.Frame(*g, w, h); cv.selected = 0; Commit(before, true);
            Say_(colour ? "Example: noise turned into colour, from brown to white. White leaves the material as it is." : "Example: noise on flat ground. Change the nodes, or press Undo on the Super Terrain panel to go back.");
        }
        void OnArrange(void*) { st::Graph* g = G(); if (!g) return; const st::Graph before = *g; cv.Arrange(*g); int w = 600, h = 400; qx::Size(canvas, w, h); cv.Frame(*g, w, h); Commit(before, false); }
        void OnFrame(void*) { st::Graph* g = G(); if (!g) return; int w = 600, h = 400; qx::Size(canvas, w, h); cv.Frame(*g, w, h); redraw = true; }
        void OnClear(void*) { st::Graph* g = G(); if (!g || g->nodes.empty()) return; const st::Graph before = *g; *g = st::Graph(); cv.selected = 0; Commit(before, true); Say_("Graph cleared. The layer's Rules list counts again. Undo on the Super Terrain panel brings the graph back."); }
        void OnOn(void*, int v) { if (filling) return; st::Graph* g = G(); if (!g) return; const st::Graph before = *g; g->on = v != 0; Commit(before, true); }
        void OnMode(void*, int v) { if (filling) return; colour = v == 1; FillPalette(); ShowLayer(); }
        void OnInvert(void*, int v) { if (filling) return; st::Graph* g = G(); st::GNode* n = Node(); if (!g || !n) return; const st::Graph before = *g; n->invert = v != 0; Commit(before, true); }
        void OnRef(void*, int v) { if (filling) return; st::Graph* g = G(); st::GNode* n = Node(); if (!g || !n || v < 0 || v >= static_cast<int>(refIds.size())) return; const st::Graph before = *g; n->ref = refIds[size_t(v)]; Commit(before, true); }
        void SetParam(int i, double v)
        {
            st::Graph* g = G(); st::GNode* n = Node(); if (!g || !n || i >= st::NodeInfo(n->type).params) return; const st::ParamDef& d = st::NodeInfo(n->type).p[i];
            v = std::min(d.hi, std::max(d.lo, v)); if (d.whole) v = std::floor(v + 0.5); if (v == n->p[i]) return;
            Layer* l = Target(); PushUndo("node" + std::to_string(l ? l->id : 0) + "." + std::to_string(n->id) + "." + std::to_string(i)); g = G(); n = Node(); if (!n) return;
            n->p[i] = v; Changed(); thumbsDirty = true; evalAt = GetTickCount64() + 120; filling = true; UI()->SetEditText(prow[i].edit, Num(v).c_str()); filling = false;
        }
        void OnSlider(void* u, int pos) { if (filling) return; st::GNode* n = Node(); const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); if (!n || i >= st::NodeInfo(n->type).params) return; const st::ParamDef& d = st::NodeInfo(n->type).p[i]; SetParam(i, d.lo + (d.hi - d.lo) * pos / 1000.0); }
        void OnEdit(void* u, int) { if (filling) return; const int i = static_cast<int>(reinterpret_cast<intptr_t>(u)); char* end = nullptr; const std::string t = rp::EditText(prow[i].edit); const double v = std::strtod(t.c_str(), &end); if (end == t.c_str()) return; SetParam(i, v); ShowProps(); }

        void Build(ModToolsWidget tabWidget)
        {
            const ModToolsUiApi* ui = UI(); const ModToolsHostApi* h = rp::host; tabs = tabWidget;
            page = ui->Widget(nullptr); ModToolsWidget pv = ui->VBox(page); ui->LayoutMargins(pv, 6, 6, 6, 6); ui->LayoutSpacing(pv, 5);
            layerLabel = ui->Label("", page); ui->SetWordWrap(layerLabel, 1); SetTip(layerLabel, "The graph belongs to the layer picked in the Super Terrain panel. Pick another layer there to edit its graph.");
            modeBox = ui->ComboBox(page); ui->ComboAdd(modeBox, "Material Alpha Rules"); ui->ComboAdd(modeBox, "Material Color Rules"); h->OnChanged(rp::self, modeBox, OnMode, nullptr);
            SetTip(modeBox, "Material Alpha Rules decide where the layer shows. They take the place of its Rules list while the graph is on.\nMaterial Color Rules tint a Blend Material layer through its patches' vertex colour.");
            chkOn = Check(page, "Use this graph", true, OnOn, "Untick to switch the graph off and use the layer's Rules list again, without losing the graph.");
            RowOf(pv, { layerLabel, modeBox, chkOn });
            ModToolsWidget split = ui->Splitter(1, page);
            // left: palette and properties
            ModToolsWidget left = ui->Widget(nullptr), lb = ui->VBox(left); ui->LayoutMargins(lb, 0, 0, 4, 0); ui->LayoutSpacing(lb, 5);
            Head(left, lb, "Nodes", "Pick a node, then press Add node or double-click the canvas where it should go.");
            filter = ui->LineEdit("", left); ui->SetPlaceholder(filter, "Search nodes"); SetTip(filter, "Shows only nodes whose name contains this."); h->OnChanged(rp::self, filter, OnFilter, nullptr); ui->BoxAddWidget(lb, filter, 0);
            palette = ui->TreeWidget(1, left); ui->SetMinimumHeight(palette, 160); SetTip(palette, "Terrain: shapes of the ground. Patterns: noise, cells and waves. Nearby: other layers, roads and buildings. Adjust and Math: change and combine. Output: where the result goes."); ui->BoxAddWidget(lb, palette, 1);
            RowOf(lb, { Btn(left, "Add node", OnAdd, "Adds the node picked above. When a node is selected on the canvas, the new one reads it."), Btn(left, "Start from example", OnExample, "Replaces this graph with a small working example to build on. Undo on the Super Terrain panel brings the old one back.") });
            Head(left, lb, "Properties", "Settings of the node selected on the canvas.");
            propTitle = ui->Label("", left); ui->BoxAddWidget(lb, propTitle, 0);
            about = ui->Label("", left); ui->SetWordWrap(about, 1); ui->BoxAddWidget(lb, about, 0);
            ModToolsWidget grid = ui->Grid(); ui->LayoutMargins(grid, 0, 0, 0, 0); ui->LayoutSpacing(grid, 4);
            for (int i = 0; i < st::kNodeParams; ++i) prow[i] = MakeRow(left, grid, i, "", OnSlider, OnEdit, i, [i] { st::GNode* n = Node(); if (!n || i >= st::NodeInfo(n->type).params) return std::string(); const st::ParamDef& d = st::NodeInfo(n->type).p[i]; return std::string(d.tip ? d.tip : "") + "\nRange: " + Num(d.lo) + " to " + Num(d.hi); });
            ui->BoxAddLayout(lb, grid, 0);
            refBox = ui->ComboBox(left); SetTip(refBox, "The Blend Material layer this node looks at."); h->OnChanged(rp::self, refBox, OnRef, nullptr); ui->BoxAddWidget(lb, refBox, 0);
            chkInvert = Check(left, "Invert", false, OnInvert, "Turns this node's result around: 1 becomes 0 and 0 becomes 1.");
            btnDel = Btn(left, "Delete node", OnDelete, "Removes the selected node and its links.");
            RowOf(lb, { chkInvert, btnDel });
            lb = PageOf(lb); ui->BoxAddStretch(lb, 0);
            // right: the canvas
            ModToolsWidget right = ui->Widget(nullptr), rb = ui->VBox(right); ui->LayoutMargins(rb, 4, 0, 0, 0); ui->LayoutSpacing(rb, 4);
            canvas = ui->Label("", right); ui->SetMinimumSize(canvas, 320, 360); ui->BoxAddWidget(rb, canvas, 1);
            canvasFilter = h->MakeEventFilter ? h->MakeEventFilter(rp::self, OnCanvas, nullptr) : nullptr; if (canvasFilter) ui->InstallFilter(canvas, canvasFilter);
            RowOf(rb, { Btn(right, "Arrange", OnArrange, "Lines the nodes up in columns, from the inputs on the left to the output on the right."), Btn(right, "Frame all", OnFrame, "Fits every node in view."), Btn(right, "Clear graph", OnClear, "Removes every node. The layer's Rules list counts again.") });
            msg = ui->Label("", right); ui->SetWordWrap(msg, 1); ui->BoxAddWidget(rb, msg, 0);
            ui->SplitterAdd(split, left, 0); ui->SplitterAdd(split, right, 1);
            ui->BoxAddWidget(pv, split, 1);
            tabIndex = ui->TabAdd(tabWidget, page, "Rules graph");
            FillPalette(); ShowLayer();
        }
        void Tick()
        {
            Layer* l = Target(); const int id = l ? l->id : 0;
            if (id != layerId) { layerId = id; ShowLayer(); }
            if (!Visible()) return;
            if (thumbsDirty && GetTickCount64() >= evalAt) Thumbs();
            if (redraw) Draw();
        }
    }

    // ======================================================================== Base materials library
    // A base material is a saved look: a _tess material with its settings, given a name and a group such as Rain or Desert.
    // Saving one makes its own copy in tess_materials.gdt (bm_<name>_tess), so two presets of the same material can differ.
    // The presets are small text files in the plugin's base_materials folder, so they can be copied to another PC.
    namespace lib_
    {
        struct Preset { std::string name, group, material, base, notes; double depth = 2, offset = 1, world = 0, fade = 2000, cavity = 0; std::wstring file; };
        std::vector<Preset> all; ModToolsWidget tree = nullptr, details = nullptr, nameEdit = nullptr, groupEdit = nullptr, notesEdit = nullptr, from = nullptr, say = nullptr;
        int picked = -1;
        std::wstring Dir() { return rp::PluginDir() + L"\\base_materials"; }
        std::string Slug(const std::string& s) { std::string o; for (char c : Lower(s)) { if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o += c; else if (!o.empty() && o.back() != '_') o += '_'; } while (!o.empty() && o.back() == '_') o.pop_back(); return o.substr(0, 40); }
        std::string MaterialFor(const std::string& name) { return "bm_" + Slug(name) + "_tess"; }
        std::string Text(const Preset& p)
        {
            return "SuperTerrainBaseMaterial 1\nname=" + p.name + "\ngroup=" + p.group + "\nmaterial=" + p.material + "\nbase=" + p.base + "\ndepth=" + Num(p.depth) + "\noffset=" + Num(p.offset) + "\nworld=" + Num(p.world) +
                "\nfade=" + Num(p.fade) + "\ncavity=" + Num(p.cavity) + "\nnotes=" + p.notes + "\n";
        }
        bool Parse(const std::string& s, Preset& p)
        {
            std::istringstream in(s); std::string l; if (!std::getline(in, l) || l.rfind("SuperTerrainBaseMaterial 1", 0) != 0) return false;
            while (std::getline(in, l))
            {
                if (!l.empty() && l.back() == '\r') l.pop_back(); const size_t eq = l.find('='); if (eq == std::string::npos) continue; const std::string k = l.substr(0, eq), v = l.substr(eq + 1);
                if (k == "name") p.name = v; else if (k == "group") p.group = v; else if (k == "material") p.material = v; else if (k == "base") p.base = v; else if (k == "notes") p.notes = v;
                else { const double d = std::atof(v.c_str()); if (k == "depth") p.depth = d; else if (k == "offset") p.offset = d; else if (k == "world") p.world = d; else if (k == "fade") p.fade = d; else if (k == "cavity") p.cavity = d; }
            }
            return !p.name.empty() && !p.material.empty();
        }
        void Load()
        {
            all.clear(); WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((Dir() + L"\\*.txt").c_str(), &f);
            if (h != INVALID_HANDLE_VALUE)
            {
                do { const std::wstring file = Dir() + L"\\" + f.cFileName; std::string s; Preset p; if (ReadFile_(file, s) && Parse(s, p)) { p.file = file; all.push_back(p); } } while (FindNextFileW(h, &f));
                FindClose(h);
            }
            std::sort(all.begin(), all.end(), [](const Preset& a, const Preset& b) { return Lower(a.group) != Lower(b.group) ? Lower(a.group) < Lower(b.group) : Lower(a.name) < Lower(b.name); });
        }
        void Show()
        {
            if (!tree) return; filling = true; UI()->TreeClear(tree); std::string grp = "\x01"; ModToolsTreeItem top = nullptr, cur = nullptr;
            for (size_t i = 0; i < all.size(); ++i)
            {
                const Preset& p = all[i]; const std::string g = p.group.empty() ? "Ungrouped" : p.group;
                if (Lower(g) != Lower(grp)) { grp = g; top = UI()->TreeAdd(tree, nullptr, g.c_str()); UI()->TreeSetExpanded(top, 1); }
                ModToolsTreeItem it = UI()->TreeAdd(tree, top, (p.name + "\t" + p.material).c_str()); UI()->TreeSetItemId(it, static_cast<int64_t>(i) + 1); if (static_cast<int>(i) == picked) cur = it;
            }
            if (cur) UI()->TreeSetCurrent(tree, cur);
            filling = false;
        }
        Preset* Picked() { return picked >= 0 && picked < static_cast<int>(all.size()) ? &all[size_t(picked)] : nullptr; }
        void ShowDetails()
        {
            Preset* p = Picked(); if (!details) return;
            if (!p) { UI()->SetLabelText(details, all.empty() ? "No base materials yet. Pick a material in the Material editor tab, give it a name and a group below, and press Save as base material." : "Click a base material to see it."); return; }
            const stm::Entry* m = Find(p->material);
            std::string s = "<b>" + p->name + "</b>" + (p->group.empty() ? "" : "  (" + p->group + ")") + "<br>Material: " + p->material + (m ? "" : "  <span style=\"color:#e0b040\">not in tess_materials.gdt</span>") +
                "<br>Made from: " + (p->base.empty() ? "?" : p->base) + "<br>Max depth " + Num(p->depth) + ", height offset " + Num(p->offset) + (p->world > 0 ? ", world projection " + Num(p->world) : "");
            if (!p->notes.empty()) s += "<br><i>" + p->notes + "</i>";
            UI()->SetLabelText(details, s.c_str());
        }
        void Pick() { ModToolsTreeItem it = UI()->TreeCurrent(tree); picked = it ? static_cast<int>(UI()->TreeItemId(it)) - 1 : -1; ShowDetails(); }
        void OnTree(void*, int what) { if (filling || what != 0) return; Pick(); }
        void SayL(const std::string& s) { if (say) UI()->SetLabelText(say, s.c_str()); }
        void ShowFrom() { if (from) { stm::Entry* m = Selected(); UI()->SetLabelText(from, m ? ("From: <b>" + m->name + "</b> with its current settings").c_str() : "Pick a material in the Material editor tab first."); } }
        void OnSave(void*)
        {
            stm::Entry* m = Selected(); if (!m) { SayL("Pick a material in the Material editor tab first. Its current settings are what gets saved."); return; }
            const std::string name = rp::EditText(nameEdit); if (Slug(name).empty()) { SayL("Type a name for the base material, such as Wet mud."); return; }
            Preset p; p.name = name; p.group = rp::EditText(groupEdit); p.notes = rp::EditText(notesEdit); p.material = MaterialFor(name);
            const stm::Entry* src = m; p.base = m->name; for (auto& q : all) if (q.material == m->name && !q.base.empty()) p.base = q.base;      // saving from a preset's own copy keeps the first material
            if (lib.Find(p.material)) { SayL(p.material + " already exists in another GDT. Choose another name."); return; }
            const stm::TessSettings s = stm::ReadSettings(*src); p.depth = s.depth; p.offset = s.offset; p.world = s.worldSize; p.fade = s.fade; p.cavity = s.cavity;
            stm::Entry copy = *src; copy.name = p.material; copy.derived = false;
            stm::Entry* there = Find(p.material); if (there) { if (there != src) { const std::string keep = there->name; *there = copy; there->name = keep; } } else book.push_back(copy);
            std::string why; if (!SaveBook(why)) { SayL(why); LoadBook(why); return; }
            CreateDirectoryW(Dir().c_str(), nullptr); const std::wstring file = Dir() + L"\\" + Wide(Slug(name)) + L".txt";
            if (!WriteFile_(file, Text(p))) { SayL("Could not write the preset file in the plugin's base_materials folder."); return; }
            Load(); for (size_t i = 0; i < all.size(); ++i) if (all[i].material == p.material) picked = static_cast<int>(i);
            Show(); ShowDetails(); FillList();
            SayL("Saved " + p.name + " as " + p.material + " in tess_materials.gdt. Press Update asset database on the Material editor tab before using it in Radiant.");
        }
        void OnGround(void*)
        {
            Preset* p = Picked(); if (!p) { SayL("Click a base material first."); return; }
            const stm::Entry* m = Find(p->material); if (!m) { SayL(p->material + " is not in tess_materials.gdt. Save the base material again to make it."); return; }
            if (stm::KindOf(*m) != stm::TK_Tess) { SayL("Only lit_tess materials can be the ground. Decal ones go on a Blend Material layer."); return; }
            if (g_matEdit) { U()->SetEditText(g_matEdit, m->name.c_str()); OnMaterial(nullptr, 0); }
            SayL(p->name + " is now the ground material. Press Build in map on the Super Terrain panel.");
        }
        void OnLayer(void*)
        {
            Preset* p = Picked(); if (!p) { SayL("Click a base material first."); return; }
            Layer* l = Sel(); if (!l || l->type != st::LT_Material) { SayL("Pick a Blend Material layer in the Super Terrain panel first."); return; }
            PushUndo(""); l = Sel(); l->material = p->material; Changed(); if (g_layerMat) U()->SetEditText(g_layerMat, p->material.c_str());
            const stm::Entry* m = Find(p->material);
            SayL(p->name + " is on the layer " + l->name + "." + (m && stm::KindOf(*m) == stm::TK_Tess ? " It is a lit_tess material, so its bumps can poke through the ground under it; a decal _tess material blends more cleanly." : ""));
        }
        void OnOpen(void*)
        {
            Preset* p = Picked(); if (!p) return; if (!Find(p->material)) { SayL(p->material + " is not in tess_materials.gdt."); return; }
            sel = p->material; UI()->SetEditText(filter, ""); FillList(); ShowSelected(); if (gt::tabs) UI()->TabSetCurrent(gt::tabs, 0); Say("Editing " + p->material + ". Save there, then save the base material again to update its preset.");
        }
        void OnDelete(void*)
        {
            Preset* p = Picked(); if (!p) return; DeleteFileW(p->file.c_str());
            SayL("Removed the preset " + p->name + ". Its material " + p->material + " stays in tess_materials.gdt, so maps using it keep working."); picked = -1; Load(); Show(); ShowDetails();
        }
        void OnRefresh(void*) { Load(); Show(); ShowDetails(); ShowFrom(); }
        void Build(ModToolsWidget tabWidget)
        {
            const ModToolsUiApi* ui = UI(); const ModToolsHostApi* h = rp::host;
            ModToolsWidget root = ui->Widget(nullptr), box = ui->VBox(root); ui->LayoutMargins(box, 8, 8, 8, 8); ui->LayoutSpacing(box, 5);
            Head(root, box, "Library", "Your saved base materials, by group. Use them for the ground or a Blend Material layer, in any map.");
            tree = ui->TreeWidget(2, root); ui->SetMinimumHeight(tree, 180); SetTip(tree, "Base materials by group, with the material each one uses."); h->OnChanged(rp::self, tree, OnTree, nullptr); ui->BoxAddWidget(box, tree, 0);
            details = ui->Label("", root); ui->SetWordWrap(details, 1); ui->BoxAddWidget(box, details, 0);
            RowOf(box, { Btn(root, "Use as ground material", OnGround, "Makes this the Super Terrain ground material. Press Build in map afterwards."), Btn(root, "Put on selected layer", OnLayer, "Gives the Blend Material layer picked in the Super Terrain panel this material.") });
            RowOf(box, { Btn(root, "Open in Material editor", OnOpen, "Shows its material in the Material editor tab, to change its settings."), Btn(root, "Delete preset", OnDelete, "Removes the preset. Its material stays in tess_materials.gdt, so maps using it keep working."), Btn(root, "Refresh", OnRefresh, "Reads the base_materials folder again, for example after copying presets from another PC.") });
            Head(root, box, "Save a base material", "Saves the material picked in the Material editor tab, with its current settings, under a name and a group.");
            from = ui->Label("", root); ui->SetWordWrap(from, 1); ui->BoxAddWidget(box, from, 0);
            nameEdit = ui->LineEdit("", root); ui->SetPlaceholder(nameEdit, "Name, such as Wet mud"); SetTip(nameEdit, "Its name in the library. The material is called bm_<name>_tess.");
            groupEdit = ui->LineEdit("", root); ui->SetPlaceholder(groupEdit, "Group, such as Rain, Snow or Desert"); SetTip(groupEdit, "Presets with the same group are listed together. Use it for weathers or biomes.");
            RowOf(box, { nameEdit, groupEdit });
            notesEdit = ui->LineEdit("", root); ui->SetPlaceholder(notesEdit, "Notes (optional)"); SetTip(notesEdit, "Anything worth remembering, such as which maps use it."); ui->BoxAddWidget(box, notesEdit, 0);
            ui->BoxAddWidget(box, Btn(root, "Save as base material", OnSave, "Makes bm_<name>_tess in tess_materials.gdt from the material picked in the Material editor, and adds it to the library."), 0);
            box = PageOf(box);
            say = ui->Label("", root); ui->SetWordWrap(say, 1); ui->BoxAddWidget(box, say, 0);
            ui->BoxAddStretch(box, 1);
            ModToolsWidget sa = ui->ScrollArea(root, nullptr); Scrolls(sa); ui->TabAdd(tabWidget, sa, "Base materials");
            Load(); Show(); ShowDetails(); ShowFrom();
        }
    }

    // ---- FX: the effects in share\raw\fx, FX presets, and what the terrain's FX cost
    namespace fx_
    {
        std::vector<std::string> all;      // effect names: path under share\raw\fx, forward slashes, no .efx
        int tabIndex = -1; ModToolsWidget tabs = nullptr;
        std::vector<int> shown; ModToolsWidget list = nullptr, filterEdit = nullptr, details = nullptr, say = nullptr, budget = nullptr, presetTree = nullptr, presetName = nullptr;
        std::string picked;
        struct Preset { std::string name, fx; double p[st::kModelParams] = {}; std::wstring file; };
        std::vector<Preset> presets; int pickedPreset = -1;
        fs::path FxDir() { return Root() / L"share" / L"raw" / L"fx"; }
        std::wstring PresetDir() { return rp::PluginDir() + L"\\fx_presets"; }
        void SayF(const std::string& t) { if (say) UI()->SetLabelText(say, t.c_str()); }
        Layer* FxLayer() { Layer* l = Sel(); return l && l->type == st::LT_FX ? l : nullptr; }
        void Show()
        {
            if (!list) return; const std::string f = Lower(rp::EditText(filterEdit)); filling = true; UI()->TreeClear(list); shown.clear(); ModToolsTreeItem cur = nullptr;
            for (size_t i = 0; i < all.size() && shown.size() < 2000; ++i) { if (!f.empty() && Lower(all[i]).find(f) == std::string::npos) continue; ModToolsTreeItem it = UI()->TreeAdd(list, nullptr, all[i].c_str()); UI()->TreeSetItemId(it, static_cast<int64_t>(i) + 1); shown.push_back(static_cast<int>(i)); if (all[i] == picked) cur = it; }
            if (cur) UI()->TreeSetCurrent(list, cur); filling = false;
        }
        void ShowDetails()
        {
            if (!details) return; Layer* l = FxLayer();
            std::string t = picked.empty() ? std::string(all.empty() ? "Press Find FX to list the effects in share\\raw\\fx." : "Click an effect to pick it.") : "<b>" + picked + "</b>";
            t += l ? "<br>Selected FX layer: " + l->name + " (" + std::to_string(l->models.size()) + (l->models.size() == 1 ? " effect)" : " effects)") : std::string("<br>No FX layer is selected in the Super Terrain panel. New FX layer makes one.");
            UI()->SetLabelText(details, t.c_str());
        }
        void ShowBudget()
        {
            if (!budget) return; std::string t = "Placed by this terrain now: <b>" + std::to_string(g_fxPlaced) + " FX</b>";
            if (g_fxPlaced > size_t(st::kFxBudget)) t += "  <span style=\"color:#e0b040\">over " + std::to_string(st::kFxBudget) + ": thin them out</span>";
            t += "<br>Each effect plays and draws all the time, so a few well placed ones look better than many. Keep each FX layer under about 48, use Outdoor only for rain and snow, and Random delay so loops do not pulse together.";
            UI()->SetLabelText(budget, t.c_str());
        }
        void OnFind(void*)
        {
            const fs::path dir = FxDir(); auto out = std::make_shared<std::vector<std::string>>();
            Run("Looking for FX", [dir, out] {
                std::error_code ec; for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
                {
                    if (!it->is_regular_file(ec) || Lower(Utf8(it->path().extension().wstring())) != ".efx") continue;
                    std::string r = Utf8(it->path().lexically_relative(dir).wstring()); for (auto& c : r) if (c == '\\') c = '/'; r.resize(r.size() - 4); if (st::GoodMaterial(r)) out->push_back(r); if (out->size() >= 50000) break;
                }
                std::sort(out->begin(), out->end());
            }, [out] { all = std::move(*out); Show(); ShowDetails(); Say("Found " + std::to_string(all.size()) + " effects in share\\raw\\fx."); SayF("Found " + std::to_string(all.size()) + " effects. Type in the filter to narrow them down."); });
        }
        void OnFilter(void*, int) { Show(); }
        void OnList(void*, int what) { if (filling || what != 0) return; ModToolsTreeItem it = UI()->TreeCurrent(list); const int64_t id = it ? UI()->TreeItemId(it) : 0; picked = id > 0 && id <= static_cast<int64_t>(all.size()) ? all[size_t(id - 1)] : ""; ShowDetails(); }
        void AddTo(Layer* l, const std::string& name, const double* p)
        {
            for (auto& m : l->models) if (Lower(m.name) == Lower(name)) { SayF(l->name + " already has " + name + "."); return; }
            PushUndo(""); l = g_t.Find(l->id); st::Model& m = l->AddModel(name, 0); if (p) std::copy(p, p + st::kModelParams, m.p); g_model = m.id; g_layerDirty = true; Changed();
            SayF("Added " + name + " to " + l->name + ". Paint where it should go on the terrain. It starts sparse (about " + Num(m.p[st::MP_Spacing]) + " units apart); tune it in the Super Terrain panel.");
        }
        void OnAdd(void*) { if (picked.empty()) { SayF("Pick an effect first."); return; } Layer* l = FxLayer(); if (!l) { SayF("Select an FX layer in the Super Terrain panel, or press New FX layer."); return; } AddTo(l, picked, nullptr); ShowDetails(); }
        void OnNewLayer(void*)
        {
            if (picked.empty()) { SayF("Pick an effect first."); return; }
            const int biome = BiomeId(); PushUndo(""); Layer& made = g_t.Add(st::LT_FX, g_sel); if (biome) made.group = biome; std::string nm = picked; const size_t sl = nm.rfind('/'); made.name = "FX: " + (sl == std::string::npos ? nm : nm.substr(sl + 1));
            g_sel = made.id; st::Model& m = made.AddModel(picked, 0); g_model = m.id; st::Tidy(g_t); g_treeDirty = g_layerDirty = true; Changed();
            SayF("Made the layer " + made.name + (biome ? " in the selected biome" : "") + " with " + picked + ". Paint where it should go."); ShowDetails();
        }
        // presets: an effect with its settings, kept in the plugin's fx_presets folder for any map
        std::string Slug(const std::string& x) { std::string o; for (char c : Lower(x)) { if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) o += c; else if (!o.empty() && o.back() != '_') o += '_'; } while (!o.empty() && o.back() == '_') o.pop_back(); return o.substr(0, 40); }
        void LoadPresets()
        {
            presets.clear(); WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((PresetDir() + L"\\*.txt").c_str(), &f);
            if (h != INVALID_HANDLE_VALUE)
            {
                do {
                    std::string t; const std::wstring file = PresetDir() + L"\\" + f.cFileName; if (!ReadFile_(file, t)) continue; std::istringstream in(t); std::string l; Preset p; p.file = file; bool ok = std::getline(in, l) && l.rfind("SuperTerrainFx 1", 0) == 0; int got = 0;
                    for (int i = 0; i < st::kModelParams; ++i) p.p[i] = st::ModelDef(i).def;
                    while (ok && std::getline(in, l)) { if (!l.empty() && l.back() == '\r') l.pop_back(); const size_t eq = l.find('='); if (eq == std::string::npos) continue; const std::string k = l.substr(0, eq), v = l.substr(eq + 1); if (k == "name") p.name = v; else if (k == "fx") p.fx = v; else if (k == "p") { std::istringstream q(v); double x; while (got < st::kModelParams && q >> x) { const st::ParamDef& d = st::ModelDef(got); p.p[got++] = std::clamp(x, d.lo, d.hi); } } }
                    if (ok && !p.name.empty() && st::GoodMaterial(p.fx)) presets.push_back(p);
                } while (FindNextFileW(h, &f));
                FindClose(h);
            }
            std::sort(presets.begin(), presets.end(), [](const Preset& a, const Preset& b) { return Lower(a.name) < Lower(b.name); });
        }
        void ShowPresets()
        {
            if (!presetTree) return; filling = true; UI()->TreeClear(presetTree);
            for (size_t i = 0; i < presets.size(); ++i) { ModToolsTreeItem it = UI()->TreeAdd(presetTree, nullptr, (presets[i].name + "\t" + presets[i].fx).c_str()); UI()->TreeSetItemId(it, static_cast<int64_t>(i) + 1); if (static_cast<int>(i) == pickedPreset) UI()->TreeSetCurrent(presetTree, it); }
            filling = false;
        }
        void OnPresetTree(void*, int what) { if (filling || what != 0) return; ModToolsTreeItem it = UI()->TreeCurrent(presetTree); pickedPreset = it ? static_cast<int>(UI()->TreeItemId(it)) - 1 : -1; }
        void OnSavePreset(void*)
        {
            st::Model* m = SelModel(); Layer* l = FxLayer(); if (!m || !l) { SayF("Pick an effect in an FX layer in the Super Terrain panel first. Its current settings are what gets saved."); return; }
            std::string name = rp::EditText(presetName); if (name.empty()) name = m->name; if (Slug(name).empty()) { SayF("Type a name for the preset."); return; }
            std::string t = "SuperTerrainFx 1\nname=" + name + "\nfx=" + m->name + "\np="; for (int i = 0; i < st::kModelParams; ++i) t += (i ? " " : "") + Num(m->p[i]); t += "\n";
            CreateDirectoryW(PresetDir().c_str(), nullptr); if (!WriteFile_(PresetDir() + L"\\" + Wide(Slug(name)) + L".txt", t)) { SayF("Could not write the preset in the plugin's fx_presets folder."); return; }
            LoadPresets(); for (size_t i = 0; i < presets.size(); ++i) if (presets[i].name == name) pickedPreset = static_cast<int>(i); ShowPresets(); UI()->SetEditText(presetName, "");
            SayF("Saved the FX preset " + name + " (" + m->name + " with its spacing, amount, delay and the rest). Use it in any map.");
        }
        void OnUsePreset(void*)
        {
            if (pickedPreset < 0 || pickedPreset >= static_cast<int>(presets.size())) { SayF("Click a preset first."); return; }
            const Preset& p = presets[size_t(pickedPreset)]; Layer* l = FxLayer(); if (!l) { SayF("Select an FX layer in the Super Terrain panel first."); return; }
            for (auto& m : l->models) if (Lower(m.name) == Lower(p.fx)) { PushUndo(""); l = g_t.Find(l->id); for (auto& x : l->models) if (Lower(x.name) == Lower(p.fx)) { std::copy(p.p, p.p + st::kModelParams, x.p); g_model = x.id; } g_layerDirty = true; Changed(); SayF("Gave " + p.fx + " on " + l->name + " the settings of " + p.name + "."); return; }
            AddTo(l, p.fx, p.p);
        }
        void OnDeletePreset(void*)
        {
            if (pickedPreset < 0 || pickedPreset >= static_cast<int>(presets.size())) return; const std::string n = presets[size_t(pickedPreset)].name; DeleteFileW(presets[size_t(pickedPreset)].file.c_str()); pickedPreset = -1; LoadPresets(); ShowPresets(); SayF("Removed the FX preset " + n + ". Layers that used it keep their settings.");
        }
        void Build(ModToolsWidget tabWidget)
        {
            const ModToolsUiApi* ui = UI(); const ModToolsHostApi* h = rp::host;
            ModToolsWidget root = ui->Widget(nullptr), box = ui->VBox(root); ui->LayoutMargins(box, 8, 8, 8, 8); ui->LayoutSpacing(box, 5);
            Head(root, box, "Effects", "The effects in share\\raw\\fx. Pick one and put it on an FX layer, which you then paint onto the terrain like clutter.");
            filterEdit = ui->LineEdit("", root); ui->SetPlaceholder(filterEdit, "Filter, for example dust or leaves"); SetTip(filterEdit, "Shows only effects whose path contains this."); h->OnChanged(rp::self, filterEdit, OnFilter, nullptr);
            RowOf(box, { filterEdit, Btn(root, "Find FX", OnFind, "Lists every .efx file in share\\raw\\fx. It only reads the folder.") });
            list = ui->TreeWidget(1, root); ui->SetMinimumHeight(list, 160); ui->SetMaximumHeight(list, 260); SetTip(list, "The effects found, by their path under share\\raw\\fx. Click one to pick it."); h->OnChanged(rp::self, list, OnList, nullptr); ui->BoxAddWidget(box, list, 0);
            details = ui->Label("", root); ui->SetWordWrap(details, 1); ui->BoxAddWidget(box, details, 0);
            RowOf(box, { Btn(root, "Add to selected FX layer", OnAdd, "Puts the picked effect on the FX layer selected in the Super Terrain panel, with sparse settings."), Btn(root, "New FX layer with it", OnNewLayer, "Makes an FX layer (inside the selected biome, if one is selected) with the picked effect.") });
            Head(root, box, "FX presets", "An effect with all its settings (spacing, amount, random delay, time scale, outdoor and the rest), saved for any map.");
            presetTree = ui->TreeWidget(2, root); ui->SetMinimumHeight(presetTree, 100); ui->SetMaximumHeight(presetTree, 180); SetTip(presetTree, "Your FX presets, with the effect each one uses."); h->OnChanged(rp::self, presetTree, OnPresetTree, nullptr); ui->BoxAddWidget(box, presetTree, 0);
            presetName = ui->LineEdit("", root); ui->SetPlaceholder(presetName, "Preset name, such as Light dust"); SetTip(presetName, "Its name in the list. Empty uses the effect's name.");
            RowOf(box, { presetName, Btn(root, "Save picked FX", OnSavePreset, "Saves the effect picked in an FX layer of the Super Terrain panel, with its current settings, as a preset.") });
            RowOf(box, { Btn(root, "Use on selected FX layer", OnUsePreset, "Adds the preset's effect to the selected FX layer with its settings, or gives the settings to that effect if the layer has it."), Btn(root, "Delete FX preset", OnDeletePreset, "Removes the preset file. Layers that used it keep their settings.") });
            Head(root, box, "Cost", "How many effects the terrain places, and how to keep FX cheap.");
            budget = ui->Label("", root); ui->SetWordWrap(budget, 1); ui->BoxAddWidget(box, budget, 0);
            box = PageOf(box); say = ui->Label("", root); ui->SetWordWrap(say, 1); ui->BoxAddWidget(box, say, 0); ui->BoxAddStretch(box, 1);
            ModToolsWidget sa = ui->ScrollArea(root, nullptr); Scrolls(sa); tabIndex = ui->TabAdd(tabWidget, sa, "FX"); tabs = tabWidget;
            LoadPresets(); ShowPresets(); ShowDetails(); ShowBudget();
        }
        void OnMenu(void*) { if (!pane) return; rp::host->ShowPane(rp::self, pane, 1); if (tabs && tabIndex >= 0 && UI()->TabSetCurrent) UI()->TabSetCurrent(tabs, tabIndex); ShowDetails(); ShowBudget(); }
        size_t budgetShown = size_t(-1); int selShown = -1;
        void Tick() { if (g_fxPlaced != budgetShown) { budgetShown = g_fxPlaced; ShowBudget(); } if (g_sel != selShown) { selShown = g_sel; ShowDetails(); } }
    }

    void Build()
    {
        const ModToolsUiApi* ui = UI(); const ModToolsHostApi* h = rp::host;
        if (!rp::HasUi(&ui->TabWidget) || !ui->TabWidget || !ui->TabAdd) { rp::Log("this MTPlugins has no tab widgets, so the Workspace is off"); return; }
        ModToolsWidget outer = ui->Widget(nullptr), ob = ui->VBox(outer); ui->LayoutMargins(ob, 4, 4, 4, 4);
        ModToolsWidget tabs = ui->TabWidget(outer); ui->BoxAddWidget(ob, tabs, 1);

        // Material editor
        ModToolsWidget root = ui->Widget(nullptr), box = ui->VBox(root); ui->LayoutMargins(box, 8, 8, 8, 8); ui->LayoutSpacing(box, 5);
        status = ui->Label("Make tessellation versions of your materials, then tune them here. Your original GDTs are only ever read.", root); ui->SetWordWrap(status, 1); ui->BoxAddWidget(box, status, 0);

        Head(root, box, "Make tessellation versions", "Finds materials by the start of their name and makes a _tess copy of each in source_data\\tess_materials.gdt. The originals and their GDTs are not changed.");
        prefix = ui->LineEdit("mw4_", root); ui->SetPlaceholder(prefix, "Start of the names, such as mw4_"); SetTip(prefix, "Materials whose names start with this are found. mw4_ finds the Modern Warfare set.");
        scope = ui->ComboBox(root); for (const char* s : { "texture_assets", "source_data", "model_export", "All three" }) ui->ComboAdd(scope, s); SetTip(scope, "Which folders to search for GDTs. texture_assets is where material packs usually are. All three is slower.");
        RowOf(box, { prefix, scope, Btn(root, "Find materials", OnFind, "Searches the GDTs for materials starting with the text on the left. It only reads them.") });
        found = ui->TreeWidget(1, root); ui->SetMinimumHeight(found, 90); ui->SetMaximumHeight(found, 160); SetTip(found, "What was found. Ticked ones get a _tess copy when you press Make. Alpha-tested materials cannot be tessellated, and ones made before keep their settings."); ui->BoxAddWidget(box, found, 0);
        btnMake = Btn(root, "Make _tess versions of ticked", OnMake, "Writes a tessellation copy of every ticked material into source_data\\tess_materials.gdt, named with _tess at the end. The height map starts as the material's occlusion map, so it works straight away.");
        RowOf(box, { btnMake, Btn(root, "Update asset database", OnUpdateDb, "Runs the tools' gdtdb so Radiant and APE see new and changed materials. Takes a minute.") });

        Head(root, box, "Edit tessellation materials", "Settings of the materials in tess_materials.gdt. Changes are kept in memory until you press Save.");
        filter = ui->LineEdit("", root); ui->SetPlaceholder(filter, "Filter, for example dirt"); SetTip(filter, "Shows only materials whose names contain this."); h->OnChanged(rp::self, filter, OnFilter, nullptr);
        RowOf(box, { filter, Btn(root, "Reload", OnReload, "Reads tess_materials.gdt from disk again, for example after changing it in APE. Unsaved changes here are dropped.") });
        list = ui->TreeWidget(1, root); ui->SetMinimumHeight(list, 120); ui->SetMaximumHeight(list, 220); SetTip(list, "Your tessellation materials. Click one to edit it."); h->OnChanged(rp::self, list, OnList, nullptr); ui->BoxAddWidget(box, list, 0);
        title = ui->Label("", root); ui->BoxAddWidget(box, title, 0);
        info = ui->Label("", root); ui->SetWordWrap(info, 1); SetTip(info, "The material's type and the picture its height comes from."); ui->BoxAddWidget(box, info, 0);
        ModToolsWidget grid = ui->Grid(); ui->LayoutMargins(grid, 0, 0, 0, 0); ui->LayoutSpacing(grid, 4);
        for (int i = 0; i < R_Count; ++i) { const char* tip = kRows[i].tip; rows[i] = MakeRow(root, grid, i, kRows[i].name, OnRowSlider, OnRowEdit, i, [tip, i] { return std::string(tip) + "\nRange: " + Num(kRows[i].lo) + " to " + Num(kRows[i].hi); }); if (i == R_Fade) ui->SetMaximumWidth(rows[i].edit, 64); }
        ui->BoxAddLayout(box, grid, 0);

        Head(root, box, "Height map", "The black and white picture that shapes the surface: bright is the top, dark is carved in.");
        sourceBox = ui->ComboBox(root); for (int i = 0; i < stm::HS_Count; ++i) ui->ComboAdd(sourceBox, stm::SourceName(i)); h->OnChanged(rp::self, sourceBox, OnSource, nullptr);
        SetTip(sourceBox, "Where the height comes from.\nAmbient occlusion map: quick, and fine for most ground.\nGloss map or Colour map: for materials without a good occlusion map.\nMade from the normal map: works out the real shape from the bumps, best for stones, bricks and cobbles.");
        sizeBox = ui->ComboBox(root); for (const char* s : { "512", "1024", "2048", "4096" }) ui->ComboAdd(sizeBox, s); ui->ComboSetCurrent(sizeBox, 2); h->OnChanged(rp::self, sizeBox, OnSize, nullptr); SetTip(sizeBox, "The largest side of the saved height picture. 2048 is plenty: the game only subdivides about every 4 units.");
        RowOf(box, { sourceBox, sizeBox });
        chkInvert = Check(root, "Invert", false, OnInvert, "Swaps bright and dark, for a picture that is the wrong way round."); chkFlip = Check(root, "Normal map is OpenGL style", false, OnFlip, "Tick it if stones come out as dents instead of bumps. Some normal maps have their green channel the other way up.");
        RowOf(box, { chkInvert, chkFlip });
        preview = ui->Label("", root); SetTip(preview, "The height map. Bright is the surface, dark is carved in."); ui->BoxAddWidget(box, preview, 0);
        RowOf(box, { Btn(root, "Preview", OnPreview, "Makes the height map with these settings and shows it, without saving anything."), Btn(root, "Save height map", OnMakeHeight, "Writes the height map to texture_assets\\super_terrain\\tess_heights and points this material at it. The original pictures are not changed.") });
        unsaved = ui->Label("", root); ui->BoxAddWidget(box, unsaved, 0);
        RowOf(box, { Btn(root, "Save", OnSave, "Writes your changes to source_data\\tess_materials.gdt. The previous version is kept as tess_materials.gdt.bak."), Btn(root, "Use as ground material", OnUseGround, "Makes this the Super Terrain ground material. Press Build in map afterwards.") });
        box = PageOf(box); ui->BoxAddStretch(box, 1);
        ModToolsWidget sa = ui->ScrollArea(root, nullptr); Scrolls(sa); ui->TabAdd(tabs, sa, "Material editor");
        std::string why; LoadBook(why); FillList(); ShowSelected();
        gt::Build(tabs); lib_::Build(tabs); fx_::Build(tabs);

        pane = h->CreatePane(rp::self, "Super Terrain Workspace", outer, 760, 820);
        GuardAll(outer);
    }
    std::string fromShown = "\x01";
    void Tick() { TickJob(); gt::Tick(); fx_::Tick(); if (sel != fromShown) { fromShown = sel; lib_::ShowFrom(); } }
    void Unload() { fx_::tabs = nullptr; fx_::list = fx_::filterEdit = fx_::details = fx_::say = fx_::budget = fx_::presetTree = fx_::presetName = nullptr; if (worker.joinable()) worker.join(); working = false; then = nullptr; pane = nullptr; status = nullptr; lib = stm::Library(); if (gt::canvasFilter && gt::canvas && UI()->RemoveFilter) UI()->RemoveFilter(gt::canvas, gt::canvasFilter); gt::canvasFilter = nullptr; gt::canvas = nullptr; gt::page = nullptr; gt::tabs = nullptr; lib_::tree = nullptr; stg::ShutdownCanvas(); }
}

// Super Terrain's "One tessellated surface" option: the Blakintosh Shaders material for the ground and its painted layers,
// added to (or brought up to date in) tess_materials.gdt. name = the material to put on the ground patches.
bool BlakMaterial(const std::vector<st::Blend>& layers, std::string& name, std::string& why)
{
    if (!ws::bookLoaded || ws::dirty) { if (ws::dirty) { why = "The Material editor has unsaved changes. Save them first, then press Build in map again."; return false; } ws::LoadBook(why); if (!ws::bookLoaded) return false; }
    else { std::string now; if (ReadFile_(ws::BookPath().wstring(), now) && now != ws::bookOnDisk) ws::LoadBook(why); }
    auto tessOf = [](const std::string& n) -> const stm::Entry* {
        if (n.empty()) return nullptr;
        if (const stm::Entry* e = ws::Find(n)) if (!stm::HeightImageOf(*e).empty()) return e;
        if (const stm::Entry* e = ws::Find(stm::TessName(n))) if (!stm::HeightImageOf(*e).empty()) return e;
        return nullptr; };
    const std::string groundName = g_material.empty() ? g_fmt.material : g_material;
    const stm::Entry* ground = tessOf(groundName);
    if (!ground || stm::KindOf(*ground) != stm::TK_Tess) { why = "The ground material " + groundName + " has no _tess copy yet. Make one in the Workspace's Material editor, then press Build in map again."; return false; }
    std::vector<const stm::Entry*> tl; std::vector<std::string> names;
    for (auto& l : layers) { const stm::Entry* e = tessOf(l.material); if (!e) { why = l.material + " has no _tess copy yet. Make one in the Workspace's Material editor, then press Build in map again."; return false; } tl.push_back(e); names.push_back(e->name); }
    name = stm::BlakName(ground->name, names);
    stm::Entry* had = ws::Find(name);
    stm::BlakSettings s = stm::BlakDefaults(*ground);
    if (had && stm::IsBlak(*had))      // keep what was tuned in APE or the editor
    {
        auto num = [&](const char* k, double d) { const std::string& v = had->Get(k); char* e = nullptr; double x = v.empty() ? d : std::strtod(v.c_str(), &e); return v.empty() || e == v.c_str() ? d : x; };
        s.spacing = num("cg10_x", s.spacing); s.height = num("cg10_y", s.height); s.mid = num("cg10_z", s.mid); s.worldScale = num("cg11_z", 0); s.softness = num("cg12_x", 0);
        s.layerHeight[0] = num("cg12_y", 1); s.layerHeight[1] = num("cg12_z", 1); s.layerHeight[2] = num("cg12_w", 1); s.parallax = num("tessSize", 0);
    }
    {
        const double patch = g_t.spacing * st::kTileQuads; const int patches = g_t.tiles * g_t.tiles; const double was = s.spacing;
        if (g_fitSpacing) s.spacing = st::FitTessSpacing(patches, patch, s.spacing);
        const long long v = st::TessCollisionVerts(patches, patch, s.spacing);
        auto k = [](long long n) { return n >= 1000000 ? Num(n / 1e6) + " million" : std::to_string((n + 500) / 1000) + "k"; };
        g_spacingNote.clear();
        if (s.spacing != was) g_spacingNote = "Tess spacing (cg10_x) raised from " + Num(was) + " to " + Num(s.spacing) + " so bullet collision fits (about " + k(v) + " of BO3's 262k collision vertices). ";
        else if (v > st::kCollisionVertLimit) g_spacingNote = "Warning: at tess spacing " + Num(s.spacing) + " bullet collision needs about " + k(v) + " vertices, over BO3's 262k limit, so bullets will hit the flat surface. Raise cg10_x or tick Fit tess spacing. ";
        else if (v > st::kCollisionBudget) g_spacingNote = "Bullet collision uses about " + k(v) + " of BO3's 262k vertices, which leaves little room for other terrain. ";
    }
    auto image = [](const std::string& n) -> const stm::Entry* { if (const stm::Entry* e = ws::Find(n)) return e; return ws::lib.Find(n); };
    stm::Entry made; if (!stm::MakeBlak(name, *ground, tl, s, image, made, why)) return false;
    if (had && had->kv == made.kv) { why.clear(); return true; }
    if (had) *had = made; else ws::book.insert(std::find_if(ws::book.begin(), ws::book.end(), [](const stm::Entry& e) { return e.IsImage(); }), made);
    if (!ws::SaveBook(why)) { std::string ignore; ws::LoadBook(ignore); return false; }
    rp::Log("blakintosh: %s %s in tess_materials.gdt (%zu layers)", had ? "updated" : "added", name.c_str(), layers.size());
    why.clear(); return true;
}

// Without the Blakintosh option a tess copy is drawn by the retired lit_tess_st shader, which shows radial streaks in game.
// Returns the first such material among the ground and the blend layers, or "" when there is none.
std::string RawTessIn(const std::string& groundName, const std::vector<st::Blend>& layers)
{
    if (!ws::bookLoaded || ws::dirty) { std::string ignore; if (!ws::dirty) ws::LoadBook(ignore); }
    auto raw = [](const std::string& n) {
        if (n.empty()) return false;
        if (ws::bookLoaded) { for (auto& e : ws::book) if (Lower(e.name) == Lower(n)) return stm::KindOf(e) == stm::TK_Tess; return false; }
        const std::string sfx = "_tess"; return n.size() > sfx.size() && Lower(n).compare(n.size() - sfx.size(), sfx.size(), sfx) == 0; };
    if (raw(groundName)) return groundName;
    for (auto& l : layers) if (raw(l.material)) return l.material;
    return "";
}
