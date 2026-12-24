#pragma once

// Opt in on a disposable project copy. The same driver can run against pre.67.
static void roadLatency(Editor &e, QQuickWindow *win, const QString &path, const QString &output) {
    auto *v = win->findChild<Viewport *>("voxelViewport");
    check(v && QFileInfo(path).isFile() && !output.isEmpty() && !QFileInfo::exists(output),
          "road benchmark requires a project copy and a fresh report path");
    win->setProperty("projectHubOpen", false);
    const auto metrics = v->renderMetrics();
    auto settle = [&] {
        check(QTest::qWaitFor([&] {
            return !e.commandBusy() && !e.meshBusy() && e.scene() &&
                   metrics->renderedMeshRevision.load() == e.scene()->revision;
        }, 240000), "road scene settled");
    };
    settle();
    check(e.open(QUrl::fromLocalFile(path)), "open copied project");
    settle();
    const auto &w = e.world();
    const auto &s = w.creation;
    const auto t = std::find_if(w.heights.instances.begin(), w.heights.instances.end(),
        [](const auto &i) { return i.enabled && !i.libraryOnly && i.width >= 3000; });
    check(t != w.heights.instances.end() && !s.waterEdges.empty() && !s.volumes.empty(), "mixed 8K scene");
    const int x = t->x + t->width / 2, z = t->z + t->depth / 2;
    int y = w.seaLevel + 8;
    for (int dx = -36; dx <= 36; ++dx)
        y = std::max(y, w.height(x + dx, z) + 7);
    y = std::min(y, wb::World::MaxY - 8);
    v->applyCamera({{"position", QJsonArray{x, y + 26, z + 64}}, {"yaw", 0.}, {"pitch", -23.}});
    v->setShowInstanceIcons(false);
    QTest::qWait(250);
    settle();
    QJsonObject report{{"width", w.width}, {"pcg", int(s.volumes.size())},
                       {"water", int(s.waterNodes.size())}, {"x", x}, {"y", y}, {"z", z}};
    auto measure = [&](const QString &name, auto action) {
        QElapsedTimer timer;
        const auto generation = w.generated;
        const auto seq = e.scene()->revision;
        const auto frames = v->frameCounter()->load();
        double last = 0, gap = 0;
        int upload = 0;
        QTimer interval;
        interval.setInterval(5);
        auto sample = [&] {
            double ms = timer.nsecsElapsed() / 1e6;
            gap = std::max(gap, ms - last);
            last = ms;
            upload = std::max(upload, metrics->uploadKiB.load());
        };
        QObject::connect(&interval, &QTimer::timeout, sample);
        interval.start();
        timer.start();
        check(action(), qPrintable(name));
        const double commit = timer.nsecsElapsed() / 1e6;
        sample();
        settle();
        sample();
        interval.stop();
        QJsonObject row{{"commit_ms", commit}, {"settled_ms", last}, {"max_event_gap_ms", gap},
                        {"generation_ms", e.lastPlacementGenerationMs()}, {"peak_upload_kib", upload},
                        {"frames", v->frameCounter()->load() - frames}, {"same_generation", generation == w.generated},
                        {"scene_changed", seq != e.scene()->revision},
                        {"paint_pages", int(w.generated->paint.size())}, {"road_samples", int(w.generated->roadSamples.size())}};
        report[name] = row;
        std::cout << name.toStdString() << " " << QJsonDocument(row).toJson(QJsonDocument::Compact).constData() << std::endl;
        QFile file(output);
        check(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(report).toJson()) > 0, "save benchmark report");
    };
    const QString road = "bench68-stone", other = "bench68-unrelated";
    for (const auto &id : {road, other}) {
        wb::StructureAsset a;
        a.id = a.name = id;
        a.width = 5;
        a.depth = 3;
        a.height = 1;
        a.category = "open";
        for (int dx = 0; dx < 5; ++dx)
            for (int dz = 0; dz < 3; ++dz)
                a.blocks.push_back({dx, 0, dz, "minecraft:stone"});
        measure("add-" + id, [&] {
            return e.creationEdit("add", {{"kind", "assets"}, {"changes", a.toJson().toVariantMap()}});
        });
    }
    for (int i : {0, 1}) {
        const QString id = i ? "bench68-b" : "bench68-a";
        QVariantMap changes{{"id", id}, {"position", QVariantList{x - 32 + 64 * i, y, z}}, {"followTerrain", false}};
        measure("add-" + id, [&] {
            return e.creationEdit("add", {{"kind", "structureRoadNodes"}, {"changes", changes}});
        });
    }
    measure("connect", [&] { return e.connectRoadNodes("bench68-a", "bench68-b"); });
    QVariantMap style{{"blend", "intersect"}, {"widthOverflow", 6}, {"bend", 0.}, {"density", .75},
                      {"assets", QVariantList{QVariantMap{{"assetId", road}, {"weight", 1}}}}};
    measure("configure", [&] {
        return e.creationEdit("roadSettings", {{"id", "bench68-a"}, {"changes", style}});
    });
    for (int i : {1, 2, 3, 4}) {
        const int step = i == 4 ? 1 : i;
        const QVariantMap changes{{"position", QVariantList{x + 32, y + step, z + 3 * step}}};
        measure("road-" + QString::number(i), [&] {
            return e.creationEdit("patch", {{"kind", "structureRoadNodes"}, {"id", "bench68-b"}, {"changes", changes}});
        });
        check(!w.generated->roadSamples.isEmpty(), "manual elevated road crosses the steep third endpoint");
    }
    for (const auto &id : {other, road}) {
        auto *b = e.structureEditor();
        check(b->open(id), "open structure draft");
        check(b->command("shape", {{"size", QVariantList{2, 1, 2}}, {"position", QVariantList{5, 0, 0}}}),
              "extend existing road material");
        settle();
        measure("save-" + id, [&] { return b->save(); });
        check(!b->isModified(id), "saved structure clean");
    }
    const auto edge = s.waterEdges.front();
    const auto node = std::find_if(s.waterNodes.begin(), s.waterNodes.end(),
                                  [&](const auto &n) { return n.id == edge.from; });
    check(node != s.waterNodes.end(), "connected river endpoint");
    const auto p = node->position;
    for (int i : {1, 2, 3}) {
        const QVariantMap changes{{"position", QVariantList{p.x() + i, p.y(), p.z()}}};
        measure("river-" + QString::number(i), [&] {
            return e.creationEdit("patch", {{"kind", "waterNodes"}, {"id", edge.from}, {"changes", changes}});
        });
    }
    const auto expected = s;
    e.undo();
    settle();
    check(s != expected, "undo river move");
    e.redo();
    settle();
    check(s == expected, "redo river move");
    e.setSelectedNode("bench68-b");
    const auto anchor=s.roadNodes.back().position;
    QJsonArray releases;
    measure("rapid-road-drags",[&] {
        for (int i=0;i<10;++i) {
            const float offset=(i%2) ? -1.f : 1.f;
            e.beginCreationTransform();
            e.previewCreationTransform({{"z",offset}});
            QElapsedTimer release;
            release.start();
            e.endCreationTransform();
            releases.append(release.nsecsElapsed()/1.e6);
            check(e.canResumeNetworkDrag() && e.assetBusy() && !e.paintBlocked(), "immediate follow-up road drag");
            check(s.roadNodes.back().position.z()==anchor.z()+(i%2 ? 0 : 1), "road gizmo accepted");
            QTest::qWait(i==3 ? 120 : 16);
        }
        e.beginCreationTransform();
        e.previewCreationTransform({{"x",5}});
        e.endCreationTransform(true);
        return s.roadNodes.back().position==anchor;
    });
    report["road_release_ms"]=releases;
    check(s.roadNodes==expected.roadNodes && !w.generated->roadLines.empty(), "no stale drag result");
    const auto edgeId=s.roadEdges.back().id;
    auto endpoint=[&] { return w.generated->roadLines.value(edgeId).back().z(); };
    check(endpoint()==anchor.z(), "generated route matches last accepted endpoint");
    e.undo();
    settle();
    check(s.roadNodes.back().position.z()==anchor.z()+1 && endpoint()==anchor.z()+1, "one undo per drag");
    e.redo();
    settle();
    check(s.roadNodes==expected.roadNodes && endpoint()==anchor.z(), "redo final drag");
    // A moving river and a follow-up road drag share one worker. Return both
    // to their initial positions, then undo and redo the last river action.
    const auto waterId = edge.from;
    QJsonArray riverReleases;
    auto moveNode = [&](const QString &id, float dx) {
        e.setSelectedNode(id);
        e.beginCreationTransform();
        e.previewCreationTransform({{"x", dx}});
        QElapsedTimer release;
        release.start();
        e.endCreationTransform();
        if (id == waterId) riverReleases.append(release.nsecsElapsed()/1.e6);
        check(e.canResumeNetworkDrag() && e.assetBusy() && !e.paintBlocked(), "next network drag after release");
        QTest::qWait(16);
    };
    auto riverX = [&] {
        return std::find_if(s.waterNodes.begin(), s.waterNodes.end(),
                            [&](const auto &n){return n.id==waterId;})->position.x();
    };
    const auto originalX = riverX();
    // The earlier programmatic patch preserved its supplied Y. The gizmo
    // grounds ordinary river nodes at the new X/Z, even after a round trip.
    auto expectedWater = expected.waterNodes;
    const auto moved = std::find_if(expectedWater.begin(), expectedWater.end(),
                                    [&](const auto &n){return n.id==waterId;});
    check(moved != expectedWater.end() && !moved->basin && !moved->excludeSea, "flowing river fixture");
    const int surface = w.heights[w.column(qRound(moved->position.x()), qRound(moved->position.z()))];
    moved->position.setY(std::clamp(surface,wb::World::MinY+2,wb::World::MaxY-2));
    measure("mixed-network-drags", [&] {
        for (int i=0; i<5; ++i) {
            moveNode(waterId, 1);
            check(riverX() == originalX+1, "accepted updated river");
            if (i==2) {
                moveNode("bench68-b", 1);
                check(s.roadNodes.back().position.x()==anchor.x()+1, "road while river pending");
                moveNode("bench68-b", -1);
            }
            moveNode(waterId, -1);
        }
        return riverX()==originalX;
    });
    report["river_release_ms"]=riverReleases;
    check(s.roadNodes==expected.roadNodes && riverX()==originalX && endpoint()==anchor.z(), "network merge");
    e.undo();
    settle();
    check(riverX()==originalX+1, "one undo per river drag");
    e.redo();
    settle();
    check(s.waterNodes==expectedWater && s.waterEdges==expected.waterEdges, "redo last grounded river drag");
    const auto finalLines=w.generated->roadLines;
    const auto riverLines=w.generated->channels->lines;
    QFile reportFile(output);
    check(reportFile.open(QIODevice::WriteOnly) && reportFile.write(QJsonDocument(report).toJson())>0,
          "write drag response samples");
    reportFile.close();
    if (QCoreApplication::arguments().contains("--save-benchmark")) {
        const auto destination = QUrl::fromLocalFile(output + ".wbench");
        check(!QFile::exists(destination.toLocalFile()) && e.save(destination), "save mixed 8K benchmark");
        settle();
        check(e.open(destination), "reopen mixed 8K benchmark");
        settle();
        check(s.roadNodes == expected.roadNodes && s.roadEdges == expected.roadEdges &&
              s.waterNodes == expectedWater && s.waterEdges==expected.waterEdges &&
              !w.generated->roadSamples.isEmpty() && w.generated->roadLines==finalLines &&
              w.generated->channels->lines==riverLines, "restored roads and water");
    }
    std::cout << "road latency verified" << std::endl;
}
