#include "trayiconcontroller.h"

#include <QAction>
#include <QBrush>
#include <QColor>
#include <QConicalGradient>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QLinearGradient>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QRadialGradient>
#include <QRectF>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QtGlobal>
#include <QtMath>

#include <cmath>

namespace {

constexpr int kTrayIconSizes[] = {16, 22, 24, 32, 48, 64};
constexpr qreal kReferenceTraySize = 24.0;
constexpr int kSnakePathSegments = 96;

qreal normalizePercent(qreal percent)
{
  percent = std::fmod(percent, qreal(1.0));
  if (percent < qreal(0.0)) percent += qreal(1.0);
  return qBound(qreal(0.0), percent, qreal(1.0));
}

qreal normalizeAngle(qreal degrees)
{
  degrees = std::fmod(degrees, qreal(360.0));
  if (degrees < qreal(0.0)) degrees += qreal(360.0);
  return degrees;
}

// Build an explicit clockwise rounded-rectangle perimeter path so direction
// and start point are independent of QPainterPath::addRoundedRect() internals.
QPainterPath buildClockwiseRoundedRectPath(const QRectF &rect, qreal radius)
{
  const qreal r = qBound(qreal(0.0), radius, qMin(rect.width(), rect.height()) * qreal(0.5));
  const qreal d = r * qreal(2.0);

  QPainterPath path;
  path.moveTo(rect.left() + r, rect.top());
  path.lineTo(rect.right() - r, rect.top());
  if (r > qreal(0.0))
    path.arcTo(QRectF(rect.right() - d, rect.top(), d, d), 90.0, -90.0);
  path.lineTo(rect.right(), rect.bottom() - r);
  if (r > qreal(0.0))
    path.arcTo(QRectF(rect.right() - d, rect.bottom() - d, d, d), 0.0, -90.0);
  path.lineTo(rect.left() + r, rect.bottom());
  if (r > qreal(0.0))
    path.arcTo(QRectF(rect.left(), rect.bottom() - d, d, d), 270.0, -90.0);
  path.lineTo(rect.left(), rect.top() + r);
  if (r > qreal(0.0))
    path.arcTo(QRectF(rect.left(), rect.top(), d, d), 180.0, -90.0);
  path.closeSubpath();
  return path;
}

QPixmap darkenAppIconPixmap(const QPixmap &source)
{
  if (source.isNull()) return source;

  QImage image = source.toImage().convertToFormat(QImage::Format_ARGB32);
  const int height = image.height();
  const int width = image.width();
  for (int y = 0; y < height; ++y) {
    QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
    for (int x = 0; x < width; ++x) {
      const QRgb px = line[x];
      const int alpha = qAlpha(px);
      if (alpha == 0) continue;

      const qreal r = qreal(qRed(px)) / qreal(255.0);
      const qreal g = qreal(qGreen(px)) / qreal(255.0);
      const qreal b = qreal(qBlue(px)) / qreal(255.0);
      // Darken green-dominant background pixels smoothly while keeping the
      // white RSS arcs and gold star crisp.
      const qreal greenMask = qBound(qreal(0.0), (g - qMax(r, b)) / qreal(0.09), qreal(1.0));
      const qreal nr = r * (qreal(1.0) - greenMask * qreal(0.48)) * qreal(0.95);
      const qreal ng = g * (qreal(1.0) - greenMask * qreal(0.40)) * qreal(0.95);
      const qreal nb = b * (qreal(1.0) - greenMask * qreal(0.34)) * qreal(0.95);
      line[x] = qRgba(qBound(0, qRound(nr * qreal(255.0)), 255),
                      qBound(0, qRound(ng * qreal(255.0)), 255),
                      qBound(0, qRound(nb * qreal(255.0)), 255),
                      alpha);
    }
  }
  return QPixmap::fromImage(image);
}

QColor monochromeInkColor(bool darkMode)
{
  return darkMode ? QColor(0xea, 0xed, 0xf0) : QColor(0x24, 0x26, 0x29);
}

void drawMonochromeRssGlyph(QPainter &painter, const QRectF &bounds, const QColor &color)
{
  const qreal w = qMin(bounds.width(), bounds.height());
  if (w <= qreal(0.0)) return;

  const qreal ox = bounds.left();
  const qreal oy = bounds.bottom();
  const qreal lw = qMax(qreal(1.3), w * qreal(0.165));
  const qreal dotR = w * qreal(0.145);

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(Qt::NoPen);
  painter.setBrush(color);
  painter.drawEllipse(QPointF(ox + dotR, oy - dotR), dotR, dotR);

  const QPointF arcOrigin(ox + lw * qreal(0.45), oy - lw * qreal(0.45));
  painter.setBrush(Qt::NoBrush);
  painter.setPen(QPen(color, lw, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  static constexpr qreal kArcRadii[] = {qreal(0.50), qreal(0.86)};
  for (qreal radiusFrac : kArcRadii) {
    const qreal radius = w * radiusFrac;
    painter.drawArc(QRectF(arcOrigin.x() - radius, arcOrigin.y() - radius,
                           radius * qreal(2.0), radius * qreal(2.0)),
                    0, 90 * 16);
  }
  painter.restore();
}

QFont fitCountFont(int size, const QString &text, qreal maxWidth, qreal maxHeight, QRectF *inkOut)
{
  QFont font = QGuiApplication::font();
  font.setBold(true);
  font.setItalic(false);
  font.setStyleStrategy(QFont::PreferAntialias);

  const qreal initialScale = (text.size() == 1)
      ? qreal(0.70)
      : (text.size() == 2 ? qreal(0.62) : qreal(0.46));
  int pixelSize = qMax(6, qRound(qreal(size) * initialScale));

  font.setPixelSize(pixelSize);
  QFontMetricsF fm(font);
  QRectF ink = fm.tightBoundingRect(text);
  while (pixelSize > 6 &&
         (qMax(fm.horizontalAdvance(text), ink.width()) > maxWidth ||
          ink.height() > maxHeight)) {
    --pixelSize;
    font.setPixelSize(pixelSize);
    fm = QFontMetricsF(font);
    ink = fm.tightBoundingRect(text);
  }

  if (inkOut) *inkOut = ink;
  return font;
}

QPixmap renderMonochromeRssPixmap(int size, bool darkMode, bool showNewDot)
{
  QPixmap pixmap(size, size);
  pixmap.fill(Qt::transparent);

  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const QColor ink = monochromeInkColor(darkMode);
  const qreal pad = qreal(size) * qreal(0.16);
  const QRectF glyphRect(pad, pad, qreal(size) - pad * qreal(2.0), qreal(size) - pad * qreal(2.0));
  drawMonochromeRssGlyph(painter, glyphRect, ink);

  if (showNewDot) {
    const qreal dotR = qMax(qreal(1.8), qreal(size) * qreal(0.13));
    const QPointF dotCenter(qreal(size) - pad - dotR * qreal(0.65), pad + dotR * qreal(0.65));
    painter.setPen(Qt::NoPen);
    painter.setBrush(ink);
    painter.drawEllipse(dotCenter, dotR, dotR);
  }

  return pixmap;
}

QPixmap renderMonochromeCountPixmap(int size, int count, bool darkMode)
{
  QPixmap pixmap(size, size);
  pixmap.fill(Qt::transparent);

  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::TextAntialiasing, true);

  const QColor ink = monochromeInkColor(darkMode);
  QColor watermark = ink;
  watermark.setAlpha(87);
  const qreal pad = qreal(size) * qreal(0.10);
  const QRectF glyphRect(pad, pad, qreal(size) - pad * qreal(2.0), qreal(size) - pad * qreal(2.0));
  drawMonochromeRssGlyph(painter, glyphRect, watermark);

  const QString countText = (count < 1000) ? QString::number(count) : QStringLiteral("#");
  const QRectF fullRect(0, 0, size, size);
  QRectF inkRect;
  const QFont font = fitCountFont(size, countText,
                                  qreal(size) * qreal(0.84),
                                  qreal(size) * qreal(0.70),
                                  &inkRect);

  painter.setFont(font);
  if (!inkRect.isEmpty()) {
    const QPointF origin = fullRect.center() - inkRect.center();
    // Knock out a thin transparent halo from the RSS watermark behind the digits
    // so counts stay sharp at 16-24 px while preserving the RSS silhouette.
    QPainterPath textPath;
    textPath.addText(origin, font, countText);
    const qreal haloWidth = qMax(qreal(1.6), qreal(size) * qreal(0.10));
    painter.save();
    painter.setCompositionMode(QPainter::CompositionMode_Clear);
    painter.strokePath(textPath, QPen(Qt::black, haloWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.fillPath(textPath, Qt::black);
    painter.restore();

    painter.setPen(ink);
    painter.drawText(origin, countText);
  } else {
    painter.setPen(ink);
    painter.drawText(fullRect, Qt::AlignCenter, countText);
  }

  return pixmap;
}

QPixmap renderCountIconPixmap(int size, int count, bool darkMode)
{
  QPixmap pixmap(size, size);
  pixmap.fill(Qt::transparent);

  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  painter.setPen(Qt::NoPen);

  // Match the geometry and diagonal lighting palette of notquiterss-lighting-pro.svg
  // (1100x1100 viewBox) so the count badge belongs to the same icon family.
  const qreal k = qreal(size) / qreal(1100.0);
  const QRectF rimRect(qreal(21.0) * k, qreal(27.0) * k,
                       qreal(1057.0) * k, qreal(1041.0) * k);
  const qreal rimRadius = qreal(238.0) * k;

  QLinearGradient rimGradient(qreal(85.0) * k, qreal(35.0) * k,
                              qreal(1030.0) * k, qreal(1065.0) * k);
  if (darkMode) {
    rimGradient.setColorAt(0.00, QColor(0x4e, 0x9e, 0x35));
    rimGradient.setColorAt(0.55, QColor(0x05, 0x72, 0x2b));
    rimGradient.setColorAt(1.00, QColor(0x00, 0x4a, 0x2b));
  } else {
    rimGradient.setColorAt(0.00, QColor(0x9c, 0xff, 0x4d));
    rimGradient.setColorAt(0.18, QColor(0x54, 0xeb, 0x36));
    rimGradient.setColorAt(0.55, QColor(0x05, 0xbc, 0x3b));
    rimGradient.setColorAt(0.82, QColor(0x00, 0x9b, 0x43));
    rimGradient.setColorAt(1.00, QColor(0x00, 0x7a, 0x40));
  }
  painter.setBrush(rimGradient);
  painter.drawRoundedRect(rimRect, rimRadius, rimRadius);

  const QRectF bodyRect(qreal(43.0) * k, qreal(50.0) * k,
                        qreal(1013.0) * k, qreal(990.0) * k);
  const qreal bodyRadius = qreal(208.0) * k;

  QLinearGradient bgGradient(qreal(80.0) * k, qreal(65.0) * k,
                             qreal(1015.0) * k, qreal(1020.0) * k);
  if (darkMode) {
    bgGradient.setColorAt(0.00, QColor(0x3d, 0x96, 0x2b));
    bgGradient.setColorAt(0.45, QColor(0x07, 0x79, 0x2f));
    bgGradient.setColorAt(1.00, QColor(0x00, 0x4e, 0x34));
  } else {
    bgGradient.setColorAt(0.00, QColor(0x79, 0xf4, 0x3f));
    bgGradient.setColorAt(0.24, QColor(0x35, 0xdf, 0x42));
    bgGradient.setColorAt(0.53, QColor(0x08, 0xc9, 0x43));
    bgGradient.setColorAt(0.80, QColor(0x00, 0xa1, 0x4d));
    bgGradient.setColorAt(1.00, QColor(0x00, 0x82, 0x4f));
  }
  painter.setBrush(bgGradient);
  painter.drawRoundedRect(bodyRect, bodyRadius, bodyRadius);

  // Subtle top-left specular glow toned down so white digits retain contrast.
  QRadialGradient glowGradient(qreal(260.0) * k, qreal(180.0) * k, qreal(700.0) * k);
  if (darkMode) {
    glowGradient.setColorAt(0.00, QColor(0xa6, 0xe6, 0x90, 42));
    glowGradient.setColorAt(0.45, QColor(0x1a, 0x8c, 0x4b, 14));
    glowGradient.setColorAt(1.00, QColor(0x00, 0x5c, 0x3a, 0));
  } else {
    glowGradient.setColorAt(0.00, QColor(0xe4, 0xff, 0xc4, 107));
    glowGradient.setColorAt(0.28, QColor(0xb8, 0xff, 0x91, 56));
    glowGradient.setColorAt(0.65, QColor(0x1a, 0xbe, 0x63, 10));
    glowGradient.setColorAt(1.00, QColor(0x00, 0x8c, 0x55, 0));
  }
  painter.setBrush(glowGradient);
  painter.drawRoundedRect(bodyRect, bodyRadius, bodyRadius);

  const QString countText = (count < 1000) ? QString::number(count) : QStringLiteral("#");
  QRectF ink;
  const QFont font = fitCountFont(size, countText,
                                  bodyRect.width() * qreal(0.84),
                                  bodyRect.height() * qreal(0.76),
                                  &ink);

  painter.setFont(font);
  const qreal shadowOffsetY = qMax(qreal(0.5), qreal(size) * qreal(3.0 / 128.0));
  const QColor shadowColor = darkMode ? QColor(0x00, 0x2e, 0x1a, 140)
                                      : QColor(0x00, 0x4b, 0x2c, 120);
  const QColor textColor = darkMode ? QColor(0xf2, 0xf7, 0xf5) : QColor(Qt::white);

  if (!ink.isEmpty()) {
    const QPointF origin = bodyRect.center() - ink.center();
    painter.setPen(shadowColor);
    painter.drawText(origin + QPointF(qreal(0.0), shadowOffsetY), countText);
    painter.setPen(textColor);
    painter.drawText(origin, countText);
  } else {
    painter.setPen(shadowColor);
    painter.drawText(bodyRect.translated(qreal(0.0), shadowOffsetY), Qt::AlignCenter, countText);
    painter.setPen(textColor);
    painter.drawText(bodyRect, Qt::AlignCenter, countText);
  }

  return pixmap;
}

QPainterPath buildIconPerimeterPath(int size, qreal strokeWidth, QPointF *centerOut)
{
  // Hug the shared rounded-rectangle outer silhouette (~2% transparent padding,
  // ~19.5% corner radius) of application-256 and the refreshed count badge.
  const qreal artworkMargin = qreal(size) * qreal(0.02);
  const qreal inset = qMax(artworkMargin, strokeWidth * qreal(0.5));
  const QRectF borderRect(inset, inset,
                          qreal(size) - inset * qreal(2.0),
                          qreal(size) - inset * qreal(2.0));
  if (centerOut) *centerOut = borderRect.center();
  if (borderRect.width() <= qreal(0.0) || borderRect.height() <= qreal(0.0))
    return QPainterPath();

  const qreal baseRadius = qreal(size) * qreal(0.195);
  const qreal cornerRadius = qMax(qreal(0.0), baseRadius - (inset - artworkMargin));
  return buildClockwiseRoundedRectPath(borderRect, cornerRadius);
}

void paintFetchSnake(QPainter &painter, int size,
                     int frameIndex, int frameCount,
                     const TrayIconController::FetchIndicatorOptions &options,
                     bool clipToAlpha)
{
  const qreal length = qBound(qreal(0.05), options.lengthFraction, qreal(0.90));
  const qreal scaledWidth = options.strokeWidthPx * (qreal(size) / kReferenceTraySize);
  const qreal strokeWidth = qBound(qreal(1.0), scaledWidth, qreal(size) * qreal(0.25));

  QPointF center;
  const QPainterPath perimeter = buildIconPerimeterPath(size, strokeWidth, &center);
  if (perimeter.isEmpty()) return;

  const qreal stepFraction = qreal(frameIndex % frameCount) / qreal(frameCount);
  const qreal headPercent = options.clockwise
      ? stepFraction
      : normalizePercent(qreal(1.0) - stepFraction);

  auto snakePercentAt = [headPercent, length, clockwise = options.clockwise](qreal u) {
    const qreal offset = length * (qreal(1.0) - u);
    return normalizePercent(clockwise ? (headPercent - offset) : (headPercent + offset));
  };

  QPainterPath snakePath;
  const QPointF tailPoint = perimeter.pointAtPercent(snakePercentAt(qreal(0.0)));
  snakePath.moveTo(tailPoint);
  for (int i = 1; i <= kSnakePathSegments; ++i) {
    const qreal u = qreal(i) / qreal(kSnakePathSegments);
    snakePath.lineTo(perimeter.pointAtPercent(snakePercentAt(u)));
  }
  const QPointF headPoint = perimeter.pointAtPercent(snakePercentAt(qreal(1.0)));

  const qreal headAngle = normalizeAngle(
      qRadiansToDegrees(std::atan2(center.y() - headPoint.y(), headPoint.x() - center.x())));
  const qreal tailAngle = normalizeAngle(
      qRadiansToDegrees(std::atan2(center.y() - tailPoint.y(), tailPoint.x() - center.x())));

  // QConicalGradient sweeps counter-clockwise from its start angle.
  // Fade the tail to the body RGB with zero alpha so it dissolves cleanly into
  // the underlying pixels without dark premultiplied fringing.
  const qreal headStop = qBound(qreal(0.0), options.headFraction, qreal(0.95));
  const qreal fadeFraction = qBound(qreal(0.0), options.tailFadeFraction, qreal(1.0));
  const qreal fadeStart = qMax(headStop, qreal(1.0) - fadeFraction);
  QColor tailTipColor = options.bodyColor;
  if (fadeFraction > qreal(0.0)) tailTipColor.setAlpha(0);

  const qreal startAngle = options.clockwise ? headAngle : tailAngle;
  const qreal endAngle = options.clockwise ? tailAngle : headAngle;
  const QColor &startColor = options.clockwise ? options.headColor : tailTipColor;
  const QColor &endColor = options.clockwise ? tailTipColor : options.headColor;

  const qreal spanDeg = normalizeAngle(endAngle - startAngle);
  const qreal spanFrac = qBound(qreal(0.01), spanDeg / qreal(360.0), qreal(0.94));
  // Keep round caps protruding slightly past the endpoints in their own colors.
  const qreal capMargin = qMin(qreal(0.04), (qreal(1.0) - spanFrac) * qreal(0.45));

  QConicalGradient gradient(center, startAngle);
  gradient.setColorAt(0.0, startColor);
  if (options.clockwise) {
    if (headStop > qreal(0.0) && headStop < qreal(1.0))
      gradient.setColorAt(spanFrac * headStop, options.bodyColor);
    if (fadeStart > headStop && fadeStart < qreal(1.0))
      gradient.setColorAt(spanFrac * fadeStart, options.bodyColor);
  } else {
    if (fadeStart > headStop && fadeStart < qreal(1.0))
      gradient.setColorAt(spanFrac * (qreal(1.0) - fadeStart), options.bodyColor);
    if (headStop > qreal(0.0) && headStop < qreal(1.0))
      gradient.setColorAt(spanFrac * (qreal(1.0) - headStop), options.bodyColor);
  }
  gradient.setColorAt(spanFrac, endColor);
  gradient.setColorAt(spanFrac + capMargin, endColor);
  gradient.setColorAt(qreal(1.0) - capMargin, startColor);
  gradient.setColorAt(1.0, startColor);

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  // Clip colored icons to their anti-aliased alpha silhouette so the stroke
  // never bleeds onto the taskbar; monochrome icons have transparent backgrounds
  // so they paint the chasing arc with normal SourceOver.
  painter.setCompositionMode(clipToAlpha ? QPainter::CompositionMode_SourceAtop
                                         : QPainter::CompositionMode_SourceOver);
  painter.strokePath(
      snakePath,
      QPen(QBrush(gradient), strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  painter.restore();
}

} // namespace

TrayIconController::TrayIconController(QWidget *menuParent, QAction *showWindowAction,
                                       QAction *addFeedAction, QAction *updateAllFeedsAction,
                                       QAction *markAllFeedsReadAction, QAction *optionsAction,
                                       QAction *exitAction, QObject *parent)
  : QObject(parent)
  , trayIcon_(new QSystemTrayIcon(QIcon(":/icons/application-256"), this))
  , trayMenu_(new QMenu(menuParent))
  , animationTimer_(new QTimer(this))
  , startDelayTimer_(new QTimer(this))
{
  trayIcon_->setToolTip(QGuiApplication::applicationDisplayName());

  trayMenu_->addAction(showWindowAction);
  trayMenu_->addAction(addFeedAction);
  trayMenu_->addAction(updateAllFeedsAction);
  trayMenu_->addAction(markAllFeedsReadAction);
  trayMenu_->addSeparator();
  trayMenu_->addAction(optionsAction);
  trayMenu_->addSeparator();
  trayMenu_->addAction(exitAction);
  trayIcon_->setContextMenu(trayMenu_);

  startDelayTimer_->setSingleShot(true);
  connect(startDelayTimer_, &QTimer::timeout, this, &TrayIconController::beginAnimation);
  connect(animationTimer_, &QTimer::timeout, this, &TrayIconController::advanceAnimation);

  rebuildBaseIcon();
}

QSystemTrayIcon *TrayIconController::systemTrayIcon() const
{
  return trayIcon_;
}

void TrayIconController::activateMenu()
{
  trayMenu_->activateWindow();
}

void TrayIconController::setToolTip(const QString &text)
{
  trayIcon_->setToolTip(text);
}

void TrayIconController::show()
{
  trayIcon_->show();
  syncAnimationState();
}

void TrayIconController::hide()
{
  stopAnimation();
  trayIcon_->hide();
}

void TrayIconController::showMessage(const QString &title, const QString &message)
{
  trayIcon_->showMessage(title, message);
}

void TrayIconController::showDefaultIcon()
{
  setBaseIconState(BaseIconMode::Default, 0);
}

void TrayIconController::showNewNewsIcon()
{
  setBaseIconState(BaseIconMode::NewNews, 0);
}

void TrayIconController::showCountIcon(int count)
{
  if (count <= 0) {
    showDefaultIcon();
    return;
  }
  setBaseIconState(BaseIconMode::Count, count);
}

void TrayIconController::setUpdating(bool updating)
{
  if (updating_ == updating) return;
  updating_ = updating;
  syncAnimationState();
}

void TrayIconController::setIconAppearance(bool monochrome, bool darkMode)
{
  if (monochrome_ == monochrome && darkMode_ == darkMode)
    return;

  monochrome_ = monochrome;
  darkMode_ = darkMode;
  rebuildBaseIcon();
  applyCurrentIcon();
}

TrayIconController::FetchIndicatorOptions TrayIconController::fetchIndicatorOptions() const
{
  return fetchOptions_;
}

void TrayIconController::setFetchIndicatorOptions(const FetchIndicatorOptions &options)
{
  if (fetchOptions_ == options) return;
  const bool wasAnimating = animating_;
  fetchOptions_ = options;
  animatedFrames_.clear();
  if (animating_) {
    const int frames = effectiveFrameCount();
    animationFrame_ %= frames;
    animationTimer_->setInterval(effectiveFrameIntervalMs());
  }
  syncAnimationState();
  if (wasAnimating && animating_) applyCurrentIcon();
}

void TrayIconController::setBaseIconState(BaseIconMode mode, int count)
{
  if (baseMode_ == mode && baseCount_ == count && !cachedBaseIcon_.isNull())
    return;

  baseMode_ = mode;
  baseCount_ = count;
  rebuildBaseIcon();
  applyCurrentIcon();
}

void TrayIconController::rebuildBaseIcon()
{
  scaledBasePixmaps_.clear();
  animatedFrames_.clear();

  if (monochrome_) {
    cachedBasePixmap_ = QPixmap();
    QIcon icon;
    const int sizeCount = static_cast<int>(sizeof(kTrayIconSizes) / sizeof(kTrayIconSizes[0]));
    scaledBasePixmaps_.reserve(sizeCount);
    auto renderForSize = [this](int size) {
      if (baseMode_ == BaseIconMode::Count)
        return renderMonochromeCountPixmap(size, baseCount_, darkMode_);
      return renderMonochromeRssPixmap(size, darkMode_, baseMode_ == BaseIconMode::NewNews);
    };
    for (int size : kTrayIconSizes) {
      const QPixmap pixmap = renderForSize(size);
      scaledBasePixmaps_.append(pixmap);
      icon.addPixmap(pixmap);
    }
    icon.addPixmap(renderForSize(128));
    cachedBaseIcon_ = icon;
    return;
  }

  switch (baseMode_) {
  case BaseIconMode::Default: {
    QPixmap base(QStringLiteral(":/icons/application-256"));
    if (darkMode_) base = darkenAppIconPixmap(base);
    cachedBasePixmap_ = base;
    cachedBaseIcon_ = darkMode_ ? QIcon(base) : QIcon(QStringLiteral(":/icons/application-256"));
    return;
  }

  case BaseIconMode::NewNews: {
    // Derive the notification state from the current application artwork.
    QPixmap icon(QStringLiteral(":/icons/application-256"));
    if (darkMode_) icon = darkenAppIconPixmap(icon);
    {
      QPainter painter(&icon);
      painter.setRenderHint(QPainter::Antialiasing);
      const qreal size = icon.width();
      painter.setPen(QPen(darkMode_ ? QColor("#E0E0E0") : QColor("#FFFFFF"), size / 64));
      painter.setBrush(QColor("#B84DDB"));
      painter.drawEllipse(QRectF(size / 64, size * 0.61,
                                 size * 0.375, size * 0.375));
    }
    cachedBasePixmap_ = icon;
    cachedBaseIcon_ = QIcon(icon);
    return;
  }

  case BaseIconMode::Count: {
    cachedBasePixmap_ = QPixmap();
    QIcon icon;
    const int sizeCount = static_cast<int>(sizeof(kTrayIconSizes) / sizeof(kTrayIconSizes[0]));
    scaledBasePixmaps_.reserve(sizeCount);
    for (int size : kTrayIconSizes) {
      const QPixmap pixmap = renderCountIconPixmap(size, baseCount_, darkMode_);
      scaledBasePixmaps_.append(pixmap);
      icon.addPixmap(pixmap);
    }
    icon.addPixmap(renderCountIconPixmap(128, baseCount_, darkMode_));
    cachedBaseIcon_ = icon;
    return;
  }
  }
}

void TrayIconController::ensureScaledBasePixmaps()
{
  if (!scaledBasePixmaps_.isEmpty() || cachedBasePixmap_.isNull()) return;

  const int sizeCount = static_cast<int>(sizeof(kTrayIconSizes) / sizeof(kTrayIconSizes[0]));
  scaledBasePixmaps_.reserve(sizeCount);
  for (int size : kTrayIconSizes) {
    scaledBasePixmaps_.append(
        cachedBasePixmap_.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation));
  }
}

void TrayIconController::applyCurrentIcon()
{
  if (!animating_) {
    trayIcon_->setIcon(cachedBaseIcon_);
    return;
  }

  const int frames = effectiveFrameCount();
  if (animatedFrames_.size() != frames)
    animatedFrames_ = QVector<QIcon>(frames);

  const int index = animationFrame_ % frames;
  if (animatedFrames_[index].isNull())
    animatedFrames_[index] = buildAnimatedFrameIcon(index);

  trayIcon_->setIcon(animatedFrames_[index]);
}

void TrayIconController::syncAnimationState()
{
  const bool shouldAnimate = updating_ && fetchOptions_.enabled && trayIcon_->isVisible();
  if (!shouldAnimate) {
    stopAnimation();
    return;
  }

  if (animating_) return;

  if (fetchOptions_.startDelayMs > 0) {
    if (!startDelayTimer_->isActive())
      startDelayTimer_->start(fetchOptions_.startDelayMs);
  } else {
    startDelayTimer_->stop();
    beginAnimation();
  }
}

void TrayIconController::beginAnimation()
{
  if (!updating_ || !fetchOptions_.enabled || !trayIcon_->isVisible()) return;
  if (animating_) return;

  animating_ = true;
  animationFrame_ = 0;
  applyCurrentIcon();
  animationTimer_->start(effectiveFrameIntervalMs());
}

void TrayIconController::stopAnimation()
{
  startDelayTimer_->stop();
  animationTimer_->stop();
  const bool wasAnimating = animating_;
  animating_ = false;
  animationFrame_ = 0;
  animatedFrames_.clear();
  if (wasAnimating)
    trayIcon_->setIcon(cachedBaseIcon_);
}

void TrayIconController::advanceAnimation()
{
  if (!animating_ || !trayIcon_->isVisible()) {
    stopAnimation();
    return;
  }

  animationFrame_ = (animationFrame_ + 1) % effectiveFrameCount();
  applyCurrentIcon();
}

QIcon TrayIconController::buildAnimatedFrameIcon(int frameIndex)
{
  ensureScaledBasePixmaps();
  if (scaledBasePixmaps_.isEmpty()) return cachedBaseIcon_;

  FetchIndicatorOptions effectiveOptions = fetchOptions_;
  if (monochrome_) {
    if (darkMode_) {
      effectiveOptions.headColor = QColor(Qt::white);
      effectiveOptions.bodyColor = QColor(210, 215, 220, 220);
    } else {
      effectiveOptions.headColor = QColor(25, 28, 32);
      effectiveOptions.bodyColor = QColor(70, 75, 82, 220);
    }
  }

  const int frames = effectiveFrameCount();
  QIcon frameIcon;
  int idx = 0;
  for (int size : kTrayIconSizes) {
    QPixmap pixmap = scaledBasePixmaps_[idx++];
    {
      QPainter painter(&pixmap);
      paintFetchSnake(painter, size, frameIndex, frames, effectiveOptions, !monochrome_);
    }
    frameIcon.addPixmap(pixmap);
  }
  return frameIcon;
}

int TrayIconController::effectiveFrameCount() const
{
  return qMax(4, fetchOptions_.frameCount);
}

int TrayIconController::effectiveFrameIntervalMs() const
{
  const int revolution = qMax(200, fetchOptions_.revolutionMs);
  return qMax(16, qRound(qreal(revolution) / qreal(effectiveFrameCount())));
}
