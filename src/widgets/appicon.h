// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef APPICON_H
#define APPICON_H

#include <QIcon>

namespace AppIcon {
void initialize(const QString &id);
QIcon icon(const QString &path);
QIcon icon(const QString &svgPath, const QString &pngPath);
QString labelPath(int index);
QIcon label(const QByteArray &data, QString *presetPath = nullptr);
QString styleSheet(const QString &sheet);
QString imagePath(const QString &path, int physicalSize = 0);
}
#endif
