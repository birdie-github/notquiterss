// SPDX-License-Identifier: GPL-3.0-or-later
#include "appicon.h"

#include <QFile>
#include <QImage>
#include <QPixmapCache>
#include <QIconEngine>
#include <QPainter>
#include <QLibraryInfo>
#include <QVersionNumber>
#include <QRegularExpression>
#include <algorithm>
#include <utility>

// Read once at startup. Existing actions and cached decorations keep their
// original style until restart, even if another window is opened meanwhile.
namespace AppIcon {
enum class Style { Automatic, Classic, Modern };
static Style style = Style::Automatic;
static bool sharpenFavicons = true;

void setFaviconSharpening(bool enabled)
{
  sharpenFavicons = enabled;
}

void initialize(const QString &id)
{
  if (id == QStringLiteral("classic")) style = Style::Classic;
  else if (id == QStringLiteral("modern")) style = Style::Modern;
  else style = Style::Automatic;
}

static QString classicPath(const QString &path)
{
  return QStringLiteral(":/classic") + path.mid(1);
}

static bool useClassic(int physicalSize)
{
  return style == Style::Classic || (style == Style::Automatic && physicalSize <= 18);
}

QString labelPath(int index) {
  // Keep the colors in the same order as nameLabels().
  static const QStringList icons = {
    QStringLiteral(":/icons/label-red"), QStringLiteral(":/icons/label-gray"),
    QStringLiteral(":/icons/label-orange"), QStringLiteral(":/icons/label-green"),
    QStringLiteral(":/icons/label-yellow"), QStringLiteral(":/icons/label-purple")
  };
  return icons.at(index);
}

QIcon label(const QByteArray &data, QString *presetPath)
{
  if (presetPath) presetPath->clear();
  if (data.isEmpty()) return {};

  // Older databases contain either the original artwork or a 16 px PNG
  // rendered from it. Never infer a preset from a label ID or name.
  struct Preset { QString path; QByteArray svg; QImage modern, classic; };
  static const auto presets = [] {
    QList<Preset> result;
    for (int i = 0; i < 6; ++i) {
      const QString path = labelPath(i);
      QFile file(path);
      if (!file.open(QIODevice::ReadOnly)) continue;
      const QByteArray svg = file.readAll();
      result.append(Preset{path, svg, QImage::fromData(svg).convertToFormat(QImage::Format_ARGB32),
                           QImage(classicPath(path)).convertToFormat(QImage::Format_ARGB32)});
    }
    return result;
  }();
  for (const auto &preset : presets) {
    if (data == preset.svg) {
      if (presetPath) *presetPath = preset.path;
      return icon(preset.path);
    }
  }
  const QImage image = QImage::fromData(data).convertToFormat(QImage::Format_ARGB32);
  if (image.isNull()) return {};
  for (const auto &preset : presets) {
    if (image != preset.modern && image != preset.classic) continue;
    if (presetPath) *presetPath = preset.path;
    return icon(preset.path);
  }
  return QIcon(QPixmap::fromImage(image));
}

// QSS loads images directly, bypassing QIconEngine. Resolve only complete
// icon URLs with a classic counterpart, including in externally supplied themes.
QString styleSheet(const QString &sheet)
{
  if (style != Style::Classic) return sheet;

  static const QRegularExpression url(
      QStringLiteral(R"(\burl\(\s*['"]?(:/icons/[\w/-]+)['"]?\s*\))"),
      QRegularExpression::CaseInsensitiveOption);
  auto matches = url.globalMatch(sheet);
  QString result;
  int start = 0;
  while (matches.hasNext()) {
    const auto match = matches.next();
    const QString classic = classicPath(match.captured(1));
    if (!QFile::exists(classic)) continue;
    result += sheet.mid(start, match.capturedStart(1) - start);
    result += classic;
    start = match.capturedEnd(1);
  }
  return start ? result + sheet.mid(start) : sheet;
}

// Add a quarter of the difference from the four-neighbor average.
// Limit each channel to its local range to avoid halos beside hard edges.
static int sharpenChannel(int center, int left, int right, int up, int down)
{
  const int delta = 4 * center - left - right - up - down;
  return qBound(std::min({center, left, right, up, down}), center + delta / 16,
                std::max({center, left, right, up, down}));
}

static QPixmap sharpenFavicon(const QPixmap &scaled)
{
  const QImage input = scaled.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
  QImage output = input.copy();
  if (output.isNull()) return scaled;
  for (int y = 1; y < input.height() - 1; ++y) {
    const auto *above = reinterpret_cast<const QRgb *>(input.constScanLine(y - 1));
    const auto *row = reinterpret_cast<const QRgb *>(input.constScanLine(y));
    const auto *below = reinterpret_cast<const QRgb *>(input.constScanLine(y + 1));
    auto *out = reinterpret_cast<QRgb *>(output.scanLine(y));
    for (int x = 1; x < input.width() - 1; ++x) {
      const QRgb c = row[x], l = row[x - 1], r = row[x + 1], u = above[x], d = below[x];
      // Leave transparent edges and their neighbors exactly as Qt scaled them.
      if (qAlpha(c & l & r & u & d) != 255) continue;
      out[x] = qRgb(sharpenChannel(qRed(c), qRed(l), qRed(r), qRed(u), qRed(d)),
                    sharpenChannel(qGreen(c), qGreen(l), qGreen(r), qGreen(u), qGreen(d)),
                    sharpenChannel(qBlue(c), qBlue(l), qBlue(r), qBlue(u), qBlue(d)));
    }
  }
  return QPixmap::fromImage(std::move(output));
}

class Engine final : public QIconEngine
{
public:
  Engine(const QString &path, const QString &classic)
    : modern_(path.isEmpty() ? QIcon() : QIcon(path)), original_(classic) {}

  explicit Engine(const QPixmap &favicon) : original_(favicon), favicon_(true) {}

  QIconEngine *clone() const override { return new Engine(*this); }

  QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
  {
    return render(size, mode, state);
  }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
  {
    // The calling Qt library determines whether size is logical or physical.
    static const bool logical = QLibraryInfo::version() >= QVersionNumber(6, 8, 0);
    return render(logical ? size * scale : size, mode, state);
  }
#else
  void virtual_hook(int id, void *data) override
  {
    if (id != ScaledPixmapHook) return QIconEngine::virtual_hook(id, data);
    auto *arg = static_cast<ScaledPixmapArgument *>(data);
    arg->pixmap = render(arg->size, arg->mode, arg->state);
  }
#endif

  void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
  {
    const qreal scale = painter->device()->devicePixelRatioF();
    if (!modern_.isNull() && !useClassic(qRound(qMax(rect.width(), rect.height()) * scale))) {
      modern_.paint(painter, rect, Qt::AlignCenter, mode, state);
      return;
    }
    painter->drawPixmap(rect, render(rect.size() * scale, mode, state));
  }

private:
  QPixmap modernPixmap(const QSize &pixels, QIcon::Mode mode, QIcon::State state) const
  {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return modern_.pixmap(pixels, 1.0, mode, state);
#else
    // Qt 5's windowless pixmap() applies the application-wide DPR again.
    if (modern_.isNull()) return {};
    QPixmap result(pixels);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    modern_.paint(&painter, result.rect(), Qt::AlignCenter, mode, state);
    return result;
#endif
  }

  QPixmap render(const QSize &pixels, QIcon::Mode mode, QIcon::State state) const
  {
    if (pixels.isEmpty()) return {};
    const bool preferClassic = useClassic(qMax(pixels.width(), pixels.height()));
    if (original_.isNull() || (!preferClassic && !modern_.isNull()))
      return modernPixmap(pixels, mode, state);

    const QSize native = original_.availableSizes().value(0);
    QPixmap source = original_.pixmap(native, mode, state);
    if (source.isNull()) return modernPixmap(pixels, mode, state);
    if (source.size() == pixels) return source;

    // Reuse resized variants across repaints, including disabled actions.
    // Compare physical sizes before padding. Both dimensions must fit at 1.2x.
    const bool sharpen = favicon_ && sharpenFavicons &&
        pixels.width() * 5 >= source.width() * 6 && pixels.height() * 5 >= source.height() * 6;
    const QString key = (sharpen ? QStringLiteral("nqrss-sharp-%1-%2-%3-%4")
                                 : QStringLiteral("nqrss-classic-%1-%2-%3-%4"))
        .arg(source.cacheKey()).arg(pixels.width()).arg(pixels.height()).arg(int(style));
    QPixmap result;
    if (QPixmapCache::find(key, &result)) return result;
    source.setDevicePixelRatio(1);
    // Automatic keeps native 16 px artwork centred in 17 and 18 px slots.
    // Enlarge PNG-only services even when a larger SVG would be preferred.
    if (favicon_ || style == Style::Classic || !preferClassic ||
        source.width() > pixels.width() || source.height() > pixels.height())
      source = source.scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (sharpen && !source.isNull()) source = sharpenFavicon(source);
    if (source.size() == pixels) {
      result = source;
    } else {
      result = QPixmap(pixels);
      result.fill(Qt::transparent);
      QPainter painter(&result);
      painter.drawPixmap((pixels.width() - source.width()) / 2,
                         (pixels.height() - source.height()) / 2, source);
    }
    QPixmapCache::insert(key, result);
    return result;
  }

  QIcon modern_;
  QIcon original_;
  bool favicon_ = false;
};

QIcon icon(const QString &path)
{
  if (style == Style::Modern || !path.startsWith(QStringLiteral(":/icons/"))) return QIcon(path);
  const QString classic = classicPath(path);
  if (!QFile::exists(classic)) return QIcon(path);
  return icon(path, classic);
}

QIcon icon(const QString &svgPath, const QString &pngPath)
{
  if (pngPath.isEmpty()) return svgPath.isEmpty() ? QIcon() : QIcon(svgPath);
  if (style == Style::Modern && !svgPath.isEmpty()) return QIcon(svgPath);
  return QIcon(new Engine(svgPath, pngPath));
}

QIcon feed(const QByteArray &favicon)
{
  QPixmap custom;
  if (!favicon.isEmpty()) custom.loadFromData(favicon);
  return feedPixmap(custom);
}

QIcon feedPixmap(const QPixmap &favicon)
{
  // A plain pixmap icon can leave enlargement to the platform style.
  // Render from the original pixels at the destination's current DPR.
  if (!favicon.isNull()) return QIcon(new Engine(favicon));
  static const QIcon fallback = icon(QStringLiteral(":/icons/feed-default"));
  return fallback;
}

QPixmap pixmap(const QIcon &icon, const QSize &size, qreal dpr)
{
  const QSize pixels = size * dpr;
  if (icon.isNull() || pixels.isEmpty()) return {};
  QPixmap result(pixels);
  result.fill(Qt::transparent);
  {
    QPainter painter(&result);
    icon.paint(&painter, result.rect());
  }
  result.setDevicePixelRatio(dpr);
  return result;
}

Label::Label(QWidget *parent) : QLabel(parent)
{
  setFixedSize(16, 16);
}

void Label::setIcon(const QIcon &icon)
{
  clear();
  icon_ = icon;
  update();
}

void Label::paintEvent(QPaintEvent *event)
{
  if (icon_.isNull()) return QLabel::paintEvent(event);
  QPainter painter(this);
  icon_.paint(&painter, QRect(0, 0, 16, 16));
}
}
