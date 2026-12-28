// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FEEDHTML_H
#define FEEDHTML_H

#include <QString>

namespace FeedHtml {
QString plainText(const QString &html);
QString decodeHref(QString href);
}

#endif
