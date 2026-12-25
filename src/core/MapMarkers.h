#pragma once
#include <QJsonObject>
#include <QString>

namespace wb {
class World;
// layout.markers uses world-space, inclusive block coordinates. A point has
// one [x,z] pair, a rectangle two opposite corners and a polygon 3+ vertices.
// Validate before publishing any layout edit, including edits from tools.
bool validateMapMarkers(const QJsonObject &layout, QString &error);
bool validateMapSpawn(const World &world, QString &error);
} // namespace wb
