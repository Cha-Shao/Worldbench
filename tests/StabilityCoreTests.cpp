#include "core/World.h"
#include "core/Perlin.h"
#include "core/WorldCreation.h"
#include "core/MinecraftExport.h"
#include "core/NbtPayload.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtEndian>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool ok, const char *message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
QByteArray entityChunk(const QString &path, int cx, int cz) {
    QFile f(path + QString("/entities/r.%1.%2.mca").arg(wb::floorDiv(cx, 32)).arg(wb::floorDiv(cz, 32)));
    check(f.open(QIODevice::ReadOnly), "entity region present");
    const auto data = f.readAll();
    const int entry = ((cx % 32 + 32) % 32 + (cz % 32 + 32) % 32 * 32) * 4;
    const auto offset = (qFromBigEndian<quint32>(data.constData() + entry) >> 8) * 4096;
    check(offset >= 8192 && offset + 5 < quint32(data.size()), "entity chunk location valid");
    const auto size = qFromBigEndian<quint32>(data.constData() + offset);
    QByteArray framed(4, '\0');
    qToBigEndian<quint32>(1024 * 1024, framed.data());
    framed += data.mid(offset + 5, size - 1);
    const auto raw = qUncompress(framed);
    check(!raw.isEmpty(), "entity NBT decompresses");
    return raw;
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    try {
        wb::StructureAsset asset;
        asset.id = "audit-asset"; asset.name = "Audit";
        asset.width = asset.height = asset.depth = 4;
        asset.blocks.push_back({1, 1, 1, "minecraft:stone"});
        const auto valid = asset.toJson();
        QString error;
        {
            wb::WorldOptions options;
            options.width=options.depth=64;
            options.flat=true;
            auto roads=wb::World::create(options);
            auto &state=roads.creation;
            state.roadNodes={{"a","A",{-12,24,-12}},{"b","B",{12,75,12}}};
            state.roadEdges={{"path","a","b",1,"minecraft:stone"}};
            auto &path=state.roadEdges.front();
            path.followTerrain=true;
            check(roads.rebuildCreation(error),"diagonal road builds");
            const auto before=roads.generated->heights;
            check(before.size()==49,"single block path has one face-connected turn per diagonal step");
            for(int k=-12;k<=12;++k) {
                check(before.contains(roads.column(k,k)),"path includes centerline");
                if(k>-12)check(before.contains(roads.column(k,k-1)) || before.contains(roads.column(k-1,k)),
                               "one-block diagonal remains walkable");
            }
            std::swap(path.from,path.to);
            check(roads.rebuildCreation(error) && roads.generated->heights==before,"path independent of endpoint order");
            path.bend=7;
            check(roads.rebuildCreation(error) && roads.generated->heights!=before,"bend changes diagonal route");
            const auto curved=roads.generated->heights;
            std::swap(path.from,path.to);
            check(roads.rebuildCreation(error) && roads.generated->heights==curved,"curved road direction independent");
            auto remaining=curved;
            std::vector<int> visit{roads.column(-12,-12)};
            while(!visit.empty()) {
                int p=visit.back();visit.pop_back();
                if(!remaining.erase(p))continue;
                for(int step:{-1,1,-roads.width,roads.width})visit.push_back(p+step);
            }
            check(remaining.empty() && curved.contains(roads.column(12,12)),"one-wide curve connected between both nodes");
            path.bendSeed=309;
            check(roads.rebuildCreation(error) && roads.generated->heights!=curved,"different seed changes bend");
            path.bend=0;
            state.roadNodes[1].position.setZ(-12);
            for(int width:{1,2,3,4,7,8}) {
                path.width=width;
                check(roads.rebuildCreation(error),"moved road rebuild");
                int painted=0;
                for(int z=-32;z<32;++z)painted+=roads.generated->heights.contains(roads.column(0,z));
                check(painted==width && !roads.generated->heights.contains(roads.column(12,12)),
                      "exact cross section and previous path removed");
            }
        }
        {
            wb::TerrainInstance example;
            example.id="math";example.name="Math";
            wb::PcgGraph graph;
            graph.id=example.id;graph.name=example.name;
            graph.nodes={{"a","constant",{{"value",.25}}},{"sum","add",{{"b",.25},{"uiX",160}}},
                         {"map","remap",{{"inMin",0},{"inMax",.25},{"outMin",0},{"outMax",.4}}},
                         {"limit","clamp",{{"min",.1},{"max",.7}}},{"height","output_height",{}}};
            graph.connections={{"a","value","sum","a"},{"sum","value","map","value"},
                               {"map","value","limit","value"},{"limit","value","height","value"}};
            example.recipe=example.draft=graph.toJson();
            wb::upgradeTerrainGraph(example);
            const auto upgraded=example.recipe;
            wb::upgradeTerrainGraph(example);
            check(example.recipe==upgraded && example.draft==upgraded &&
                  upgraded["connections"]==graph.toJson()["connections"] &&
                  upgraded["nodes"].toArray()[1].toObject()["parameters"].toObject()["uiX"]==160,
                  "user math graph retains layout, wiring and draft");
            std::atomic_bool stop{false};
            check(wb::bakeTerrain(example,upgraded,error,stop,64) && example.image &&
                  std::abs(int(example.image->values[0])-45875)<=1,
                  "old add, extended remap and clamp preserve height");
        }
        {
            check(std::abs(wb::perlin2D(-1.000001,.33,7)-wb::perlin2D(-.999999,.33,7))<.00001,
                  "gradient field is continuous across negative cell boundaries");
            wb::TerrainInstance hill;
            hill.id="hill"; hill.name="Hill";
            wb::PcgGraph g;
            g.id=hill.id;g.name=hill.name;
            g.nodes={{"p","perlin",{{"seed",19},{"scale",84},{"octaves",4}}},
                     {"height","output_height",{}},{"prior","constant",{{"value",.6}}},
                     {"keep","isolate",{{"centerX",.5},{"centerZ",.5},{"radiusX",.35},{"radiusZ",.3},{"feather",.3}}},
                     {"out","output_coverage",{}}};
            g.connections={{"p","value","height","value"},{"prior","value","keep","value"},{"keep","value","out","value"}};
            std::atomic_bool stop{false};
            check(wb::bakeTerrain(hill,g.toJson(),error,stop,64) && hill.coverage && hill.image,"bake isolated hill");
            auto field=hill.image->values;
            check(hill.coverage->sample(.5,.5)>.59 && hill.coverage->sample(.5,.5)<.61 &&
                  hill.coverage->sample(.8,.5)>.1 && hill.coverage->sample(.8,.5)<.5 &&
                  hill.apply(12,hill.x+2,hill.z+2)==12,"combine upstream mask, feather and preserve surrounding terrain");
            check(wb::bakeTerrain(hill,g.toJson(),error,stop,64) && field==hill.image->values,"reproducible Perlin bake");
            g.nodes.front().parameters["seed"]=20;
            check(wb::bakeTerrain(hill,g.toJson(),error,stop,64) && field!=hill.image->values,"seed changes Perlin field");
        }
        wb::StructureAsset decoded;
        check(wb::StructureAsset::fromJson(valid, decoded, error), "valid coordinates accepted");
        for (const auto &key : {"x", "y", "z"}) {
            for (const auto &value : QJsonArray{"invalid", 1.5, true, QJsonValue(), -1, 4, 1e20}) {
                auto bad = valid;
                auto blocks = bad["blocks"].toArray();
                auto block = blocks[0].toObject(); block[key] = value;
                blocks[0] = block; bad["blocks"] = blocks;
                check(!wb::StructureAsset::fromJson(bad, decoded, error), "malformed block coordinate rejected");
            }
        }
        for (const auto &key : {"width", "height", "depth", "groundBlend"}) {
            auto bad = valid; bad[key] = "invalid";
            check(!wb::StructureAsset::fromJson(bad, decoded, error), "non-numeric dimension rejected");
        }
        wb::CaveMarker marker;
        marker.id = "marker"; marker.assetId = asset.id; marker.kind = "portal";
        marker.position = marker.end = {2, 2, 2};
        auto json = marker.toJson(); json["end"] = QJsonArray{1, "invalid", 1};
        wb::CaveMarker parsed;
        check(!wb::CaveMarker::fromJson(json, parsed, error), "malformed cave endpoint rejected");
        json.remove("end");
        check(wb::CaveMarker::fromJson(json, parsed, error) && parsed.end == marker.position,
              "legacy missing endpoint retains position");
        wb::StructureAsset large;
        large.width = large.depth = 512; large.height = 61;
        int checkpoints = 0;
        const auto cancelled = wb::analyzeAssetCave(large, {}, [&] { return ++checkpoints < 3; });
        check(cancelled.cancelled && cancelled.labels.empty() && !cancelled.valid,
              "large cave analysis cancels without publishing partial labels");
        for (int side : {-1, 1}) {
            auto world = wb::World::create(wb::WorldOptions{32, 1, -60, 10, 0, true});
            auto generated = std::make_shared<wb::GeneratedCreation>(32, 32);
            const int coordinate = side < 0 ? -15 : 1, selected = side < 0 ? -16 : 0;
            const auto entity = wb::nbtText("id", "minecraft:armor_stand") +
                                wb::nbtVector("Pos", {float(coordinate), 12, float(coordinate)}) + QByteArray(1, '\0');
            generated->entities.push_back({{float(coordinate), 12, float(coordinate)}, entity});
            // An entity in the adjacent chunk must remain excluded.
            generated->entities.push_back({{float(side < 0 ? 1 : -1), 12, float(coordinate)},
                                          wb::nbtText("id", "minecraft:pig") + QByteArray(1, '\0')});
            world.generated = generated;
            auto partial = wb::exportMinecraft(world, temp.filePath(QString("partial%1").arg(side)),
                                                nullptr, {}, QRect(selected, selected, 1, 1));
            auto aligned = wb::exportMinecraft(world, temp.filePath(QString("aligned%1").arg(side)),
                                                nullptr, {}, QRect(selected, selected, 16, 16));
            check(partial.ok && aligned.ok && partial.chunks == 1 && aligned.chunks == 1,
                  "partial and aligned selections export the same chunk");
            const int c = side < 0 ? -1 : 0;
            auto raw = entityChunk(partial.path, c, c);
            check(raw == entityChunk(aligned.path, c, c) && raw.contains("minecraft:armor_stand") &&
                      !raw.contains("minecraft:pig"), "entities match effective chunk bounds");
        }
        std::cout << "PASS " << checks << " stability core checks\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL after " << checks << " stability checks: " << e.what() << '\n';
        return 1;
    }
}
