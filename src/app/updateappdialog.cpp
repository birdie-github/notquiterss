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
#include "updateappdialog.h"
#include "articles/rendering/articlecontent.h"

#include "mainapplication.h"
#include "projectmetadata.h"
#include "releaseinfo.h"
#include "releasenotes.h"
#include <QTextBrowser>
#include <QTimer>
#include "preferences/settings.h"


UpdateAppDialog::UpdateAppDialog(QWidget *parent, bool show)
  : Dialog(parent)
  , showDialog_(show)
{
  networkManagerProxy_ = new NetworkManagerProxy(this);

  if (showDialog_) {
    setWindowTitle(tr("Check for Updates"));
    setObjectName("UpdateAppDialog");
    resize(720, 520);

    infoLabel = new QLabel(tr("Checking for updates..."), this);
    infoLabel->setOpenExternalLinks(false);
    connect(infoLabel, &QLabel::linkActivated, this, [](const QString &link) {
      const QUrl url(link);
      if (ArticleContent::isExternalLink(url)) mainApp->openExternalUrl(url);
    });

    history_ = new QTextBrowser(this);
    history_->setObjectName("history_");
    history_->setOpenLinks(false);
    history_->setOpenExternalLinks(false);
    history_->setAcceptDrops(false);
    connect(history_, &QTextBrowser::anchorClicked, this, [](const QUrl &url) {
      mainApp->openExternalUrl(url);
    });
    history_->setPlainText(tr("Loading history..."));

    remindAboutVersion_ = new QCheckBox(tr("Don't remind me about this version"), this);
    remindAboutVersion_->hide();

    pageLayout->addWidget(infoLabel, 0);
    pageLayout->addWidget(history_, 1);
    pageLayout->addWidget(remindAboutVersion_, 0);

    buttonBox->addButton(QDialogButtonBox::Close);

    bindGeometrySetting(QStringLiteral("updateAppDlg/geometry"));
  }
  // Let the caller connect the background completion signal before any outcome.
  QTimer::singleShot(0, this, &UpdateAppDialog::renderStatistics);
}

UpdateAppDialog::~UpdateAppDialog()
{

}

void UpdateAppDialog::disconnectObjects()
{
  if (!networkManagerProxy_) return;
  networkManagerProxy_->disconnectObjects();

  delete networkManagerProxy_;
  networkManagerProxy_ = nullptr;
}

void UpdateAppDialog::finishUpdatesChecking()
{
  reply_->deleteLater();

  QString info;
  QString newVersion;
  const int status = reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  const QByteArray response = reply_->readAll();
  const ReleaseInfo release = response.size() <= 1024 * 1024
      ? parseReleaseInfo(response, QCoreApplication::applicationVersion()) : ReleaseInfo();
  if (reply_->error() == QNetworkReply::NoError && status == 200 && release.valid) {
    if (release.newer) {
      newVersion = release.version;
      info = tr("A new version of %1 is available!").arg(QCoreApplication::applicationName().toHtmlEscaped())
          + QString("<p><a href=\"%1\">%2</a></p>")
              .arg(ProjectMetadata::releasesUrl().toHtmlEscaped(), tr("Click here to go to the download page"));
    } else {
      info = tr("You already have the latest version.");
    }
    info.prepend(QString("<p>%1 <b>%2</b><br>%3 <b>%4</b></p>")
                     .arg(tr("You're running version"), QCoreApplication::applicationVersion().toHtmlEscaped(),
                          tr("The latest version is"), release.version.toHtmlEscaped()));
    if (showDialog_) {
      // Resolve documentation links against the release, including a leading v.
      const QUrl base(ProjectMetadata::sourceUrl() + "/blob/" + release.tag + "/CHANGELOG.md");
      auto *notes = new ReleaseNotes(release.notes, base, history_);
      notes->setDocumentMargin(12);
      history_->setDocument(notes);
    }
  } else if (status == 404) {
    info = tr("No published release is available at the configured update endpoint.");
    if (showDialog_) history_->clear();
  } else {
    qWarning() << "Error checking updates" << status << reply_->errorString();
    info = tr("Error checking for updates");
    if (showDialog_) history_->clear();
  }

  if (showDialog_) infoLabel->setText(info);
  if (newVersion.isEmpty()) {
    if (!showDialog_) emit signalNewVersion();
    return;
  }

  Settings settings;
  if (settings.value("currentVersionApp").toString() != newVersion) {
    settings.setValue("currentVersionApp", newVersion);
    settings.setValue("remindAboutVersion", false);
  }
  const bool suppressed = settings.value("remindAboutVersion", false).toBool();
  if (!showDialog_) {
    emit signalNewVersion(suppressed ? QString() : newVersion);
    return;
  }

  // A manual check can undo suppression. Only a user click should change
  // the preference, and only while it still belongs to the displayed release.
  remindAboutVersion_->setChecked(suppressed);
  connect(remindAboutVersion_, &QCheckBox::clicked, this, [newVersion](bool checked) {
    Settings settings;
    if (settings.value("currentVersionApp").toString() == newVersion)
      settings.setValue("remindAboutVersion", checked);
  });
  remindAboutVersion_->show();
}

void UpdateAppDialog::renderStatistics()
{
  if (!networkManagerProxy_) return; // Shutdown may precede the queued check.
  bool updateCheckEnabled = AppSettings::updateCheckEnabled.get();
  if (updateCheckEnabled || showDialog_) {
    QNetworkRequest request{QUrl(ProjectMetadata::updateEndpoint())};
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(15000);
    reply_ = networkManagerProxy_->get(request);
    connect(reply_, &QIODevice::readyRead, this, [this]() {
      if (reply_->bytesAvailable() > 1024 * 1024) reply_->abort();
    });
    connect(reply_, &QNetworkReply::finished, this, &UpdateAppDialog::finishUpdatesChecking);
  } else {
    emit signalNewVersion();
  }
}
