// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef OPMLINPUT_H
#define OPMLINPUT_H
#include <QByteArray>
#include <QList>
#include <QString>

class QSqlQuery;

namespace OpmlInput {
QString prepare(const QByteArray &xmlData);
bool inspect(const QString &data, int &httpCount, QString &error);

struct ImportResult {
  struct Feed { int id; QString url; };
  QList<Feed> feeds;
  int folders = 0;
  int duplicates = 0;
};

// The caller validates the document with inspect() and owns the transaction.
bool insertOutlines(QSqlQuery &q, const QString &data, bool upgradeHttp,
                    ImportResult &result, QString &error);
}
#endif
