#ifndef TRAYICONCONTROLLER_H
#define TRAYICONCONTROLLER_H

#include <QColor>
#include <QIcon>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QVector>
#include <QtGlobal>

class QAction;
class QMenu;
class QSystemTrayIcon;
class QTimer;
class QWidget;

class TrayIconController : public QObject
{
  Q_OBJECT
public:
  enum class IconAppearance {
    ColorLight,
    ColorDark,
    MonochromeLight,
    MonochromeDark,
    MonochromeTransparent,
    Classic
  };

  struct FetchIndicatorOptions {
    bool enabled = true;
    QColor headColor = QColor(Qt::white);
    QColor bodyColor = QColor(QStringLiteral("#34ebe8"));
    qreal lengthFraction = 0.65;
    qreal headFraction = 0.14;
    qreal tailFadeFraction = 0.64;
    qreal strokeWidthPx = 2.0;
    int revolutionMs = 4000;
    int frameCount = 32;
    bool clockwise = true;
    int startDelayMs = 0;

    bool operator==(const FetchIndicatorOptions &other) const
    {
      return enabled == other.enabled &&
             headColor == other.headColor &&
             bodyColor == other.bodyColor &&
             qFuzzyCompare(lengthFraction + 1.0, other.lengthFraction + 1.0) &&
             qFuzzyCompare(headFraction + 1.0, other.headFraction + 1.0) &&
             qFuzzyCompare(tailFadeFraction + 1.0, other.tailFadeFraction + 1.0) &&
             qFuzzyCompare(strokeWidthPx + 1.0, other.strokeWidthPx + 1.0) &&
             revolutionMs == other.revolutionMs &&
             frameCount == other.frameCount &&
             clockwise == other.clockwise &&
             startDelayMs == other.startDelayMs;
    }

    bool operator!=(const FetchIndicatorOptions &other) const
    {
      return !(*this == other);
    }
  };

  TrayIconController(QWidget *menuParent, QAction *showWindowAction,
                     QAction *addFeedAction, QAction *updateAllFeedsAction,
                     QAction *markAllFeedsReadAction, QAction *optionsAction,
                     QAction *exitAction, QObject *parent = nullptr);

  QSystemTrayIcon *systemTrayIcon() const;
  void activateMenu();
  void setToolTip(const QString &text);
  void show();
  void hide();
  void showMessage(const QString &title, const QString &message);
  void showDefaultIcon();
  void showNewNewsIcon();
  void showCountIcon(int count);

  void setUpdating(bool updating);
  void setIconAppearance(IconAppearance appearance);
  FetchIndicatorOptions fetchIndicatorOptions() const;
  void setFetchIndicatorOptions(const FetchIndicatorOptions &options);

private:
  enum class BaseIconMode {
    Default,
    NewNews,
    Count
  };

  void setBaseIconState(BaseIconMode mode, int count);
  void rebuildBaseIcon();
  void ensureScaledBasePixmaps();
  void applyCurrentIcon();
  void syncAnimationState();
  void beginAnimation();
  void stopAnimation();
  void advanceAnimation();
  QIcon buildAnimatedFrameIcon(int frameIndex);
  int effectiveFrameCount() const;
  int effectiveFrameIntervalMs() const;

  QSystemTrayIcon *trayIcon_;
  QMenu *trayMenu_;
  QTimer *animationTimer_;
  QTimer *startDelayTimer_;
  FetchIndicatorOptions fetchOptions_;
  BaseIconMode baseMode_ = BaseIconMode::Default;
  int baseCount_ = 0;
  IconAppearance appearance_ = IconAppearance::ColorLight;
  bool updating_ = false;
  bool animating_ = false;
  int animationFrame_ = 0;
  QPixmap cachedBasePixmap_;
  QIcon cachedBaseIcon_;
  QVector<QPixmap> scaledBasePixmaps_;
  QVector<QIcon> animatedFrames_;
};

#endif // TRAYICONCONTROLLER_H
