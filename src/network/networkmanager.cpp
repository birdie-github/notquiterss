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
#include "networkmanager.h"
#include "networkpolicy.h"

#include "app/mainapplication.h"
#include "app/globals.h"
#include "preferences/settings.h"
#include "authenticationdialog.h"

#include <QAuthenticator>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QSemaphore>
#include <QThread>
#include <atomic>
#include <memory>
#include <QSslConfiguration>
#include <QDirIterator>
#include <QFile>

NetworkManager::NetworkManager(bool isThread, QObject* parent)
  : NetworkManager(isThread, parent, false)
{
}

NetworkManager::NetworkManager(bool isThread, QObject *parent, bool isolatedTransport)
  : QNetworkAccessManager(parent), isThread_(isThread), isolatedTransport_(isolatedTransport)
{
  setCookieJar(mainApp->cookieJar()->createNetworkJar(this));

#ifndef QT_NO_NETWORKPROXY
  qRegisterMetaType<QNetworkProxy>("QNetworkProxy");
  qRegisterMetaType<QList<QSslError> >("QList<QSslError>");
#endif

  connect(this, &QNetworkAccessManager::sslErrors, this, &NetworkManager::slotSslError);

  connect(this, &QNetworkAccessManager::authenticationRequired,
          this, &NetworkManager::slotAuthentication);
  connect(this, &QNetworkAccessManager::proxyAuthenticationRequired,
          this, &NetworkManager::slotProxyAuthentication);

  if (!isThread && !isolatedTransport_) loadSettings();
}

NetworkManager::~NetworkManager()
{
}

void NetworkManager::loadSettings()
{
  // Load roots from Qt's platform trust store, not the retired bundled file.
  loadCertificates();
}

void NetworkManager::loadCertificates()
{
  Settings settings("SSL-Configuration");
  const QStringList certPaths = settings.value("CACertPaths", QStringList()).toStringList();

  // CA Certificates
  QList<QSslCertificate> caCerts = QSslConfiguration::systemCaCertificates();

  for (const QString &path : certPaths) {
    QDirIterator it(path, QDir::Files, QDirIterator::FollowSymlinks | QDirIterator::Subdirectories);
    while (it.hasNext()) {
      QString filePath = it.next();
      if (!filePath.endsWith(QLatin1String(".crt"))) {
        continue;
      }

      QFile file(filePath);
      if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        caCerts += QSslCertificate::fromData(file.readAll(), QSsl::Pem);
      }
    }
  }
  // Saved certificate exceptions are not CA trust anchors. Only platform
  // roots and explicitly configured CA paths participate in verification.
  QSslConfiguration ssl = QSslConfiguration::defaultConfiguration();
  ssl.setProtocol(AppSettings::requireTls13.get() ? QSsl::TlsV1_3OrLater : QSsl::TlsV1_2OrLater);
  ssl.setCaCertificates(caCerts);
  QSslConfiguration::setDefaultConfiguration(ssl);

}

namespace {
template<typename Endpoint>
bool promptForCredentials(const Endpoint &endpoint, QAuthenticator *auth)
{
  if (mainApp->isClosing()) return false;
  AuthenticationDialog dialog(endpoint, auth);
  return dialog.save_->isChecked() || dialog.exec() == QDialog::Accepted;
}

struct AuthChallenge {
  QAuthenticator credentials;
  QSemaphore done;
  std::atomic_bool cancelled{false};
  bool accepted = false;
};

template<typename Endpoint>
void authenticate(const Endpoint &endpoint, QAuthenticator *auth)
{
  QThread *worker = QThread::currentThread();
  if (worker == mainApp->thread()) {
    promptForCredentials(endpoint, auth);
    return;
  }
  if (worker->isInterruptionRequested()) return;

  // Qt needs an answer before the signal returns. Only copied challenge
  // data may outlive this callback if the GUI is joining the worker.
  auto challenge = std::make_shared<AuthChallenge>();
  challenge->credentials = *auth;
  if (!QMetaObject::invokeMethod(mainApp, [challenge, endpoint] {
    if (!challenge->cancelled.load())
      challenge->accepted = promptForCredentials(endpoint, &challenge->credentials);
    challenge->done.release();
  }, Qt::QueuedConnection)) return;

  while (!challenge->done.tryAcquire(1, 50)) {
    if (worker->isInterruptionRequested()) {
      challenge->cancelled.store(true);
      return;
    }
  }
  if (challenge->accepted) {
    auth->setUser(challenge->credentials.user());
    auth->setPassword(challenge->credentials.password());
  }
}
} // namespace

/** @brief Request authentication
 *---------------------------------------------------------------------------*/
void NetworkManager::slotAuthentication(QNetworkReply *reply, QAuthenticator *auth)
{
  // The outer manager can forward signals for an isolated reply. Never
  // answer a rejected subscription login with shared origin credentials.
  if (isolatedTransport_ || reply->property("explicitCredentials").toBool() ||
      reply->request().attribute(NetworkPolicy::SuppressServerAuthentication).toBool())
    return;
  authenticate(reply->url(), auth);
}
/** @brief Request proxy authentication
 *---------------------------------------------------------------------------*/
void NetworkManager::slotProxyAuthentication(const QNetworkProxy &proxy, QAuthenticator *auth)
{
  authenticate(proxy, auth);
}

void NetworkManager::slotSslError(QNetworkReply *reply, QList<QSslError> errors)
{
  // Leave verification enabled. Qt will fail the request through its normal
  // error/finished path, without a modal dialog or a worker-thread UI call.
  QStringList descriptions;
  for (const QSslError &error : errors) {
    if (error.error() != QSslError::NoError)
      descriptions.append(error.errorString());
  }
  descriptions.removeDuplicates();
  reply->setProperty("tlsCertificateErrors", descriptions.join(QLatin1String("; ")));
}

QNetworkReply *NetworkManager::createRequest(QNetworkAccessManager::Operation op,
                                             const QNetworkRequest &request,
                                             QIODevice *outgoingData)
{
  if (!NetworkPolicy::isRequestUrl(request.url()))
    return new NetworkPolicy::RejectedReply(op, request, this);
  QNetworkRequest checked(request);
  checked.setRawHeader("User-Agent", globals.requestUserAgent(checked.url()).toUtf8());
  // Feed, favicon and download callers resolve and validate redirects themselves.
  checked.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
  if (!isolatedTransport_ && !checked.url().userInfo().isEmpty()) {
    // Explicit feed credentials must not enter the shared origin/realm cache.
    // A separate manager also isolates Qt's authenticated HTTP connections.
    auto *transport = new NetworkManager(isThread_, this, true);
    transport->setProxy(proxy());
    // Return the raw reply: the outer head()/get() call installs Qt's normal
    // reply forwarding once, while the HTTP backend belongs to this transport.
    QNetworkReply *reply = transport->createRequest(op, checked, outgoingData);
    reply->setProperty("explicitCredentials", true);
    // Callers may retain or reparent a finished reply (e.g. downloads). Keep its
    // backend alive until the reply itself is released, including cancellation.
    connect(reply, &QObject::destroyed, transport, &QObject::deleteLater);
    return reply;
  }
  return QNetworkAccessManager::createRequest(op, checked, outgoingData);
}
