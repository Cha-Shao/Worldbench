#pragma once
#include "World.h"
namespace wb {
bool importMinecraft(const QString &folder, World &out, QString &error,
                     const std::function<void(int,QString)> &progress = {}, QRect chunks = {},
                     bool substituteUnknown = false);
}
