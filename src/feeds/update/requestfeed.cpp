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
#include "common/logfile.h"
#include "requestfeed.h"
#include "feedhtml.h"
#include <utility>
#include "network/httprequestqueue.h"
#include "network/networkmanager.h"
#include "network/networkpolicy.h"
#include "network/credentialscope.h"
#include "app/mainapplication.h"
#include "app/globals.h"
#include "projectmetadata.h"

#include <QDebug>
#include <QtSql>
#include <QRegularExpression>
#include <QSslConfiguration>
#include <QThread>

#define REPLY_MAX_COUNT 10

namespace {
// Full-content feeds can be large; cap download buffering before XML decoding
// and DOM construction amplify its memory cost.
constexpr qint64 FeedResponseLimit = 32LL * 1024 * 1024;
QString browserChallengeKey(QNetworkReply *reply)
{
  if (reply->rawHeader("cf-mitigated").trimmed().toLower() == "challenge")
    return QStringLiteral("Cloudflare");

  const QByteArray contentType = reply->rawHeader("Content-Type")
                                    .split(';').value(0).trimmed().toLower();
  if (contentType != "text/html" && contentType != "application/xhtml+xml") return {};

  // Anubis has no equivalent challenge header. Inspect a bounded prefix
  // without consuming the reply, and require its generated HTML/script
  // markers rather than matching the product name in article text.
  const QString html = QString::fromUtf8(reply->peek(256 * 1024));
  static const QRegularExpression document(
      QStringLiteral(R"(^\s*(?:<!doctype\s+html[^>]*>\s*)?<html(?:\s|>))"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression challenge(
      QStringLiteral(R"(<script\b[^>]*\sid\s*=\s*["']anubis_challenge["'][^>]*>)"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression runner(
      QStringLiteral(R"(<script\b[^>]*\ssrc\s*=\s*["'][^"']*/\.within\.website/x/cmd/anubis/static/js/main\.mjs(?:\?[^"']*)?["'][^>]*>)"),
      QRegularExpression::CaseInsensitiveOption);
  // The alternate Preact challenge embeds its runner and uses preact_info.
  static const QRegularExpression preact(
      QStringLiteral(R"(<script\b[^>]*\sid\s*=\s*["']preact_info["'][^>]*>\s*\{)"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression version(
      QStringLiteral(R"(<script\b[^>]*\sid\s*=\s*["']anubis_version["'][^>]*>)"),
      QRegularExpression::CaseInsensitiveOption);
  const bool preactChallenge = preact.match(html).hasMatch() &&
      version.match(html).hasMatch() &&
      html.contains(QStringLiteral("/.within.website/x/cmd/anubis/static/img/pensive.webp"));
  if (document.match(html).hasMatch() &&
      ((challenge.match(html).hasMatch() && runner.match(html).hasMatch()) ||
       preactChallenge))
    return QStringLiteral("Anubis");
  return FeedHtml::verificationKey(html);
}
}

RequestFeed::RequestFeed(int timeoutRequest, int numberRequests,
                         int numberRepeats, QObject *parent)
  : QObject(parent)
  , queue_(new HttpRequestQueue(50, qMin(numberRequests, REPLY_MAX_COUNT), timeoutRequest, this))
  , numberRepeats_(numberRepeats)
{
  setObjectName("requestFeed_");

  connect(this, &RequestFeed::signalHead, this, &RequestFeed::slotHead, Qt::QueuedConnection);
  connect(this, &RequestFeed::signalGet, this, &RequestFeed::slotGet, Qt::QueuedConnection);
}

RequestFeed::~RequestFeed()
{
  disconnectObjects();
}

void RequestFeed::disconnectObjects()
{
  if (QThread::currentThread() != thread()) {
    QMetaObject::invokeMethod(this, [this] { disconnectObjects(); }, Qt::QueuedConnection);
    return;
  }
  disconnect(this);
  queue_->shutdown(this);
  activeMeta_.clear();
}

/** @brief Put URL in request queue
 *----------------------------------------------------------------------------*/
void RequestFeed::requestUrl(int id, QString urlString,
                              QDateTime date, QString userInfo)
{
  requestTrackedUrl(id, urlString, date, userInfo, QString());
}

void RequestFeed::requestTrackedUrl(int id, QString urlString, QDateTime date,
                                   QString userInfo, QString identity)
{
  if (queue_->isShuttingDown()) return;

  if (!queue_->networkManager()) {
    NetworkManager *nm = queue_->ensureNetworkManager();
    connect(nm, &QNetworkAccessManager::finished, this, &RequestFeed::finished);
  }

  const QString host = QUrl(urlString).host();
  queue_->enqueue(
      host,
      [this, id, urlString, date, userInfo, identity] {
        emit setStatusFeed(id, "1 Update");

        QUrl getUrl = QUrl::fromEncoded(urlString.toUtf8());
        if (!userInfo.isEmpty()) {
          getUrl.setUserInfo(userInfo, QUrl::StrictMode);
        }

        qDebug() << "getQueuedUrl() >>" << LogFile::urlForLog(QUrl(urlString))
                 << "countQueue=" << queue_->queuedCount();
        if (!identity.isEmpty())
          emit requestStarted(id, identity, QDateTime::currentDateTimeUtc());
        if (date.isValid())
          emit signalHead(getUrl, id, urlString, date);
        else
          emit signalGet(getUrl, id, urlString, date);
      },
      [this, id, urlString] {
        emit getUrlDone(-7, id, urlString);
      });

  qDebug() << "requestUrl() <<" << LogFile::urlForLog(QUrl(urlString)) << "countQueue=" << queue_->queuedCount();
}

void RequestFeed::stopRequest()
{
  queue_->stop(false);
}

void RequestFeed::scheduleOrDispatch(bool isHead, const QUrl &getUrl, int id,
                                     const QString &feedUrl, const QDateTime &date, int count)
{
  if (queue_->isShuttingDown()) return;

  const QString overrideError = globals.overrides().validationError(getUrl);
  if (!overrideError.isEmpty()) {
    emit getUrlDone(-1, id, feedUrl, overrideError);
    return;
  }
  auto dispatch = [this, isHead, getUrl, id, feedUrl, date, count] {
    if (isHead)
      dispatchHead(getUrl, id, feedUrl, date, count);
    else
      dispatchGet(getUrl, id, feedUrl, date, count);
  };
  if (count > 0) {
    queue_->scheduleRetry(QUrl(feedUrl).host(), 30, std::move(dispatch),
                          [this, id, feedUrl] { emit getUrlDone(-7, id, feedUrl); });
    return;
  }

  dispatch();
}

/** @brief Prepare and send network request to get head
 *----------------------------------------------------------------------------*/
void RequestFeed::slotHead(const QUrl &getUrl, const int &id, const QString &feedUrl,
                            const QDateTime &date, const int &count)
{
  scheduleOrDispatch(true, getUrl, id, feedUrl, date, count);
}

void RequestFeed::dispatchHead(const QUrl &getUrl, int id, const QString &feedUrl,
                               const QDateTime &date, int count)
{
  if (queue_->isShuttingDown()) return;

  qDebug() << objectName() << "::head:" << LogFile::urlForLog(getUrl) << "feed:" << LogFile::urlForLog(QUrl(feedUrl)) << "countRepeats:" << count;
  QNetworkRequest request(getUrl);

  emit feedProgressStage(id, tr("Checking…"));
  QNetworkReply *reply = queue_->networkManager()->head(request);
  reply->setProperty("feedReply", QVariant(true));
  trackActiveReply(reply, id, feedUrl, date, count, true);
}

/** @brief Prepare and send network request to get all data
 *----------------------------------------------------------------------------*/
void RequestFeed::slotGet(const QUrl &getUrl, const int &id, const QString &feedUrl,
                           const QDateTime &date, const int &count)
{
  scheduleOrDispatch(false, getUrl, id, feedUrl, date, count);
}

void RequestFeed::dispatchGet(const QUrl &getUrl, int id, const QString &feedUrl,
                              const QDateTime &date, int count)
{
  if (queue_->isShuttingDown()) return;

  qDebug() << objectName() << "::get:" << LogFile::urlForLog(getUrl) << "feed:" << LogFile::urlForLog(QUrl(feedUrl)) << "countRepeats:" << count;
  QNetworkRequest request(getUrl);
  if (id <= 0 && NetworkPolicy::isHttpsWwwAlias(QUrl(feedUrl), getUrl))
    NetworkPolicy::suppressRedirectCredentials(request);
  else if (id <= FirstProbe)
    NetworkPolicy::suppressServerAuthentication(request);
  request.setRawHeader("Accept", "application/atom+xml,application/rss+xml;q=0.9,application/xml;q=0.8,text/xml;q=0.7,*/*;q=0.6");

  emit feedProgressStage(id, count ? tr("Retrying…") : tr("Connecting…"));
  QNetworkReply *reply = queue_->networkManager()->get(request);
  // Report the stage once, not on every data chunk. Length may be unknown.
  connect(reply, &QIODevice::readyRead, this, [this, reply, id] {
    if (!queue_->containsReply(reply) ||
        reply->property("progressDownloading").toBool()) return;
    reply->setProperty("progressDownloading", true);
    emit feedProgressStage(id, tr("Downloading…"));
  });
  reply->setProperty("feedReply", QVariant(true));
  trackActiveReply(reply, id, feedUrl, date, count, false);
  NetworkPolicy::limitReplySize(reply, FeedResponseLimit);
}

void RequestFeed::trackActiveReply(QNetworkReply *reply, int id, const QString &feedUrl,
                                   const QDateTime &date, int count, bool isHead)
{
  activeMeta_.insert(reply, {id, feedUrl, date, count, isHead});
  queue_->trackReply(QUrl(feedUrl).host(), reply, [this, reply](const QUrl &replyUrl) {
    const ActiveRequestMeta meta = activeMeta_.take(reply);
    const int nextCount = meta.count + 1;
    if (meta.id > FirstProbe && nextCount < numberRepeats_) {
      emit signalGet(replyUrl, meta.id, meta.feedUrl, meta.date, nextCount);
    } else {
      emit getUrlDone(-3, meta.id, meta.feedUrl, tr("Request timed out"));
    }
  });
}

/** @brief Process network reply
 *----------------------------------------------------------------------------*/
void RequestFeed::finished(QNetworkReply *reply)
{
  QUrl replyUrl = reply->url();

  qDebug() << "reply.finished():" << LogFile::urlForLog(replyUrl);
  qDebug() << reply->header(QNetworkRequest::ContentTypeHeader);
  qDebug() << reply->header(QNetworkRequest::ContentLengthHeader);
  qDebug() << "Location:" << LogFile::urlForLog(replyUrl.resolved(reply->header(QNetworkRequest::LocationHeader).toUrl()));
  qDebug() << reply->header(QNetworkRequest::LastModifiedHeader);
  // Cookie values are credentials; never write raw cookie headers to the log.

  if (queue_->takeReply(reply)) {
    // Retire this exact reply before dispatching any completion or retry.
    const ActiveRequestMeta active = activeMeta_.take(reply);
    int feedId         = active.id;
    QString feedUrl    = active.feedUrl;
    QDateTime feedDate = active.date;
    int count          = active.count + 1;
    bool headOk        = active.isHead;
    const QString challengeKey = browserChallengeKey(reply);

    if (!headOk && NetworkPolicy::replyExceedsSizeLimit(reply, FeedResponseLimit)) {
      // Size rejection is neither a user cancellation nor a retryable failure.
      // Never send a partial body to the parser.
      emit getUrlDone(-6, feedId, feedUrl,
                     tr("Feed exceeds the %1 MiB size limit.")
                         .arg(FeedResponseLimit / (1024 * 1024)));
    } else if (reply->error() == QNetworkReply::OperationCanceledError) {
      emit getUrlDone(-7, feedId, feedUrl);
    } else if (feedId <= 0 && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 429) {
      emit getUrlDone(RateLimited, feedId, feedUrl, tr("Too many requests. Try again later."));
    } else if (!challengeKey.isEmpty()) {
      // Finish once. Never pass challenge markup or tokens to feed parsing.
      const bool known = challengeKey == "Cloudflare" || challengeKey == "Anubis";
      const QString diagnostic = known
          ? tr("%1 is blocking access to this feed.\n\n"
               "This website requires browser verification before allowing access. "
               "%2 cannot complete this verification because it does not include "
               "a full web browser.\n\n"
               "You can try completing verification in your browser, then exporting "
               "cookies in Netscape format and importing them in Tools > "
               "Website cookies. A matching User-Agent may also be required "
               "in overrides.ini. Importing cookies does not guarantee access. "
               "Alternatively, ask the website operator to exempt RSS/Atom feeds.")
              .arg(challengeKey, QCoreApplication::applicationName())
          : tr("This site requires browser verification. Try a direct RSS or Atom feed URL.");
      // Only a successful generic HTML response can seed a limited directory
      // search. Preserve explicit provider blocks and HTTP errors in the wizard.
      const bool searchable = !known && feedId == 0 &&
          reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
      emit getUrlDone(BrowserVerification, feedId, feedUrl, diagnostic, {}, {}, {},
                      searchable ? replyUrl.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveFragment) : QUrl(),
                      {}, challengeKey);
    } else if (reply->error() != QNetworkReply::NoError) {
      qDebug() << "  error retrieving RSS feed:" << reply->error() << reply->errorString();
      const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
      QString diagnostic = httpStatus > 0
          ? tr("HTTP %1: %2").arg(httpStatus).arg(reply->errorString())
          : tr("Network error: %1").arg(reply->errorString());
      const QString certificateErrors = reply->property("tlsCertificateErrors").toString();
      if (!certificateErrors.isEmpty()) {
        diagnostic = tr("TLS certificate error: %1").arg(certificateErrors);
      } else if (reply->error() == QNetworkReply::SslHandshakeFailedError &&
                 reply->errorString().trimmed().endsWith(
                     QLatin1String(":tlsv1 alert protocol version"), Qt::CaseInsensitive)) {
        // QNetworkReply has no distinct protocol-version error. Match only
        // OpenSSL's explicit alert and use the active policy, not pending settings.
        diagnostic = QSslConfiguration::defaultConfiguration().protocol() == QSsl::TlsV1_3OrLater
            ? tr("The server rejected TLS 1.3. To allow TLS 1.2, change the minimum TLS "
                 "version in Options → Network and restart %1.").arg(ProjectMetadata::displayName())
            : tr("The server rejected the offered TLS versions. %1 requires TLS 1.2 or newer.")
                  .arg(ProjectMetadata::displayName());
      }
      if (reply->error() == QNetworkReply::ProtocolUnknownError) {
        emit getUrlDone(-1, feedId, feedUrl, diagnostic);
      } else if (!headOk) {
        if (reply->error() == QNetworkReply::AuthenticationRequiredError)
          emit getUrlDone(-2, feedId, feedUrl, diagnostic);
        else if (reply->error() == QNetworkReply::ContentNotFoundError)
          emit getUrlDone(-5, feedId, feedUrl, diagnostic);
        else {
          if (queue_->markHostIfRateLimited(QUrl(feedUrl).host(), reply))
            count--;

          if (feedId > FirstProbe && count < numberRepeats_) {
            emit signalGet(replyUrl, feedId, feedUrl, feedDate, count);
          } else {
            emit getUrlDone(-1, feedId, feedUrl, diagnostic);
          }
        }
      } else {
        emit signalGet(replyUrl, feedId, feedUrl, feedDate);
      }
    } else {
      QUrl redirectionTarget = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
      if (!redirectionTarget.isEmpty()) {
        redirectionTarget = CredentialScope::redirectTarget(replyUrl, redirectionTarget);
        if (!NetworkPolicy::isSafeRedirect(replyUrl, redirectionTarget)) {
          emit getUrlDone(-4, feedId, feedUrl, tr("Unsupported or unsafe redirect URL."));
        } else if (feedId <= FirstProbe &&
                   CredentialScope::origin(redirectionTarget) != CredentialScope::origin(QUrl(feedUrl)) &&
                   !NetworkPolicy::isHttpsWwwAlias(QUrl(feedUrl), redirectionTarget)) {
          emit getUrlDone(-4, feedId, feedUrl, tr("Redirect to another site."));
        } else if (count < (numberRepeats_ + 3)) {
          if (headOk && (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 302)) {
            emit signalGet(replyUrl, feedId, feedUrl, feedDate);
          } else {
            if (reply->operation() == QNetworkAccessManager::HeadOperation) {
              qDebug() << objectName() << "  head redirect..." << LogFile::urlForLog(redirectionTarget);
              emit signalHead(redirectionTarget, feedId, feedUrl, feedDate, count);
            }
            else {
              qDebug() << objectName() << "  get redirect..." << LogFile::urlForLog(redirectionTarget);
              emit signalGet(redirectionTarget, feedId, feedUrl, feedDate, count);
            }
          }
        } else {
          emit getUrlDone(-4, feedId, feedUrl, tr("Redirect error!"));
        }
      } else {
        const QDateTime replyDate = reply->header(QNetworkRequest::LastModifiedHeader).toDateTime().toUTC();
        qDebug() << feedDate << replyDate;
        if ((reply->operation() == QNetworkAccessManager::HeadOperation) &&
            ((!feedDate.isValid()) || (!replyDate.isValid()) ||
             (feedDate != replyDate) || !replyDate.toMSecsSinceEpoch())) {
          emit signalGet(replyUrl, feedId, feedUrl, feedDate);
        }
        else {
          const QString contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
          static const QRegularExpression charsetRx(
              QStringLiteral(R"rx(;\s*charset\s*=\s*(?:"([^"]*)"|([^;\s]+)))rx"),
              QRegularExpression::CaseInsensitiveOption);
          const auto match = charsetRx.match(contentType);
          const QString codecName = match.capturedStart(1) >= 0 ? match.captured(1) : match.captured(2);

          const QByteArray data = reply->readAll();
          if (data.trimmed().isEmpty() && reply->operation() != QNetworkAccessManager::HeadOperation &&
              reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 304)
            emit getUrlDone(-6, feedId, feedUrl, tr("The server returned an empty feed response."));
          else
            emit getUrlDone(queue_->queuedCount(), feedId, feedUrl, "", data, replyDate, codecName,
                            replyUrl.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveFragment),
                            contentType.section(';', 0, 0).trimmed().toLower());
        }
      }
    }
  } else {
    // A timeout removes its reply before aborting it. Ignore that completion
    // so it cannot consume another request or dispatch a second result.
    reply->deleteLater();
    return;
  }

  reply->abort();
  reply->deleteLater();
}
