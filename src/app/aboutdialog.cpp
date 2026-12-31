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
#include "common/common.h"
#include "aboutdialog.h"
#include "backup/databasebackup.h"
#include "database/databasestatistics.h"
#include <QGroupBox>
#include <QHeaderView>
#include <QLocale>
#include <QSqlDatabase>
#include <QTreeWidget>
#include <utility>
#include "platform/filemanager.h"
#include <QMap>
#include <QMouseEvent>
#include <QTextBrowser>
#include <QTextTable>
#include "articles/rendering/articlecontent.h"
#ifdef NQRSS_ENABLE_DONATE_BUTTON
#include "widgets/donatebutton.h"
#endif
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QPalette>
#include <QStringList>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include "mainapplication.h"
#include "preferences/settings.h"
#include "projectmetadata.h"
#include "globals.h"

#include <sqlite3.h>

namespace {
class InformationBrowser final : public QTextBrowser
{
protected:
  void mouseMoveEvent(QMouseEvent *event) override
  {
    QTextBrowser::mouseMoveEvent(event);
    setHoveredPath(anchorAt(event->pos()), event->pos());
  }

  bool viewportEvent(QEvent *event) override
  {
    if (event->type() == QEvent::Leave) setHoveredPath(QString());
    return QTextBrowser::viewportEvent(event);
  }

private:
  void setHoveredPath(const QString &href, const QPoint &pos = QPoint())
  {
    if (href == hovered_) return;
    hovered_ = href;
    if (href.isEmpty()) {
      setExtraSelections({});
      return;
    }
    QTextEdit::ExtraSelection hover;
    hover.cursor = cursorForPosition(pos);
    hover.cursor.movePosition(QTextCursor::StartOfBlock);
    hover.cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    hover.format.setForeground(palette().brush(QPalette::Link));
    hover.format.setFontUnderline(true);
    setExtraSelections({hover});
  }

  QString hovered_;
};
}

AboutDialog::AboutDialog(QWidget *parent) :
  Dialog(parent, Qt::MSWindowsFixedSizeDialogHint)
{
  setWindowTitle(tr("About"));
  setObjectName("AboutDialog");
  setMinimumWidth(480);

  QTabWidget *tabWidget = new QTabWidget();

  const auto link = [](const QString &url, const QString &label) {
    return QStringLiteral(R"(<a href="%1">%2</a>)")
        .arg(url.toHtmlEscaped(), label.toHtmlEscaped());
  };
  const QString appName = QCoreApplication::applicationName().toHtmlEscaped();
  const QString version = QStringLiteral("%1 <b>%2</b> (%3)")
      .arg(tr("Version").toHtmlEscaped(), QCoreApplication::applicationVersion().toHtmlEscaped(),
           ProjectMetadata::releaseDate().toHtmlEscaped());
  const QString revision = ProjectMetadata::revision();
  const QString revisionLine = revision.isEmpty() ? QString()
      : QStringLiteral("<br>%1 %2").arg(tr("Revision").toHtmlEscaped(), revision.toHtmlEscaped());
  const QString dependencies = tr("Uses ").toHtmlEscaped()
      + QStringLiteral("Qt-%1, SQLite-%2").arg(QT_VERSION_STR, SQLITE_VERSION);
  const QString originalProjectName = QStringLiteral("QuiteRSS Project");
  QString originalCredit = ProjectMetadata::originalCopyright().toHtmlEscaped();
  originalCredit.replace(originalProjectName,
                         link(ProjectMetadata::originalProjectUrl(), originalProjectName));
  const QStringList links{
    link(ProjectMetadata::homepageUrl(), tr("Homepage")),
    link(QStringLiteral("mailto:") + ProjectMetadata::email(), tr("E-mail")),
    link(ProjectMetadata::releasesUrl(), tr("Releases"))
  };

  const QString appInfo = QStringLiteral(R"html(
<html>
<head><style>a { color: %9; text-decoration: none; }</style></head>
<body>
<center>
  <img src=":/icons/application-256" width="128" height="128">
  <br><b>%1</b>
  <p>%2%3</p>
  <br>%4
  <p>%5</p>
  <p>%6</p>
  <p>%7</p>
  <p>%8</p>
</center>
</body>
</html>
)html").arg(appName, version, revisionLine,
            tr("%1 is an open-source, cross-platform RSS/Atom news feed reader")
                .arg(QCoreApplication::applicationName()).toHtmlEscaped(),
            dependencies, originalCredit,
            ProjectMetadata::copyright().toHtmlEscaped(), links.join(QStringLiteral(" · ")),
            palette().color(QPalette::Link).name());
  QLabel *infoLabel = new QLabel(appInfo);
  infoLabel->setOpenExternalLinks(false);
  connect(infoLabel, &QLabel::linkActivated, this, [](const QString &link) {
    const QUrl url(link);
    if (ArticleContent::isExternalLink(url)) mainApp->openExternalUrl(url);
  });
  infoLabel->setTextInteractionFlags(Qt::TextBrowserInteraction);

  auto *mainWidget = new QWidget();
  auto *versionLayout = new QVBoxLayout(mainWidget);
  versionLayout->addWidget(infoLabel, 1);

#ifdef NQRSS_ENABLE_DONATE_BUTTON
  auto *donateButton = new DonateButton(mainWidget);
  versionLayout->addWidget(donateButton, 0, Qt::AlignHCenter);
  connect(donateButton, &QPushButton::clicked, this, [this] {
    mainApp->openDonationPage(this);
  });
#endif

  tabWidget->addTab(mainWidget, tr("Version"));

  auto addReadOnlyTextTab = [&tabWidget](const QString &title) {
    auto *tab = new QWidget(tabWidget);
    auto *layout = new QHBoxLayout(tab);
    auto *edit = new QTextEdit(tab);
    edit->setReadOnly(true);
    layout->addWidget(edit);
    tabWidget->addTab(tab, title);
    return edit;
  };

  addReadOnlyTextTab(tr("Authors"))->setPlainText(Common::readAllFileContents(":/file/AUTHORS"));

  QString supportersText = tr("Thank you to everyone who has supported %1 with a donation.")
      .arg(QCoreApplication::applicationName());
  supportersText += QStringLiteral("\n");
  const auto supporterNames = Common::readAllFileContents(":/file/SUPPORTERS").split('\n');
  for (const QString &line : supporterNames) {
    const QString name = line.trimmed();
    if (!name.isEmpty())
      supportersText += QStringLiteral("\n• ") + name;
  }
  addReadOnlyTextTab(tr("Supporters"))->setPlainText(supportersText);

  addReadOnlyTextTab(tr("License"))->setPlainText(Common::readAllFileContents(":/file/COPYING"));

  Settings settings;
  const QString overridesPath = globals.overrides().path();
  const bool overridesMissing = !QFileInfo::exists(overridesPath);
  QString overridesTooltip;
  if (overridesMissing) {
    const QString sample = QDir::cleanPath(
        QDir(mainApp->resourcesDir()).filePath("overrides.ini.sample"));
    overridesTooltip = tr("File not found. Copy %1 to %2, then edit it and restart the application.")
        .arg(QDir::toNativeSeparators(sample), QDir::toNativeSeparators(overridesPath));
  } else if (!globals.overrides().error().isEmpty()) {
    overridesTooltip = globals.overrides().error();
  } else if (!globals.overrides().loaded()) {
    overridesTooltip = tr("Restart the application to load this file.");
  }
  auto *informationPage = new QWidget(tabWidget);
  auto *informationLayout = new QVBoxLayout(informationPage);
  const int informationIndex = tabWidget->addTab(informationPage, tr("Information"));
  auto *database = new QGroupBox(tr("Database"), informationPage);
  auto *databaseLayout = new QVBoxLayout(database);
  auto *summary = new QLabel(tr("Calculating…"), database);
  summary->setTextFormat(Qt::PlainText);
  summary->setWordWrap(true);
  summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
  databaseLayout->addWidget(summary);
  auto *ranking = new QLabel(tr("Top 5 feeds by estimated article storage"), database);
  ranking->setToolTip(tr("Size includes stored article text and binary data, including deleted articles. "
                         "Share is relative to all article data. SQLite indexes and overhead are excluded."));
  databaseLayout->addWidget(ranking);
  auto *feeds = new QTreeWidget(database);
  feeds->setRootIsDecorated(false);
  feeds->setUniformRowHeights(true);
  feeds->setAlternatingRowColors(true);
  feeds->setSelectionMode(QAbstractItemView::NoSelection);
  feeds->setHeaderLabels({tr("Feed"), tr("Articles"), tr("Size"), tr("Share")});
  feeds->header()->setStretchLastSection(false);
  feeds->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int column = 1; column < 4; ++column)
    feeds->header()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
  feeds->setFixedHeight(feeds->header()->sizeHint().height() +
                        5 * (feeds->fontMetrics().height() + 4) + 2 * feeds->frameWidth());
  databaseLayout->addWidget(feeds);
  informationLayout->addWidget(database);

  auto *information = new InformationBrowser();
  informationLayout->addWidget(information, 1);
  information->setMinimumHeight(7 * information->fontMetrics().lineSpacing());
  information->setOpenLinks(false);

  const bool memory = mainApp->storeDBMemory();
  auto *stats = new DatabaseStatistics(QSqlDatabase::database().databaseName(), memory, database);
  connect(tabWidget, &QTabWidget::currentChanged, database,
          [stats, informationIndex](int index) {
    if (index == informationIndex && !stats->isRunning() && !stats->isFinished())
      stats->start(QThread::LowPriority);
  });
  connect(stats, &QThread::finished, database, [stats, memory, summary, ranking, feeds] {
    const QLocale locale;
    const QFileInfo file(mainApp->dbFileName());
    QStringList lines;
    lines << tr("File size: %1").arg(file.isFile() ? locale.formattedDataSize(file.size(), 2)
                                                  : tr("Not saved yet"));
    if (!stats->complete) {
      lines << tr("Database statistics unavailable.");
      ranking->hide();
      feeds->hide();
      summary->setText(lines.join(QLatin1Char('\n')));
      return;
    }
    if (memory)
      lines.last() += tr("    In memory: %1").arg(locale.formattedDataSize(stats->databaseBytes, 2));
    lines << tr("Reusable space: %1    Articles: %2    Subscriptions: %3")
             .arg(locale.formattedDataSize(stats->reusableBytes, 2),
                  locale.toString(stats->articles), locale.toString(stats->subscriptions));
    summary->setText(lines.join(QLatin1Char('\n')));
    for (const auto &feed : std::as_const(stats->largest)) {
      const QString name = feed.unknown ? tr("Unknown feed") :
                           feed.name.isEmpty() ? tr("Unnamed feed") : feed.name;
      const double share = stats->articleBytes ? 100.0 * feed.bytes / stats->articleBytes : 0;
      auto *item = new QTreeWidgetItem(feeds, {name, locale.toString(feed.articles),
          locale.formattedDataSize(feed.bytes, 2), tr("%1%").arg(locale.toString(share, 'f', 1))});
      item->setToolTip(0, QStringLiteral("<qt>%1</qt>").arg(name.toHtmlEscaped()));
      for (int column = 1; column < 4; ++column)
        item->setTextAlignment(column, Qt::AlignRight | Qt::AlignVCenter);
    }
    if (stats->largest.isEmpty()) {
      ranking->setText(tr("No articles stored."));
      feeds->hide();
    }
  }, Qt::QueuedConnection);

  enum class Action { Directory, Reveal, Open };
  struct Entry {
    QString label;
    QString path;
    Action action;
    QString tooltip;
    bool strikeOut = false;
  };
  const QList<Entry> entries{
    {tr("Application directory:"), QCoreApplication::applicationDirPath(), Action::Directory, {}},
    {tr("Resource directory:"), mainApp->resourcesDir(), Action::Directory, {}},
    {tr("Data directory:"), mainApp->dataDir(), Action::Directory, {}},
    {tr("Backup directory:"), DatabaseBackup::directory(), Action::Directory, {}},
    {tr("Database file:"), mainApp->dbFileName(), Action::Reveal, {}},
    {tr("Settings file:"), settings.fileName(), Action::Open, {}},
    {tr("Website overrides:"), overridesPath, Action::Open, overridesTooltip, overridesMissing},
    {tr("Log file:"), QDir(mainApp->dataDir()).filePath(ProjectMetadata::log()), Action::Open, {}}
  };

  QTextTableFormat layout;
  layout.setBorder(0);
  layout.setCellSpacing(2);
  QTextTable *table = information->textCursor().insertTable(entries.size(), 2, layout);
  // Keep paths as literal text. Only internal row links can launch an action.
  QMap<QUrl, int> pathRows;
  for (int row = 0; row < entries.size(); ++row) {
    const Entry &entry = entries.at(row);
    table->cellAt(row, 0).firstCursorPosition().insertText(entry.label + QLatin1Char(' '));
    QTextCharFormat format;
    format.setFontStrikeOut(entry.strikeOut);
    if (!entry.tooltip.isEmpty())
      format.setToolTip(QStringLiteral("<qt>") + entry.tooltip.toHtmlEscaped() + QStringLiteral("</qt>"));
    const QFileInfo info(entry.path);
    if (entry.action == Action::Directory ? info.isDir() : info.isFile()) {
      const QUrl url(QStringLiteral("path:%1").arg(row));
      pathRows.insert(url, row);
      format.setAnchor(true);
      format.setAnchorHref(url.toString());
    }
    table->cellAt(row, 1).firstCursorPosition().insertText(entry.path, format);
  }
  information->moveCursor(QTextCursor::Start);

  connect(information, &QTextBrowser::anchorClicked, information, [entries, pathRows](const QUrl &url) {
    const int row = pathRows.value(url, -1);
    if (row < 0) return;
    const Entry &entry = entries.at(row);
    const QFileInfo info(entry.path);
    if (entry.action == Action::Directory) {
      if (info.isDir()) FileManager::openDirectory(entry.path);
    } else if (info.isFile()) {
      if (entry.action == Action::Reveal ||
          !QDesktopServices::openUrl(QUrl::fromLocalFile(entry.path)))
        FileManager::showFile(entry.path);
    }
  });

  pageLayout->addWidget(tabWidget);

  buttonBox->addButton(QDialogButtonBox::Close);
}
