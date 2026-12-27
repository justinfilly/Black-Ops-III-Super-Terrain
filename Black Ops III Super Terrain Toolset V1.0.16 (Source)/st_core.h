// SuperTerrain core: the layer stack, brushes, heightmap loading and patch text. No Windows or Radiant code in here.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>

namespace st
{
    constexpr int kTileQuads = 8;      // a patch is 9 x 9 points (odd, which the host's PatchSetGrid needs)
    constexpr int kMaxTiles  = 32;     // 32 x 32 patches = 257 x 257 points
    constexpr int kParams    = 11;
    constexpr int kModelParams = 16;
    constexpr int kMaxModels = 8000;   // over the whole terrain

    enum LayerType { LT_Paint, LT_Noise, LT_Peaks, LT_Distort, LT_Levels, LT_Smooth, LT_Erosion, LT_Image, LT_Material, LT_Clutter, LT_Spline, LT_Biome, LT_FX, LT_Count };
    enum BlendMode { BM_Additive, BM_Override };

    struct ParamDef { const char* name; double lo, hi, def; bool whole; const char* tip; };
    struct Terrain; struct Layer;
    struct TypeDef  { const char* name; int params; ParamDef p[kParams]; bool generator; const char* about; };
    const TypeDef& Type(int t);
    inline bool Scatters(int type) { return type == LT_Clutter || type == LT_FX; }      // places entities: models, or FX
    inline bool Paints(int type) { return type == LT_Material || Scatters(type) || type == LT_Biome; }      // the brush paints where these show, they do not shape the ground

    // LT_Clutter: one model a layer scatters
    enum ModelParam { MP_Spacing, MP_Amount, MP_SizeLo, MP_SizeHi, MP_Turn, MP_Lean, MP_Sink, MP_From, MP_To, MP_Room, MP_ClipWidth, MP_ClipHeight, MP_Bake, MP_Delay, MP_TimeScale, MP_Outdoor };      // the last three are for FX only
    const ParamDef& ModelDef(int i);
    struct Model { int id = 0; std::string name; double p[kModelParams] = {}; };

    struct Image { int w = 0, h = 0; std::vector<float> px; bool Empty() const { return px.empty(); } };   // 0..1
    bool  DecodePng(const std::string& bytes, Image& out, std::string& err, int channel = -1);       // 8/16 bit, any colour type, not interlaced. channel -1 = brightness, 0..3 = R, G, B, A
    bool  DecodeRaw16(const std::string& bytes, Image& out, std::string& err);     // square, little endian (.r16 / .raw)
    void  Shrink(Image& im, int maxSide);                                          // area average, so large heightmaps stay light
    float SampleImage(const Image& im, double u, double v);                        // bilinear, clamped

    // Rules of a material or clutter layer. They change what Auto cover gives, one after another; hand painting comes on top
    enum RuleType { RT_Valleys, RT_Peaks, RT_Direction, RT_Slope, RT_Height, RT_Noise, RT_Cracks, RT_Layer, RT_Spline, RT_Object, RT_Blur, RT_Contrast, RT_Edge, RT_Dither, RT_Count };
    enum RuleOp { OP_Multiply, OP_Add, OP_Subtract, OP_Lighten, OP_Darken, OP_Count };
    constexpr int kRuleParams = 4, kMaxRules = 16;
    struct RuleDef { const char* name; int params; ParamDef p[kRuleParams]; bool adjust; const char* about; };      // adjust = works on the result so far, has no op
    const RuleDef& RuleInfo(int type);
    const char* OpName(int op);
    const ParamDef& StrengthDef();
    struct Rule { int id = 0, type = 0, op = OP_Multiply, ref = 0; bool on = true, invert = false; double amount = 1, p[kRuleParams] = {}; };
    enum ClutterParam { CP_KeepOff = 9, CP_ObjectGap = 10 };
    // Rules as a node graph (the Workspace's Rules graph). A node reads up to three other nodes and makes one field over the
    // terrain grid: a mask (0..1) or a colour. The alpha graph replaces a layer's Rules list; the colour graph tints a
    // Blend Material layer's patches through their vertex colour.
    constexpr int kNodeParams = 8, kNodeInputs = 3;
    struct GNode { int id = 0, type = 0, ref = 0; bool invert = false; double x = 0, y = 0; int in[kNodeInputs] = {}; double p[kNodeParams] = {}; };
    struct Graph
    {
        std::vector<GNode> nodes; int nextId = 1; bool on = true;
        GNode* Find(int id); const GNode* Find(int id) const;
        const GNode* Output() const;        // the output node, when something is connected to it
        bool Used() const { return on && Output() != nullptr; }
    };
    enum NodeKind { NK_None, NK_Mask, NK_Color };
    enum NodeType
    {
        NT_Valleys, NT_Peaks, NT_Direction, NT_Slope, NT_Height, NT_Noise, NT_Cracks, NT_NearLayer, NT_NearSplines, NT_NearObjects,   // the rules' own
        NT_Painted, NT_Altitude, NT_Voronoi, NT_Waves, NT_Constant,
        NT_Blur, NT_Contrast, NT_Edges, NT_Dither, NT_Invert, NT_Levels, NT_Clamp, NT_Power,
        NT_Multiply, NT_Add, NT_Subtract, NT_Max, NT_Min, NT_Mix,
        NT_Color, NT_Ramp, NT_ColorMix, NT_Brightness,
        NT_AlphaOut, NT_ColorOut, NT_Count
    };
    struct NodeDef { const char* name; const char* group; int out; int inputs; int inKind[kNodeInputs]; const char* inName[kNodeInputs]; int params; ParamDef p[kNodeParams]; int rule; const char* about; };
    const NodeDef& NodeInfo(int type);
    struct NodeField { int kind = NK_None; std::vector<float> v; };     // mask: n*n values, colour: 3 per point
    GNode& AddNode(Graph& g, int type, double x, double y);
    void RemoveNode(Graph& g, int id);                                  // and every link to it
    // from's output to input `input` of node `to`. False, with why in plain words, when the kinds do not fit or it would loop
    bool Connect(Graph& g, int from, int to, int input, std::string* why = nullptr);
    Graph StarterGraph(bool colour);                                    // a small working graph to begin from
    // Works the graph out over the terrain grid. all (optional) gets every node's field, for previews. False = nothing reaches the output
    bool EvalGraph(const Terrain& t, const Layer& l, const Graph& g, const std::vector<float>& h, NodeField& out, std::unordered_map<int, NodeField>* all = nullptr);
    // what the rule types make, for the graph's input nodes. ref = the layer an RT_Layer rule looks at
    void RuleField(const Terrain& t, const Layer& l, int ruleType, const double* p, int ref, const std::vector<float>& h, std::vector<float>& out);
    // RT_Blur, RT_Contrast, RT_Edge, RT_Dither on a field, as the Rules list does it
    void AdjustField(const Terrain& t, int ruleType, const double* p, std::vector<float>& v);


    // Outlines of things that stand in the map, in map coordinates: a convex shape seen from above, and its height range
    struct Foot { std::vector<std::pair<double, double>> o; double z0 = 0, z1 = 0; };
    struct PrefabRef { std::string model; double origin[3] = {}, angles[3] = {}; };
    void BrushOutlines(const std::string& mapText, std::vector<Foot>& out, std::vector<PrefabRef>* prefabs = nullptr);      // solid brushes only: no tools, triggers, volumes, patches
    void PlaceOutlines(const std::vector<Foot>& in, const PrefabRef& at, std::vector<Foot>& out);      // from a prefab's space to outside it
    bool ModelOutline(const double mins[3], const double maxs[3], double yaw, const std::string& name, Foot& out);      // false = too big to trust its box
    void SetObjects(std::vector<Foot> list);      // what RT_Object and "Keep off objects" look at
    const std::vector<Foot>& Objects();

    // LT_Spline: points relative to the terrain's corner and base height
    enum SplineParam { SP_Width, SP_Blend, SP_Depth, SP_Round, SP_Follow, SP_Paint, SP_Rough, SP_Gap, SP_Loop };
    struct Knot { double x = 0, y = 0, z = 0; };
    struct CurvePt { double x = 0, y = 0, z = 0; int seg = 0; };       // seg = the knot it comes after

    struct Layer
    {
        int id = 0, type = LT_Paint, blend = BM_Additive;
        bool on = true;
        double opacity = 1.0;
        std::string name;
        double p[kParams] = {};
        std::vector<float> content;    // LT_Paint: height offsets, LT_Material and LT_Clutter: painted alpha added to the rules, n*n
        std::vector<float> mask;       // painted alpha 0..1, empty = 1 everywhere
        std::string material;          // LT_Material
        std::string imagePath;         // LT_Image (UTF-8)
        Image image;
        std::vector<Model> models;     // LT_Clutter
        int nextModel = 1;
        int follow = 0, followMode = 0;   // LT_Clutter: id of a material layer, 1 = only where it shows, 2 = only where it does not. LT_Spline: 1 = the material laid along it
        std::vector<Knot> knots;       // LT_Spline
        std::vector<Rule> rules;       // LT_Material, LT_Clutter
        Graph alphaGraph, colorGraph;  // LT_Material, LT_Clutter (colour: LT_Material only). A used alpha graph takes the place of the rules
        int nextRule = 1;
        int group = 0;                 // LT_Material, LT_Clutter: id of the biome it belongs to
        int src = 0;                   // in a biome's layers: their id in the biome's file
        std::string source;            // LT_Biome: the file it came from
        Rule& AddRule(int type);
        std::vector<uint64_t> skip;    // LT_Clutter: cells the user emptied by hand
        Model& AddModel(const std::string& name, double radius, double height = 0);      // radius = half the model's width, sets fitting spacing; height = above its origin, sets the clip height
        Model* FindModel(int id);
    };

    struct Terrain
    {
        double origin[3] = { 0, 0, 0 };   // lower left corner
        int    tiles = 16;                // patches per side
        double spacing = 64;              // units between points
        std::vector<Layer> layers;        // bottom first
        int    nextId = 1;

        int    N() const { return tiles * kTileQuads + 1; }
        double Size() const { return tiles * kTileQuads * spacing; }
        Layer* Find(int id);
        int    IndexOf(int id) const;
        Layer& Add(int type, int aboveId = 0);
        bool   UsesObjects() const;
        bool   Shows(const Layer& l) const;       // switched on, and so is its biome
    };

    Terrain NewTerrain();
    // Heights relative to origin z. upTo = number of layers to apply from the bottom (-1 = all)
    void Evaluate(const Terrain& t, std::vector<float>& out, int upTo = -1);
    // the smooth curve through a spline layer's knots, sampled about every `step` units. One knot gives one point: a round pad
    void SplineCurve(const Layer& l, double step, std::vector<CurvePt>& out);
    double CurveDistance(const std::vector<CurvePt>& c, double x, double y);
    void EvenSlope(Layer& l);          // knots between the first and last get heights on one steady slope
    // LT_Material, from the finished ground. rules = slope, height and noise (0..1); what shows is saturate(rules + painted) * opacity
    void MaterialRules(const Terrain& t, const Layer& l, const std::vector<float>& h, std::vector<float>& rules);
    void MaterialAlpha(const Terrain& t, const Layer& l, const std::vector<float>& h, std::vector<float>& alpha);
    bool MaterialColor(const Terrain& t, const Layer& l, const std::vector<float>& h, std::vector<float>& rgb);   // false = no colour graph, white
    // Everything the clutter layers put on the ground. The same terrain always gives the same result, and a change in one place leaves the rest alone
    struct Spot { int layer = 0, model = 0; uint64_t cell = 0; double pos[3] = {}, ang[3] = {}, scale = 1; };
    void Scatter(const Terrain& t, const std::vector<float>& h, std::vector<Spot>& out, int* cut = nullptr);     // cut = how many the layers' limits left out
    std::string SpotText(const Spot& s, const std::string& model, bool bake = true);
    // An fx entity: fxdef is the effect's path under share\raw\fx without .efx. Its delay is picked from 0 to the
    // FX entry's Random delay by the spot's cell, so loops placed together do not pulse in step.
    std::string FxText(const Spot& s, const Model& fx);
    void FxDefaults(Model& m);      // sparse, cheap settings for a new FX entry
    constexpr int kFxBudget = 256;  // FX placed by all layers together past which Super Terrain warns: each one plays and draws all the time      // a misc_model entity; bake = in the baked shadows and probes ("static")
    // A box clip brush in the middle of a placed model: width x width, from below the ground to height above its origin,
    // both scaled with the model. "" when width is 0. guid "" leaves the guid line out (for comparing)
    std::string ClipText(const Spot& s, double width, double height, const std::string& material, const std::string& guid);
    // Reflection probes. A BO3 reflection_probe is a box: it captures a cube map at its origin and bakes the diffuse GI
    // for everything inside size_min/size_max, fading into its neighbours over blend_mins/blend_maxs.
    struct Probe { double origin[3] = {}, lo[3] = {}, hi[3] = {}, blend[3] = {}; };      // lo/hi: the box's world corners
    // Tiles the terrain with boxes about `spacing` apart, each from below its lowest ground to `above` units over its highest
    std::vector<Probe> ProbeLayout(const Terrain& t, const std::vector<float>& heights, double spacing, double above);
    std::string ProbeText(const Probe& p, const std::string& resolution);      // a reflection_probe entity
    bool ProbeFromText(const std::string& entityText, Probe& out, std::string* resolution = nullptr);
    bool SameProbe(const Probe& a, const Probe& b);      // within half a unit
    bool InProbe(const Probe& p, const double pt[3]);
    extern const char* const kProbeQualities[3];      // resolution per quality: Low, Medium, High

    // Blakintosh Shaders' cod2map collision patch puts a vertex every tess spacing (cg10_x) units on each tessellated patch.
    // BO3 stops at 262144 curve/terrain collision vertices; past that the patch leaves bullets on the flat surface.
    constexpr long long kCollisionVertLimit = 262144;
    constexpr long long kCollisionBudget = 200000;      // what Super Terrain aims for, leaving room for the rest of the map
    long long TessCollisionVerts(int patches, double patchSize, double spacing);
    double FitTessSpacing(int patches, double patchSize, double spacing, long long budget = kCollisionBudget);      // whole units, never lower than spacing, at most 256
    bool ClipBox(const Spot& s, double width, double height, double lo[3], double hi[3]);      // the box ClipText writes; false = none
    constexpr const char* kClipMaterial = "clip";       // blocks players and AI, as Radiant's own clip brushes do
    uint64_t TextKey(const std::string& s);
    void Resample(Terrain& t, int tiles, double spacing);      // keeps painted content, stretched over the new size
    float HeightAt(const std::vector<float>& h, int n, double gx, double gy);   // bilinear, grid coordinates
    bool  RayHit(const Terrain& t, const std::vector<float>& h, const double o[3], const double d[3], double hit[3]);

    // ---- brushes ----
    enum BrushMode { BR_Raise, BR_Smooth, BR_Flatten, BR_Noise, BR_Clone, BR_Clay, BR_Set, BR_Stamp, BR_Count };
    const char* BrushName(int m);
    const char* BrushAbout(int m);
    struct Rect { int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1; bool Empty() const { return x1 < x0; } void Add(const Rect& r); };
    struct Dab
    {
        int mode = BR_Raise;
        double gx = 0, gy = 0;         // centre in grid coordinates
        double radius = 8;             // in points
        double softness = 0.7;         // 0..1
        double strength = 0.5;         // 0..1
        double dt = 0.016;             // seconds this dab stands for
        bool   invert = false;         // lower
        double value = 0;              // flatten / set target, or stamp height
        double unit = 64;              // point spacing, scales raise, noise and clay
        double cdx = 0, cdy = 0;       // clone: source minus destination, in points
        const std::vector<float>* source = nullptr;   // clone: heights when the stroke began
        const Image* stamp = nullptr;
        double turn = 0;               // stamp rotation, radians
        double lo = -1e9, hi = 1e9;    // clamp (0..1 for masks)
    };
    Rect ApplyDab(std::vector<float>& h, int n, const Dab& d);

    // ---- patches ----
    struct PatchTemplate               // learned from a patch Radiant wrote, never guessed
    {
        bool ok = false;
        std::vector<std::string> head; // lines between "mesh {" and the size line
        int  materialLine = -1;
        std::string sizeTail;          // what follows "rows cols"
        std::string material;
        int  nuv = 0;                  // numbers after "t"
        double uv[8][3] = {};          // each = a*x + b*y + c
        bool rowsAlongY = false;       // point order that makes the patch face up
        bool hasColor = false;         // the sample carried painted vertex colour / alpha
        int  rows = 0, cols = 0;
        std::string sort;              // the sample's decalLayerSort, blend patches have one
    };
    // text = entity or clipboard text. guid picks the brush ("" = the first mesh). On failure err says why in plain words
    bool LearnPatch(const std::string& text, const std::string& guid, PatchTemplate& out, std::string& err, std::string* raw = nullptr);
    std::string SaveTemplate(const PatchTemplate& t);
    bool LoadTemplate(const std::string& s, PatchTemplate& t);

    // xyz of tile (tx, ty), 81 points in the template's row/column order
    void TilePoints(const Terrain& t, const std::vector<float>& h, int tx, int ty, bool rowsAlongY, float* xyz);
    // A patch on top of the ground, alpha per point. rgb: 3 per point, empty = white.
    // ground = true: not a patch on top but the ground's own vertex colour (Blakintosh Shaders' blend2/3/4_tess: R, G, B pick
    // layers 2, 3, 4 and alpha scales the displacement), so the ground stays solid and gets no decal sort.
    struct Blend { int layerId = 0; std::string material, sort; double texSize = 0; std::vector<float> alpha, rgb; bool ground = false; };
    // The ground's vertex colour for a Blakintosh blend material: layer i's channel goes from white (unpainted) down to 0 where
    // it shows fully. Up to 3 layers, bottom first; alpha (the displacement scale) is 1 everywhere.
    Blend BlakGround(const Terrain& t, const std::vector<const Blend*>& layers);
    // alpha of a tile in the patch's own point order, 0..255. Returns false when nothing shows there
    bool TileAlpha(const Terrain& t, const Blend& b, int tx, int ty, bool rowsAlongY, uint8_t* out);
    std::string TileText(const Terrain& t, const std::vector<float>& h, int tx, int ty, const PatchTemplate& p, const std::string& material, bool flip, const std::string& guid, const Blend* blend = nullptr);
    constexpr int kMaxBlends = 5;
    const char* BlendSort(int index, int count);   // Radiant's own sort level for blend `index` of `count`, bottom first
    bool GoodMaterial(const std::string& m);
    // what the patches in entity text are: guid, material and first point
    struct Found { std::string guid, material; double x = 0, y = 0; };
    void ReadPatches(const std::string& text, std::vector<Found>& out);
    std::string MaterialOf(const std::string& text, const std::string& guid);   // of a patch, or a brush's first face
    std::string TileGuid(uint64_t seed, int index);
    // worldspawn block with every tile, as Radiant's paste takes it
    bool BuildMapText(const Terrain& t, const std::vector<float>& h, const PatchTemplate& p, const std::string& material, bool flip, uint64_t seed, std::string& out, std::string& err, const std::vector<Blend>* blends = nullptr, const Blend* groundColour = nullptr);

    // ---- biomes: a group of material and clutter layers with one painted zone. In the list the members sit right below their biome ----
    enum BiomeParam { BP_Cover, BP_Rough, BP_Clutter };
    void Tidy(Terrain& t);                                        // puts members back under their biome, frees ones whose biome is gone
    bool MoveLayer(Terrain& t, int id, int by);                   // past the next layer or whole biome, or inside its own biome
    void RemoveLayer(Terrain& t, int id);                         // a biome goes with its members
    int  MakeBiome(Terrain& t, const std::string& name);          // of every loose material and clutter layer, looks the same as before. 0 = there were none
    Terrain BiomeOf(Terrain& t, int id, int* lost = nullptr);     // the biome alone, without anything painted, its layers numbered as in its file (kept in src). lost = links to layers outside it
    int  AddBiome(Terrain& t, const Terrain& biome, int aboveId);
    bool UpdateBiome(Terrain& t, int id, const Terrain& biome);   // new settings from the file, painting stays
    std::string SaveBiome(const Terrain& biome, const std::string& ground);
    bool LoadBiome(const std::string& s, Terrain& biome, std::string& ground, std::string& err);

    // ---- project file ----
    std::string SaveTerrain(const Terrain& t);
    bool LoadTerrain(const std::string& s, Terrain& t, std::string& err);
}
