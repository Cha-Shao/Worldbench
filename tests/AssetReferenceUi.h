#pragma once

// Exercise the actual browser and instance details. The duplicated structure
// keeps the original geometry, so the following mesh budget tests are unchanged.
static void checkAssetReferences(Editor &editor, QQuickWindow *window, QQuickItem *shelf,
                                 const QString &placed, const QString &source, const QString &graph,
                                 const auto &cardPoint, const auto &settle) {
    auto find = [&](auto &self, QQuickItem *item, const QString &name) -> QQuickItem * {
        if (!item || !item->isVisible()) return nullptr;
        if (item->objectName() == name) return item;
        for (auto *child : item->childItems())
            if (auto *match = self(self, child, name)) return match;
        return nullptr;
    };
    auto item = [&](const QString &name) { return find(find, window->contentItem(), name); };
    auto click = [&](const QString &name) {
        auto *target = item(name);
        check(target && target->isEnabled(), "reference button is visible and enabled");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          target->mapToScene(target->boundingRect().center()).toPoint());
    };
    auto pick = [&](const QString &id) {
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, cardPoint(id));
        check(QTest::qWaitFor([&] {
                  auto *card = item("libraryCard-" + id);
                  return card && card->property("selected").toBool() && editor.selectedLibraryAsset() == id;
              }), "single click selects library card and paints its highlight");
        check(editor.selectedNode() == placed && window->property("inScene").toBool(),
              "browser selection preserves edited instance and active tab");
        shelf->setProperty("expanded", false);
        QTest::qWait(270);
    };
    editor.setSelectedNode(placed);
    settle();
    const auto current = [&] { return editor.creationDetails()["assetId"].toString(); };
    check(current() == source && item("instanceAssetLocate"), "instance has a browsable structure reference");
    pick(graph);
    auto *apply = item("instanceAssetUseSelected");
    check(apply && !apply->isEnabled() && current() == source,
          "a graph cannot be applied to a structure field");
    auto *search = shelf->findChild<QQuickItem *>("assetShelfSearch");
    check(search, "shelf has a search control");
    search->setProperty("text", "missing-reference-filter");
    shelf->setProperty("filters", QStringList{"terrain"});
    shelf->setProperty("collapsed", QStringList{"创作"});
    const auto before = editor.revision();
    click("instanceAssetLocate");
    check(QTest::qWaitFor([&] {
              const auto card = item("libraryCard-" + source);
              return shelf->height() > 150 && shelf->property("folder").toString() == "创作/植物" &&
                     card && card->property("selected").toBool() && search->property("text").toString().isEmpty();
          }), "locate opens the nested directory, clears filters and selects the current reference");
    check(editor.revision() == before && editor.selectedNode() == placed, "locating is non-editing");
    shelf->setProperty("expanded", false);
    QTest::qWait(320);
    check(!editor.prepareReferenceAsset(graph, "assets", ""), "backend rejects a mistyped reference");
    const auto original = editor.world().creation.assets.front();
    auto alternate = original;
    alternate.id = "alternate-tree-ref";
    alternate.name = "备选树";
    check(editor.creationEdit("add", {{"kind","assets"},{"changes",alternate.toJson().toVariantMap()}}),
          "create another valid structure reference");
    settle();
    editor.setSelectedNode(placed);
    const auto prior=editor.revision();
    click("instanceAssetButton");
    const auto locateName="instanceAssetChoice_"+alternate.id+"Locate";
    check(QTest::qWaitFor([&]{return item("instanceAssetSearch")!=nullptr;}),"open reference search");
    item("instanceAssetSearch")->setProperty("text",alternate.id);
    check(QTest::qWaitFor([&]{return item(locateName)!=nullptr;}),"filtered candidate locate action");
    QTest::qWait(160);
    click(locateName);
    check(QTest::qWaitFor([&]{return !item("instanceAssetSearch");}),"candidate closes the search popup");
    check(QTest::qWaitFor([&]{return shelf->property("expanded").toBool();}),"candidate reveals the browser");
    check(QTest::qWaitFor([&]{return editor.selectedLibraryAsset()==alternate.id;}),
          "candidate selects its own asset");
    check(current()==source && editor.revision()==prior,"locating a candidate cannot apply it");
    shelf->setProperty("expanded",false);
    QTest::qWait(280);
    pick(alternate.id);
    click("instanceAssetUseSelected");
    settle();
    check(current() == alternate.id, "apply selected assigns the hovered field only");
    editor.undo();
    settle();
    check(current() == source, "undo restores previous reference");
    editor.undo();
    settle();
    check(editor.world().creation.assets.size() == 1, "temporary structure removed by its own undo");
    editor.setSelectedLibraryAsset({});
}
