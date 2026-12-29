// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QTextDocument>
#include <QVariant>

class ReleaseNotes final : public QTextDocument
{
public:
  ReleaseNotes(const QString &markdown, const QUrl &base, QObject *parent);

protected:
  QVariant loadResource(int, const QUrl &) override { return {}; }
};
