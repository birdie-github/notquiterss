// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FEEDHTML_H
#define FEEDHTML_H

#include <QString>

namespace FeedHtml {
bool isWebPage(const QString &html);
// Stable across per-request tokens. Empty unless both heading and widget match.
QString verificationKey(const QString &html);
QString plainText(const QString &html);
QString decodeHref(QString href);
}

#endif
