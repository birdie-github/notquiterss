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
#include "widgets/databaseui.h"
#include "feeds/update/feedxml.h"
#include "widgets/appicon.h"
#include "feeddiscovery.h"
#include "feedcounters.h"
#include "feeddeletion.h"
#include "feedselectiontree.h"
#include "common/logfile.h"
#include "database/credentialstore.h"
#include "database/transaction.h"
#include "network/credentialscope.h"
#include "network/feedurl.h"
#include "network/networkpolicy.h"
#include "addfeedwizard.h"

#include "app/mainapplication.h"
#include "addfolderdialog.h"
#include "network/authenticationdialog.h"
#include "widgets/toolbutton.h"
#include "preferences/settings.h"
#include "widgets/wizardbackbutton.h"

#include <QDebug>
#include <QTimer>
#include <QDomDocument>
#include <QRegularExpression>

extern QString kCreateNewsTableQuery;

AddFeedWizard::AddFeedWizard(QWidget *parent, int curFolderId)
  : QWizard(parent),
    curFolderId_(curFolderId)
{
  setModal(true);
  setWindowFlags (windowFlags() & ~Qt::WindowContextHelpButtonHint);
  setWindowTitle(tr("Add Feed"));
  setWizardStyle(QWizard::ModernStyle);
  WizardBackButton::hide(this);
  setOptions(QWizard::HaveFinishButtonOnEarlyPages |
             QWizard::NoBackButtonOnStartPage);

  addPage(createUrlFeedPage());
  addPage(createNameFeedPage());

  updateFeeds_ = new UpdateFeeds(this, true);
  updateFeeds_->start();

  connect(button(QWizard::BackButton), &QAbstractButton::clicked, this, &AddFeedWizard::backButtonClicked);
  connect(button(QWizard::NextButton), &QAbstractButton::clicked, this, &AddFeedWizard::nextButtonClicked);
  connect(this, &QWizard::currentIdChanged, this, &AddFeedWizard::slotCurrentIdChanged, Qt::QueuedConnection);
  resize(400, 300);

  Settings settings;
  restoreGeometry(settings.value("addFeedWizard/geometry").toByteArray());
}

AddFeedWizard::~AddFeedWizard()
{
  Settings settings;
  settings.setValue("addFeedWizard/geometry", saveGeometry());

  updateFeeds_->disconnectObjects();
  delete updateFeeds_;
}

/*virtual*/ void AddFeedWizard::done(int result)
{
  // QWizard handles Finish itself. Only complete the dialog after commit.
  if (result == QDialog::Accepted) {
    if (selectedPage) {
      finish();
    } else {
      finishOn = true;
      addFeed();
    }
    return;
  }
  if (result == QDialog::Rejected || result == FeedSkipped) {
    // Leave the provisional row in place until the in-flight parser reports
    // its result. Cancel and Skip are already disabled during this step.
    if (feedId_ > 0 && !selectedPage && !page(0)->isEnabled()) return;
    const QString error = deleteFeed();
    if (!error.isEmpty()) qWarning().noquote() << "Unfinished subscription cleanup failed:" << error;
  }
  // Selection and skipping return control to the feed queue without
  // finishing the current subscription. Its page may still be incomplete.
  if (result == FeedsSelected || result == FeedSkipped)
    QDialog::done(result);
  else
    QWizard::done(result);
}

void AddFeedWizard::changeEvent(QEvent *event)
{
  QWizard::changeEvent(event);
  if (!firstActivation_ || event->type() != QEvent::ActivationChange || !isActiveWindow()) return;
  firstActivation_ = false;
  if (configuring_ || currentId() != 0 || !urlFeedEdit_->isEnabled() || !urlFeedEdit_->text().isEmpty())
    return;

  const QString text = QApplication::clipboard()->text();
  const QString prefix = text.left(8);
  if (prefix.startsWith("feed:", Qt::CaseInsensitive) ||
      prefix.contains("http://", Qt::CaseInsensitive) ||
      prefix.contains("https://", Qt::CaseInsensitive) ||
      prefix.contains("www.", Qt::CaseInsensitive) ||
      prefix.contains("feed://", Qt::CaseInsensitive) ||
      prefix.contains("file://", Qt::CaseInsensitive)) {
    urlFeedEdit_->setText(text);
    urlFeedEdit_->selectAll();
    urlFeedEdit_->setFocus();
  }
}

QWizardPage *AddFeedWizard::createUrlFeedPage()
{
  QWizardPage *page = new QWizardPage;
  page->setTitle(tr("Create New Feed"));
  page->setButtonText(QWizard::NextButton, tr("Choose Name and Folder…"));
  page->setButtonText(QWizard::FinishButton, tr("Add Feed", "button"));

  selectedPage = false;
  finishOn = false;

  urlFeedEdit_ = new LineEdit(this);
  urlFeedEdit_->setPlaceholderText("https://example.org/feed");

  titleFeedAsName_ = new QCheckBox(
        tr("Use the feed title as the display name"), this);
  titleFeedAsName_->setChecked(true);

  authentication_ = new QGroupBox(this);
  authentication_->setTitle(tr("Server requires authentication:"));
  authentication_->setCheckable(true);
  authentication_->setChecked(false);

  user_ = new LineEdit(this);
  pass_ = new LineEdit(this);
  pass_->setEchoMode(QLineEdit::Password);

  QGridLayout *authenticationLayout = new QGridLayout();
  authenticationLayout->addWidget(new QLabel(tr("Username:")), 0, 0);
  authenticationLayout->addWidget(user_, 0, 1);
  authenticationLayout->addWidget(new QLabel(tr("Password:")), 1, 0);
  authenticationLayout->addWidget(pass_, 1, 1);

  authentication_->setLayout(authenticationLayout);

  auto *iconWarning = new AppIcon::Label(this);
  iconWarning->setIcon(AppIcon::icon(":/icons/warning"));
  textWarning = new QLabel(this);
  textWarning->setTextFormat(Qt::PlainText);
  textWarning->setWordWrap(true);
  QFont font = textWarning->font();
  font.setBold(true);
  textWarning->setFont(font);

  QHBoxLayout *warningLayout = new QHBoxLayout();
  warningLayout->setContentsMargins(0, 0, 0, 0);
  warningLayout->addWidget(iconWarning);
  warningLayout->addWidget(textWarning, 1);

  warningWidget_ = new QWidget(this);
  warningWidget_->setLayout(warningLayout);

  progressBar_ = new QProgressBar(this);
  progressBar_->setObjectName("progressBar_");
  progressBar_->setTextVisible(false);
  progressBar_->setFixedHeight(15);
  progressBar_->setMinimum(0);
  progressBar_->setMaximum(0);
  progressBar_->setVisible(false);

  QVBoxLayout *layout = new QVBoxLayout;
  layout->addWidget(new QLabel(tr("Feed URL or website address:")));
  layout->addWidget(urlFeedEdit_);
  layout->addWidget(titleFeedAsName_);
  layout->addSpacing(10);
  layout->addWidget(authentication_);
  layout->addStretch(1);
  layout->addWidget(warningWidget_);
  layout->addWidget(progressBar_);
  page->setLayout(layout);

  connect(urlFeedEdit_, &QLineEdit::textChanged, this, &AddFeedWizard::urlFeedEditChanged);
  connect(titleFeedAsName_, &QAbstractButton::toggled, this, &AddFeedWizard::titleFeedAsNameToggled);

  return page;
}

QWizardPage *AddFeedWizard::createNameFeedPage()
{
  QWizardPage *page = new QWizardPage;
  page->setTitle(tr("Create New Feed"));
  page->setFinalPage(false);
  page->setButtonText(QWizard::FinishButton, tr("Add Feed", "button"));

  nameFeedEdit_ = new LineEdit(this);

  foldersTree_ = new QTreeWidget(this);
  FeedSelectionTree::configure(foldersTree_, QStringLiteral("foldersTree_"));

  QString treeError;
  if (!FeedSelectionTree::populateFolders(foldersTree_, QSqlDatabase::database(),
                                          tr("All Feeds"), curFolderId_, treeError)) {
    qWarning().noquote() << treeError;
  }

  ToolButton *newFolderButton = new ToolButton(this);
  newFolderButton->setIcon(AppIcon::icon(":/icons/item-add-small"));
  newFolderButton->setToolTip(tr("New Folder..."));
  newFolderButton->setAutoRaise(true);

  QHBoxLayout *newFolderLayout = new QHBoxLayout;
  newFolderLayout->setContentsMargins(0, 0, 0, 0);
  newFolderLayout->addWidget(newFolderButton);
  newFolderLayout->addStretch();
  QVBoxLayout *newFolderVLayout = new QVBoxLayout;
  newFolderVLayout->setContentsMargins(2, 2, 2, 2);
  newFolderVLayout->addStretch();
  newFolderVLayout->addLayout(newFolderLayout);

  foldersTree_->setLayout(newFolderVLayout);

  QVBoxLayout *layout = new QVBoxLayout;
  layout->addWidget(new QLabel(tr("Display name:")));
  layout->addWidget(nameFeedEdit_);
  layout->addWidget(new QLabel(tr("Location:")));
  layout->addWidget(foldersTree_);
  page->setLayout(layout);

  connect(nameFeedEdit_, &QLineEdit::textChanged, this, &AddFeedWizard::nameFeedEditChanged);
  connect(newFolderButton, &QAbstractButton::clicked, this, &AddFeedWizard::newFolder);

  return page;
}

void AddFeedWizard::configureFeed(const QString &url, int position, int total)
{
  configuring_ = true;
  setUrlFeed(url);
  page(1)->setSubTitle(url.toHtmlEscaped());
  setWindowTitle(tr("Create New Feed (%1 of %2)").arg(position).arg(total));
  if (position < total)
    page(1)->setButtonText(QWizard::FinishButton, tr("Add and Continue"));
  setOption(QWizard::HaveCustomButton1, total > 1);
  setButtonText(QWizard::CustomButton1, tr("Skip"));
  connect(button(QWizard::CustomButton1), &QAbstractButton::clicked, this, [this] { done(FeedSkipped); });
  QTimer::singleShot(0, this, &AddFeedWizard::nextButtonClicked);
}

void AddFeedWizard::setUrlFeed(const QString &feedUrl)
{
  urlFeedEdit_->setText(feedUrl);
}

void AddFeedWizard::urlFeedEditChanged(const QString& text)
{
  button(QWizard::NextButton)->setEnabled(
        NetworkPolicy::isRequestUrl(FeedUrl::normalize(text)));

  bool buttonEnable = false;
  if (titleFeedAsName_->isChecked() && NetworkPolicy::isRequestUrl(FeedUrl::normalize(text))) {
    buttonEnable = true;
  }
  warningWidget_->setVisible(false);
  button(QWizard::FinishButton)->setEnabled(buttonEnable);
}

void AddFeedWizard::titleFeedAsNameToggled(bool checked)
{
  button(QWizard::FinishButton)->setEnabled(
        checked && NetworkPolicy::isRequestUrl(FeedUrl::normalize(urlFeedEdit_->text())));
}

void AddFeedWizard::nameFeedEditChanged(const QString& text)
{
  button(QWizard::FinishButton)->setEnabled(!text.isEmpty());
}

void AddFeedWizard::backButtonClicked()
{
  const QString error = deleteFeed();
  nameFeedEdit_->clear();
  page(0)->setEnabled(true);
  selectedPage = false;
  if (!error.isEmpty()) failed(error);
}

void AddFeedWizard::nextButtonClicked()
{
  if (currentId() == 0) {
    finishOn = false;
    addFeed();
  }
}

void AddFeedWizard::addFeed()
{
  if (!page(0)->isEnabled()) return;
  const QString cleanupError = deleteFeed();
  if (!cleanupError.isEmpty()) {
    failed(cleanupError);
    return;
  }
  QUrl feedUrl = FeedUrl::normalize(urlFeedEdit_->text());
  if (!FeedUrl::confirm(this, feedUrl)) return;
  feedUrlString_ = feedUrl.toString();
  urlFeedEdit_->setText(feedUrlString_);

  if (feedUrl.host().isEmpty() && !feedUrl.isLocalFile()) {
    textWarning->setText(tr("Invalid URL"));
    warningWidget_->setVisible(true);
    return;
  }

  auto access = Database::tryAccess();
  if (!access.owns_lock()) return failed(DatabaseUi::busyMessage());
  QSqlQuery q;
  if (!q.prepare("SELECT id FROM feeds WHERE xmlUrl = ?")) return failed(q.lastError().text());
  q.addBindValue(feedUrlString_);
  if (!q.exec()) return failed(q.lastError().text());
  const bool duplicate = q.next();
  if (q.lastError().isValid()) return failed(q.lastError().text());
  q.finish();
  access.unlock();

  if (duplicate) {
    textWarning->setText(tr("Duplicate feed"));
    warningWidget_->setVisible(true);
  } else {
    button(QWizard::NextButton)->setEnabled(false);
    button(QWizard::CancelButton)->setEnabled(false);
    button(QWizard::FinishButton)->setEnabled(false);
    page(0)->setEnabled(false);
    showProgressBar();

    const QString credentials = authentication_->isChecked()
        ? CredentialScope::encodedUserInfo(user_->text(), pass_->text()) : QString();
    emit signalRequestUrl(0, feedUrlString_, QDateTime(), credentials);
  }
}

bool AddFeedWizard::insertFeed()
{
  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    failed(DatabaseUi::busyMessage());
    return false;
  }
  QSqlQuery q;
  if (!q.prepare("INSERT INTO feeds(xmlUrl, created, rowToParent, authentication, disableUpdate) "
                 "SELECT ?, ?, (SELECT count(*) FROM feeds WHERE parentId=0), ?, 1 "
                 "WHERE NOT EXISTS (SELECT 1 FROM feeds WHERE xmlUrl=?)")) {
    failed(q.lastError().text());
    return false;
  }
  q.addBindValue(feedUrlString_);
  q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
  q.addBindValue(int(authentication_->isChecked()));
  q.addBindValue(feedUrlString_);
  if (!q.exec()) { failed(q.lastError().text()); return false; }
  if (q.numRowsAffected() != 1) { failed(tr("Duplicate feed")); return false; }
  feedId_ = q.lastInsertId().toInt();
  return true;
}

QString AddFeedWizard::deleteFeed()
{
  if (feedId_ <= 0) return {};

  auto databaseAccess = Database::tryAccess();
  if (!databaseAccess.owns_lock())
    return tr("The database is busy. Please try again shortly.");

  QString error;
  if (!FeedDeletion::apply(QSqlDatabase::database(), {feedId_}, error))
    return tr("Could not remove the unfinished subscription. %1").arg(error);

  feedId_ = 0;
  return {};
}

void AddFeedWizard::slotCurrentIdChanged(int idPage)
{
  if (idPage == 0)
    urlFeedEditChanged(urlFeedEdit_->text());
  else if (idPage == 1)
    nameFeedEditChanged(nameFeedEdit_->text());
}

/*virtual*/ bool AddFeedWizard::validateCurrentPage()
{
  if (!selectedPage) {
    return false;
  }
  return true;
}

void AddFeedWizard::showProgressBar()
{
  progressBar_->show();
  QTimer::singleShot(250, this, &AddFeedWizard::slotProgressBarUpdate);
}

void AddFeedWizard::slotProgressBarUpdate()
{
  progressBar_->update();
  if (progressBar_->isVisible())
    QTimer::singleShot(250, this, &AddFeedWizard::slotProgressBarUpdate);
}

void AddFeedWizard::failed(const QString &message)
{
  progressBar_->hide();
  page(0)->setEnabled(true);
  selectedPage = false;
  finishOn = false;
  button(QWizard::CancelButton)->setEnabled(true);
  urlFeedEditChanged(urlFeedEdit_->text());
  textWarning->setText(message);
  warningWidget_->setVisible(true);
  // Measure the whole page once the wrapped warning has its final width.
  QTimer::singleShot(0, this, [this] {
    const QWidget *urlPage = page(0);
    if (currentPage() != urlPage || !warningWidget_->isVisible()) return;
    const int missing = urlPage->layout()->totalHeightForWidth(urlPage->width()) - urlPage->height();
    if (missing > 0) resize(width(), height() + missing);
  });
}

void AddFeedWizard::getUrlDone(int result, int id, QString, QString error, QByteArray data,
                               QDateTime dtReply, QString codecName, QUrl effective, QString mimeType)
{
  if (id != 0) return; // Probe completions belong to the discovery dialog.
  const bool blockedPage = result == RequestFeed::BrowserVerification && !configuring_ &&
      NetworkPolicy::isHttpUrl(effective);
  if (!blockedPage && (result < 0 || data.isEmpty())) {
    failed(error.isEmpty() ? tr("Request failed") : error);
    return;
  }
  QDomDocument doc;
  int line, column;
  if (!blockedPage && FeedXml::parse(doc, FeedXml::decode(data, codecName), error, line, column) &&
      FeedXml::isFeed(doc)) {
    if (!insertFeed()) return;
    if (configuring_) button(QWizard::CustomButton1)->setEnabled(false);
    emit xmlReadyParse(data, feedId_, dtReply, codecName);
    return;
  }

  const QByteArray prefix = data.left(512).trimmed().toLower();
  if (configuring_ || !NetworkPolicy::isHttpUrl(effective) ||
      !(blockedPage || mimeType == "text/html" || mimeType == "application/xhtml+xml" ||
        prefix.startsWith("<!doctype html") || prefix.startsWith("<html"))) {
    failed(tr("The server returned content that is not a valid RSS or Atom feed."));
    return;
  }

  // Snapshot subscriptions once, without holding database access during probing.
  QSet<QString> subscriptions;
  {
    auto access = Database::tryAccess();
    if (!access.owns_lock()) return failed(DatabaseUi::busyMessage());
    QSqlQuery q;
    if (!q.exec(QStringLiteral("SELECT xmlUrl FROM feeds WHERE xmlUrl!=''")))
      return failed(q.lastError().text());
    while (q.next()) subscriptions.insert(q.value(0).toString());
    if (q.lastError().isValid()) return failed(q.lastError().text());
  }

  // Discovery has its own progress display. The initial page request is done.
  progressBar_->hide();
  FeedDiscovery discovery(data, codecName, effective, QUrl(feedUrlString_), scanId_--, subscriptions, blockedPage, this);
  auto *worker = updateFeeds_->requestFeed_;
  connect(&discovery, &FeedDiscovery::stopRequests, worker, &RequestFeed::stopRequest);
  connect(&discovery, &FeedDiscovery::requestUrl, worker, &RequestFeed::requestUrl);
  connect(worker, &RequestFeed::getUrlDone, &discovery, &FeedDiscovery::received);
  const int choice = discovery.exec();
  QMetaObject::invokeMethod(worker, &RequestFeed::stopRequest, Qt::QueuedConnection);
  if (choice == QDialog::Accepted && !mainApp->isClosing()) {
    selectedUrls_ = discovery.selection();
    done(FeedsSelected);
  } else {
    failed(QString());
    warningWidget_->hide();
  }
}

void AddFeedWizard::slotUpdateFeed(int feedId, bool, int newCount, const QString &status)
{
  if (feedId_ <= 0 || feedId != feedId_) return;
  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    QTimer::singleShot(50, this, [this, feedId, newCount, status] {
      slotUpdateFeed(feedId, false, newCount, status);
    });
    return;
  }
  qDebug() << "ParseDone: " << LogFile::urlForLog(QUrl(feedUrlString_));
  if (configuring_) button(QWizard::CustomButton1)->setEnabled(true);
  if (status != QLatin1String("0")) {
    QString error = status;
    if (status.section(' ', 0, 0).toInt() < 0) error = status.section(' ', 1);
    if (error.isEmpty()) error = tr("Could not import the feed.");

    const QString cleanupError = deleteFeed();
    if (!cleanupError.isEmpty()) error += QLatin1Char('\n') + cleanupError;
    failed(error);
    return;
  }

  selectedPage = true;
  newCount_ = newCount;

  if (titleFeedAsName_->isChecked()) {
    QSqlQuery q;
    q.exec(QString("SELECT title FROM feeds WHERE id=='%1'").arg(feedId));
    if (q.first()) nameFeedEdit_->setText(q.value(0).toString());
    nameFeedEdit_->selectAll();
    nameFeedEdit_->setFocus();
  }
  access.unlock();
  if (!finishOn) {
    button(QWizard::CancelButton)->setEnabled(true);
    next();
  } else {
    finish();
  }
  progressBar_->hide();
}

void AddFeedWizard::finish()
{
  QSqlDatabase db = QSqlDatabase::database();
  feedParentId_ = FeedSelectionTree::currentFolderId(foldersTree_);
  const bool auth = authentication_->isChecked();
  QString error;
  auto access = Database::tryAccess();
  if (!access.owns_lock()) error = DatabaseUi::busyMessage();
  if (!access.owns_lock() || !DbTransaction::run(db, "Finish subscription", [&](QSqlQuery &q) {
    if (!FeedCounters::renumberSiblings(db, 0, feedId_, nullptr, &error)) return false;
    if (!q.prepare("SELECT htmlUrl, (SELECT count(*) FROM feeds WHERE parentId=? AND id!=?) "
                   "FROM feeds WHERE id=? AND xmlUrl=? AND disableUpdate=1")) return false;
    q.addBindValue(feedParentId_);
    q.addBindValue(feedId_);
    q.addBindValue(feedId_);
    q.addBindValue(feedUrlString_);
    if (!q.exec() || !q.next()) return false;
    htmlUrlString_ = q.value(0).toString();
    const int row = q.value(1).toInt();
    q.finish();

    if (auth && !CredentialStore::insertIfMissing(db, CredentialScope::feed(QUrl(feedUrlString_)),
                                                  user_->text(), pass_->text())) {
      error = tr("Could not save feed credentials.");
      return false;
    }
    if (!q.prepare("UPDATE feeds SET text=?, parentId=?, rowToParent=?, authentication=?, "
                   "disableUpdate=0 WHERE id=?")) return false;
    q.addBindValue(nameFeedEdit_->text());
    q.addBindValue(feedParentId_);
    q.addBindValue(row);
    q.addBindValue(int(auth));
    q.addBindValue(feedId_);
    return q.exec() && q.numRowsAffected() == 1;
  }, &error)) {
    if (access.owns_lock()) access.unlock();
    // The one-page Finish path disabled navigation during discovery.
    if (currentId() == 0) {
      button(QWizard::CancelButton)->setEnabled(true);
      next();
    }
    QMessageBox::warning(this, tr("Error"), error);
    return;
  }
  access.unlock();
  QWizard::done(QDialog::Accepted);
}

/*! \brief Adding new folder **************************************************/
void AddFeedWizard::newFolder()
{
  const int selectedFolderId = FeedSelectionTree::currentFolderId(foldersTree_);
  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  QPointer<AddFolderDialog> addFolderDialog = new AddFolderDialog(this, selectedFolderId);
  access.unlock();

  const int result = addFolderDialog->exec();
  if (!addFolderDialog) return;
  if (result == QDialog::Rejected) {
    delete addFolderDialog;
    return;
  }

  const int folderId = addFolderDialog->folderId_;
  const QString folderText = addFolderDialog->nameFeedEdit_->text();
  const int parentId = FeedSelectionTree::currentFolderId(addFolderDialog->foldersTree_);

  const QList<QTreeWidgetItem *> treeItems =
      foldersTree_->findItems(QString::number(parentId),
                              Qt::MatchFixedString | Qt::MatchRecursive,
                              1);
  if (!treeItems.isEmpty()) {
    auto *treeWidgetItem = new QTreeWidgetItem(QStringList{folderText, QString::number(folderId)});
    treeWidgetItem->setData(0, FeedSelectionTree::IsFeedRole, false);
    treeWidgetItem->setIcon(0, AppIcon::icon(QStringLiteral(":/icons/folder")));
    treeItems.at(0)->addChild(treeWidgetItem);
    foldersTree_->setCurrentItem(treeWidgetItem);
  }

  delete addFolderDialog;
}
