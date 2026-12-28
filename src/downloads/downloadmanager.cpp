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
#include "downloadmanager.h"
#include "widgets/appicon.h"
#include <utility>

#include "app/mainapplication.h"
#include "network/networkmanager.h"
#include "network/networkpolicy.h"
#include "network/credentialscope.h"
#include "downloaditem.h"
#include "preferences/settings.h"
#include "common/common.h"

#include <QRegularExpression>
#include <QStandardPaths>

DownloadManager::DownloadManager(QWidget *parent)
  : QWidget(parent)
{
  listWidget_ = new QListWidget();
  listWidget_->setFrameStyle(QFrame::NoFrame);

  listClaerAct_ = new QAction(AppIcon::icon(":/icons/download-list-clear"), tr("Clear"), this);

  QToolBar *toolBar = new QToolBar(this);
  toolBar->setObjectName("newsToolBar");
  toolBar->setStyleSheet("QToolBar { border: none; padding: 0px; }");
  toolBar->setIconSize(QSize(18, 18));
  toolBar->addAction(listClaerAct_);

  QHBoxLayout *buttonLayout = new QHBoxLayout();
  buttonLayout->setContentsMargins(2, 2, 2, 2);
  buttonLayout->addWidget(toolBar);

  QWidget *buttonPanelWidget = new QWidget(this);
  buttonPanelWidget->setObjectName("buttonPanelWidget");
  buttonPanelWidget->setStyleSheet(
        QString("#buttonPanelWidget {border-bottom: 1px solid %1;}").
        arg(qApp->palette().color(QPalette::Mid).name()));

  buttonPanelWidget->setLayout(buttonLayout);

  QVBoxLayout *mainLayout = new QVBoxLayout();
  mainLayout->setContentsMargins(0, 0, 0, 0);
  mainLayout->setSpacing(0);
  mainLayout->addWidget(buttonPanelWidget);
  mainLayout->addWidget(listWidget_);
  setLayout(mainLayout);

  connect(listClaerAct_, &QAction::triggered, this, &DownloadManager::clearList);
  connect(&updateInfoTimer_, &QTimer::timeout, this, &DownloadManager::updateInfo);
  updateInfoTimer_.setInterval(2000);

  hide();
}

void DownloadManager::shutdown()
{
  updateInfoTimer_.stop();
  // Replies waiting for headers or a destination are direct children.
  // Disconnect first because abort() can emit finished() synchronously.
  const auto pending = findChildren<QNetworkReply *>(QString(), Qt::FindDirectChildrenOnly);
  for (auto *reply : pending) {
    disconnect(reply, nullptr, this, nullptr);
    if (!reply->isFinished()) reply->abort();
    reply->deleteLater();
  }
  for (int i = 0; i < listWidget_->count(); ++i) {
    auto *item = qobject_cast<DownloadItem *>(listWidget_->itemWidget(listWidget_->item(i)));
    if (item) item->stop();
  }
}

void DownloadManager::download(const QNetworkRequest &request)
{
  if (mainApp->isClosing()) return;
  if (!NetworkPolicy::isHttpUrl(request.url())) {
    QMessageBox::warning(this, tr("Download failed"), tr("Only HTTP and HTTPS downloads are supported."));
    return;
  }
  requestDownload(request, request.url(), 0);
}

void DownloadManager::requestDownload(QNetworkRequest request, const QUrl &original, int redirects)
{
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
  QNetworkReply *reply = mainApp->networkManager()->get(request);
  reply->setReadBufferSize(256 * 1024);
  reply->setParent(this); // DownloadItem takes ownership when saving starts.
  // Wait for response headers. Leave the network callback before opening a
  // modal dialog and handle replies that finish without sending metadata.
  const auto ready = [this, reply, original, redirects]() {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!reply->isFinished() && (status < 200 || status == 401 || status == 407)) return;
    disconnect(reply, nullptr, this, nullptr);
    QTimer::singleShot(0, this, [this, pending = QPointer<QNetworkReply>(reply), original, redirects]() {
      if (pending) chooseDestination(pending, original, redirects);
    });
  };
  connect(reply, &QNetworkReply::metaDataChanged, this, ready);
  connect(reply, &QNetworkReply::finished, this, ready);
  ready();
}

namespace {
QString safeDownloadName(QString name)
{
  // Treat both path separators alike even on Unix.
  name.replace(QLatin1Char('\\'), QLatin1Char('/'));
  name = name.section(QLatin1Char('/'), -1).trimmed();
  static const QRegularExpression invalid(QStringLiteral(R"rx([:*?"<>|;\x00-\x1f\x7f])rx"));
  static const QRegularExpression edges(QStringLiteral("^[. ]+|[. ]+$"));
  static const QRegularExpression device(
      QStringLiteral(R"rx(^(CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9\x{b9}\x{b2}\x{b3}]|LPT[1-9\x{b9}\x{b2}\x{b3}]) *(?:\.|$))rx"),
      QRegularExpression::CaseInsensitiveOption);
  name.replace(invalid, QStringLiteral("_"));
  name.remove(edges);
  if (name.contains(device)) name.prepend(QLatin1Char('_'));
  return name.toUtf8().size() <= 240 ? name : QString();
}

QString suggestedName(const QNetworkReply *reply)
{
  // Consume complete parameters so quoted semicolons cannot start a new one.
  static const QRegularExpression parameter(QStringLiteral(
      R"rx(;\s*([^=;\s]+)\s*=\s*(?:"((?:\\.|[^"\\])*)"|([^;"]*)))rx"));
  static const QRegularExpression utf8(QStringLiteral("^UTF-8'[^']*'(.+)$"),
                                       QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression badEscape(QStringLiteral("%(?![0-9a-fA-F]{2})"));
  const QString header = QString::fromUtf8(reply->rawHeader("Content-Disposition"));
  auto matches = parameter.globalMatch(header);
  QString plain;
  while (matches.hasNext()) {
    const auto match = matches.next();
    const QString key = match.captured(1).toLower();
    const bool quoted = match.capturedStart(2) >= 0;
    QString value = quoted ? match.captured(2) : match.captured(3).trimmed();
    if (key == QLatin1String("filename*")) {
      const auto extended = utf8.match(value);
      if (!extended.hasMatch() || value.contains(badEscape)) continue;
      const QByteArray bytes = QByteArray::fromPercentEncoding(extended.captured(1).toUtf8());
      const QString decoded = QString::fromUtf8(bytes);
      if (decoded.toUtf8() != bytes) continue;
      const QString name = safeDownloadName(decoded);
      if (!name.isEmpty()) return name;
    } else if (key == QLatin1String("filename") && plain.isEmpty()) {
      if (quoted) {
        static const QRegularExpression quotedPair(QStringLiteral(R"(\\(.))"));
        value.replace(quotedPair, QStringLiteral("\\1"));
      }
      plain = safeDownloadName(value);
    }
  }
  if (!plain.isEmpty()) return plain;
  const QString name = safeDownloadName(reply->url().fileName(QUrl::FullyDecoded));
  return name.isEmpty() ? QStringLiteral("no_name") : name;
}
}

QDir DownloadManager::saveDirectory(const QString &lastUsed)
{
  const QStringList candidates = {
    lastUsed,
    mainApp->mainWindow()->downloadLocation_,
    QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)
  };
  for (const QString &path : candidates) {
    // QDir("") would silently select the process working directory.
    if (path.trimmed().isEmpty()) continue;
    const QDir dir(mainApp->absolutePath(path));
    if (dir.exists()) return dir;
  }
  return QDir::home();
}

void DownloadManager::chooseDestination(QNetworkReply *reply, const QUrl &original, int redirects)
{
  if (mainApp->isClosing()) return; // shutdown() already took care of pending replies.
  const auto fail = [this, reply](const QString &message) {
    reply->abort();
    reply->deleteLater();
    QMessageBox::warning(this, tr("Download failed"), message);
  };
  if (reply->error() != QNetworkReply::NoError) return fail(reply->errorString());
  if (!NetworkPolicy::isHttpUrl(reply->url()))
    return fail(tr("Only HTTP and HTTPS downloads are supported."));
  const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
    const QUrl location = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    const QUrl target = CredentialScope::redirectTarget(reply->url(), location);
    if (location.isEmpty() || !NetworkPolicy::isHttpUrl(target))
      return fail(DownloadItem::tr("Invalid redirect or unsupported redirect scheme; only HTTP and HTTPS are allowed."));
    if (!NetworkPolicy::isSafeRedirect(reply->url(), target))
      return fail(DownloadItem::tr("Redirect from HTTPS to HTTP is not allowed."));
    if (redirects >= 10) return fail(DownloadItem::tr("Too many redirects."));
    reply->abort();
    reply->deleteLater();
    // Do not forward request headers across hosts.
    return requestDownload(QNetworkRequest(target), original, redirects + 1);
  }
  if (status < 200 || status >= 300)
    return fail(DownloadItem::tr("Unexpected HTTP response: %1").arg(status));

  Settings settings;
  const QString key = QStringLiteral("Settings/curDownloadLocation");
  const QDir directory = saveDirectory(settings.value(key).toString());
  const QString suggested = Common::ensureUniqueFilename(directory.filePath(suggestedName(reply)));
  const QString suffix = QFileInfo(suggested).suffix();
  QString filter = tr("All Files (*.*)");
  static const QRegularExpression extension(QStringLiteral("^[a-zA-Z0-9_-]+$"));
  if (suffix.contains(extension))
    filter.prepend(tr("File %1 (*.%2)").arg(suffix.toUpper(), suffix.toLower()) + ";;");
  const QPointer<DownloadManager> managerGuard(this);
  const QPointer<QNetworkReply> replyGuard(reply);
  const QString fileName = QFileDialog::getSaveFileName(mainApp->mainWindow(), tr("Save As..."),
                                                        suggested, filter);
  if (!replyGuard || mainApp->isClosing()) return;
  if (!managerGuard || fileName.isEmpty()) {
    reply->abort();
    reply->deleteLater();
    return;
  }

  settings.setValue(key, QFileInfo(fileName).absolutePath());

  // A pending QSaveFile does not reserve its destination on disk.
  for (int i = 0; i < listWidget_->count(); ++i) {
    auto *active = qobject_cast<DownloadItem *>(listWidget_->itemWidget(listWidget_->item(i)));
    if (active && active->isDownloading() && active->fileName() == fileName) {
      reply->abort();
      reply->deleteLater();
      QMessageBox::warning(this, tr("Download failed"),
                           tr("Another download is already saving to %1.").arg(fileName));
      return;
    }
  }

  reply->setReadBufferSize(0);
  QListWidgetItem *item = new QListWidgetItem(listWidget_);
  auto *downItem = new DownloadItem(reply, fileName, false, original);
  listWidget_->setItemWidget(item, downItem);
  item->setSizeHint(downItem->sizeHint());
  const QPersistentModelIndex index = listWidget_->model()->index(listWidget_->row(item), 0);
  connect(downItem, &DownloadItem::removeRequested, this, [this, index, downItem] {
    if (index.isValid() && !downItem->isDownloading())
      delete listWidget_->takeItem(index.row());
  });
  connect(downItem, &DownloadItem::downloadFinished, this, [this, index, downItem] {
    if (mainApp->isClosing() || !index.isValid()) return;
    listWidget_->item(index.row())->setSizeHint(downItem->sizeHint());
    updateInfo();
  });

  downItem->show();
  downItem->startDownloading();
  emit signalShowDownloads(false);
  updateInfo();
}

void DownloadManager::clearList()
{
  // Removing a row releases its widget through the view. Only the detached
  // list item belongs to us, and active transfers keep their rows.
  for (int i = listWidget_->count() - 1; i >= 0; --i) {
    auto *item = qobject_cast<DownloadItem *>(listWidget_->itemWidget(listWidget_->item(i)));
    if (item && !item->isDownloading()) delete listWidget_->takeItem(i);
  }
}

void DownloadManager::updateInfo()
{
  if (mainApp->isClosing()) return;
  QVector<QTime> remTimes;
  for (int i = 0; i < listWidget_->count(); i++) {
    DownloadItem* downItem = qobject_cast<DownloadItem*>(listWidget_->itemWidget(listWidget_->item(i)));
    if (!downItem || !downItem->isDownloading()) {
      continue;
    }
    remTimes.append(downItem->remainingTime());
  }
  QTime remaining;
  for (const QTime &time : std::as_const(remTimes)) {
    if (time > remaining) {
      remaining = time;
    }
  }

  QString info;
  if (remTimes.isEmpty()) {
    updateInfoTimer_.stop();
  } else {
    if (!updateInfoTimer_.isActive()) updateInfoTimer_.start();
    info = QString("%1 (%2)").arg(remaining.toString("mm:ss")).arg(remTimes.count());
  }

  emit signalUpdateInfo(info);
}

void DownloadManager::retranslateStrings()
{
  listClaerAct_->setText(tr("Clear"));
}
