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
#include "dialog.h"
#include "preferences/settings.h"

#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QSvgRenderer>
#include <QXmlStreamReader>

Dialog::Dialog(QWidget *parent, Qt::WindowFlags flag)
  : QDialog(parent, flag)
{
  setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
  pageLayout = new QVBoxLayout();
  pageLayout->setContentsMargins(10, 10, 10, 5);
  pageLayout->setSpacing(5);

  buttonBox = new QDialogButtonBox();

  buttonsLayout = new QHBoxLayout();
  buttonsLayout->setContentsMargins(10, 10, 10, 10);
  buttonsLayout->addWidget(buttonBox);

  QFrame *line = new QFrame();
  line->setFrameStyle(QFrame::HLine | QFrame::Sunken);

  mainLayout = new QVBoxLayout();
  mainLayout->setContentsMargins(0, 0, 0, 0);
  mainLayout->setSpacing(0);
  mainLayout->addLayout(pageLayout, 1);
  mainLayout->addWidget(line);
  mainLayout->addLayout(buttonsLayout);
  setLayout(mainLayout);

  connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void Dialog::bindGeometrySetting(const QString &key, QSizeF initialScale)
{
  Settings settings;
  const QByteArray saved = settings.value(key).toByteArray();
  if (!restoreGeometry(saved) && initialScale.isValid()) {
    const QSize base = sizeHint().expandedTo(minimumSize());
    QSize initial(qRound(base.width() * initialScale.width()),
                  qRound(base.height() * initialScale.height()));
    if (const QScreen *display = screen())
      initial = initial.boundedTo(display->availableGeometry().size() - QSize(64, 64));
    resize(initial);
  }
  connect(this, &QDialog::finished, this, [this, key] {
    Settings out;
    out.setValue(key, saveGeometry());
  });
}

QPixmap Dialog::pickIconPixmap(QWidget *parent, const QString &imageFilesText,
                               const QString &dialogTitle, const QString &errorText)
{
  QString filter;
  for (const QByteArray &imageFormat : QImageReader::supportedImageFormats()) {
    if (!filter.isEmpty()) filter.append(QLatin1Char(' '));
    filter.append(QLatin1String("*.")).append(QString::fromLatin1(imageFormat));
  }
  filter = imageFilesText + QStringLiteral(" (%1)").arg(filter);

  const QString fileName = QFileDialog::getOpenFileName(
      parent, dialogTitle, QDir::homePath(), filter);
  if (fileName.isNull()) return QPixmap();

  QFile file(fileName);
  QPixmap pixmap;
  if (!file.open(QIODevice::ReadOnly) || !pixmap.loadFromData(file.readAll())) {
    QMessageBox::warning(parent, dialogTitle, errorText);
    return QPixmap();
  }

  return pixmap.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QByteArray Dialog::prepareFaviconIcoData(const QPixmap &pixmap)
{
  if (pixmap.isNull()) return QByteArray();

  const QPixmap icon = (pixmap.size() == QSize(16, 16))
      ? pixmap
      : pixmap.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  QByteArray faviconData;
  QBuffer buffer(&faviconData);
  buffer.open(QIODevice::WriteOnly);
  if (!icon.save(&buffer, "ICO"))
    return QByteArray();
  // Qt's ICO writer leaves the 2-byte row-alignment padding in each 16-pixel
  // 1-bit AND-mask scanline (offset 1086 + y * 4 + 2..3) uninitialized.
  if (faviconData.size() == 1150) {
    for (int y = 0; y < 16; ++y) {
      faviconData[1086 + y * 4 + 2] = 0;
      faviconData[1086 + y * 4 + 3] = 0;
    }
  }
  return faviconData;
}

static QPixmap renderDownloadedSvg(const QByteArray &data)
{
  // Limit the document separately from the output surface. Keep local
  // references such as <use href="#logo">, but exclude nested images.
  if (data.size() > 256 * 1024) return {};
  QXmlStreamReader xml(data);
  bool rootSeen = false;
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isDTD()) return {};
    if (!xml.isStartElement()) continue;
    const auto name = xml.name();
    if (!rootSeen && name != QLatin1String("svg")) return {};
    rootSeen = true;
    if (name == QLatin1String("image") || name == QLatin1String("feImage")) return {};
    const auto attributes = xml.attributes();
    for (const auto &attribute : attributes) {
      if (attribute.name() == QLatin1String("href") &&
          !attribute.value().startsWith(QLatin1Char('#')))
        return {};
    }
  }
  if (!rootSeen || xml.hasError()) return {};

  QSvgRenderer renderer;
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
  renderer.setOptions(QtSvg::DisableAnimations);
#endif
  if (!renderer.load(data)) return {};

  // Never allocate the output pixmap from the SVG's declared canvas size.
  QPixmap icon(64, 64);
  icon.fill(Qt::transparent);
  QPainter painter(&icon);
  renderer.render(&painter, QRectF(icon.rect()));
  painter.end();
  return icon;
}

QByteArray Dialog::prepareFaviconIcoData(const QByteArray &byteArray)
{
  // Choose a single decoder from the file signature. Sites commonly serve
  // PNG data at /favicon.ico, so the URL suffix is not a reliable hint.
  QByteArray format;
  if (byteArray.startsWith(QByteArray("\0\0\1\0", 4))) format = "ico";
  else if (byteArray.startsWith("\x89PNG\r\n\x1a\n")) format = "png";
  else if (byteArray.startsWith("\xff\xd8\xff")) format = "jpeg";
  else if (byteArray.startsWith("GIF87a") || byteArray.startsWith("GIF89a")) format = "gif";
  else if (byteArray.startsWith("RIFF") && byteArray.mid(8, 4) == "WEBP") format = "webp";
  else if (byteArray.startsWith("BM")) format = "bmp";
  else return prepareFaviconIcoData(renderDownloadedSvg(byteArray));

  QBuffer buffer;
  buffer.setData(byteArray);
  if (!buffer.open(QIODevice::ReadOnly)) return {};
  QImageReader reader(&buffer, format);
  reader.setAutoDetectImageFormat(false);

  // Account for 16-bit RGBA input before decoding, including on Qt 5.
  constexpr qint64 maxBytes = 8 * 1024 * 1024;
  const QSize size = reader.size();
  if (size.isEmpty() || size.width() > 2048 || size.height() > 2048 ||
      qint64(size.width()) * size.height() * 8 > maxBytes)
    return {};

  const QImage image = reader.read();
  if (image.isNull() || image.size() != size || image.sizeInBytes() > maxBytes)
    return {};
  return prepareFaviconIcoData(QPixmap::fromImage(image));
}

QIcon Dialog::colorSwatchIcon(const QColor &color)
{
  QPixmap pixmap(14, 14);
  pixmap.fill(color.isValid() ? color : QColor(0, 0, 0, 0));
  return QIcon(pixmap);
}

QColor Dialog::pickColor(QWidget *parent, const QColor &initial)
{
  // Pass initial to the QColorDialog constructor rather than getColor(), whose
  // default constructor seeds native color dialogs with Qt::white.
  QColorDialog colorDialog(initial.isValid() ? initial : QColor(Qt::black), parent);
  return colorDialog.exec() == QDialog::Accepted ? colorDialog.selectedColor() : QColor();
}
