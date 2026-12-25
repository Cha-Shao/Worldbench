#include "ProjectFormat.h"
#include "ProjectDigest.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QBuffer>
#include <QTemporaryFile>
#include <QFileInfo>
#ifdef Q_OS_WIN
#include <io.h>
#else
#include <unistd.h>
#endif
#include <QDir>
#include <QtEndian>
#include <cmath>
#include <set>
#include <deque>
#include <future>
#include <QThreadPool>
#include <QThread>
#include <algorithm>

namespace wb {
namespace {
constexpr qint64 HeaderSize = 52, MaxFile = 5ll << 30, MaxManifest = 16ll << 20, MaxBlock = 1ll << 20;
constexpr int Tile = 256, MaxRecords = 200000;
bool integer(QJsonValue value, qint64 low, qint64 high) {
    const double n = value.toDouble(-1);
    return value.isDouble() && std::isfinite(n) && n == std::floor(n) && n >= low && n <= high;
}
QByteArray digest(const QByteArray &bytes) {
    return projectDigest(bytes);
}
// In a v17 file, each of two separate sectors can publish one manifest.
// All blocks are immutable once published. A failed append or torn slot leaves
// the other slot usable, and a compact rewrite always uses QSaveFile.
constexpr qint64 SlotStride = 4096, PayloadStart = SlotStride*2;
struct Snapshot {
    qint64 slot = -1, offset = -1;
    QByteArray header, raw;
};
bool readSnapshot(QIODevice &file,Snapshot &current) {
    if (file.size() > MaxFile || file.size() < PayloadStart) return false;
    for (qint64 slot : {qint64(0),SlotStride}) {
        if (!file.seek(slot)) continue;
        const auto h = file.read(HeaderSize);
        if (h.size()!=HeaderSize || !h.startsWith("WBENCH17")) continue;
        const auto at = qFromLittleEndian<quint64>(h.constData()+8);
        const auto len = qFromLittleEndian<quint32>(h.constData()+16);
        if (at<PayloadStart || at>quint64(file.size()) || len<4 || len>MaxManifest+65536 ||
            at+len>quint64(file.size()) || qint64(at)<=current.offset || !file.seek(qint64(at))) continue;
        const auto packed = file.read(len);
        QByteArray bytes;
        if (packed.size()!=len || !unpackProjectBlock(packed,MaxManifest,bytes) || digest(bytes)!=h.mid(20)) continue;
        current={slot,qint64(at),h,std::move(bytes)};
    }
    return current.slot>=0;
}
bool syncFile(QFile &file) {
    if (!file.flush() || file.handle()<0) return false;
#ifdef Q_OS_WIN
    return _commit(file.handle()) == 0;
#else
    return fsync(file.handle()) == 0;
#endif
}
struct Increment {
    QFile original;
    Snapshot current;
    QByteArray slotsBefore, header;
    qint64 bytes = 0, live = 0;
    QHash<QByteArray,QList<QJsonObject>> reusable;
    bool prepare(const QString &path) {
        original.setFileName(path);
        if (!original.open(QIODevice::ReadOnly) || !readSnapshot(original,current)) return false;
        const auto doc=QJsonDocument::fromJson(current.raw).object();
        const auto blocks=doc.value("blocks").toArray();
        if (!doc.value("blocks").isArray() || blocks.size()>MaxRecords ||
            doc.value("world").toObject().value("format").toInt()!=17) return false;
        std::map<qint64,qint64> extents;
        for (const auto &v:blocks) {
            const auto e=v.toObject();
            if (!integer(e["offset"],PayloadStart,current.offset) || !integer(e["stored"],4,MaxBlock+65536)
                || !integer(e["raw"],1,MaxBlock)) return false;
            const qint64 at=qint64(e["offset"].toDouble()), end=at+e["stored"].toInt();
            const auto after=extents.lower_bound(at);
            if (end>current.offset || (after!=extents.end() && after->first<end) ||
                (after!=extents.begin() && std::prev(after)->second>at)) return false;
            extents.emplace_hint(after,at,end);
            const auto sha=QByteArray::fromHex(e["sha256"].toString().toLatin1());
            if (sha.size()!=32 || e["packedSha256"].toString().size()!=64) return false;
            reusable[sha].push_back(e);
        }
        bytes=original.size();
        if (!original.seek(0)) return false;
        slotsBefore=original.read(PayloadStart);
        return slotsBefore.size()==PayloadStart;
    }
    bool append(const QString &path,QTemporaryFile &delta,QString &error) {
        original.close();
        QFile file(path);
        if (!file.open(QIODevice::ReadWrite|QIODevice::ExistingOnly) ||
            file.size()!=bytes || file.read(PayloadStart)!=slotsBefore) {
            error="工程已被其他程序修改或无法写入，请另存为新文件";
            return false;
        }
        if (header.mid(20)==current.header.mid(20)) return true;
        if (!delta.seek(0) || !file.seek(bytes)) {
            error="无法定位工程增量数据";
            return false;
        }
        const qint64 slot=SlotStride-current.slot;
        auto rollback=[&](bool published) {
            if (published && file.seek(slot)) file.write(slotsBefore.mid(slot,HeaderSize));
            file.resize(bytes);
            syncFile(file);
            error="增量保存失败，上一版索引仍可恢复";
            return false;
        };
        while (delta.pos()<delta.size()) {
            const auto data=delta.read(1<<20);
            if (data.isEmpty() || file.write(data)!=data.size()) return rollback(false);
        }
        if (!syncFile(file) || !file.seek(slot)) return rollback(false);
        if (file.write(header)!=HeaderSize || !syncFile(file)) return rollback(true);
        return true;
    }
};
bool backupLegacy(const QString &path, QString &error, bool instanceFormat, bool partitionFormat) {
    QFile original(path);
    if (!original.exists())
        return true;
    if (!original.open(QIODevice::ReadOnly)) {
        error = original.errorString();
        return false;
    }
    const auto magic = original.read(8);
    const bool toPartitions=partitionFormat && (magic=="WBENCH01" || magic=="WBENCH09" ||
                                               magic=="WBENCH13" || magic=="WBENCH15");
    if (!toPartitions && magic != "WBENCH01" && !(instanceFormat && magic == "WBENCH09"))
        return true;
    original.seek(0);
    QString backup;
    for (int n = 0; n < 100; ++n) {
        backup = path.left(path.endsWith(".wbench", Qt::CaseInsensitive) ? path.size() - 7 : path.size()) +
                 (toPartitions ? ".pre-v17" : instanceFormat ? ".pre-v13" : ".pre-v9") + (n ? QString("-%1").arg(n) : QString()) + ".wbench";
        if (!QFile::exists(backup))
            break;
        backup.clear();
    }
    if (backup.isEmpty()) {
        error = "旧格式迁移备份名称已用尽，请另存到新路径";
        return false;
    }
    QSaveFile file(backup);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    while (!original.atEnd()) {
        const auto data = original.read(1 << 20);
        if (data.isEmpty() || file.write(data) != data.size()) {
            error = "旧格式备份失败，未覆盖工程";
            return false;
        }
    }
    if (!file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}
} // namespace

static bool writeProject(QIODevice &file, const World &world, QString &error, bool *hasInstances=nullptr,
                         Increment *inc=nullptr) {
    try {
        Environment environment;
        if (!world.layout.isEmpty()) {
            World validation;
            validation.width = world.width; validation.depth = world.depth;
            validation.originX = world.originX; validation.originZ = world.originZ;
            if (!validation.restoreLayout(world.layout,error)) return false;
        }
        if (!validateTerrain(world.heights.instances, error) ||
            !validateTheme(world.theme, world.palette.size(), error) ||
            !validateCreation(world.creation, error) ||
            !loadEnvironment(saveEnvironment(world.environment), environment, error))
            return false;

        auto fail = [&](QString message) {
            error = message;
            return false;
        };
        if (!file.isOpen() && !file.open(QIODevice::WriteOnly))
            return fail(file.errorString());
        const bool partitioned=!world.layout.isEmpty();
        const auto preamble=partitioned ? PayloadStart : HeaderSize;
        if (!inc && file.write(QByteArray(preamble, '\0')) != preamble)
            return fail(file.errorString());
        QJsonArray blocks;
        uint64_t totalRaw = 0;
        // Compress independent tiles concurrently, but keep offsets, manifest order
        // and all device access on the writer. Bound both queued input and results.
        struct Packed { QByteArray bytes, sha; QJsonObject old; };
        auto pack = [](const QByteArray &raw, const QByteArray &sha, const QJsonObject &old) {
            return Packed{old.isEmpty() ? qCompress(raw,1) : QByteArray(),
                          sha.isEmpty() ? digest(raw) : sha,old};
        };
        struct Pending { QJsonObject entry; std::future<Packed> data; };
        QThreadPool workers;
        workers.setMaxThreadCount(std::clamp(QThread::idealThreadCount() - 2, 1, 8));
        std::deque<Pending> pending;
        auto flushOne = [&]() {
            auto &item = pending.front();
            auto packed = item.data.get();
            auto &entry = item.entry;
            if (!packed.old.isEmpty()) {
                const qint64 offset=qint64(packed.old.value("offset").toDouble());
                const int length=packed.old.value("stored").toInt();
                if (!inc->original.seek(offset)) return fail("无法读取已有分块");
                const auto existing=inc->original.read(length);
                if (existing.size()!=length || digest(existing).toHex()!=packed.old.value("packedSha256").toString().toLatin1())
                    return fail("磁盘分块已损坏，未覆盖原工程");
                for (const auto *k:{"offset","stored","packedSha256"}) entry[k]=packed.old.value(k);
            } else {
                if (packed.bytes.isEmpty() || file.pos() + packed.bytes.size() > MaxFile)
                    return fail("工程分块压缩失败或超过 5 GiB 文件预算");
                entry["offset"] = double(file.pos()+(inc ? inc->bytes : 0));
                entry["stored"] = packed.bytes.size();
                if (partitioned) entry["packedSha256"]=QString::fromLatin1(digest(packed.bytes).toHex());
                if (file.write(packed.bytes) != packed.bytes.size()) return fail(file.errorString());
            }
            if (inc) inc->live+=entry.value("stored").toInt();
            entry["sha256"] = QString::fromLatin1(packed.sha.toHex());
            blocks.append(entry);
            pending.pop_front();
            return true;
        };
        auto write = [&](QJsonObject entry, const QByteArray &raw) {
            totalRaw += raw.size();
            if (raw.isEmpty() || raw.size() > MaxBlock || totalRaw > MaxFile || blocks.size() + pending.size() >= MaxRecords)
                return fail("工程分块数据超过当前5 GiB/200000块预算，未覆盖原文件");
            entry["raw"] = raw.size();
            QByteArray sha;
            QJsonObject old;
            if (inc) {
                sha=digest(raw);
                auto it=inc->reusable.find(sha);
                if (it!=inc->reusable.end() && !it->isEmpty() && it->front().value("raw").toInt()==raw.size())
                    old=it->takeFirst();
            }
            std::packaged_task<Packed()> job([raw, pack, sha, old] { return pack(raw,sha,old); });
            pending.push_back({entry,job.get_future()});
            if (!old.isEmpty() || raw.size() < 32768 || workers.maxThreadCount()==1)
                job();
            else
                workers.start([job=std::move(job)]() mutable { job(); });
            if (pending.size() >= size_t(workers.maxThreadCount()*2) && !flushOne())
                return false;
            return true;
        };
        auto writeGrid = [&](const auto &values, int width, int depth, QJsonObject base) {
            if (values.size() != size_t(width) * depth)
                return fail("工程图像/基底大小不匹配");
            for (int z = 0; z < depth; z += Tile)
                for (int x = 0; x < width; x += Tile) {
                    const int w = std::min(Tile, width - x), h = std::min(Tile, depth - z);
                    QByteArray raw(w * h * 2, Qt::Uninitialized);
                    for (int dz = 0; dz < h; ++dz)
                        for (int dx = 0; dx < w; ++dx)
                            qToLittleEndian<uint16_t>(uint16_t(values[size_t(z + dz) * width + x + dx]),
                                                      raw.data() + (dz * w + dx) * 2);
                    auto entry = base;
                    entry["x"] = x;
                    entry["z"] = z;
                    entry["width"] = w;
                    entry["depth"] = h;
                    if (!write(entry, raw))
                        return false;
                }
            return true;
        };
        std::set<const HeightmapData *> seen;
        int asset = 0;
        for (const auto &instance : world.heights.instances)
            for (const auto &image : instance.rasters())
                if (image && seen.insert(image.get()).second)
                    if (!writeGrid(image->values, image->width, image->depth,
                                   {{"kind", "image"}, {"asset", asset++}}))
                        return false;
        if (world.heights.dense &&
            !writeGrid(*world.heights.dense, world.width, world.depth, {{"kind", "dense"}}))
            return false;
        uint64_t deltaBytes = 0;
        for (size_t layer = 0; layer < world.heights.layers.size(); ++layer) {
            const auto &store = *world.heights.layers[layer].deltas;
            deltaBytes += store.allocatedBytes();
            if (deltaBytes > 512ull * 1024 * 1024)
                return fail("雕刻数据超过512 MiB分块驻留预算");
            for (const auto &[groupId, group] : store.groups()) {
                QByteArray raw(2 + qsizetype(group->pages.size()) * (2 + HeightDeltas::PageColumns * 4),
                               Qt::Uninitialized);
                qToLittleEndian<uint16_t>(uint16_t(group->pages.size()), raw.data());
                int pos = 2;
                for (const auto &[pageId, page] : group->pages) {
                    qToLittleEndian<uint16_t>(uint16_t(pageId), raw.data() + pos);
                    pos += 2;
                    for (int value : page->values) {
                        qToLittleEndian<int32_t>(value, raw.data() + pos);
                        pos += 4;
                    }
                }
                if (!write({{"kind", "deltas"}, {"layer", int(layer)}, {"group", groupId}}, raw))
                    return false;
            }
        }
        if (world.overrides.size() > 4 * 1024 * 1024)
            return fail("独立体素修改超过当前4M格存储预算");
        QByteArray explicitCells, terrainCells;
        auto flush = [&](QByteArray &cells, bool terrain) {
            if (cells.isEmpty())
                return true;
            const bool ok = write({{"kind", terrain ? "terrainCells" : "cells"}}, cells);
            cells.clear();
            return ok;
        };
        for (auto [key, block] : world.overrides) {
            const bool terrain = world.terrainOverrideKeys.contains(key);
            auto &cells = terrain ? terrainCells : explicitCells;
            const auto pos = cells.size();
            cells.resize(pos + 12);
            qToLittleEndian<uint64_t>(key, cells.data() + pos);
            qToLittleEndian<uint32_t>(block, cells.data() + pos + 8);
            if (cells.size() >= 8192 * 12 && !flush(cells, terrain))
                return false;
        }
        if (!flush(explicitCells, false) || !flush(terrainCells, true))
            return false;
        auto metadata = projectMetadata(world, false);
        uint64_t instanceCells = 0, instanceBytes = 0;
        auto writeEdits = [&](const QString &id, const std::shared_ptr<const TerrainEdits> &e) {
            if (!e) return true;
            if (e->width < 1 || e->depth < 1 || e->width > 16384 || e->depth > 16384)
                return fail("实例修改尺寸无效");
            instanceCells += e->cells.size(); instanceBytes += e->heights.allocatedBytes();
            if (instanceCells > 4 * 1024 * 1024 || instanceBytes > 512ull * 1024 * 1024)
                return fail("实例修改超过400万格/512 MiB高度页预算");
            QByteArray raw;
            auto flush = [&](const char *kind) {
                if (raw.isEmpty()) return true;
                const bool ok = write({{"kind", kind}, {"target", id}}, raw); raw.clear(); return ok;
            };
            for (const auto &[index, value] : e->heights) {
                if (index < 0 || index >= e->width * e->depth || value < -1000000 || value > 1000000)
                    return fail("实例高度修改越界");
                const auto pos = raw.size(); raw.resize(pos + 8);
                qToLittleEndian<uint32_t>(uint32_t(index), raw.data() + pos);
                qToLittleEndian<int32_t>(value, raw.data() + pos + 4);
                if (raw.size() >= 8192 * 8 && !flush("instanceHeights")) return false;
            }
            if (!flush("instanceHeights")) return false;
            for (const auto &[key, block] : e->cells) {
                if (key < uint64_t(e->width) * e->depth || key >= uint64_t(e->width) * e->depth * 384 || block >= world.palette.size())
                    return fail("实例方块修改越界");
                const auto pos = raw.size(); raw.resize(pos + 12);
                qToLittleEndian<uint64_t>(key, raw.data() + pos);
                qToLittleEndian<uint32_t>(block, raw.data() + pos + 8);
                if (raw.size() >= 8192 * 12 && !flush("instanceCells")) return false;
            }
            return flush("instanceCells");
        };
        if (!writeEdits("terrain-foundation", world.heights.foundation)) return false;
        for (const auto &i : world.heights.instances) if (!writeEdits(i.id, i.edits)) return false;
        // Column groups are self-contained, always written in X/Z scan order.
        if (world.imported) {
            const auto &map=*world.imported;
            if (!world.heights.dense || map.columns.size()!=world.heights.size() ||
                map.columns.size()>ImportedMap::MaxColumns || map.runs.size()>ImportedMap::MaxRuns)
                return fail("导入地图基底大小无效");
            metadata["minecraftSource"]=map.report;
            QByteArray buf;
            auto number=[&](uint16_t v) {
                char b[2]; qToLittleEndian<uint16_t>(v,b); buf.append(b,2);
            };
            for (auto c:map.columns) {
                if (buf.size()+4+c.count*4>MaxBlock) {
                    if (!write({{"kind","anvilColumns"}},buf)) return false;
                    buf.clear();
                }
                number(c.count); number(c.biome);
                for (unsigned j=0;j<c.count;++j) {
                    auto r=map.runs[c.start+j];
                    number(uint16_t(r.top+64)); number(r.block);
                }
            }
            if (!buf.isEmpty() && !write({{"kind","anvilColumns"}},buf)) return false;
        }
        const auto creationBytes =
            QJsonDocument(metadata["creation"].toObject()).toJson(QJsonDocument::Compact);
        if (creationBytes.size() > 256ll * 1024 * 1024)
            return fail("创作资产存储超过256MiB预算");
        metadata.remove("creation");
        int creationParts = 0;
        for (qsizetype at = 0; at < creationBytes.size(); at += MaxBlock) {
            if (!write({{"kind", "creation"}, {"part", creationParts++}}, creationBytes.mid(at, MaxBlock)))
                return false;
        }
        while (!pending.empty()) if (!flushOne()) return false;
        const QJsonObject manifest{{"world", metadata},
                                   {"creationParts", creationParts},
                                   {"blocks", blocks},
                                   {"hasDense", bool(world.heights.dense)}};
        const auto raw = QJsonDocument(manifest).toJson(QJsonDocument::Compact);
        if (raw.size() > MaxManifest)
            return fail("分块工程索引超过16 MiB预算");
        const auto compressed = qCompress(raw, 1);
        const qint64 offset = file.pos()+(inc ? inc->bytes : 0);
        if (inc) inc->live+=compressed.size()+PayloadStart;
        if (file.pos() + compressed.size() > MaxFile)
            return fail("工程超过5 GiB文件预算");
        if (file.write(compressed) != compressed.size())
            return fail(file.errorString());
        const bool instanceFormat = metadata["format"].toInt() >= 13;
        if (hasInstances) *hasInstances=instanceFormat;
        QByteArray header = QByteArray(metadata["format"].toInt() == 17 ? "WBENCH17" : metadata["format"].toInt() == 15 ? "WBENCH15" : instanceFormat ? "WBENCH13" : "WBENCH09", 8) + QByteArray(12, '\0') + digest(raw);
        qToLittleEndian<uint64_t>(uint64_t(offset), header.data() + 8);
        qToLittleEndian<uint32_t>(uint32_t(compressed.size()), header.data() + 16);
        if (inc) inc->header=header;
        else if (!file.seek(0) || file.write(header) != header.size())
            return fail(file.errorString());

        return true;
    } catch (const std::bad_alloc &) {
        error = "保存内存不足，未覆盖原文件";
        return false;
    }
}

bool saveProject(const QString &path, const World &world, QString &error,
                 const std::function<bool(QString &)> &beforeCommit) {
    if (!world.layout.isEmpty() && QFileInfo::exists(path)) {
        try {
            Increment inc;
            if (inc.prepare(path)) {
                // Stage the small delta separately until the edit lease rechecks
                // the original file. A rejected commit writes zero project bytes.
                QTemporaryFile delta(QFileInfo(path).absolutePath()+"/.worldbench-XXXXXX.tmp");
                if (!delta.open()) { error=delta.errorString(); return false; }
                if (!writeProject(delta,world,error,nullptr,&inc)) return false;
                const qint64 total=inc.bytes+delta.size();
                if (total<=MaxFile && total-inc.live<=std::max<qint64>(1<<20,inc.live/3)) {
                    if (beforeCommit && !beforeCommit(error)) return false;
                    return inc.append(path,delta,error);
                }
            }
        } catch (const std::bad_alloc &) {
            error="增量保存内存不足，未覆盖原工程";
            return false;
        }
    }
    QSaveFile file(path);
    bool instanceFormat=false;
    if (!writeProject(file,world,error,&instanceFormat) || (beforeCommit && !beforeCommit(error))) return false;
    if (!backupLegacy(path,error,instanceFormat,!world.layout.isEmpty())) return false;
    if (file.commit()) return true;
    error=file.errorString();
    return false;
}
QByteArray encodeProject(const World &world,QString &error) {
    QBuffer buffer;
    if (!writeProject(buffer,world,error)) return {};
    return buffer.data();
}
static bool readProject(QIODevice &file,const QString &path, World &world, QString &error) {
    try {
        auto fail = [&](QString message) {
            error = message;
            return false;
        };
        if (!file.open(QIODevice::ReadOnly))
            return fail(file.errorString());
        auto header = file.read(HeaderSize);
        Snapshot active;
        const bool legacy = header.startsWith("WBENCH09") || header.startsWith("WBENCH13") ||
                            header.startsWith("WBENCH15") || header.startsWith("WBENCH01");
        if (!legacy && readSnapshot(file,active)) header=active.header;
        const bool journal=active.slot>=0;
        if (header.left(8) == "WBENCH01") {
            file.close();
            return loadLegacyProject(path, world, error);
        }
        if (header.size() != HeaderSize || (header.left(8) != "WBENCH09" && header.left(8) != "WBENCH13" && header.left(8) != "WBENCH15" && header.left(8) != "WBENCH17") || file.size() > MaxFile)
            return fail("不支持的工程格式或文件超过5 GiB预算");
        const auto offset = qFromLittleEndian<uint64_t>(header.constData() + 8);
        const auto stored = qFromLittleEndian<uint32_t>(header.constData() + 16);
        QByteArray raw=std::move(active.raw);
        if (!journal) {
            if (header.startsWith("WBENCH17") || offset < HeaderSize || offset > uint64_t(file.size()) || stored < 4 ||
                stored > MaxManifest + 65536 || offset + stored != uint64_t(file.size()) ||
                !file.seek(qint64(offset)))
                return fail("分块工程索引位置错误");
            const auto compressed = file.read(stored);
            if (compressed.size() != stored || qFromBigEndian<uint32_t>(compressed.constData()) > MaxManifest)
                return fail("分块工程索引大小错误");
            if (!unpackProjectBlock(compressed, MaxManifest, raw) || digest(raw) != header.mid(20, 32))
                return fail("分块工程索引校验失败");
        }
        QJsonParseError parse;
        const auto doc = QJsonDocument::fromJson(raw, &parse);
        if (parse.error != QJsonParseError::NoError || !doc.isObject())
            return fail("分块工程索引JSON错误");
        const auto manifest = doc.object();
        auto metadata = manifest["world"].toObject();
        if ((!integer(metadata["format"], 9, 9) && !integer(metadata["format"], 11, 11) && !integer(metadata["format"], 13, 13) && !integer(metadata["format"], 15, 15) && !integer(metadata["format"], 17, 17)) ||
            ((header.left(8) == "WBENCH13") != (metadata["format"].toInt() == 13)) ||
            ((header.left(8) == "WBENCH15") != (metadata["format"].toInt() == 15)) ||
            ((header.left(8) == "WBENCH17") != (metadata["format"].toInt() == 17)) ||
            !integer(metadata["width"], 32, 16384) ||
            !integer(metadata["depth"], 32, 16384) || !manifest["blocks"].isArray() ||
            !manifest["hasDense"].isBool() || manifest["blocks"].toArray().size() > MaxRecords)
            return fail("分块工程元数据错误");
        const int width = metadata["width"].toInt(), depth = metadata["depth"].toInt();
        // Own the value: operator[] on a temporary mutable QJsonObject returns
        // a QJsonValueRef that dangles after this statement (visible with /O2).
        const QJsonValue imageDefs = metadata["terrainInstances"].toObject().value("images");
        const auto layerDefs = metadata["sculptLayers"];
        if (!imageDefs.isArray() || imageDefs.toArray().size() > 1024 || !layerDefs.isArray() ||
            layerDefs.toArray().isEmpty() || layerDefs.toArray().size() > 32)
            return fail("资源或雕刻层列表错误");
        ProjectPayload payload;
        if (metadata["format"].toInt() >= 13) {
            if (!metadata["terrainEditLayers"].isArray() || metadata["terrainEditLayers"].toArray().size() > 33)
                return fail("实例修改索引错误");
            for (const auto &value : metadata["terrainEditLayers"].toArray()) {
                const auto entry = value.toObject(); const auto id = entry["id"].toString();
                if (id.isEmpty() || id.size() > 80 || payload.terrainEdits.contains(id) ||
                    !integer(entry["width"], 1, 16384) || !integer(entry["depth"], 1, 16384))
                    return fail("实例修改目标重复或尺寸错误");
                payload.terrainEdits[id] = std::make_shared<TerrainEdits>(entry["width"].toInt(), entry["depth"].toInt());
            }
        }
        uint64_t instanceCellCount = 0, instanceDeltaBytes = 0;
        std::vector<std::shared_ptr<HeightmapData>> images;
        uint64_t pixels = 0;
        for (const auto &value : imageDefs.toArray()) {
            const auto image = value.toObject();
            if (!integer(image["width"], 1, MaxHeightmapEdge) ||
                !integer(image["depth"], 1, MaxHeightmapEdge))
                return fail("高度图尺寸超过16384边长预算");
            auto data = std::make_shared<HeightmapData>();
            data->width = image["width"].toInt();
            data->depth = image["depth"].toInt();
            pixels += uint64_t(data->width) * data->depth;
            if (pixels > MaxTerrainPixels)
                return fail("工程高度图超过1536M像素预算");
            data->values.resize(size_t(data->width) * data->depth);
            images.push_back(data);
            payload.images.push_back(data);
        }
        std::shared_ptr<std::vector<int16_t>> dense;
        if (manifest["hasDense"].toBool()) {
            dense = std::make_shared<std::vector<int16_t>>(size_t(width) * depth);
            payload.dense = dense;
        }
        for (int i = 0; i < layerDefs.toArray().size(); ++i)
            payload.deltas.push_back(std::make_shared<HeightDeltas>());
        std::vector<std::set<int>> tiles(images.size() + 1), groups(payload.deltas.size());
        QByteArray creationBytes;
        int creationParts = 0;
        if (metadata.contains("minecraftSource")) {
            if (!dense || !metadata["minecraftSource"].isObject() || dense->size()>ImportedMap::MaxColumns)
                return fail("导入地图元数据或尺寸错误");
            payload.imported=std::make_shared<ImportedMap>();
            payload.imported->report=metadata["minecraftSource"].toObject();
            payload.imported->columns.reserve(dense->size());
        }
        const auto paletteSize=metadata["palette"].toArray().size();
        uint64_t expectedOffset = HeaderSize, totalRaw = 0, deltaBytes = 0;
        std::map<uint64_t,uint64_t> extents;
        for (const auto &value : manifest["blocks"].toArray()) {
            const auto entry = value.toObject();
            if (!integer(entry["offset"], journal ? PayloadStart : HeaderSize, qint64(offset)) ||
                (!journal && uint64_t(entry["offset"].toDouble()) != expectedOffset) ||
                !integer(entry["stored"], 4, MaxBlock + 65536) || !integer(entry["raw"], 1, MaxBlock))
                return fail("工程分块索引重叠或大小无效");
            const int length = entry["stored"].toInt(), rawSize = entry["raw"].toInt();
            if (journal) {
                const auto at=uint64_t(entry["offset"].toDouble());
                const auto after=extents.lower_bound(at);
                if ((after!=extents.end() && after->first<at+length) ||
                    (after!=extents.begin() && std::prev(after)->second>at)) return fail("工程分块索引重叠");
                extents.emplace_hint(after,at,at+length);
                expectedOffset=at;
            }
            expectedOffset += length;
            totalRaw += rawSize;
            if (expectedOffset > offset || totalRaw > MaxFile || !file.seek(qint64(expectedOffset - length)))
                return fail("分块数据越界");
            const auto packed = file.read(length);
            if (packed.size() != length || qFromBigEndian<uint32_t>(packed.constData()) != uint32_t(rawSize))
                return fail("分块压缩长度错误");
            QByteArray bytes;
            if (!unpackProjectBlock(packed, MaxBlock, bytes) || bytes.size() != rawSize ||
                entry["sha256"].toString() != QString::fromLatin1(digest(bytes).toHex()))
                return fail("分块校验失败，当前工程未替换");
            const auto kind = entry["kind"].toString();
            if (kind == "anvilColumns") {
                if (!payload.imported || rawSize%4) return fail("导入地图分块无效");
                auto &map=*payload.imported;
                int pos=0;
                auto get=[&] { pos+=2;return qFromLittleEndian<uint16_t>(bytes.constData()+pos-2); };
                while (pos<rawSize) {
                    auto count=get(), biome=get();
                    if (count>384 || biome>=std::size(World::Biomes) || count*4>rawSize-pos ||
                        map.columns.size()>=dense->size() || map.runs.size()+count>ImportedMap::MaxRuns)
                        return fail("导入地图列数据错误");
                    ImportedMap::Column c{uint32_t(map.runs.size()),count,-65,uint8_t(biome)};
                    for (int j=0;j<count;++j) {
                        int top=int(get())-64;
                        auto block=get();
                        if (top<=c.top || top>=World::MaxY || block>=paletteSize)
                            return fail("导入地图高度或材质越界");
                        map.runs.push_back({int16_t(top),block});
                        c.top=int16_t(top);
                    }
                    map.columns.push_back(c);
                }
            } else if (kind == "image" || kind == "dense") {
                int id = int(images.size()), w = width, h = depth;
                if (kind == "image") {
                    if (!integer(entry["asset"], 0, qint64(images.size()) - 1))
                        return fail("图像资源索引错误");
                    id = entry["asset"].toInt();
                    w = images[id]->width;
                    h = images[id]->depth;
                } else if (!dense)
                    return fail("工程含未声明的高度基底");
                if (!integer(entry["x"], 0, w - 1) || !integer(entry["z"], 0, h - 1) ||
                    !integer(entry["width"], 1, Tile) || !integer(entry["depth"], 1, Tile))
                    return fail("图像分块范围错误");
                const int x = entry["x"].toInt(), z = entry["z"].toInt(), tw = entry["width"].toInt(),
                          th = entry["depth"].toInt();
                if (x % Tile || z % Tile || tw != std::min(Tile, w - x) || th != std::min(Tile, h - z) ||
                    rawSize != tw * th * 2 ||
                    !tiles[id].insert(z / Tile * ((w + Tile - 1) / Tile) + x / Tile).second)
                    return fail("图像分块重复或尺寸错误");
                for (int dz = 0; dz < th; ++dz)
                    for (int dx = 0; dx < tw; ++dx) {
                        const auto sample =
                            qFromLittleEndian<uint16_t>(bytes.constData() + (dz * tw + dx) * 2);
                        const size_t index = size_t(z + dz) * w + x + dx;
                        if (kind == "image")
                            images[id]->values[index] = sample;
                        else
                            (*dense)[index] = int16_t(sample);
                    }
            } else if (kind == "deltas") {
                if (!integer(entry["layer"], 0, qint64(payload.deltas.size()) - 1) ||
                    !integer(entry["group"], 0,
                             (qint64(width) * depth - 1) /
                                 (HeightDeltas::PageColumns * HeightDeltas::GroupPages)) ||
                    rawSize < 2)
                    return fail("雕刻分块范围错误");
                const int layer = entry["layer"].toInt(), group = entry["group"].toInt();
                if (!groups[layer].insert(group).second)
                    return fail("重复雕刻分块");
                const int pages = qFromLittleEndian<uint16_t>(bytes.constData());
                if (pages < 1 || pages > 64 || rawSize != 2 + pages * (2 + 256 * 4))
                    return fail("雕刻分块长度错误");
                const auto before = payload.deltas[layer]->allocatedBytes();
                std::set<int> pageIds;
                int pos = 2;
                for (int p = 0; p < pages; ++p) {
                    const int page = qFromLittleEndian<uint16_t>(bytes.constData() + pos);
                    pos += 2;
                    if (page >= 64 || !pageIds.insert(page).second)
                        return fail("雕刻页重复或越界");
                    int used = 0;
                    for (int i = 0; i < 256; ++i, pos += 4) {
                        const int delta = qFromLittleEndian<int32_t>(bytes.constData() + pos);
                        const int index = (group * 64 + page) * 256 + i;
                        if (delta < -1000000 || delta > 1000000 || (delta && index >= width * depth))
                            return fail("雕刻差量越界");
                        if (delta) {
                            payload.deltas[layer]->set(index, delta);
                            ++used;
                        }
                    }
                    if (!used)
                        return fail("空雕刻页不应存储");
                }
                deltaBytes += payload.deltas[layer]->allocatedBytes() - before;
                if (deltaBytes > 512ull * 1024 * 1024)
                    return fail("雕刻驻留数据超过512 MiB预算");
            } else if (kind == "instanceHeights" || kind == "instanceCells") {
                const auto target = entry["target"].toString();
                if (!payload.terrainEdits.contains(target)) return fail("未声明的实例修改目标");
                auto &e = *payload.terrainEdits[target];
                const bool heights = kind == "instanceHeights";
                const int stride = heights ? 8 : 12;
                if (rawSize % stride) return fail("实例修改分块长度错误");
                const auto beforeBytes = e.heights.allocatedBytes();
                for (int pos = 0; pos < rawSize; pos += stride) {
                    if (heights) {
                        const uint32_t index = qFromLittleEndian<uint32_t>(bytes.constData() + pos);
                        const int delta = qFromLittleEndian<int32_t>(bytes.constData() + pos + 4);
                        if (index >= uint64_t(e.width) * e.depth || delta == 0 || delta < -1000000 || delta > 1000000 ||
                            !e.heights.insert(int(index), delta)) return fail("实例高度键重复或越界");
                    } else {
                        const uint64_t key = qFromLittleEndian<uint64_t>(bytes.constData() + pos);
                        const auto block = qFromLittleEndian<uint32_t>(bytes.constData() + pos + 8);
                        if (key < uint64_t(e.width) * e.depth || key >= uint64_t(e.width) * e.depth * 384 ||
                            !e.cells.emplace(key, block).second || ++instanceCellCount > 4 * 1024 * 1024)
                            return fail("实例方块键重复或超出范围/预算");
                    }
                }
                instanceDeltaBytes += e.heights.allocatedBytes() - beforeBytes;
                if (instanceDeltaBytes > 512ull * 1024 * 1024) return fail("实例高度修改超出512 MiB预算");
            } else if (kind == "creation") {
                if (!integer(entry["part"], creationParts, creationParts) ||
                    creationBytes.size() + bytes.size() > 256ll * 1024 * 1024)
                    return fail("创作数据分块顺序或大小无效");
                ++creationParts;
                creationBytes.append(bytes);
            } else if (kind == "cells" || kind == "terrainCells") {
                if (rawSize % 12 || payload.overrides.size() + rawSize / 12 > 4 * 1024 * 1024)
                    return fail("体素分块数量无效");
                for (int pos = 0; pos < rawSize; pos += 12) {
                    if (kind == "terrainCells")
                        payload.terrainOverrideKeys.insert(
                            qFromLittleEndian<uint64_t>(bytes.constData() + pos));
                    if (!payload.overrides
                             .emplace(qFromLittleEndian<uint64_t>(bytes.constData() + pos),
                                      qFromLittleEndian<uint32_t>(bytes.constData() + pos + 8))
                             .second)
                        return fail("重复体素键");
                }
            } else
                return fail("不支持的工程分块类型");
        }
        if (payload.imported && payload.imported->columns.size()!=dense->size())
            return fail("导入地图列缺失");
        if (!journal && expectedOffset != offset)
            return fail("分块数据缺失或含未索引字节");
        for (size_t id = 0; id < images.size(); ++id) {
            if (tiles[id].size() !=
                size_t((images[id]->width + Tile - 1) / Tile) * ((images[id]->depth + Tile - 1) / Tile))
                return fail("高度图分块不完整");
            images[id]->buildBounds();
        }
        if (dense && tiles.back().size() != size_t((width + Tile - 1) / Tile) * ((depth + Tile - 1) / Tile))
            return fail("高度基底分块不完整");
        if (creationParts != manifest["creationParts"].toInt())
            return fail("创作数据分块缺失");
        if (creationParts) {
            auto creation = QJsonDocument::fromJson(creationBytes);
            if (!creation.isObject() || metadata.contains("creation"))
                return fail("创作数据损坏或重复");
            metadata["creation"] = creation.object();
        }
        if(!path.isEmpty())payload.manifestDigest=header.mid(20,32);
        return decodeProjectMetadata(metadata, world, error, &payload);
    } catch (const std::bad_alloc &) {
        error = "读取工程内存不足，当前工程未替换";
        return false;
    }
}
bool loadProject(const QString &path, World &world, QString &error) {
    QFile file(path);
    return readProject(file,path,world,error);
}
bool decodeProject(QByteArray &bytes, World &world, QString &error) {
    QBuffer buffer(&bytes);
    return readProject(buffer,{},world,error);
}
} // namespace wb
