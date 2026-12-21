#include "ProjectDigest.h"
#include <QCryptographicHash>
#include <QFile>
#include <algorithm>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <bcrypt.h>
#endif

namespace wb {
#ifdef Q_OS_WIN
namespace {
// CNG uses the platform SHA implementation. Keep Qt as the portable fallback.
class NativeDigest {
    BCRYPT_HASH_HANDLE handle = nullptr;
  public:
    NativeDigest() = default;
    NativeDigest(const NativeDigest &) = delete;
    NativeDigest &operator=(const NativeDigest &) = delete;
    ~NativeDigest() { if (handle) BCryptDestroyHash(handle); }
    bool start() {
        return BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &handle, nullptr, 0, nullptr, 0, 0) == 0;
    }
    bool append(QByteArrayView bytes) {
        while (!bytes.empty()) {
            const auto n = std::min<qsizetype>(bytes.size(), 1 << 28);
            auto *data = reinterpret_cast<PUCHAR>(const_cast<char *>(bytes.data()));
            if (BCryptHashData(handle, data, ULONG(n), 0) != 0) return false;
            bytes = bytes.sliced(n);
        }
        return true;
    }
    QByteArray finish() {
        QByteArray out(32, Qt::Uninitialized);
        if (BCryptFinishHash(handle, reinterpret_cast<PUCHAR>(out.data()), 32, 0) != 0) return {};
        return out;
    }
};
}
#endif

QByteArray projectDigest(QByteArrayView data) {
#ifdef Q_OS_WIN
    NativeDigest digest;
    if (digest.start() && digest.append(data)) {
        auto result = digest.finish();
        if (!result.isEmpty()) return result;
    }
#endif
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

QByteArray projectDigest(QFile &file) {
    const auto offset = file.pos();
    const auto size = file.size();
    if (!file.isReadable() || offset < 0 || offset > size) return {};
#ifdef Q_OS_WIN
    NativeDigest digest;
    if (digest.start()) {
        QByteArray buffer(std::min<qint64>(size-offset, 1 << 20), Qt::Uninitialized);
        while (file.pos() < size) {
            auto count = file.read(buffer.data(), std::min<qint64>(buffer.size(), size-file.pos()));
            if (count <= 0) return {};
            if (!digest.append(QByteArrayView(buffer.constData(), count))) break;
            if (file.pos() == size && file.size() == size) {
                auto result = digest.finish();
                if (!result.isEmpty()) return result;
            }
        }
        if (!file.seek(offset)) return {};
    }
#endif
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file) || file.pos() != size || file.size() != size) return {};
    return hash.result();
}
} // namespace wb
