#pragma once
#include <QByteArray>
#include <QByteArrayView>

class QFile;
namespace wb {
// Same SHA-256 as the file format and existing session stamps. File input
// starts at the current offset (the paint cache has a separate header).
QByteArray projectDigest(QByteArrayView data);
QByteArray projectDigest(QFile &file);
} // namespace wb
