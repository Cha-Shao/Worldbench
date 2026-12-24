#pragma once
#include "VoxelPages.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QMatrix4x4>
#include <QRect>
#include <QString>
#include <QVector3D>
#include <cstdint>
#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace wb {

// The creation graph is intentionally a small, typed, deterministic subset of
// UE/Houdini PCG. It is a data model first: the same graph is evaluated by the
// preview, export and MCP paths, and unknown node types remain diagnosable.
struct PcgNode {
    QString id;
    QString type;
    QJsonObject parameters;
    bool operator==(const PcgNode &) const = default;
};
struct PcgConnection {
    QString fromNode, fromPort, toNode, toPort;
    bool operator==(const PcgConnection &) const = default;
};
struct PcgGraph {
    QString id, name = "未命名 PCG 图";
    int version = 1;
    bool enabled = true;
    std::vector<PcgNode> nodes;
    std::vector<PcgConnection> connections;
    QStringList diagnostics;
    bool surfaceMaterial = false;
    bool validate(QString &error) const;
    double evaluate(double x, double z, double height, double slope, uint32_t seed,
                    QString *error = nullptr) const;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, PcgGraph &, QString &error);
    bool operator==(const PcgGraph &) const = default;
};

struct PcgVolume {
    QString id, name = "PCG 范围";
    QString graphId;
    QVector3D min{-32, 0, -32}, max{32, 128, 32};
    float transition = 8.f;
    uint32_t seed = 1;
    bool enabled = true, visible = true;
    QString sourceId;
    bool contributionOnly = true;
    QJsonObject overrides;
    QVector3D rotation;
    QString seedDomain; // Preserve random field identity when separating a legacy mixed graph.
    QRectF footprint() const;
    QMatrix4x4 orientation() const; // Rotate world-aligned min/max around their midpoint.
    bool operator==(const PcgVolume &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, PcgVolume &, QString &error);
};

struct StructureBlock {
    int x = 0, y = 0, z = 0;
    QString state = "minecraft:air";
    QByteArray nbt;
    bool operator==(const StructureBlock &) const = default;
};
// Imported voxel data is shared by immutable world/history snapshots. Editing
// metadata never duplicates millions of block strings.
template <class T> class SharedValues {
    std::shared_ptr<std::vector<T>> data_ = std::make_shared<std::vector<T>>();
    void detach() {
        if (data_.use_count() != 1)
            data_ = std::make_shared<std::vector<T>>(*data_);
    }

  public:
    size_t size() const { return data_->size(); }
    bool empty() const { return data_->empty(); }
    auto begin() const { return data_->cbegin(); }
    auto end() const { return data_->cend(); }
    const T &operator[](size_t i) const { return (*data_)[i]; }
    void clear() { data_ = std::make_shared<std::vector<T>>(); }
    void reserve(size_t n) {
        detach();
        data_->reserve(n);
    }
    void push_back(T value) {
        detach();
        data_->push_back(std::move(value));
    }
    const void *identity() const { return data_.get(); }
    bool operator==(const SharedValues &o) const { return data_ == o.data_ || *data_ == *o.data_; }
};
struct StructureEntity {
    QVector3D position;
    QByteArray nbt;
    bool operator==(const StructureEntity &) const = default;
};
struct StructureModifier {
    QString id, type = "array";
    bool enabled = true, relative = true, constant = false;
    int count = 2;
    QVector3D relativeOffset{1, 0, 0}, constantOffset;
    QString axis = "x";
    int thickness = 1;
    bool shell() const { return type == "hollow" || type == "frame"; }
    bool operation() const { return type == "subtract" || type == "replace"; }
    bool operator==(const StructureModifier &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, StructureModifier &, QString &);
};
struct StructurePart {
    QString id, name;
    QString shape;
    QVector3D shapeSize;
    bool shapeHollow = false, editOperation = false;
    bool shapeFrame = false;
    int shapeStepDepth = 2;
    std::vector<QVector3D> shapeVertices;
    int shapeThickness = 1, shapeSides = 6;
    QVector3D position, rotation, scale{1, 1, 1};
    QVector3D pivot;
    bool customPivot = false;
    std::vector<StructureModifier> modifiers;
    bool visible = true, subtract = false;
    bool replaceOnly = false; // Evaluated output only, serialized through the modifier.
    SharedValues<StructureBlock> blocks;
    SharedValues<StructureEntity> entities;
    bool operator==(const StructurePart &) const = default;
    QJsonObject toJson(bool includeBlocks = true) const;
    static bool fromJson(const QJsonObject &, StructurePart &, QString &);
};
struct StructureAsset {
    QString id, name, sourcePath, format;
    int width = 0, height = 0, depth = 0;
    QVector3D pivot{0, 0, 0};
    int groundBlend = 0;
    QString placement = "place"; // place, carve, ignore
    QStringList markers;
    SharedValues<StructureBlock> blocks;
    SharedValues<StructureEntity> entities;
    std::vector<StructurePart> parts;
    QVector3D modelOrigin;
    QString category = "closed"; // open or closed; historical files may use plant/building/cave.
    bool isOpen() const { return placement != "cave" && (category == "open" || category == "plant"); }
    QString diagnostic;
    QVector3D defaultRotation, defaultScale{1, 1, 1};
    bool operator==(const StructureAsset &) const = default;
    QJsonObject toJson(bool includeBlocks = true) const;
    static bool fromJson(const QJsonObject &, StructureAsset &, QString &error);
};

struct AssetPreset {
    QString id, name, assetId, filePath;
    QVector3D position, rotation, scale{1, 1, 1};
    bool enabled = true;
    bool operator==(const AssetPreset &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, AssetPreset &, QString &error);
};

QMatrix4x4 placementMatrix(const AssetPreset &placement);

struct RoadSample {
    int x = 0, z = 0;
    QString block;
    int chance = 100;
    bool operator==(const RoadSample &) const = default;
};
struct RoadStyle {
    QString id, name;
    QString surface = "minecraft:gravel";
    int width = 5;
    int bend = 0, bendSeed = 42;
    // Sparse overrides. Unspecified cells inherit surface, explicitly empty
    // cells leave exposed ground. Rows repeat along the path in block units.
    int length = 1;
    std::vector<RoadSample> samples;
    bool validateSamples(QString &error) const;
    bool operator==(const RoadStyle &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, RoadStyle &, QString &error);
};
struct RoadNode {
    QString id, name;
    QVector3D position;
    bool enabled = true;
    QString styleId;
    int lift = 0, curve = 0;
    bool autoRoute = false;
    bool operator==(const RoadNode &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, RoadNode &, QString &error);
};
struct RoadEdge {
    QString id, from, to;
    int width = 5;
    QString surface = "minecraft:gravel";
    bool bridge = false, tunnel = false, enabled = true;
    float maxSlope = 30;
    int clearance = 5;
    QString styleId;
    bool followTerrain = false;
    int bend = 0, bendSeed = 42;
    bool autoRoute = false;
    int maxCut = 8;
    bool bendOverride = false;
    // Saved samples preserve an authored curve when an edge is split. The
    // first/last samples anchor subsequent node drags without rerolling bends.
    std::vector<QVector3D> guide;
    // Keep the longitudinal phase when splitting between two pattern rows.
    double sampleOffset = 0;
    bool operator==(const RoadEdge &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, RoadEdge &, QString &error);
};

// The section is mirrored around the centreline. Each radial column can
// have its own depth and up to 16 painted layers, indexed from the bed down.
struct RiverProfile {
    QString id,name;
    int width=13,depth=4,bank=3,sideWidth=2,bedLayers=1;
    QString bed="minecraft:dirt",side="minecraft:gravel",shore="minecraft:sand";
    std::vector<int> depths;
    QMap<int,QString> paint;
    int depthAt(int band) const;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &,RiverProfile &,QString &error);
    bool operator==(const RiverProfile &) const = default;
};

// Lakes use position.y as the fill level. Rivers sample terrain at X/Z
// before channel cuts and generated placements, ignoring legacy Y values.
struct WaterNode {
    QString id, name;
    QVector3D position;
    int width=9, depth=3;
    bool enabled=true;
    QString bed="minecraft:gravel";
    int bank=6;
    bool basin=false;
    QString shore, bedGraph, shoreGraph;
    QString side;
    int sideWidth=1, bedLayers=1;
    QString profileId;
    bool useProfile=false,individual=false;
    // When individual, holds the inherited style. Otherwise holds the
    // suspended override. Position, level, identity and visibility stay local.
    QJsonObject alternate;
    bool excludeSea=false; // Independent seed, never connected to a channel.
    // Fluid properties apply to an entire connected system independently
    // of the inherited / per-node cross section.
    bool lava=false;
    int viscosity=40,speed=100,cooling=0,crust=0,accretion=0,glow=100,contact=0;
    bool automatic=false,locked=false;
    QJsonObject fluid() const;
    bool setFluid(QJsonObject,QString &);
    QJsonObject style() const;
    bool applyStyle(const QJsonObject &,QString &error);
    bool operator==(const WaterNode &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, WaterNode &, QString &error);
};
struct WaterEdge {
    QString id, from, to;
    QString mode="auto"; // local drainage, graded river, explicit falls, cut-limited natural
    int meander=55, fallAt=50;
    bool enabled=true;
    int maxCut=32;
    bool automatic=false,locked=false;
    bool operator==(const WaterEdge &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, WaterEdge &, QString &error);
};
struct CaveMarker {
    QString id, assetId, kind = "portal"; // portal, interior, seal, exit
    QVector3D position;
    bool enabled = true;
    QVector3D end;
    QString name;
    QVector3D rotation;
    bool operator==(const CaveMarker &) const = default;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, CaveMarker &, QString &error);
};

struct PcgAsset {
    QString id, name;
    PcgVolume volume;
    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &, PcgAsset &, QString &error);
    bool operator==(const PcgAsset &) const = default;
};
struct BedEdit {
    QString owner;
    int height = 0;
    QString material;
    // Reference before this stroke. Legacy edits and lake beds are absolute.
    int reference = -9999;
    int resolve(int base) const {
        return reference==-9999 ? height : std::clamp(base+height-reference,-63,318);
    }
    bool operator==(const BedEdit &) const = default;
};
struct CreationState {
    QStringList folders;
    QMap<QString, QString> assetFolders;
    std::vector<PcgAsset> pcgAssets;
    std::vector<PcgGraph> graphs;
    std::vector<PcgVolume> volumes;
    std::vector<StructureAsset> assets;
    std::vector<AssetPreset> presets;
    std::vector<RiverProfile> riverProfiles;
    std::vector<RoadStyle> roadStyles;
    std::vector<RoadNode> roadNodes;
    std::vector<RoadEdge> roadEdges;
    std::vector<WaterNode> waterNodes;
    std::vector<WaterEdge> waterEdges;
    QMap<QPair<int,int>, BedEdit> bedEdits;
    std::vector<CaveMarker> caveMarkers;
    bool operator==(const CreationState &) const = default;
};

class World;
std::vector<WaterNode> resolvedWaterNodes(const CreationState &);
int waterLevel(const World &, const WaterNode &);
int basinLevel(const World &,int x,int z);
bool splitWater(const World &, CreationState &, const QString &edgeId, const QString &nodeId,
                const QString &secondId, QString &error);
QMap<QString,QStringList> waterSystems(const CreationState &);
bool validateWater(const CreationState &, QString &error);
// Restrict work to the river reaches touched by a terrain edit, or changed
// since a previous scene. A move/deletion needs both before and after areas.
QRect waterFootprint(const CreationState &, const QRect &area = {}, const CreationState *other = nullptr);
struct WaterColumn {
    int bed, level, curtain;
    QString material, owner;
    uint32_t block = 0;
    QString style;
    // Keep an open channel across a waterfall, including both landings.
    bool fallChannel = false;
    int reference = -9999;
    bool side = false;
    bool painted = false;
    int band = -1;
    uint32_t fluidBlock=0;
    uint8_t glow=100;
    float flowDistance=0;
    int brushedHeight(int y) const { return fallChannel ? std::min(y,level-1) : y; }
};
using WaterColumns=std::unordered_map<int,WaterColumn>;
struct WaterfallGuide {
    int percent=50;
    std::vector<QVector3D> lip;
};
using RiverLines=QHash<QString,std::vector<QVector3D>>;
using WaterfallGuides=QHash<QString,WaterfallGuide>;
struct RiverRouteCache;
struct RiverRoutes {
    std::shared_ptr<const RiverRouteCache> cache;
    size_t reused=0;
};
WaterColumns carveWater(const World &, const std::function<void()> &checkpoint,WaterfallGuides *guides=nullptr,
                        QHash<QString,int> *cuts=nullptr,RiverLines *lines=nullptr,RiverRoutes *routes=nullptr);
const PcgGraph *libraryGraph(const CreationState &state, const QString &id);
QStringList scatterReferences(const PcgGraph &graph);
// Imports a legacy embedded graph or an expanded exchange manifest into a staged project.
bool indexGraph(CreationState &state, const QJsonObject &bundle, QString &graphId, QString &error,
                bool authoritativeIds = false);

struct PcgSample {
    double x = 0, z = 0, height = 0, baseHeight = 0, slope = 0, localX = 0, localZ = 0, mask = 1;
    uint32_t seed = 1;
    double input = 1;
    const QJsonObject *parameters = nullptr;
    double region = 0;
    std::array<double,5> channels{};
    double gradientX = 0, gradientZ = 0;
};
struct PcgPlan;
struct PcgInstruction {
    QString type;
    QString id;
    QJsonObject parameters;
    int a = -1, b = -1, t = -1, value = -1;
    std::shared_ptr<const PcgPlan> subgraph;
    // Decode once when compiling the graph, outside the per-column loop.
    enum class Op { Parameter, Input, Subgraph, Constant, WorldX, WorldZ, LocalX, LocalZ,
        WorldHeight, BaseHeight, Community, Wetness, Erosion, Sediment, Rockiness, Riverbank,
        Region, Invert, Subtract, Snowline, Cliff, Meadow, Slope, NormalY, Mask, Seed, Noise, Perlin,
        PaintMask, Add, Multiply, Min, Max, Mix, Compare, Range, Remap, Curve, Clamp, Output };
    Op op = Op::Output;
    double aDefault = 0, bDefault = 0, valueDefault = 1;
    std::array<double, 8> args{};
    QString parameterName;
    std::vector<std::array<double, 2>> points;
    void decode();
};
struct PcgPlan {
    std::vector<PcgInstruction> instructions;
    int output = -1;
    double evaluate(const PcgSample &sample) const;
    std::vector<double> evaluateValues(const PcgSample &sample) const;
    void evaluateValues(const PcgSample &sample, std::vector<double> &values,
                        const std::vector<std::vector<float>> *fields = nullptr, size_t column = 0) const;
};
bool compileGraph(const PcgGraph &graph, PcgPlan &plan, QString &error);
QJsonArray pcgNodeCatalog();
// Macro definitions are embedded in graph nodes. Expansion is transient and
// preserves the output node ID, so probes, field previews and exports agree.
bool expandMacros(QJsonObject &graph,bool terrain,QString &error,const QString &only={});
bool checkMacro(const QJsonObject &,QString &error);
bool validateCreation(const CreationState &state, QString &error);
bool validAssetTransform(const AssetPreset &preset);
class World;
// A row is padded to 32 columns. One bit per column is shared by CPU
// queries and the viewport instead of materializing an air voxel per depth.
struct SeaExclusion {
    int originX=0, originZ=0, width=0, depth=0, stride=0;
    QByteArray bits;
    QRect bounds;
    bool contains(int x,int z) const {
        x-=originX; z-=originZ;
        return x>=0 && x<width && z>=0 && z<depth &&
               (uint8_t(bits[z*stride+(x>>3)]) & (1<<(x&7)));
    }
};
std::shared_ptr<const SeaExclusion> closedSeaBasins(const World &,const std::function<void()> &checkpoint);
struct GeneratedCreation {
    explicit GeneratedCreation(int width, int depth)
        : objectCells(width, depth), cells(width, depth), geometryCells(width, depth), caveAir(width, depth) {
    }
    // World immediately after roads and scatter, before individually placed structures.
    std::shared_ptr<const GeneratedCreation> procedural;
    std::vector<QVector3D> reservationWitnesses;
    // Only shared across repaints with identical object geometry and ownership.
    std::shared_ptr<const char> geometryIdentity = std::make_shared<const char>(0);
    // Bounds include rejected candidates: removing a ground obstruction may admit one.
    struct ScatterFootprint {
        QRect bounds; // Includes the sample itself, even with an off-centre pivot.
        int owner = -1;
    };
    std::vector<ScatterFootprint> scatterFootprints;
    // Candidates that passed the graph, in raster order, including collisions.
    // Local edits replace only roots in the changed region, before placement.
    struct ScatterRequest { AssetPreset placement; int embed; size_t footprint; };
    using ScatterList = std::vector<ScatterRequest>;
    QHash<QString, std::shared_ptr<const ScatterList>> scatterLists;
    // Water/terrain geometry can change without changing any object mesh.
    std::shared_ptr<const char> objectIdentity = std::make_shared<const char>(0);
    // For an immediate transition only. The token does not retain the previous world.
    std::shared_ptr<const char> replaySource;
    std::vector<int> replayOwners;
    bool footprintsComplete = true;
    std::set<int> placementPages;
    struct PlacementStamp {
        AssetPreset transform;
        std::vector<std::pair<QVector3D, uint32_t>> voxels;
        std::vector<std::pair<QVector3D, QByteArray>> blockEntities;
    };
    QHash<QString, std::shared_ptr<const PlacementStamp>> stamps;
    struct Object {
        QString id, ownerId;
        AssetPreset placement;
    };
    struct MaterialRun {
        int x, y, z, depth;
        uint32_t surface, under;
    };
    std::shared_ptr<const std::vector<MaterialRun>> materialRuns;
    // Dense paint uses shared 64-column tiles. A column can have several
    // overlapping depths, with the most recent output taking priority.
    struct PaintTile {
        struct Layer {
            int16_t top, depth;
            uint32_t surface, under, previous;
            bool operator==(const Layer &) const = default;
        };
        std::array<uint32_t,4096> heads{};
        // One horizontal biome sample per Minecraft 4x4 quart, repeated vertically.
        std::array<uint8_t,256> biomes{};
        std::vector<Layer> layers;
    };
    using PaintTiles=std::unordered_map<int,std::shared_ptr<PaintTile>>;
    PaintTiles paint;
    static int tileKey(int x,int z) {return (z>>6)*256+(x>>6);}
    static int tileIndex(int x,int z) {return (z&63)*64+(x&63);}
    const uint32_t *paintAt(int x,int y,int z) const {
        if (paint.empty()) return nullptr;
        auto it=paint.find(tileKey(x,z));
        if (it==paint.end()) return nullptr;
        auto &tile=*it->second;
        for (auto n=tile.heads[tileIndex(x,z)];n;) {
            auto &layer=tile.layers[n-1];
            if (y<=layer.top && y>layer.top-layer.depth)
                return y==layer.top?&layer.surface:&layer.under;
            n=layer.previous;
        }
        return nullptr;
    }
    using ScatterSamples = std::unordered_map<int, PcgSample>;
    QHash<QString, std::shared_ptr<const ScatterSamples>> scatterSamples;
    uint64_t evaluatedSurfaceColumns = 0, sampledScatterColumns = 0;
    size_t reusedScatterObjects = 0;
    std::vector<Object> objects;
    // Ownership is derived only. Export still uses the complete cells map.
    VoxelPages<size_t> objectCells;
    VoxelPages<uint32_t> cells;
    std::unordered_map<int, int> heights;
    // Share this immutable index with placement-only snapshots.
    struct Channels {
        QRect bounds;
        std::unordered_map<int, short> top;
        std::unordered_map<int, QRect> wetPages;
        WaterfallGuides guides;
        RiverLines lines;
        WaterColumns surface;
        QRect lavaBounds;
        QHash<QString,int> cuts;
        std::vector<int> levels;
        RiverRoutes routes;
    };
    std::shared_ptr<const Channels> channels;
    QHash<QString, std::vector<QVector3D>> roadLines;
    QHash<QString, QRect> roadBounds;
    bool hasMolten=false;
    std::shared_ptr<const SeaExclusion> excludedSea;
    std::vector<QVector3D> scatterPoints;
    QStringList diagnostics;
    std::set<int> geometryChunks;
    VoxelPages<uint8_t> geometryCells;
    VoxelPages<uint8_t> caveAir; // Confirmed interiors and portals clip underlying edits.
    std::vector<QRect> surfaceHoles;
    std::unordered_map<uint64_t, QByteArray> blockEntities;
    std::vector<StructureEntity> entities;
};
using CreationProgress = std::function<bool(int, const QString &)>;
std::shared_ptr<const GeneratedCreation> generateCreation(World &world, QString &error,
                                                          const CreationProgress &progress = {},
                                                          bool reuseMaterials = false,
                                                          bool reuseScatter = false, QRect terrainDirty = {});
bool canReuseScatter(const World &, const AssetPreset &, const AssetPreset &);
bool importStructure(const QString &path, StructureAsset &asset, QString &error);
bool parseCreationBlock(const QString &text, struct BlockState &state, QString &error);
struct CaveAnalysis;
CaveAnalysis analyzeAssetCave(const StructureAsset &asset, const std::vector<CaveMarker> &markers,
                              const std::function<bool()> &keepGoing = {});

QJsonObject saveCreation(const CreationState &state);
bool loadCreation(const QJsonObject &object, CreationState &state, QString &error);
bool importStructureJson(const QString &path, StructureAsset &asset, QString &error);

struct CaveAnalysis {
    int width = 0, height = 0, depth = 0;
    std::vector<uint8_t> labels; // 0 outside, 1 inside, 2 portal, 3 leak, 4 unconfirmed chamber
    int chambers = 0;
    int unconfirmedChambers = 0;
    int interior = 0, portals = 0;
    bool cancelled = false;
    QStringList diagnostics;
    bool valid = false;
};
CaveAnalysis analyzeCave(const std::vector<uint8_t> &solid, int width, int height, int depth,
                         const std::vector<QVector3D> &portals, const std::vector<QVector3D> &interiorSeeds);
bool splitRoad(CreationState &state, const World &world, const QString &edgeId,
               const QString &newNodeId, const QString &newEdgeId, float fraction, QString &error);
bool validateRoadGuide(const RoadEdge &, QString &error);
QRect roadSearchArea(QVector3D a, QVector3D b, int width);
void generateRoads(const World &world, GeneratedCreation &out, QRect &dirty,
                   const std::function<uint32_t(const QString &)> &block,
                   const std::function<void(int, int, int, uint32_t, bool, bool)> &put,
                   const std::function<void()> &checkpoint);
std::vector<QVector3D> buildRoadPolyline(const RoadNode &start, const RoadNode &end,
                                         const RoadEdge &edge, float spacing);
std::vector<QVector3D> buildRoadPolyline(const std::vector<RoadNode> &nodes, const RoadEdge &edge,
                                         float spacing = 2.f);

} // namespace wb
