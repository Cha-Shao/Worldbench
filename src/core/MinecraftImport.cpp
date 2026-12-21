#include "MinecraftImport.h"
#include "NbtReader.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QtZlib/zlib.h>
#include <array>
#include <bit>
#include <set>

namespace wb {
namespace {
[[noreturn]] void fail(const QString &s) { throw std::runtime_error(s.toStdString()); }
constexpr int Section = 4096;
QVariantMap readNbt(QByteArray src, int mode) {
    constexpr int limit=16<<20;
    if (src.isEmpty() || src.size()>limit) fail("地图数据包大小异常");
    if (mode==1 || mode==2) {
        z_stream z{};
        if (inflateInit2(&z,mode==1 ? 31 : 15)!=Z_OK) fail("无法初始化地图解压器");
        struct End { z_stream &z; ~End(){ inflateEnd(&z); } } end{z};
        z.next_in=reinterpret_cast<Bytef *>(src.data());
        z.avail_in=uInt(src.size());
        QByteArray output;
        int status=Z_OK;
        while (status==Z_OK) {
            char buffer[65536];
            z.next_out=reinterpret_cast<Bytef *>(buffer);
            z.avail_out=sizeof buffer;
            status=inflate(&z,Z_NO_FLUSH);
            output.append(buffer,sizeof buffer-z.avail_out);
            if (output.size()>limit) fail("地图单块解压超过 16 MiB");
        }
        if (status!=Z_STREAM_END || z.avail_in) fail("地图压缩数据截断或损坏");
        src=std::move(output);
    } else if (mode!=3) fail("不支持此区块压缩方式，请在游戏中使用默认压缩另存副本");
    return NbtReader{std::move(src),0,500000}.read();
}

struct Region {
    QString path;
    int x,z;
    QByteArray header;
    uint32_t location(int slot) const {
        return qFromBigEndian<uint32_t>(header.constData()+slot*4);
    }
};

QJsonObject registry(QString name) {
    QFile file(":/translations/"+name+".json");
    if (!file.open(QIODevice::ReadOnly)) fail("缺少内置方块注册表");
    auto data=QJsonDocument::fromJson(file.readAll()).object();
    if (data.isEmpty()) fail("方块注册表为空");
    return data;
}

struct Converter {
    World &world;
    QJsonObject numeric=registry("legacy_blockstates").value("blocks").toObject();
    QJsonObject known=registry("block_properties_1.20.1");
    QHash<QString,uint16_t> cache;
    std::array<int,65536> old;
    bool substitute=false;
    QSet<QString> replaced;
    uint16_t substituteStone(const QString &name) {
        if (!substitute) fail("1.20.1 无对应方块 "+name.left(180)+"，请在副本中替换或勾选「未知方块转石头」");
        if (replaced.size()>=4096) fail("未知方块类型超过 4096 种");
        replaced.insert(name.left(180));
        return Stone;
    }
    std::vector<bool> ground;
    QSet<QString> adjusted;
    QSet<QString> unknownBiomes;
    QHash<QString,uint8_t> biomeIds;
    explicit Converter(World &w):world(w) {
        old.fill(-1);
        for (int i=0;i<int(std::size(World::Biomes));++i) biomeIds.insert(World::Biomes[i],uint8_t(i));
        for (auto &state:w.palette) ground.push_back(state.name!="minecraft:air" && state.name!="minecraft:water");
    }
    uint16_t convert(QString label) {
        if (auto it=cache.constFind(label);it!=cache.cend()) return it.value();
        if (cache.size()>=65536) fail("地图方块状态数量超过预算");
        BlockState s; QString error;
        if (!parseCreationBlock(label,s,error)) fail(error.left(220));
        if (s.name=="minecraft:cave_air" || s.name=="minecraft:void_air") s.name="minecraft:air";
        if (s.name=="minecraft:grass_path") s.name="minecraft:dirt_path";
        if (s.name=="minecraft:short_grass") s.name="minecraft:grass";
        if (s.name=="minecraft:flowing_water") s.name="minecraft:water";
        if (s.name=="minecraft:water" && !s.properties.contains("level")) s.properties["level"]="0";
        if (s.name=="minecraft:grass_block" && !s.properties.contains("snowy")) s.properties["snowy"]="false";
        if (!known.contains(s.name) && s.name!="minecraft:air") {
            // A new or modded block must not silently disappear or be exported as another material.
            return substituteStone(s.name);
        }
        const auto allowed=known.value(s.name).toObject();
        for (auto it=s.properties.begin();it!=s.properties.end();) {
            if (!allowed.value(it.key()).toArray().contains(it.value())) {
                adjusted.insert(label);
                it=s.properties.erase(it);
            } else ++it;
        }
        auto id=world.intern(s);
        if (id>=ground.size()) {
            const auto &n=s.name;
            ground.push_back(!world.isAir(id) && n!="minecraft:water" && n!="minecraft:lava" &&
                !n.endsWith("_leaves") && !n.endsWith("_log") && !n.endsWith("_wood") &&
                n!="minecraft:grass" && n!="minecraft:tall_grass" && n!="minecraft:fern" &&
                n!="minecraft:large_fern" && n!="minecraft:snow" && n!="minecraft:vine" &&
                n!="minecraft:lily_pad" && !n.endsWith("_fence") && !n.endsWith("_button") &&
                !n.contains("seagrass") && !n.contains("kelp"));
        }
        cache.insert(label,uint16_t(id));
        return uint16_t(id);
    }
    uint16_t legacy(int id,int meta) {
        auto &result=old[id*16+meta];
        if (result<0) {
            auto key=QString::number(id)+":"+QString::number(meta);
            auto state=numeric.value(key).toString();
            result=state.isEmpty() ? substituteStone(key) : convert(state);
        }
        return uint16_t(result);
    }
    uint8_t biome(QString name) {
        static const QHash<QString,QString> renamed{
            {"mountains","windswept_hills"},{"snowy_tundra","snowy_plains"},{"snowy_mountains","snowy_slopes"},
            {"wooded_hills","forest"},{"taiga_hills","taiga"},{"desert_hills","desert"},{"giant_tree_taiga","old_growth_pine_taiga"},
            {"jungle_hills","jungle"},{"stone_shore","stony_shore"},{"birch_forest_hills","birch_forest"},
            {"wooded_mountains","windswept_forest"},{"snowy_taiga_hills","snowy_taiga"}};
        if (name.startsWith("minecraft:") && renamed.contains(name.mid(10)))
            name="minecraft:"+renamed.value(name.mid(10));
        if (!biomeIds.contains(name) && unknownBiomes.size()<4096) unknownBiomes.insert(name.left(100));
        return biomeIds.value(name);
    }
    uint8_t legacyBiome(int id) {
        static const QHash<int,int> biomes{{0,6},{1,0},{2,7},{3,8},{4,1},{5,2},{6,5},{7,9},{8,51},{9,50},
            {10,10},{11,11},{12,12},{13,13},{14,14},{15,14},{16,15},{17,7},{18,1},{19,2},{20,8},
            {21,16},{22,16},{23,35},{24,17},{25,18},{26,19},{27,3},{28,3},{29,20},{30,21},{31,21},
            {32,22},{33,22},{34,41},{35,23},{36,43},{37,24},{38,36},{39,24},
            {44,49},{45,47},{46,45},{47,49},{48,48},{49,46},{50,44},{129,25},{131,26},{132,38},
            {140,28},{155,27},{156,27},{157,20},{160,40},{161,40},{163,42},{165,37},{168,39},{169,39}};
        if (biomes.contains(id)) return uint8_t(biomes.value(id));
        if (id>=128 && biomes.contains(id-128)) return uint8_t(biomes.value(id-128));
        if (unknownBiomes.size()<4096) unknownBiomes.insert(QString::number(id));
        return 0;
    }
};

// Flattened chunks through 1.15 allow a value to cross a 64-bit boundary.
// Newer chunks pad each word. Some third-party writers omit DataVersion.
std::vector<uint16_t> unpack(const QVariantList &words,int count,int minBits,const std::vector<uint16_t> &palette) {
    if (palette.empty() || palette.size()>size_t(count)) fail("区块调色板大小错误");
    std::vector<uint16_t> out(count,palette[0]);
    if (palette.size()==1 && words.empty()) return out;
    int bits=std::max(minBits,int(std::bit_width(unsigned(palette.size()-1))));
    const int per=64/bits;
    const bool padded=words.size()==(count+per-1)/per;
    if (!padded && words.size()!=(count*bits+63)/64) fail("区块位数组长度错误");
    std::vector<uint64_t> longs;
    for (const auto &word:words) longs.push_back(uint64_t(word.toLongLong()));
    for (int j=0;j<count;++j) {
        const int index=padded ? j/per : j*bits/64;
        const int shift=padded ? j%per*bits : j*bits%64;
        uint64_t value=longs[index]>>shift;
        if (shift+bits>64) value|=longs[index+1]<<(64-shift);
        value&=(1u<<bits)-1;
        if (value>=palette.size()) fail("区块调色板索引越界");
        out[j]=palette[value];
    }
    return out;
}

int nibble(const QByteArray &bytes,int j) {
    return (uchar(bytes.at(j/2))>>((j%2)*4))&15;
}

struct Importer {
    World w;
    Converter convert{w};
    std::shared_ptr<ImportedMap> map=std::make_shared<ImportedMap>();
    std::vector<int16_t> heights;
    std::array<int,384> water{};
    std::array<uint16_t,384*256> blocks{};
    std::array<uint8_t,24*64> biomes{};
    int minY=320,maxY=-64,entities=0,containers=0,legacy=0,flat=0,modern=0;
    int chunks=0,version=0;
    void chunk(const QVariantMap &root,int cx,int cz,int localX,int localZ) {
        const bool wrapped=root.contains("Level");
        const auto level=wrapped ? root.value("Level").toMap() : root;
        if (!level.contains("xPos") || !level.contains("zPos") ||
            level.value("xPos").toInt()!=cx || level.value("zPos").toInt()!=cz)
            fail("区块坐标与区域索引不一致");
        const auto sections=level.value(wrapped?"Sections":"sections");
        if (!sections.isValid() && level.value("Status").toString().endsWith("empty")) return;
        if (sections.typeId()!=QMetaType::QVariantList) fail("缺少地图区段数据");
        entities+=int(level.value("Entities").toList().size());
        containers+=int(level.value(wrapped?"TileEntities":"block_entities").toList().size());
        blocks.fill(Air);biomes.fill(0);
        std::set<int> seen;
        int ymin=320,ymax=-64;
        bool numeric=false;
        for (const auto &v:sections.toList()) {
            auto s=v.toMap();
            if (!s.contains("Y")) fail("区段缺少高度");
            int section=s.value("Y").toInt();
            if (wrapped && section>=252 && section<=255) section-=256;
            if (!seen.insert(section).second) fail("重复的地图区段");
            if (!s.contains("Blocks") && !s.contains("block_states") && !s.contains("Palette")) {
                if (s.contains("BlockStates")) fail("区段缺少方块调色板");
                continue;
            }
            if (section < -4 || section>19) fail("原地图有超出 Y −64…319 的区段，未截断");
            int y=section*16;
            ymin=std::min(ymin,y); ymax=std::max(ymax,y+15);
            auto *dst=blocks.data()+(section+4)*Section;
            if (s.contains("Blocks")) {
                numeric=true;
                auto ids=s.value("Blocks").toByteArray(),meta=s.value("Data").toByteArray(),add=s.value("Add").toByteArray();
                if (ids.size()!=4096 || meta.size()!=2048 || (!add.isEmpty() && add.size()!=2048)) fail("旧版区段长度错误");
                for (int i=0;i<Section;++i) {
                    int id=uchar(ids.at(i))+(add.isEmpty()?0:nibble(add,i)*256);
                    dst[i]=convert.legacy(id,nibble(meta,i));
                }
            } else {
                const auto bc=wrapped?s:s.value("block_states").toMap();
                std::vector<uint16_t> p;
                for (auto e:bc.value(wrapped?"Palette":"palette").toList()) {
                    auto data=e.toMap();
                    BlockState b{data.value("Name").toString(),{}};
                    const auto props=data.value("Properties").toMap();
                    for (auto prop=props.begin();prop!=props.end();++prop) b.properties[prop.key()]=prop.value().toString();
                    p.push_back(convert.convert(b.label()));
                }
                const auto result=unpack(bc.value(wrapped?"BlockStates":"data").toList(),4096,4,p);
                std::copy(result.begin(),result.end(),dst);
            }
            if (s.contains("biomes")) {
                auto b=s.value("biomes").toMap();
                std::vector<uint16_t> p;
                for (auto e:b.value("palette").toList()) p.push_back(convert.biome(e.toString()));
                auto result=unpack(b.value("data").toList(),64,1,p);
                std::copy(result.begin(),result.end(),biomes.begin()+(section+4)*64);
            }
        }
        if (numeric) ++legacy; else if (wrapped) ++flat; else ++modern;
        if (ymin>ymax) return;
        ++chunks;
        minY=std::min(minY,ymin);maxY=std::max(maxY,ymax);
        const auto bio=level.value("Biomes");
        const auto ids=bio.toByteArray();
        const auto nums=bio.toList();
        for (int i=0;i<256;++i) {
            int local=w.column(localX*16+i%16,localZ*16+i/16);
            int top=ymax;
            auto at=[&](int y){ return blocks[(y+64)*256+i]; };
            while (top>=ymin && !at(top)) --top;
            if (top<ymin) continue;
            int g=top;
            while (g>ymin && !convert.ground[at(g)]) --g;
            heights[local]=int16_t(std::clamp(g,-63,318));
            if (at(top)==Water) ++water[top+64];
            ImportedMap::Column col{uint32_t(map->runs.size()),0,int16_t(top),0};
            const int quart=(i/64)*4+(i%16)/4;
            if (ids.size()==256) col.biome=convert.legacyBiome(uchar(ids.at(i)));
            else if (nums.size()==256) col.biome=convert.legacyBiome(nums.at(i).toInt());
            else if (nums.size()==1024) col.biome=convert.legacyBiome(nums.at(std::clamp(g/4,0,63)*16+quart).toInt());
            else col.biome=biomes[(g+64)/4*16+quart];
            // Runs include explicit internal air, so tunnels and overhangs survive.
            auto last=at(ymin);
            if (ymin>-64 && last) map->runs.push_back({int16_t(ymin-1),Air});
            for (int y=ymin+1;y<=top;++y) {
                auto b=at(y);
                if (b==last) continue;
                map->runs.push_back({int16_t(y-1),last});
                last=b;
            }
            map->runs.push_back({int16_t(top),last});
            if (map->runs.size()>ImportedMap::MaxRuns) fail("地图材质过于复杂，请缩小导入区块范围");
            col.count=uint16_t(map->runs.size()-col.start);
            map->columns[local]=col;
        }
    }
    void read(const QString &folder, const std::function<void(int,QString)> &progress, QRect area) {
        QDir dir(folder);
        QFile info(dir.filePath("level.dat"));
        if (!info.open(QIODevice::ReadOnly) || info.size()>(16<<20)) fail("请选择含 level.dat 和 region 的 Java 版存档目录");
        auto data=readNbt(info.readAll(),1).value("Data").toMap();
        if (data.isEmpty()) fail("无效的 level.dat");
        version=data.value("DataVersion",data.value("Version").toMap().value("Id")).toInt();
        if (progress) progress(1,"扫描主世界区块索引");
        QDir files(dir.filePath("region"));
        if (!files.exists()) fail("存档中没有 region 主世界目录");
        QRegularExpression re("^r\\.(-?\\d+)\\.(-?\\d+)\\.mca$");
        std::vector<Region> regions;
        QRect bounds;
        int total=0;
        std::set<std::pair<int,int>> regionKeys;
        for (const auto &path:files.entryList({"r.*.*.mca"},QDir::Files|QDir::NoSymLinks)) {
            auto match=re.match(path);
            if (!match.hasMatch()) continue;
            bool okX=false,okZ=false;
            int rx=match.captured(1).toInt(&okX),rz=match.captured(2).toInt(&okZ);
            if (!okX || !okZ || rx< -58594 || rx>58594 || rz< -58594 || rz>58594) fail("地图区域坐标超出范围");
            if (!area.isNull() && !area.intersects({rx*32,rz*32,32,32})) continue;
            if (!regionKeys.emplace(rx,rz).second) fail("同一区域存在多个文件");
            QFile f(files.filePath(path));
            if (!f.open(QIODevice::ReadOnly) || f.size()<8192) fail("区域文件无法读取或已截断 "+path);
            Region r{f.fileName(),rx*32,rz*32,f.read(4096)};
            if (r.header.size()!=4096) fail("区块索引不完整");
            bool used=false;
            for (int i=0;i<1024;++i) {
                if (!r.location(i)) continue;
                QPoint pt(r.x+i%32,r.z+i/32);
                if (!area.isNull() && !area.contains(pt)) continue;
                bounds|=QRect(pt,QSize(1,1));
                used=true;
                if (++total>65536 || bounds.width()>1024 || bounds.height()>1024)
                    fail("主世界跨度过大，请指定较小的区块范围");
            }
            if (used) regions.push_back(std::move(r));
        }
        if (!total) fail("范围内没有 Java Anvil 区块，请检查 region 目录或区块坐标");
        if (!area.isNull()) bounds=area;
        const int width=std::max(2,bounds.width())*16, depth=std::max(2,bounds.height())*16;
        if (uint64_t(width)*depth>ImportedMap::MaxColumns) fail("单次导入面积超过 4096² 格，请使用局部导入");
        WorldOptions opt{width,2026,-64,0,0,true,depth};
        w=World::create(opt);
        auto centered=[](int c,int n){return std::abs(c)>62500 ? -(n/32)*16 : 16*c;};
        w.originX=centered(bounds.x(),width); w.originZ=centered(bounds.y(),depth);
        w.heights.configure(opt,w.originX,w.originZ);
        heights.assign(size_t(width)*depth,-63);
        map->columns.resize(heights.size(),{0,0,-65,0});
        map->runs.reserve(heights.size()*6);
        int readCount=0;
        for (const auto &r:regions) {
            QFile f(r.path);
            if (!f.open(QIODevice::ReadOnly) || f.read(4096)!=r.header) fail("读取期间地图区块索引发生变化");
            for (int i=0;i<1024;++i) {
                auto loc=r.location(i);
                int x=r.x+i%32,z=r.z+i/32;
                if (!loc || !bounds.contains(x,z)) continue;
                if (progress && readCount%64==0)
                    progress(3+85*readCount/total,QString("转换区块 %1 / %2").arg(readCount).arg(total));
                ++readCount;
                auto pos=qint64(loc>>8)*4096;
                if (pos<8192 || !f.seek(pos)) fail("区块偏移错误");
                auto head=f.read(5);
                if (head.size()!=5) fail("区块头截断");
                auto len=qFromBigEndian<uint32_t>(head.constData());
                int codec=uchar(head.at(4));
                if (len<1 || len+uint64_t(4)>uint64_t(loc&255)*4096) fail("区块存储长度无效");
                QByteArray bytes;
                if (codec&128) {
                    QFile external(files.filePath(QString("c.%1.%2.mcc").arg(x).arg(z)));
                    if (len!=1 || !external.open(QIODevice::ReadOnly) || external.size()>(16<<20)) fail("外部区块文件无效");
                    bytes=external.readAll();codec&=127;
                } else {
                    bytes=f.read(len-1);
                    if (bytes.size()!=len-1) fail("区块数据截断");
                }
                try {
                    auto root=readNbt(bytes,codec);
                    chunk(root,x,z,x-bounds.x()+w.originX/16,z-bounds.y()+w.originZ/16);
                } catch (const std::exception &e) {
                    fail(QString("区块 (%1, %2) · %3").arg(x).arg(z).arg(QString::fromUtf8(e.what())));
                }
            }
        }
        if (!chunks) fail("没有可导入的地形区段");
        w.heights.assign(std::move(heights));
        auto peak=std::max_element(water.begin(),water.end());
        w.seaLevel=int(peak-water.begin())-64;
        map->report={{"version",version},{"legacy",legacy},{"flattened",flat},{"modern",modern},
                     {"chunks",chunks},{"minY",minY},{"maxY",maxY},{"width",w.width},{"depth",w.depth},
                     {"sourceX",bounds.x()*16},{"sourceZ",bounds.y()*16},{"originX",w.originX},{"originZ",w.originZ},
                     {"seaLevel",w.seaLevel},{"states",int(w.palette.size())},{"adjustedStates",convert.adjusted.size()},
                     {"unknownBiomes",convert.unknownBiomes.size()},{"blockEntities",containers},{"embeddedEntities",entities}};
        QStringList replacements=convert.replaced.values();
        replacements.sort();
        map->report["substitutions"]=QJsonArray::fromStringList(replacements);
        w.imported=map;
        w.environment.enabled=true;
        w.environment.elevation=39;
        w.environment.azimuth=32;
        w.environment.haze=12;
        const double size=double(std::max(width,depth));
        const auto middle=w.column(w.originX+width/2,w.originZ+depth/2);
        const double cameraY=std::max<double>((*w.heights.dense)[middle]+size*.29,
            std::min<double>(maxY+size*.20,(*w.heights.dense)[middle]+size*.4+24));
        w.savedCamera={{"position",QJsonArray{w.originX+width*.56,cameraY,w.originZ+depth*.81}},
                       {"yaw",-8.0},{"pitch",-29.0}};
        if (progress) progress(90,"整理地形高度与方块列");
    }
};
}
bool importMinecraft(const QString &folder, World &out, QString &error,
                     const std::function<void(int,QString)> &progress, QRect chunks, bool substituteUnknown) {
    try {
        error.clear();
        if (!chunks.isNull() && (chunks.width()<1 || chunks.height()<1 || chunks.width()>1024 ||
            chunks.height()>1024 || chunks.x() < -1875000 || chunks.y() < -1875000 ||
            chunks.x()>1875000 || chunks.y()>1875000)) fail("区块范围无效");
        auto importer=std::make_unique<Importer>();
        importer->convert.substitute=substituteUnknown;
        importer->read(folder,progress,chunks);
        out=std::move(importer->w);
        return true;
    } catch (const std::exception &e) {
        error=QString::fromUtf8(e.what());
        return false;
    }
}
} // namespace wb
