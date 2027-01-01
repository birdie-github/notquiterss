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
#ifndef ARTICLEVIEW_H
#define ARTICLEVIEW_H

#include <QTextBrowser>
#include <QHash>
#include <QMap>
#include <QImage>
#include <QIcon>
#include <QSet>
#include <QTextDocument>
#include <QVector>

class QNetworkReply;
class ArticleImages;
class ArticleDocument;
class LanczosScaler;
class SmoothImageHandler;
class QMovie;
class QPrinter;
class QTimer;

// A feed document viewer. All resources go through the article image policy;
// QTextBrowser's source loading, history and automatic navigation are disabled.
class ArticleView : public QTextBrowser {
  Q_OBJECT
public:
  explicit ArticleView(QWidget *parent = nullptr);
  void beginArticles();
  QString feedIconSource(const QPixmap &favicon);
  QString prepareArticle(const QString &html, const QUrl &base, const QString &prefix,
                         bool images, QSet<QUrl> *allowedUrls = nullptr);
  void allowImages(const QSet<QUrl> &urls);
  void setPreloadPages(int pages);
  void setArticleTitleWeight(int id, int weight) { titleWeights_.insert(id, weight); }
  void setTitleWeight(int weight) { titleWeight_ = weight; }
  void setArticleHtml(const QString &html, bool preservePosition = false);
  bool updateArticleReadState(int newsId, bool isNew, bool isRead);
  bool updateArticleStarState(int newsId, bool isStarred);
  void highlightText(const QString &text, bool reveal = false);
  qreal zoomFactor() const { return zoom_; }
  void setZoomFactor(qreal factor);
  bool canRetryImage(const QUrl &url) const;
  void retryImage(const QUrl &url);
  QUrl imageAt(const QPoint &pos) const;
  QByteArray imageData(const QUrl &url) const { return imageData_.value(url); }
  QImage image(const QUrl &url) const { return imagesCache_.value(url); }
  QString exportHtml(const QString &title) const;
  void disconnectObjects();

signals:
  void articleContentChanged();
  void linkClicked(const QUrl &url);
  void linkHovered(const QString &url);
  void showContextMenu(const QPoint &pos);
  void loadStarted();
  void loadFinished(bool ok);
  void loadProgress(int percent);

public slots:
  void print(QPrinter *printer);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
  void setSource(const QUrl &) override;
#else
  void setSource(const QUrl &);
#endif
  void setSource(const QUrl &, QTextDocument::ResourceType);

protected:
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  void doSetSource(const QUrl &, QTextDocument::ResourceType) override;
#endif
  QVariant loadResource(int type, const QUrl &url) override;
  bool viewportEvent(QEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void contextMenuEvent(QContextMenuEvent *event) override;
  void wheelEvent(QWheelEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void hideEvent(QHideEvent *event) override;
  void showEvent(QShowEvent *event) override;

private:
  friend class ArticleDocument;
  friend class SmoothImageHandler;
  struct Location { QString article; int offset = 0; int absolute = 0; };
  struct ViewState { Location top, position, anchor; int topOffset = 0; int horizontal = 0; };
  struct ImageSpan { int position = 0; int length = 0; QUrl url; };
  Location location(int position) const;
  int position(const Location &location) const;
  ViewState saveView() const;
  void restoreView(const ViewState &state);
  void scaleImageCursor(QTextCursor &cursor, const QTextCharFormat &format);
  void scaleDocument(bool scaleText = true);
  void schedulePreload();
  void preloadImages();
  struct Failure { QString reason; bool retry = false; };
  enum class Action { None, Open, Retry };
  struct FailureLinks { QRectF open, retry; };
  QFont failureFont() const;
  QSizeF failureSize(const Failure &failure, bool remote) const;
  void paintFailure(QPainter *painter, const QRectF &rect, int position, const QUrl &url);
  Action failureAction(const QPoint &pos, QUrl *target) const;
  Failure imageFailure(QNetworkReply *reply) const;
  void requestImage(const QUrl &url);
  QImage readImage(const QUrl &url, const QByteArray &bytes, QString *failure);
  void relayoutImage(const QUrl &url);
  void installImage(const QUrl &url, const QImage &image);
  void updateProgress();
  ArticleImages *images_;
  LanczosScaler *lanczos_ = nullptr;
  QTimer *preloadTimer_ = nullptr;
  QHash<QUrl, QImage> imagesCache_;
  QHash<QString, QIcon> feedIcons_;
  QHash<QUrl, QByteArray> imageData_;
  QHash<QUrl, QMovie *> movies_;
  QSet<QMovie *> pausedMovies_;
  QSet<QUrl> allowedImages_, pending_;
  QHash<QUrl, Failure> failed_;
  QHash<int, FailureLinks> failureLinks_;
  Action pressedAction_ = Action::None;
  QUrl pressedImage_;
  QMap<int, QString> articleAnchors_;
  QHash<QString, int> anchorPositions_;
  QVector<ImageSpan> imageSpans_;
  QString search_;
  QHash<int, int> titleWeights_;
  int titleWeight_ = QFont::Normal;
  qreal zoom_ = 1.0;
  int preloadPages_ = 0;
  int generation_ = 0;
  int requested_ = 0;
  int completed_ = 0;
  bool loading_ = false;
  bool scaling_ = false;
  bool animationsVisible_ = false;
};
#endif
