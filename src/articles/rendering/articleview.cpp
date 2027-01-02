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
#include "articleview.h"
#include "widgets/appicon.h"
#include "articlecontent.h"
#include "articleimages.h"
#include "lanczosscaler.h"
#include "preferences/settings.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QContextMenuEvent>
#include <QHideEvent>
#include <QHelpEvent>
#include <QToolTip>
#include <QImageReader>
#include <QMouseEvent>
#include <QMovie>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPointer>
#include <QPrinter>
#include <QScrollBar>
#include <QScopedPointer>
#include <QShowEvent>
#include <QTextBlock>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QTextObjectInterface>
#include <QTimer>
#include <QWheelEvent>

namespace {
const int OriginalFontSize = QTextFormat::UserProperty + 1;
const int OriginalImageWidth = QTextFormat::UserProperty + 2;
const int OriginalImageHeight = QTextFormat::UserProperty + 3;

bool tinyImage(const QTextFormat &format) {
  const qreal w = format.doubleProperty(OriginalImageWidth);
  const qreal h = format.doubleProperty(OriginalImageHeight);
  return (w > 0 && w <= 32) || (h > 0 && h <= 32);
}
// Keep the fallback intrinsic size for layout. Paint status at the destination
// so an explicit HTML width and height never stretch a small raster icon.
const QImage &placeholder() {
  static const QImage blank = [] {
    QImage image(16, 16, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    return image;
  }();
  return blank;
}

void drawImageFailure(QPainter *painter, const QRectF &rect, QColor color) {
  const qreal side = qMin(qreal(20), qMin(rect.width(), rect.height()));
  if (side < 8) return;
  QRectF box(0, 0, side - 2, side - 2);
  box.moveCenter(rect.center());
  color.setAlphaF(0.55);
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing);
  painter->setPen(QPen(color, 1.5));
  painter->setBrush(Qt::NoBrush);
  painter->drawRoundedRect(box, 2, 2);
  painter->drawLine(box.bottomLeft() + QPointF(1, -1), box.topRight() + QPointF(-1, 1));
  painter->restore();
}
}

class SmoothImageHandler : public QObject, public QTextObjectInterface {
  Q_OBJECT
  Q_INTERFACES(QTextObjectInterface)
public:
  explicit SmoothImageHandler(ArticleView *view, QTextObjectInterface *base, QObject *parent)
    : QObject(parent), view_(view), base_(base) {}
  QSizeF intrinsicSize(QTextDocument *doc, int posInDocument, const QTextFormat &format) override {
    return base_->intrinsicSize(doc, posInDocument, format);
  }
  void drawObject(QPainter *painter, const QRectF &rect, QTextDocument *doc,
                  int posInDocument, const QTextFormat &format) override {
    // QTextDocument caches images by URL across zoom and screen changes.
    // Keep the scalable icon and draw it at the current destination instead.
    const QString name = format.toImageFormat().name();
    if (name.startsWith(QLatin1String("qrc:/icons/"))) {
      auto it = icons_.find(name);
      if (it == icons_.end())
        it = icons_.insert(name, AppIcon::icon(name.mid(3)));
      if (!it.value().isNull()) {
        it.value().paint(painter, rect.toRect());
        return;
      }
    }
    if (!view_->feedIcons_.isEmpty() && name.startsWith(QLatin1String("data:image/png;base64,"))) {
      const auto icon = view_->feedIcons_.constFind(name);
      if (icon != view_->feedIcons_.cend()) {
        icon.value().paint(painter, rect.toRect());
        return;
      }
    }
    const QUrl url(name);
    const bool prev = painter->testRenderHint(QPainter::SmoothPixmapTransform);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (view_->lanczos_ && AppSettings::highQualityImageScaling.get() &&
        painter->device() == view_->viewport()) {
      if (!view_->movies_.contains(url)) {
        const QImage src = view_->imagesCache_.value(url);
        if (!src.isNull()) {
          const qreal dpr = painter->device()->devicePixelRatioF();
          const QSize targetSize(qMax(1, qRound(rect.width() * dpr)),
                                 qMax(1, qRound(rect.height() * dpr)));
          if (src.size() != targetSize) {
            QPixmap scaled;
            if (view_->lanczos_->lookupOrSchedule(url, src, targetSize, dpr, &scaled)) {
              painter->drawPixmap(rect, scaled, scaled.rect());
              painter->setRenderHint(QPainter::SmoothPixmapTransform, prev);
              return;
            }
          }
        }
      }
    }
    // For images with explicit dimensions, drawing can be the first resource
    // lookup. Let Qt trigger loadResource() before checking the resulting state.
    base_->drawObject(painter, rect, doc, posInDocument, format);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, prev);
    if (view_->pending_.contains(url)) {
      QColor tint = view_->palette().color(QPalette::Text);
      tint.setAlphaF(0.05);
      painter->fillRect(rect, tint);
    } else if (view_->failed_.contains(url)) {
      if (tinyImage(format))
        drawImageFailure(painter, rect, view_->palette().color(QPalette::Text));
      else
        view_->paintFailure(painter, rect, posInDocument, url);
    }
  }
private:
  ArticleView *view_;
  QTextObjectInterface *base_;
  QHash<QString, QIcon> icons_;
};

class ArticleDocument : public QTextDocument {
public:
  explicit ArticleDocument(ArticleView *view) : QTextDocument(view), view_(view) {
    if (QTextObjectInterface *base = documentLayout()->handlerForObject(QTextFormat::ImageObject))
      documentLayout()->registerHandler(QTextFormat::ImageObject, new SmoothImageHandler(view, base, this));
  }
protected:
  QVariant loadResource(int type, const QUrl &name) override {
    // Never fall back to QTextDocument's local-file resource loader.
    return view_->loadResource(type, name);
  }
private:
  ArticleView *view_;
};

ArticleView::ArticleView(QWidget *parent)
  : QTextBrowser(parent)
  , images_(new ArticleImages(this))
  , lanczos_(new LanczosScaler(this))
  , preloadTimer_(new QTimer(this))
{
  setReadOnly(true);
  setOpenLinks(false);
  setOpenExternalLinks(false);
  setAcceptDrops(false);
  setUndoRedoEnabled(false);
  setDocument(new ArticleDocument(this));
  preloadTimer_->setSingleShot(true);
  preloadTimer_->setInterval(50);
  connect(preloadTimer_, &QTimer::timeout, this, &ArticleView::preloadImages);
  connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &ArticleView::schedulePreload);
  connect(this, &QTextBrowser::anchorClicked, this, &ArticleView::linkClicked);
  connect(this, QOverload<const QUrl &>::of(&QTextBrowser::highlighted), this,
          [this](const QUrl &url) { emit linkHovered(url.toString()); });
}

void ArticleView::disconnectObjects() {
  ++generation_;
  preloadTimer_->stop();
  lanczos_->reset();
  images_->reset();
  for (QMovie *movie : movies_) movie->stop();
  pausedMovies_.clear();
  disconnect(this);
}

void ArticleView::beginArticles() {
  ++generation_;
  titleWeights_.clear();
  preloadTimer_->stop();
  lanczos_->reset();
  images_->reset();
  allowedImages_.clear();
  feedIcons_.clear();
  pending_.clear();
  failed_.clear();
  pressedAction_ = Action::None;
  requested_ = completed_ = 0;
  if (loading_) {
    loading_ = false;
    emit loadFinished(false);
  }
}

QString ArticleView::feedIconSource(const QPixmap &favicon) {
  // Keep a portable PNG for HTML export, but paint the original at the
  // current screen scale and article zoom, just like a feed list decoration.
  if (!favicon.isNull()) {
    QPixmap embedded = favicon;
    if (embedded.width() > 32 || embedded.height() > 32)
      embedded = embedded.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QBuffer png;
    if (png.open(QIODevice::WriteOnly) && embedded.save(&png, "PNG")) {
      const QString source = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.data().toBase64());
      feedIcons_.insert(source, AppIcon::feedPixmap(favicon));
      return source;
    }
  }
  return QStringLiteral("qrc:/icons/feed-default");
}

QString ArticleView::prepareArticle(const QString &html, const QUrl &base, const QString &prefix,
                                    bool enabled, QSet<QUrl> *allowedUrls) {
  QSet<QUrl> urls;
  const QString result = ArticleContent::sanitize(html, base, prefix, enabled, &urls);
  allowImages(urls);
  if (allowedUrls) *allowedUrls = urls;
  ArticleImages::trace(QString("article %1 images-enabled=%2 allowed-images=%3")
                       .arg(prefix).arg(enabled).arg(urls.size()));
  return result;
}

void ArticleView::allowImages(const QSet<QUrl> &urls) {
  if (urls.isEmpty()) return;
  allowedImages_ += urls;
  images_->allow(urls);
}

void ArticleView::setPreloadPages(int pages) {
  const int clamped = qBound(0, pages, 10);
  if (preloadPages_ == clamped) return;
  preloadPages_ = clamped;
  schedulePreload();
}

void ArticleView::setArticleHtml(const QString &html, bool preservePosition) {
  const ViewState state = saveView();
  // Replacing the document is synchronous, including clearing an empty feed.
  // requestImage() starts progress only when resources actually need loading.
  QPointer<QTextDocument> old = document();
  ArticleDocument *doc = new ArticleDocument(this);
  doc->setDefaultFont(font());
  // QTextDocument has its own outer margin; the article HTML already controls
  // spacing.  Keep it at zero so body { margin: 0 } behaves like the old
  // WebKit view instead of adding a second inset around every article.
  doc->setDocumentMargin(0);
  failureLinks_.clear();
  pressedAction_ = Action::None;
  imageSpans_.clear(); // Installing the new document can trigger a resize.
  setDocument(doc);
  if (old) old->deleteLater();
  doc->setHtml(html);
  clearHistory();
  // Keep cached resources for surviving articles, but release departed articles.
  QSet<QUrl> used;
  articleAnchors_.clear();
  anchorPositions_.clear();
  for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
    for (auto it = block.begin(); !it.atEnd(); ++it) {
      const QTextFragment fragment = it.fragment();
      const QTextCharFormat format = fragment.charFormat();
      for (const QString &name : format.anchorNames()) {
        if (name.startsWith("article-")) {
          articleAnchors_.insert(fragment.position(), name);
          anchorPositions_.insert(name, fragment.position());
        }
      }
      if (format.isImageFormat()) {
        const QUrl url(format.toImageFormat().name());
        used.insert(url);
        imageSpans_.append({fragment.position(), fragment.length(), url});
      }
    }
  }
  for (auto it = imagesCache_.begin(); it != imagesCache_.end();) {
    if (!used.contains(it.key())) {
      if (QMovie *movie = movies_.take(it.key())) {
        pausedMovies_.remove(movie);
        movie->stop();
        movie->deleteLater();
      }
      lanczos_->invalidateUrl(it.key());
      imageData_.remove(it.key());
      it = imagesCache_.erase(it);
    } else ++it;
  }
  scaleDocument(!qFuzzyCompare(zoom_, 1.0));
  highlightText(search_);
  if (preservePosition) restoreView(state);
  else { moveCursor(QTextCursor::Start); verticalScrollBar()->setValue(0); }
  schedulePreload();
  updateProgress();
  // Notify after replacement is complete. Connections to the old document
  // cannot observe subsequent article replacements or empty-feed clears.
  emit articleContentChanged();
}

bool ArticleView::updateArticleReadState(int newsId, bool isNew, bool isRead) {
  const QString anchor = QStringLiteral("article-%1").arg(newsId);
  const auto anchorIt = anchorPositions_.constFind(anchor);
  if (anchorIt == anchorPositions_.cend())
    return false;

  const int startPos = anchorIt.value();
  const auto nextIt = articleAnchors_.upperBound(startPos);
  const int endPos = (nextIt != articleAnchors_.cend())
      ? nextIt.key() : document()->characterCount();

  const QString readHref = ArticleLinks::href(ArticleLinks::Action::Read, newsId);
  const QString iconUrl = isNew
      ? QStringLiteral("qrc:/icons/article-new")
      : (!isRead ? QStringLiteral("qrc:/icons/article-unread")
                 : QStringLiteral("qrc:/icons/article-read"));
  const int targetWeight = (isNew || !isRead) ? QFont::Bold : titleWeights_.value(newsId, titleWeight_);

  for (QTextBlock block = document()->findBlock(startPos);
       block.isValid() && block.position() < endPos;
       block = block.next()) {
    int readIconPos = -1;
    int readIconLen = 0;
    QTextImageFormat readIconFormat;
    QVector<ImageSpan> titleSpans;

    for (auto it = block.begin(); !it.atEnd(); ++it) {
      const QTextFragment fragment = it.fragment();
      const QTextCharFormat format = fragment.charFormat();
      if (format.isImageFormat()) {
        if (format.anchorHref() == readHref) {
          readIconPos = fragment.position();
          readIconLen = fragment.length();
          readIconFormat = format.toImageFormat();
        }
      } else if (format.isAnchor() &&
                 !ArticleLinks::isAction(QUrl(format.anchorHref()))) {
        titleSpans.append({fragment.position(), fragment.length(), QUrl()});
      }
    }

    if (readIconPos >= 0) {
      const QUrl resourceUrl(iconUrl);
      document()->addResource(QTextDocument::ImageResource, resourceUrl,
                              loadResource(QTextDocument::ImageResource, resourceUrl));
      QTextCursor edit(document());
      edit.beginEditBlock();
      if (readIconFormat.name() != iconUrl) {
        readIconFormat.setName(iconUrl);
        QTextCursor cursor(document());
        cursor.setPosition(readIconPos);
        cursor.setPosition(readIconPos + readIconLen, QTextCursor::KeepAnchor);
        cursor.setCharFormat(readIconFormat);
      }
      for (const ImageSpan &span : std::as_const(titleSpans)) {
        QTextCursor cursor(document());
        cursor.setPosition(span.position);
        cursor.setPosition(span.position + span.length, QTextCursor::KeepAnchor);
        QTextCharFormat fmt = cursor.charFormat();
        if (fmt.fontWeight() != targetWeight) {
          fmt.setFontWeight(targetWeight);
          cursor.setCharFormat(fmt);
        }
      }
      edit.endEditBlock();
      document()->markContentsDirty(block.position(), block.length());
      viewport()->update();
      return true;
    }
  }
  return false;
}

bool ArticleView::updateArticleStarState(int newsId, bool isStarred) {
  const QString anchor = QStringLiteral("article-%1").arg(newsId);
  const auto anchorIt = anchorPositions_.constFind(anchor);
  if (anchorIt == anchorPositions_.cend())
    return false;

  const int startPos = anchorIt.value();
  const auto nextIt = articleAnchors_.upperBound(startPos);
  const int endPos = (nextIt != articleAnchors_.cend())
      ? nextIt.key() : document()->characterCount();

  const QString starHref = ArticleLinks::href(ArticleLinks::Action::Star, newsId);
  const QString iconUrl = isStarred
      ? QStringLiteral("qrc:/icons/article-starred")
      : QStringLiteral("qrc:/icons/article-unstarred");

  for (QTextBlock block = document()->findBlock(startPos);
       block.isValid() && block.position() < endPos;
       block = block.next()) {
    for (auto it = block.begin(); !it.atEnd(); ++it) {
      const QTextFragment fragment = it.fragment();
      const QTextCharFormat format = fragment.charFormat();
      if (format.isImageFormat() && format.anchorHref() == starHref) {
        QTextImageFormat starFormat = format.toImageFormat();
        if (starFormat.name() != iconUrl) {
          const QUrl resourceUrl(iconUrl);
          document()->addResource(QTextDocument::ImageResource, resourceUrl,
                                  loadResource(QTextDocument::ImageResource, resourceUrl));
          starFormat.setName(iconUrl);
          QTextCursor cursor(document());
          cursor.setPosition(fragment.position());
          cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
          cursor.setCharFormat(starFormat);
          document()->markContentsDirty(block.position(), block.length());
          viewport()->update();
        }
        return true;
      }
    }
  }
  return false;
}

QVariant ArticleView::loadResource(int type, const QUrl &url) {
  if (type != QTextDocument::ImageResource) return QByteArray();
  const bool icon = url.scheme() == "qrc" && url.path().startsWith("/icons/");
  const bool inlineImage = ArticleContent::isInlineImage(url);
  const bool allowed = icon || inlineImage ||
      (allowedImages_.contains(url) && ArticleContent::isRemoteImage(url));
  if (!allowed) return placeholder();
  if (imagesCache_.contains(url)) return imagesCache_.value(url);
  if (failed_.contains(url)) return placeholder();
  if (icon) {
    const QIcon artwork = AppIcon::icon(QLatin1Char(':') + url.path());
    const QImage image = AppIcon::pixmap(artwork, QSize(16, 16), devicePixelRatioF()).toImage();
    if (!image.isNull()) {
      imagesCache_.insert(url, image);
      return image;
    }
  }
  if (inlineImage) {
    // Use the representation already checked by isInlineImage(), which
    // allows whitespace in the base64 payload.
    const QString text = url.toString();
    const auto comma = text.indexOf(QLatin1Char(','));
    const QByteArray bytes = QByteArray::fromBase64(text.mid(comma + 1).toLatin1());
    QString failure;
    const QImage image = readImage(url, bytes, &failure);
    if (!image.isNull()) {
      imagesCache_.insert(url, image);
      return image;
    }
    failed_.insert(url, {failure, false});
    // Resource lookup can happen during layout. Defer changing the document.
    QTimer::singleShot(0, this, [this, url, generation = generation_]() {
      if (generation == generation_ && failed_.contains(url)) relayoutImage(url);
    });
    return placeholder();
  }
  if (!pending_.contains(url)) {
    pending_.insert(url);
    ++requested_;
    const int generation = generation_;
    QTimer::singleShot(0, this, [this, url, generation]() {
      if (generation == generation_) requestImage(url);
    });
  }
  return placeholder();
}

void ArticleView::schedulePreload() {
  if (preloadPages_ <= 0 || imageSpans_.isEmpty() || allowedImages_.isEmpty()) return;
  if (!preloadTimer_->isActive())
    preloadTimer_->start();
}

void ArticleView::preloadImages() {
  if (preloadPages_ <= 0 || imageSpans_.isEmpty() || allowedImages_.isEmpty()) return;
  const int vpHeight = viewport()->height();
  if (vpHeight <= 0) return;

  const int startPos = cursorForPosition(QPoint(1, 1)).position();
  const int maxViewportY = vpHeight * (1 + preloadPages_);
  for (const ImageSpan &span : std::as_const(imageSpans_)) {
    if (span.position + span.length < startPos) continue;
    const QUrl &url = span.url;
    if (imagesCache_.contains(url) || pending_.contains(url) || failed_.contains(url))
      continue;
    if (!allowedImages_.contains(url) || !ArticleContent::isRemoteImage(url))
      continue;
    QTextCursor cursor(document());
    cursor.setPosition(span.position);
    if (cursorRect(cursor).top() > maxViewportY)
      break;
    pending_.insert(url);
    ++requested_;
    requestImage(url);
  }
}

ArticleView::Failure ArticleView::imageFailure(QNetworkReply *reply) const {
  const QString policy = reply->attribute(QNetworkRequest::User).toString();
  if (!policy.isEmpty()) return {policy, false};
  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (status == 403) return {tr("Access denied (HTTP 403)"), false};
  if (status == 404) return {tr("Image not found (HTTP 404)"), false};
  if (status >= 400)
    return {tr("Image download failed (HTTP %1)").arg(status), status == 408 || status == 429 || status >= 500};
  switch (reply->error()) {
  case QNetworkReply::TimeoutError: return {tr("Image download timed out"), true};
  case QNetworkReply::SslHandshakeFailedError: return {tr("Unable to establish a secure connection"), false};
  case QNetworkReply::ContentAccessDenied: return {tr("Image blocked"), false};
  default: return {tr("Image download failed"), true};
  }
}

bool ArticleView::canRetryImage(const QUrl &url) const {
  return failed_.value(url).retry && allowedImages_.contains(url) && ArticleContent::isRemoteImage(url);
}

void ArticleView::retryImage(const QUrl &url) {
  if (!canRetryImage(url)) return;
  failed_.remove(url);
  pending_.insert(url);
  ++requested_;
  relayoutImage(url);
  requestImage(url);
}

void ArticleView::requestImage(const QUrl &url) {
  if (!loading_) { loading_ = true; emit loadStarted(); }
  const int generation = generation_;
  QNetworkReply *reply = images_->get(QNetworkRequest(url));
  connect(reply, &QNetworkReply::finished, this, [this, url, reply, generation]() {
    reply->deleteLater();
    if (generation != generation_) return;
    pending_.remove(url);
    ++completed_;
    const QByteArray bytes = reply->readAll();
    QString failure;
    const QImage image = reply->error() == QNetworkReply::NoError ? readImage(url, bytes, &failure) : QImage();
    if (image.isNull()) {
      failed_.insert(url, failure.isEmpty() ? imageFailure(reply) : Failure{failure, false});
      relayoutImage(url);
      ArticleImages::trace("article image unavailable " + ArticleImages::describeUrl(url) +
                           " " + failed_.value(url).reason);
    } else {
      installImage(url, image);
    }
    updateProgress();
  });
}

QImage ArticleView::readImage(const QUrl &url, const QByteArray &bytes, QString *failure) {
  QBuffer input;
  input.setData(bytes);
  input.open(QIODevice::ReadOnly);
  QImageReader reader(&input);
  // The network reply has already validated downloaded image headers.
  if (url.scheme() == QLatin1String("data") && ArticleImages::validatedFormat(reader, url, failure).isEmpty())
    return {};

  const bool animated = reader.supportsAnimation() && reader.imageCount() > 1;
  const QImage image = reader.read();
  if (image.isNull()) { *failure = tr("Unable to decode image"); return image; }

  // Keep the original file for Save Image As, including all animation frames.
  imageData_.insert(url, bytes);
  if (!animated) return image;

  QMovie *movie = new QMovie(this);
  QBuffer *buffer = new QBuffer(movie);
  buffer->setData(bytes);
  buffer->open(QIODevice::ReadOnly);
  movie->setDevice(buffer);
  movie->setCacheMode(QMovie::CacheNone);
  movies_.insert(url, movie);
  movie->start();
  if (!animationsVisible_ && movie->state() == QMovie::Running) {
    movie->setPaused(true);
    pausedMovies_.insert(movie);
  }
  // start() emits frameChanged synchronously. The caller installs the first
  // frame, so connect afterward to avoid relayout inside loadResource().
  connect(movie, &QMovie::frameChanged, this, [this, url, movie](int) {
    if (movies_.value(url) == movie) installImage(url, movie->currentImage());
  });
  return image;
}

void ArticleView::installImage(const QUrl &url, const QImage &image) {
  if (image.isNull()) return;
  const bool changedSize = !imagesCache_.contains(url) || imagesCache_.value(url).size() != image.size();
  imagesCache_.insert(url, image);
  document()->addResource(QTextDocument::ImageResource, url, image);
  if (changedSize) relayoutImage(url);
  else viewport()->update();
}

void ArticleView::relayoutImage(const QUrl &url) {
  bool preserveView = false;
  const int topPos = cursorForPosition(QPoint(1, 1)).position();
  for (const ImageSpan &span : std::as_const(imageSpans_)) {
    if (span.url == url && span.position <= topPos) {
      preserveView = true;
      break;
    }
  }
  const ViewState state = preserveView ? saveView() : ViewState();
  QTextCursor edit(document());
  edit.beginEditBlock();
  for (const ImageSpan &span : std::as_const(imageSpans_)) {
    if (span.url != url) continue;
    failureLinks_.remove(span.position);
    QTextCursor cursor(document());
    cursor.setPosition(span.position);
    cursor.setPosition(span.position + span.length, QTextCursor::KeepAnchor);
    const QTextCharFormat format = cursor.charFormat();
    if (format.isImageFormat())
      scaleImageCursor(cursor, format);
  }
  edit.endEditBlock();
  for (const ImageSpan &span : std::as_const(imageSpans_)) {
    if (span.url == url)
      document()->markContentsDirty(span.position, span.length);
  }
  if (preserveView)
    restoreView(state);
  viewport()->update();
}

void ArticleView::updateProgress() {
  emit loadProgress(requested_ ? completed_ * 100 / requested_ : 100);
  if (pending_.isEmpty() && loading_) {
    loading_ = false;
    emit loadFinished(failed_.isEmpty());
    schedulePreload();
  }
}

ArticleView::Location ArticleView::location(int pos) const {
  Location result;
  result.absolute = result.offset = pos;
  auto it = articleAnchors_.upperBound(pos);
  if (it != articleAnchors_.constBegin()) {
    --it;
    result.article = it.value();
    result.offset = pos - it.key();
  }
  return result;
}
int ArticleView::position(const Location &loc) const {
  const int value = anchorPositions_.contains(loc.article) ?
      anchorPositions_.value(loc.article) + loc.offset : loc.absolute;
  return qBound(0, value, document()->characterCount() - 1);
}
ArticleView::ViewState ArticleView::saveView() const {
  ViewState state;
  const QTextCursor top = cursorForPosition(QPoint(1, 1));
  state.top = location(top.position());
  state.topOffset = cursorRect(top).top();
  state.position = location(textCursor().position());
  state.anchor = location(textCursor().anchor());
  state.horizontal = horizontalScrollBar()->value();
  return state;
}
void ArticleView::restoreView(const ViewState &state) {
  QTextCursor selection(document());
  selection.setPosition(position(state.anchor));
  selection.setPosition(position(state.position), QTextCursor::KeepAnchor);
  setTextCursor(selection);
  QTextCursor top(document()); top.setPosition(position(state.top));
  verticalScrollBar()->setValue(verticalScrollBar()->value() + cursorRect(top).top() - state.topOffset);
  horizontalScrollBar()->setValue(state.horizontal);
}

QFont ArticleView::failureFont() const {
  QFont result = document()->defaultFont();
  if (result.pointSizeF() > 0) result.setPointSizeF(result.pointSizeF() * zoom_);
  else if (result.pixelSize() > 0) result.setPixelSize(qMax(1, qRound(result.pixelSize() * zoom_)));
  return result;
}

QSizeF ArticleView::failureSize(const Failure &failure, bool remote) const {
  const QFontMetrics metrics(failureFont());
  const int width = qBound(32, viewport()->width() - 32, metrics.averageCharWidth() * 56 + 32);
  const int height = metrics.boundingRect(QRect(0, 0, width - 16, 10000),
      Qt::AlignCenter | Qt::TextWordWrap, failure.reason).height();
  return QSizeF(width, height + 16 + (remote + failure.retry) * (metrics.height() + 6));
}

void ArticleView::paintFailure(QPainter *painter, const QRectF &rect, int position, const QUrl &url) {
  const Failure failure = failed_.value(url);
  const QColor text = palette().color(QPalette::Text);
  const QFont font = failureFont();
  const QFontMetrics metrics(font);
  if (rect.height() < metrics.height() + 16 || rect.width() < 32) {
    drawImageFailure(painter, rect, text);
    return;
  }
  painter->save();
  painter->setClipRect(rect, Qt::IntersectClip);
  painter->setFont(font);
  QColor tint = text;
  tint.setAlphaF(0.06);
  painter->fillRect(rect, tint);
  QRectF body = rect.adjusted(8, 8, -8, -8);
  FailureLinks links;
  const auto drawAction = [&](const QString &label) {
    const int height = metrics.height() + 6;
    const QRectF row(body.left(), body.bottom() - height, body.width(), height);
    body.setBottom(row.top());
    painter->setPen(palette().color(QPalette::Link));
    QFont linkFont = font;
    linkFont.setUnderline(true);
    painter->setFont(linkFont);
    painter->drawText(row, Qt::AlignCenter, metrics.elidedText(label, Qt::ElideRight, int(row.width())));
    const qreal width = qMin(row.width(), qreal(metrics.horizontalAdvance(label) + 12));
    return QRectF(row.center().x() - width / 2, row.top(), width, height);
  };
  if (ArticleContent::isRemoteImage(url)) links.open = drawAction(tr("Open image in browser"));
  if (failure.retry) links.retry = drawAction(tr("Retry"));
  painter->setFont(font);
  painter->setPen(text);
  painter->drawText(body, Qt::AlignCenter | Qt::TextWordWrap, failure.reason);
  painter->restore();
  // Keep hit areas in document coordinates, including when the viewport scrolls.
  if (painter->device() == viewport()) failureLinks_.insert(position, links);
}

void ArticleView::scaleImageCursor(QTextCursor &cursor, const QTextCharFormat &format) {
  QTextImageFormat image = format.toImageFormat();
  if (!image.hasProperty(OriginalImageWidth)) {
    image.setProperty(OriginalImageWidth, image.width());
    image.setProperty(OriginalImageHeight, image.height());
  }
  const QUrl url(image.name());
  const auto cached = imagesCache_.constFind(url);
  const QImage pixels = cached == imagesCache_.cend() ? placeholder() : cached.value();
  qreal w = image.doubleProperty(OriginalImageWidth);
  qreal h = image.doubleProperty(OriginalImageHeight);
  if (!tinyImage(image) && failed_.contains(url)) {
    const QSizeF size = failureSize(failed_.value(url), ArticleContent::isRemoteImage(url));
    image.setWidth(size.width());
    image.setHeight(size.height());
    if (format != image) cursor.setCharFormat(image);
    return;
  }
  if (w <= 0 && h <= 0) {
    w = pixels.width() / pixels.devicePixelRatio();
    h = pixels.height() / pixels.devicePixelRatio();
  }
  else if (w <= 0) w = h * pixels.width() / qMax(1, pixels.height());
  else if (h <= 0) h = w * pixels.height() / qMax(1, pixels.width());
  else if (cached != imagesCache_.cend()) {
    const QSizeF fitted = ArticleContent::fitImage(QSizeF(w, h), pixels.size());
    w = fitted.width();
    h = fitted.height();
  }
  const qreal width = qMin(w * zoom_, qreal(qMax(16, viewport()->width() - 32)));
  image.setWidth(width);
  image.setHeight(h * width / qMax(qreal(1), w));
  if (format != image) cursor.setCharFormat(image);
}

void ArticleView::scaleDocument(bool scaleText) {
  if (scaling_) return;
  if (!scaleText && imageSpans_.isEmpty()) return;
  scaling_ = true;

  QTextCursor edit(document());
  edit.beginEditBlock();
  if (!scaleText) {
    for (const ImageSpan &span : std::as_const(imageSpans_)) {
      QTextCursor cursor(document());
      cursor.setPosition(span.position);
      cursor.setPosition(span.position + span.length, QTextCursor::KeepAnchor);
      const QTextCharFormat format = cursor.charFormat();
      if (format.isImageFormat())
        scaleImageCursor(cursor, format);
    }
  } else {
    for (QTextBlock block = document()->begin(); block.isValid(); block = block.next()) {
      // Collect ranges first because format changes invalidate fragment iterators.
      QList<QTextCursor> fragments;
      for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        QTextCursor cursor(document()); cursor.setPosition(fragment.position());
        cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
        fragments.append(cursor);
      }
      for (QTextCursor cursor : fragments) {
        QTextCharFormat format = cursor.charFormat();
        if (format.isImageFormat()) {
          scaleImageCursor(cursor, format);
        } else {
          if (!format.hasProperty(OriginalFontSize)) {
            qreal size = format.font().pointSizeF();
            if (size <= 0 && format.intProperty(QTextFormat::FontPixelSize) > 0)
              size = format.intProperty(QTextFormat::FontPixelSize) * 72.0 / logicalDpiY();
            if (size <= 0) size = document()->defaultFont().pointSizeF();
            format.setProperty(OriginalFontSize, qMax(qreal(1), size));
          }
          format.clearProperty(QTextFormat::FontPixelSize);
          format.clearProperty(QTextFormat::FontSizeAdjustment);
          format.setFontPointSize(format.doubleProperty(OriginalFontSize) * zoom_);
          if (cursor.charFormat() != format) cursor.setCharFormat(format);
        }
      }
    }
  }
  edit.endEditBlock();
  scaling_ = false;
}

void ArticleView::setZoomFactor(qreal factor) {
  const qreal clamped = qBound(qreal(0.3), factor, qreal(5.0));
  if (qFuzzyCompare(zoom_, clamped)) return;
  const ViewState state = saveView();
  zoom_ = clamped;
  lanczos_->notifyLayoutChange();
  scaleDocument(true);
  restoreView(state);
}
void ArticleView::highlightText(const QString &text, bool reveal) {
  search_ = text;
  QList<QTextEdit::ExtraSelection> highlights;
  QTextCursor cursor(document());
  if (!text.isEmpty()) {
    while (!(cursor = document()->find(text, cursor)).isNull()) {
      QTextEdit::ExtraSelection selection;
      selection.cursor = cursor;
      selection.format.setBackground(Qt::yellow);
      selection.format.setForeground(Qt::black);
      highlights.append(selection);
    }
  }
  setExtraSelections(highlights);
  if (reveal && !highlights.isEmpty()) {
    setTextCursor(highlights.first().cursor);
    ensureCursorVisible();
  }
}
QUrl ArticleView::imageAt(const QPoint &pos) const {
  const int index = document()->documentLayout()->hitTest(
      QPointF(pos.x() + horizontalScrollBar()->value(), pos.y() + verticalScrollBar()->value()), Qt::ExactHit);
  if (index < 0) return QUrl();
  QTextCursor cursor(document()); cursor.setPosition(index);
  cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
  return cursor.charFormat().isImageFormat() ? QUrl(cursor.charFormat().toImageFormat().name()) : QUrl();
}
QString ArticleView::exportHtml(const QString &title) const {
  // Export the article, excluding application controls and resource-only icons.
  QScopedPointer<QTextDocument> copy(document()->clone());
  // QTextDocument::toHtml() writes the title verbatim.
  copy->setMetaInformation(QTextDocument::DocumentTitle, title.toHtmlEscaped());
  QList<QTextCursor> runs;
  for (QTextBlock block = copy->begin(); block.isValid(); block = block.next()) {
    for (auto it = block.begin(); !it.atEnd(); ++it) {
      QTextCursor cursor(copy.data()); cursor.setPosition(it.fragment().position());
      cursor.setPosition(it.fragment().position() + it.fragment().length(), QTextCursor::KeepAnchor);
      runs.append(cursor);
    }
  }
  for (int i = runs.size() - 1; i >= 0; --i) {
    QTextCursor cursor = runs.at(i);
    QTextCharFormat format = cursor.charFormat();
    const QUrl link(format.anchorHref());
    const bool appIcon = format.isImageFormat() &&
        QUrl(format.toImageFormat().name()).scheme() == "qrc";
    if (appIcon && !ArticleLinks::isAction(link) &&
        format.toImageFormat().name().startsWith(QLatin1String("qrc:/icons/label-"))) {
      // Exported documents cannot resolve the application's preset URLs.
      QTextImageFormat image = format.toImageFormat();
      QBuffer png;
      if (png.open(QIODevice::WriteOnly) &&
          AppIcon::pixmap(AppIcon::icon(image.name().mid(3)), QSize(16, 16), 2).save(&png, "PNG")) {
        image.setName(QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.data().toBase64()));
        cursor.setCharFormat(image);
        continue;
      }
    }
    if (ArticleLinks::isAction(link) || appIcon) cursor.removeSelectedText();
    else if (ArticleLinks::isAnchor(link)) {
      format.setAnchorHref("#" + link.path());
      cursor.setCharFormat(format);
    }
  }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  return copy->toHtml(); // Qt 6 exports UTF-8 HTML.
#else
  return copy->toHtml("UTF-8");
#endif
}
void ArticleView::print(QPrinter *printer) { document()->print(printer); }
void ArticleView::setSource(const QUrl &) {
  // QTextBrowser's virtual source entry point in Qt 5.
}
void ArticleView::setSource(const QUrl &, QTextDocument::ResourceType) {
  // Deliberately no source loader: all documents are supplied by the reader.
}
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
void ArticleView::doSetSource(const QUrl &, QTextDocument::ResourceType) {
  // Qt 6 routes base-class source loading through this virtual entry point.
}
#endif
ArticleView::Action ArticleView::failureAction(const QPoint &pos, QUrl *target) const {
  if (failureLinks_.isEmpty()) return Action::None;
  const QPointF point = pos + QPoint(horizontalScrollBar()->value(), verticalScrollBar()->value());
  const int index = document()->documentLayout()->hitTest(point, Qt::ExactHit);
  const auto it = failureLinks_.constFind(index);
  if (it == failureLinks_.cend()) return Action::None;
  const QUrl url = imageAt(pos);
  if (!failed_.contains(url) || !allowedImages_.contains(url) || !ArticleContent::isRemoteImage(url))
    return Action::None;
  *target = url;
  if (it->open.contains(point)) return Action::Open;
  if (it->retry.contains(point) && canRetryImage(url)) return Action::Retry;
  return Action::None;
}

bool ArticleView::viewportEvent(QEvent *event) {
  if (event->type() == QEvent::ToolTip && !failed_.isEmpty()) {
    auto *help = static_cast<QHelpEvent *>(event);
    const auto it = failed_.constFind(imageAt(help->pos()));
    if (it != failed_.cend()) {
      QToolTip::showText(help->globalPos(), it->reason, viewport());
      return true;
    }
  }
  return QTextBrowser::viewportEvent(event);
}

void ArticleView::mousePressEvent(QMouseEvent *event) {
  pressedAction_ = Action::None;
  if (event->button() == Qt::LeftButton) {
    pressedAction_ = failureAction(event->pos(), &pressedImage_);
    if (pressedAction_ != Action::None) { event->accept(); return; }
  }
  QTextBrowser::mousePressEvent(event);
}

void ArticleView::mouseMoveEvent(QMouseEvent *event) {
  QTextBrowser::mouseMoveEvent(event);
  QUrl target;
  if (failureAction(event->pos(), &target) != Action::None)
    viewport()->setCursor(Qt::PointingHandCursor);
}

void ArticleView::mouseReleaseEvent(QMouseEvent *event) {
  if (event->button() == Qt::LeftButton && pressedAction_ != Action::None) {
    const Action action = pressedAction_;
    pressedAction_ = Action::None;
    event->accept();
    QUrl target;
    if (failureAction(event->pos(), &target) == action && target == pressedImage_) {
      if (action == Action::Retry) retryImage(target);
      else emit linkClicked(target);
    }
    return;
  }
  if (event->button() == Qt::MiddleButton ||
      (event->button() == Qt::LeftButton && event->modifiers() != Qt::NoModifier)) {
    const QUrl link(anchorAt(event->pos()));
    if (!link.isEmpty()) { emit linkClicked(link); event->accept(); return; }
  }
  QTextBrowser::mouseReleaseEvent(event);
}
void ArticleView::contextMenuEvent(QContextMenuEvent *event) {
  emit showContextMenu(event->pos());
  event->accept();
}
void ArticleView::wheelEvent(QWheelEvent *event) {
  if (event->modifiers() == Qt::ControlModifier) {
    setZoomFactor(zoom_ + (event->angleDelta().y() > 0 ? 0.1 : -0.1));
    event->accept(); return;
  }
  QTextBrowser::wheelEvent(event);
}
void ArticleView::resizeEvent(QResizeEvent *event) {
  const bool widthChanged = event->oldSize().width() != event->size().width();
  const ViewState state = saveView();
  QTextBrowser::resizeEvent(event);
  if (widthChanged && !imageSpans_.isEmpty()) {
    lanczos_->notifyLayoutChange();
    scaleDocument(false);
  }
  restoreView(state);
  schedulePreload();
}

void ArticleView::hideEvent(QHideEvent *event) {
  animationsVisible_ = false;
  for (QMovie *movie : movies_) {
    if (movie->state() == QMovie::Running) {
      movie->setPaused(true);
      pausedMovies_.insert(movie);
    }
  }
  QTextBrowser::hideEvent(event);
}

void ArticleView::showEvent(QShowEvent *event) {
  QTextBrowser::showEvent(event);
  // A minimized widget can still report isVisible() and receive show events.
  animationsVisible_ = !window()->isMinimized();
  if (!animationsVisible_) return;
  for (QMovie *movie : pausedMovies_) {
    // Only resume movies paused by visibility handling, never finished movies.
    if (movie->state() == QMovie::Paused) movie->setPaused(false);
  }
  pausedMovies_.clear();
}

#include "articleview.moc"
