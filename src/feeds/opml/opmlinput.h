// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef OPMLINPUT_H
#define OPMLINPUT_H
#include <QByteArray>
#include <QString>
namespace OpmlInput {
QString prepare(const QByteArray &xmlData);
bool inspect(const QString &data, int &httpCount, QString &error);
}
#endif
