// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ARTICLEIMAGEPOLICY_H
#define ARTICLEIMAGEPOLICY_H

#include <QByteArray>
#include <QSet>

namespace ArticleImagePolicy {
constexpr int TimeoutMs = 30000; // One deadline across all redirect hops.
constexpr int MaxRedirects = 5;
constexpr int MiB = 1024 * 1024;
constexpr int MaxDownloadBytes = 16 * MiB;
constexpr int MaxInlineUrlLength = 8 * MiB; // Entire encoded data URL, including the prefix.
// At four bytes per pixel this already permits a 256 MiB image before scaling.
constexpr qint64 MaxDecodedPixels = 8192LL * 8192;

// Qt detects the actual format from the bytes. Installing a plugin alone
// must not opt the reader into arbitrary new formats for untrusted feeds.
inline bool allowsFormat(const QByteArray &format)
{
  static const QSet<QByteArray> formats = {
    "png", "jpeg", "gif", "webp", "bmp", "avif", "jxl"
  };
  return formats.contains(format);
}
}

#endif
