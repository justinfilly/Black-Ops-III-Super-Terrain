// SuperTerrain material workshop core: GDT files, tessellation copies of materials, and height maps.
// No Windows or Radiant code in here, so it can be tested anywhere.
//
// Safety rule for the whole workshop: original GDTs are only ever read. The one GDT this code writes is
// source_data\tess_materials.gdt, and the only pictures it writes go to texture_assets\super_terrain\tess_heights.
#pragma once
#include "st_core.h"
#include <functional>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

namespace stm
{
    // ---------------------------------------------------------------- GDT files
    // One asset: "name" ( "material.gdf" ) or a derived one, "name" [ "parent" ]. Values are kept exactly as written
    // in the file (backslashes stay doubled), so reading and writing a file gives back the same bytes.
    struct Entry
    {
        std::string name, gdf;          // gdf = "material.gdf", "image.gdf"...; for a derived entry, the parent's name
        bool derived = false;
        std::vector<std::pair<std::string, std::string>> kv;
        const std::string& Get(const std::string& key) const;     // "" when absent
        bool Has(const std::string& key) const;
        void Set(const std::string& key, const std::string& value);   // adds the key when absent
        bool IsMaterial() const { return !derived && gdf == "material.gdf"; }
        bool IsImage() const { return !derived && gdf == "image.gdf"; }
    };
    bool ParseGdt(const std::string& text, std::vector<Entry>& out, std::string& err);
    std::string WriteGdt(const std::vector<Entry>& entries);      // tabs and CRLF, like the tools write them

    // Assets from several GDT files, found by name. Derived entries are flattened on request.
    struct Library
    {
        std::vector<std::pair<std::string, std::vector<Entry>>> files;      // file path, its entries
        void Add(const std::string& path, std::vector<Entry> entries);
        const Entry* Find(const std::string& name) const;                   // first file wins, like the tools
        bool Resolve(const std::string& name, Entry& out, std::string& err) const;   // a derived entry with its parents' keys filled in
        std::vector<std::string> Materials(const std::string& prefix) const;          // names, in file order, derived ones included
        std::string FileOf(const std::string& name) const;
        size_t Count() const { return index.size(); }
    private:
        std::vector<std::pair<std::string, std::pair<size_t, size_t>>> order;
        std::unordered_map<std::string, std::pair<size_t, size_t>> index;
    };

    // GDT text <-> plain text for one value: "a\\b" in the file is a\b on disk
    std::string Unescape(const std::string& raw);
    std::string Escape(const std::string& plain);

    // ---------------------------------------------------------------- tessellation copies
    enum TessKind { TK_None, TK_Tess, TK_DecalParallax, TK_RevealParallax };
    TessKind KindFor(const std::string& materialType);            // what a material of this type becomes; TK_None = cannot be done
    TessKind KindOf(const Entry& tessMaterial);                   // what a material already is
    const char* KindName(TessKind k);
    const char* WhyNot(const std::string& materialType);          // reason for TK_None, for the user

    constexpr const char* kSuffix = "_tess";
    std::string TessName(const std::string& original);            // mw4_dirt_01 -> mw4_dirt_01_tess
    std::string HeightImageName(const std::string& tessMaterial); // mw4_dirt_01_tess -> i_mw4_dirt_01_tess_h

    // The settings a tess material carries, read from and written to its GDT keys.
    struct TessSettings
    {
        double depth = 2;          // lit_tess Max Depth / decal parallax Depth, world units
        double offset = 1;         // lit_tess: 0 raises the surface, 1 carves into it (the top stays where collision is)
        double worldSize = 0;      // lit_tess: 0 follows the UVs, > 0 projects the height map from above
        double fade = 2000;        // decals: parallax fade distance, 0 = never
        double cavity = 0;         // decals: darkens the bottom of holes
    };
    TessSettings ReadSettings(const Entry& tessMaterial);
    void WriteSettings(Entry& tessMaterial, const TessSettings& s);
    const std::string& HeightImageOf(const Entry& tessMaterial);  // the image asset in its height slot

    // Makes the tess copy of `original` and a new height image asset for it.
    // image(name) finds an image entry by name, or returns null. The height image starts out pointing at the same
    // picture as the original's occlusion map (gloss, then colour, when there is none): bright = surface, dark = carved.
    struct Made { Entry material, image; std::string sourceSlot, sourceImage; };
    bool MakeTess(const Entry& original, const std::function<const Entry*(const std::string&)>& image, const Entry* imageTemplate, Made& out, std::string& why);
    // Clears texture slots whose image is the wrong kind for the tess techset (for example a specular MASK, as
    // lit_plus uses, in lit_tess's specular COLOUR slot: APE reports "Usage mismatch" and the material will not load).
    // The techset's default is used instead. Returns how many slots it cleared.
    int FixSlots(Entry& tessMaterial, const std::function<const Entry*(const std::string&)>& image);
    // A height image asset for a picture file (a path relative to the game folder, plain backslashes)
    Entry HeightImage(const std::string& name, const std::string& basePlainPath, const Entry* imageTemplate);

    // Adds the tess copies of `originals` to `book` (the contents of tess_materials.gdt). Names already in the book are
    // left alone, so edits made there are kept. Returns a short report.
    struct AddReport { int added = 0, kept = 0, refused = 0, fixed = 0; std::vector<std::string> notes; };
    AddReport AddTessCopies(std::vector<Entry>& book, const std::vector<const Entry*>& originals,
                            const std::function<const Entry*(const std::string&)>& image, const Entry* imageTemplate);

    // Only this file, under the game folder, may ever be written
    std::string TessGdtRelative();                                 // source_data\tess_materials.gdt
    std::string HeightFolderRelative();                            // texture_assets\super_terrain\tess_heights
    bool IsWritableGdt(const std::string& gameRelativePath);       // true only for TessGdtRelative(), any case or slash

    // ---------------------------------------------------------------- Blakintosh Shaders' tessellation (github.com/Blakintosh/bo3-shaders)
    // One material for the whole ground: the ground's tess copy as layer 1 and up to 3 blend layers' tess copies as
    // layers 2-4 (lit_advanced_fullspec_parallax_tess with none, blend2/3/4_tess with 1-3), picked per vertex by
    // the patch's vertex colour R, G, B. Needs Blakintosh Shaders' tessellation and its linker patch (or Dragon) to draw.
    const char* BlakType(int extraLayers);                         // 0..3
    bool IsBlak(const Entry& m);
    struct BlakSettings
    {
        double spacing = 8;        // cg10_x: units between vertices up close (only when Dragon links the map)
        double height = 4;         // cg10_y: displacement height, world units
        double mid = 1;            // cg10_z: the height that stays put, 0..1 (1 = carve down, like the tess copies' offset 1)
        double worldScale = 0;     // cg11_z: 0 = the patch UVs, > 0 = units per repeat from above
        double softness = 0;       // cg12_x: blend softness (0 = the shader's 0.2)
        double layerHeight[3] = { 1, 1, 1 };   // cg12_y/z/w: each extra layer's height strength
        double parallax = 0;       // tessSize: parallax height on top of the displacement, 0 = none
    };
    BlakSettings BlakDefaults(const Entry& groundTess);            // height and midpoint from the tess copy's own settings
    // A short name that is the same for the same ground and layers: st_blak_<ground>_<hash>
    std::string BlakName(const std::string& ground, const std::vector<std::string>& layers);
    // groundTess and layerTess must be tess copies (lit_tess_st) or decal parallax copies: anything with a height image.
    bool MakeBlak(const std::string& name, const Entry& groundTess, const std::vector<const Entry*>& layerTess, const BlakSettings& s,
                  const std::function<const Entry*(const std::string&)>& image, Entry& out, std::string& why);

    // ---------------------------------------------------------------- height maps
    enum HeightSource { HS_Occlusion, HS_Gloss, HS_Colour, HS_Normal, HS_Count };
    const char* SourceName(int s);
    struct HeightOptions
    {
        int    source = HS_Occlusion;
        bool   invert = false;
        bool   flipGreen = false;   // normal maps: OpenGL style (green = up) instead of DirectX style
        double contrast = 1;        // 0.25..4, around the middle grey
        double smooth = 0;          // blur radius as a share of the picture, 0..0.02
        double detail = 0.35;       // normal maps: 0 = big shapes only, 1 = fine detail only
        double aoMix = 0.3;         // normal maps: how much the occlusion map darkens the result
        int    maxSide = 2048;      // the saved picture's largest side
    };
    // normal: R and G of a tangent-space normal map, 0..1. Result: 0..1 heights, same size, tiling.
    bool HeightFromNormals(const st::Image& r, const st::Image& g, bool flipGreen, double detail, st::Image& out, std::string& err);
    // Levels the picture to 0..1, then contrast, blur and invert.
    void Finish(st::Image& im, const HeightOptions& o);
    void ResizeTo(st::Image& im, int w, int h);                    // bilinear, wrapping (tiles stay seamless)
    std::string EncodePngGray8(const st::Image& im);
    std::string EncodePngRGBA8(const uint32_t* argb, int w, int h);  // 0xAARRGGBB pixels, rows top first               // a valid PNG, stored without compression
}
