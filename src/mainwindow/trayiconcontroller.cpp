#include "trayiconcontroller.h"

#include <QAction>
#include <QBrush>
#include <QColor>
#include <QConicalGradient>
#include <QFont>
#include <QGuiApplication>
#include <QIcon>
#include <QLinearGradient>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QtGlobal>
#include <QtMath>

#include <cmath>

namespace {

constexpr int kTrayIconSizes[] = {16, 22, 24, 32, 48, 64};
constexpr qreal kReferenceTraySize = 24.0;
constexpr int kSnakePathSegments = 48;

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

void paintFetchSnake(QPainter &painter, int size, bool countShape,
                     int frameIndex, int frameCount,
                     const TrayIconController::FetchIndicatorOptions &options)
{
  const qreal length = qBound(qreal(0.05), options.lengthFraction, qreal(0.90));
  const qreal scaledWidth = options.strokeWidthPx * (qreal(size) / kReferenceTraySize);
  const qreal strokeWidth = qBound(qreal(1.0), scaledWidth, qreal(size) * qreal(0.25));

  // Hug the green outer silhouette of either application-256 (~2% transparent
  // padding, ~19.5% corner radius) or showCountIcon() (0% padding, 20/128 radius).
  const qreal artworkMargin = countShape ? qreal(0.0) : qreal(size) * qreal(0.02);
  const qreal inset = qMax(artworkMargin, strokeWidth * qreal(0.5));
  const QRectF borderRect(inset, inset, qreal(size) - inset * qreal(2.0), qreal(size) - inset * qreal(2.0));
  if (borderRect.width() <= qreal(0.0) || borderRect.height() <= qreal(0.0)) return;

  const qreal baseRadius = countShape ? qreal(size) * qreal(20.0 / 128.0) : qreal(size) * qreal(0.195);
  const qreal cornerRadius = qMax(qreal(0.0), baseRadius - (inset - artworkMargin));
  const QPainterPath perimeter = buildClockwiseRoundedRectPath(borderRect, cornerRadius);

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

  const QPointF center = borderRect.center();
  const qreal headAngle = normalizeAngle(
      qRadiansToDegrees(std::atan2(center.y() - headPoint.y(), headPoint.x() - center.x())));
  const qreal tailAngle = normalizeAngle(
      qRadiansToDegrees(std::atan2(center.y() - tailPoint.y(), tailPoint.x() - center.x())));

  // QConicalGradient sweeps counter-clockwise from its start angle.
  const qreal fadeFraction = qBound(qreal(0.0), options.tailFadeFraction, qreal(1.0));
  QColor tailTipColor = options.tailColor;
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
  if (fadeFraction > qreal(0.0) && fadeFraction < qreal(1.0)) {
    const qreal midFrac = options.clockwise
        ? spanFrac * (qreal(1.0) - fadeFraction)
        : spanFrac * fadeFraction;
    gradient.setColorAt(midFrac, options.tailColor);
  }
  gradient.setColorAt(spanFrac, endColor);
  gradient.setColorAt(spanFrac + capMargin, endColor);
  gradient.setColorAt(qreal(1.0) - capMargin, startColor);
  gradient.setColorAt(1.0, startColor);

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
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

  switch (baseMode_) {
  case BaseIconMode::Default:
    cachedBasePixmap_ = QPixmap(QStringLiteral(":/icons/application-256"));
    cachedBaseIcon_ = QIcon(QStringLiteral(":/icons/application-256"));
    return;

  case BaseIconMode::NewNews: {
    // Derive the notification state from the current application artwork.
    QPixmap icon(QStringLiteral(":/icons/application-256"));
    {
      QPainter painter(&icon);
      painter.setRenderHint(QPainter::Antialiasing);
      const qreal size = icon.width();
      painter.setPen(QPen(QColor("#FFFFFF"), size / 64));
      painter.setBrush(QColor("#B84DDB"));
      painter.drawEllipse(QRectF(size / 64, size * 0.61,
                                 size * 0.375, size * 0.375));
    }
    cachedBasePixmap_ = icon;
    cachedBaseIcon_ = QIcon(icon);
    return;
  }

  case BaseIconMode::Count: {
    QString countText;
    QFont font("Consolas");
    if (baseCount_ > 99) {
      font.setBold(false);
      if (baseCount_ < 1000) {
        font.setPixelSize(60);
        countText = QString::number(baseCount_);
      } else {
        font.setPixelSize(86);
        countText = "#";
      }
    } else {
      font.setBold(true);
      font.setPixelSize(90);
      countText = QString::number(baseCount_);
    }

    QPixmap icon(128, 128);
    icon.fill(Qt::transparent);
    {
      QPainter painter(&icon);
      painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
      painter.setRenderHint(QPainter::TextAntialiasing, true);
      const QRect rectangle(0, 0, 128, 128);
      QLinearGradient gradient(rectangle.bottomLeft(), rectangle.topLeft());
      const QColor color("#117C04");
      gradient.setColorAt(0, color.lighter());
      gradient.setColorAt(0.5, color);
      gradient.setColorAt(1, color.lighter());
      painter.setBrush(gradient);
      painter.drawRoundedRect(rectangle, 20, 20);
      painter.setFont(font);
      painter.setPen("#FFFFFF");
      painter.drawText(rectangle, Qt::AlignVCenter | Qt::AlignHCenter, countText);
    }
    cachedBasePixmap_ = icon;
    cachedBaseIcon_ = QIcon(icon);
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

  const int frames = effectiveFrameCount();
  const bool countShape = (baseMode_ == BaseIconMode::Count);
  QIcon frameIcon;
  int idx = 0;
  for (int size : kTrayIconSizes) {
    QPixmap pixmap = scaledBasePixmaps_[idx++];
    {
      QPainter painter(&pixmap);
      paintFetchSnake(painter, size, countShape, frameIndex, frames, fetchOptions_);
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
