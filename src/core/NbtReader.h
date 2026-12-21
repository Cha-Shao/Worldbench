#pragma once
#include <QVariant>
#include <QtEndian>
#include <cstring>
#include <stdexcept>
namespace wb {
struct NbtReader {
    QByteArray bytes;
    qsizetype at = 0;
    int nodes = 0;
    int budget = 12000000;
    const char *take(qsizetype n) {
        if (n < 0 || n > bytes.size() - at)
            throw std::runtime_error("NBT数据截断");
        auto p = bytes.constData() + at;
        at += n;
        return p;
    }
    template <class T> T number() { return qFromBigEndian<T>(take(sizeof(T))); }
    QString string() {
        auto n = number<quint16>();
        return QString::fromUtf8(take(n), n);
    }
    QVariant value(int tag, int level = 0, bool capture = false) {
        if (level > 64 || ++nodes > budget)
            throw std::runtime_error("NBT嵌套或节点超出预算");
        switch (tag) {
        case 1:
            return int(number<qint8>());
        case 2:
            return int(number<qint16>());
        case 3:
            return number<qint32>();
        case 4:
            return QVariant::fromValue(number<qint64>());
        case 5: {
            uint32_t u = number<quint32>();
            float f;
            std::memcpy(&f, &u, 4);
            return f;
        }
        case 6: {
            uint64_t u = number<quint64>();
            double d;
            std::memcpy(&d, &u, 8);
            return d;
        }
        case 7: {
            auto n = number<qint32>();
            return QByteArray(take(n), n);
        }
        case 8:
            return string();
        case 9: {
            int type = number<quint8>(), n = number<qint32>();
            if (n < 0 || n > std::min(2000000, budget - nodes) || (type == 0 && n))
                throw std::runtime_error("NBT列表过大或类型无效");
            QVariantList list;
            list.reserve(n);
            for (int i = 0; i < n; ++i)
                list.append(value(type, level + 1));
            return list;
        }
        case 10: {
            const auto begin = at;
            QVariantMap map;
            for (;;) {
                int type = number<quint8>();
                if (!type) {
                    if (capture || map.contains("id") || map.contains("Id"))
                        map.insert("__rawNbt", bytes.mid(begin, at - begin));
                    return map;
                }
                auto name = string();
                if (map.contains(name))
                    throw std::runtime_error("NBT复合标签重复");
                map.insert(name, value(type, level + 1, name == "nbt" || name == "Data"));
            }
        }
        case 11: {
            int n = number<qint32>();
            if (n < 0 || n > std::min(2000000, budget - nodes))
                throw std::runtime_error("NBT整数数组过大");
            QVariantList list;
            list.reserve(n);
            for (int i = 0; i < n; ++i)
                list.append(number<qint32>());
            return list;
        }
        case 12: {
            int n = number<qint32>();
            if (n < 0 || n > std::min(2000000, budget - nodes))
                throw std::runtime_error("NBT长整数数组过大");
            QVariantList list;
            list.reserve(n);
            for (int i = 0; i < n; ++i)
                list.append(QVariant::fromValue(number<qint64>()));
            return list;
        }
        default:
            throw std::runtime_error("NBT标签类型无效");
        }
    }
    QVariantMap read() {
        if (number<quint8>() != 10)
            throw std::runtime_error("NBT根节点必须为复合标签");
        string();
        auto out = value(10).toMap();
        if (at != bytes.size())
            throw std::runtime_error("NBT尾部存在多余数据");
        return out;
    }
};
} // namespace wb
