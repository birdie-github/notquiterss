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
#include "articleimages.h"
#include "articleimagepolicy.h"
#include "articlecontent.h"
#include "app/mainapplication.h"
#include "app/globals.h"
#include "network/networkmanager.h"
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QCoreApplication>
#include <QNetworkCookieJar>
#include <QBuffer>
#include <QImageReader>
#include <QLocale>
#include <QTimer>
#include <QPointer>
#include <cstring>
#include "common/logfile.h"
#include <QDebug>
#include <QSslSocket>
#include <QSslError>
#include <QSslConfiguration>
#include <QStringList>

namespace {
class NoCookies : public QNetworkCookieJar {
public:
  explicit NoCookies(QObject *parent) : QNetworkCookieJar(parent) {}
  bool setCookiesFromUrl(const QList<QNetworkCookie> &, const QUrl &) override { return false; }
};
class ImageReply : public QNetworkReply {
public:
  ImageReply(const QNetworkRequest &request, QNetworkAccessManager *fetcher,
             QSslConfiguration &imageSsl, bool allowed, QObject *parent)
    : QNetworkReply(parent), fetcher_(fetcher), imageSsl_(imageSsl),
      pending_(nullptr), offset_(0), redirects_(0), done_(false) {
    setRequest(request);
    setUrl(request.url());
    setOperation(QNetworkAccessManager::GetOperation);
    open(QIODevice::ReadOnly);
    QTimer::singleShot(0, this, [this, allowed]() {
      if (done_) return;
      if (allowed) fetch(url());
      else finish(QNetworkReply::ContentAccessDenied, "Article resource blocked");
    });
    QTimer::singleShot(ArticleImagePolicy::TimeoutMs, this, [this]() { if (!done_) finish(QNetworkReply::TimeoutError, "Article image timed out"); });
  }
  ~ImageReply() override {
    if (pending_) { pending_->disconnect(this); pending_->abort(); pending_->deleteLater(); }
  }
  void abort() override { if (!done_) finish(QNetworkReply::OperationCanceledError, "Article image canceled"); }
  qint64 bytesAvailable() const override { return (done_ ? body_.size() - offset_ : 0) + QNetworkReply::bytesAvailable(); }
  bool isSequential() const override { return true; }
protected:
  qint64 readData(char *data, qint64 maxSize) override {
    if (!done_) return 0;
    if (!offset_) ArticleImages::trace("article reader reads " + ArticleImages::describeUrl(url()) +
                                      " bytes=" + QString::number(body_.size()));
    const qint64 size = qMin(maxSize, qint64(body_.size()) - offset_);
    if (size <= 0) return done_ ? -1 : 0;
    std::memcpy(data, body_.constData() + offset_, size);
    offset_ += size;
    return size;
  }
private:
  void finish(NetworkError error = NoError, const QString &message = QString()) {
    if (done_) return;
    ArticleImages::trace("reply " + ArticleImages::describeUrl(url()) +
                         " error=" + QString::number(int(error)) + " " + message +
                         " bytes=" + QString::number(body_.size()));
    done_ = true;
    if (pending_) {
      pending_->disconnect(this);
      if (pending_->isRunning()) pending_->abort();
      pending_->deleteLater();
      pending_ = nullptr;
    }
    if (error != NoError) { body_.clear(); setError(error, message); }
    setFinished(true);
    if (error != NoError) emit errorOccurred(error);
    else { emit metaDataChanged(); emit readyRead(); }
    emit finished();
  }
  // Only expose our own translated policy messages to the viewer.
  void reject(const QString &reason) {
    setAttribute(QNetworkRequest::User, reason);
    finish(QNetworkReply::ContentAccessDenied, reason);
  }
  bool readChunk() {
    body_ += pending_->readAll();
    if (body_.size() <= ArticleImagePolicy::MaxDownloadBytes) return true;
    reject(QCoreApplication::translate("ArticleView", "Image exceeds the %1 MiB download limit")
           .arg(ArticleImagePolicy::MaxDownloadBytes / ArticleImagePolicy::MiB));
    return false;
  }
  void fetch(const QUrl &target) {
    if (done_) return;
    ArticleImages::trace("fetch " + ArticleImages::describeUrl(target));
    QNetworkRequest request(target);
    if (target.scheme() == QLatin1String("https")) {
      if (imageSsl_.isNull()) {
        // Use platform roots only, independently of the feed manager's custom CAs,
        // without calling setCaCertificates() and disabling on-demand root loading.
        imageSsl_ = NetworkManager::platformSslConfiguration();
        imageSsl_.setPeerVerifyMode(QSslSocket::VerifyPeer);
        if (ArticleImages::tracingEnabled())
          ArticleImages::trace("TLS image-ca-count=" + QString::number(imageSsl_.caCertificates().size()) +
                               " verify-mode=" + QString::number(int(imageSsl_.peerVerifyMode())));
      }
      request.setSslConfiguration(imageSsl_);
    }
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setRawHeader("User-Agent", globals.requestUserAgent(target).toUtf8());
    // Advertising WebP can trigger slow on-demand conversion of large originals.
    request.setRawHeader("Accept", "*/*");
    ArticleImages::trace("Accept=" + QString::fromLatin1(request.rawHeader("Accept")));
    // New request: never carry feed credentials, Referer, cookies, or publisher headers.
    pending_ = fetcher_->get(request);
    connect(pending_.data(), &QNetworkReply::sslErrors, this,
            [this](const QList<QSslError> &errors) {
      if (!pending_) return;
      for (const QSslError &error : errors) {
        ArticleImages::trace("TLS validation " + ArticleImages::describeUrl(pending_->url()) +
                             " code=" + QString::number(int(error.error())) +
                             " message=" + error.errorString());
      }
    });
    connect(pending_.data(), &QNetworkReply::readyRead, this, [this]() {
      if (pending_) readChunk();
    });
    connect(pending_.data(), &QNetworkReply::finished, this, [this]() {
      if (!pending_ || done_) return;
      ArticleImages::trace("response " + ArticleImages::describeUrl(pending_->url()) +
                           " status=" + pending_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toString() +
                           " content-type=" + pending_->header(QNetworkRequest::ContentTypeHeader).toString() +
                           " error=" + QString::number(int(pending_->error())));
      setAttribute(QNetworkRequest::HttpStatusCodeAttribute,
                   pending_->attribute(QNetworkRequest::HttpStatusCodeAttribute));
      if (pending_->error() != NoError) { finish(pending_->error(), pending_->errorString()); return; }
      const QUrl redirect = pending_->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
      if (!redirect.isEmpty()) {
        const QUrl target = pending_->url().resolved(redirect);
        if (++redirects_ > ArticleImagePolicy::MaxRedirects || !ArticleContent::isRemoteImage(target) ||
            (pending_->url().scheme() == "https" && target.scheme() != "https")) {
          reject(QCoreApplication::translate("ArticleView", "Image redirect blocked")); return;
        }
        pending_->deleteLater(); pending_ = nullptr; body_.clear();
        fetch(target); return;
      }
      if (!readChunk()) return;
      QBuffer buffer(&body_); buffer.open(QIODevice::ReadOnly);
      QImageReader reader(&buffer);
      QString failure;
      const QByteArray format = ArticleImages::validatedFormat(reader, pending_->url(), &failure);
      if (format.isEmpty()) {
        reject(failure); return;
      }
      setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
      setAttribute(QNetworkRequest::HttpReasonPhraseAttribute, QStringLiteral("OK"));
      setHeader(QNetworkRequest::ContentTypeHeader, "image/" + QString::fromLatin1(format));
      setHeader(QNetworkRequest::ContentLengthHeader, body_.size());
      finish();
    });
  }
  QNetworkAccessManager *fetcher_;
  QSslConfiguration &imageSsl_;
  QPointer<QNetworkReply> pending_;
  QByteArray body_;
  qint64 offset_;
  int redirects_;
  bool done_;
};
}

QByteArray ArticleImages::validatedFormat(QImageReader &reader, const QUrl &url, QString *failure) {
  const QByteArray format = reader.format().toLower();
  if (!ArticleImagePolicy::allowsFormat(format)) {
    trace("unsupported image " + describeUrl(url) + " format=" + QString::fromLatin1(format));
    *failure = QCoreApplication::translate("ArticleView", "Unsupported image format");
    return {};
  }
  const QSize size = reader.size();
  trace("image " + describeUrl(url) +
        " format=" + QString::fromLatin1(format) +
        " size=" + QString::number(size.width()) + "x" + QString::number(size.height()) +
        " bytes=" + QString::number(reader.device()->size()) + " decoder=" + reader.errorString());
  if (size.isEmpty())
    *failure = QCoreApplication::translate("ArticleView", "Unable to decode image");
  else if (qint64(size.width()) * size.height() > ArticleImagePolicy::MaxDecodedPixels)
    *failure = QCoreApplication::translate("ArticleView", "Image too large to display\n%1 × %2 pixels (%3 MP)")
        .arg(size.width()).arg(size.height())
        .arg(QLocale::system().toString(double(size.width()) * size.height() / 1000000, 'f', 1));
  else
    return format;
  return {};
}

ArticleImages::ArticleImages(QObject *parent) : QNetworkAccessManager(parent), fetcher_(new QNetworkAccessManager(this)) {
  if (tracingEnabled()) {
    const QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
    trace(QString("TLS default-ca-count=%1 protocol=%2 verify-mode=%3")
          .arg(ssl.caCertificates().size())
          .arg(int(ssl.protocol())).arg(int(ssl.peerVerifyMode())));
    QStringList formats;
    for (const QByteArray &format : QImageReader::supportedImageFormats())
      formats.append(QString::fromLatin1(format));
    trace(QString("Qt=%1 SSL=%2 SSL-library=%3 image-formats=%4")
          .arg(QString::fromLatin1(qVersion())).arg(QSslSocket::supportsSsl())
          .arg(QSslSocket::sslLibraryVersionString(), formats.join(",")));
  }
  fetcher_->setCookieJar(new NoCookies(fetcher_));
  fetcher_->setProxy(mainApp->networkProxy());
}
void ArticleImages::reset() {
  trace("reset image allowlist and cancel pending image replies");
  allowed_.clear();
  const auto replies = findChildren<QNetworkReply *>(QString(), Qt::FindDirectChildrenOnly);
  for (QNetworkReply *reply : replies) reply->abort();
}
QNetworkReply *ArticleImages::createRequest(Operation operation, const QNetworkRequest &request, QIODevice *) {
  const QUrl url = request.url();
  const bool trustedIcon = url.scheme() == "qrc" && url.path().startsWith("/icons/");
  const bool allowed = operation == GetOperation &&
    (trustedIcon || ArticleContent::isInlineImage(url) ||
     (allowed_.contains(url) && ArticleContent::isRemoteImage(url)));
  fetcher_->setProxy(mainApp->networkProxy());
  trace("request " + describeUrl(url) + " operation=" + QString::number(int(operation)) +
        " listed=" + QString::number(allowed_.contains(url)) + " permitted=" + QString::number(allowed));
  return new ImageReply(request, fetcher_, imageSsl_, allowed, this);
}

bool ArticleImages::tracingEnabled() {
  static const bool enabled = qEnvironmentVariableIsSet("IMAGE_DEBUG");
  return enabled || LogFile::consoleLoggingEnabled();
}
void ArticleImages::trace(const QString &message) {
  if (!tracingEnabled()) return;
  qInfo().noquote() << QStringLiteral("[article-images] %1").arg(message.simplified());
}
QString ArticleImages::describeUrl(const QUrl &url) {
  if (url.scheme() == "data") return QStringLiteral("data:[inline image]");
  return url.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment).toDisplayString();
}
