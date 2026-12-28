/* ============================================================
* QuiteRSS is an open-source cross-platform RSS/Atom news feeds reader
* © 2011-2020 QuiteRSS Project
* © 2026 Artem S. Tashkinov <aros@gmx.com> and ChatGPT
*
* This program is free software: you can redistribute it and/or modify
* it under the terms of the GNU General Public License as published by
* the Free Software Foundation, either version 3 of the License, or
* (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program.  If not, see <https://www.gnu.org/licenses/>.
* ============================================================ */
#include "common.h"

#include <QBuffer>
#include <QImage>
#include <QFile>
#include <QFileInfo>

QString Common::cleanSuggestedFilename(QString name)
{
  // Remove Unicode Bidi_Control characters before checking edges and device
  // names. Keep ordinary right-to-left text and non-directional joiners.
  static const QRegularExpression bidi(
      QStringLiteral(R"([\x{061c}\x{200e}\x{200f}\x{202a}-\x{202e}\x{2066}-\x{2069}])"));
  static const QRegularExpression invalid(QStringLiteral(R"rx([\\/:*?"<>|\x00-\x1f\x7f])rx"));
  static const QRegularExpression edges(QStringLiteral("^[. ]+|[. ]+$"));
  name.remove(bidi);
  name = name.trimmed();
  name.replace(invalid, QStringLiteral("_"));
  name.remove(edges);
  return name;
}

bool Common::isReservedDeviceName(const QString &name)
{
  static const QRegularExpression device(
      QStringLiteral(R"rx(^(CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9\x{b9}\x{b2}\x{b3}]|LPT[1-9\x{b9}\x{b2}\x{b3}]) *(?:\.|$))rx"),
      QRegularExpression::CaseInsensitiveOption);
  return name.contains(device);
}

QString Common::ensureUniqueFilename(const QString &name, const QString &appendFormat)
{
  if (!QFile::exists(name)) {
    return name;
  }

  const QString leaf = QFileInfo(name).fileName();
  const auto dot = leaf.lastIndexOf(QLatin1Char('.'));
  const auto index = dot > 0 ? name.size() - leaf.size() + dot : name.size();
  QString tmpFileName = name;
  int i = 1;
  while (QFile::exists(tmpFileName)) {
    tmpFileName = name;
    tmpFileName.insert(index, appendFormat.arg(i++));
  }
  return tmpFileName;
}

// Article HTML embeds label icons as PNG. Some databases contain the
// original SVG bytes from the bundled labels instead.
QByteArray Common::labelIconPng(const QByteArray &data)
{
  if (data.isEmpty() || data.startsWith("\x89PNG\r\n\x1a\n"))
    return data;

  const QImage image = QImage::fromData(data);
  QByteArray png;
  QBuffer buffer(&png);
  if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG"))
    return {};
  return png;
}

QString Common::readAllFileContents(const QString &filename)
{
  return QString::fromUtf8(readAllFileByteContents(filename));
}

QByteArray Common::readAllFileByteContents(const QString &filename)
{
  QFile file(filename);

  if (!filename.isEmpty() && file.open(QFile::ReadOnly)) {
    const QByteArray a = file.readAll();
    file.close();
    return a;
  }

  return QByteArray();
}
