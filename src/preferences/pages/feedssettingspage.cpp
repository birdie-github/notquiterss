// SPDX-License-Identifier: GPL-3.0-or-later
#include "common/tooltip.h"
#include "feedssettingspage.h"
#include "feeds/update/feeddate.h"
#include "widgets/appicon.h"
#include "widgets/databaseui.h"

#include "app/mainapplication.h"
#include "preferences/optionsdialog.h"
#include "preferences/optionspagebuilder.h"
#include "preferences/settings.h"
#include "widgets/lineedit.h"

#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionGroupBox>
#include <QTextDocument>
#include <QToolButton>
#include <QToolTip>
#include <utility>

namespace {
// Show a tooltip only on the group box's own title/checkbox so child controls
// without tooltips do not inherit it.
class GroupTitleToolTipFilter final : public QObject
{
public:
  GroupTitleToolTipFilter(QGroupBox *box, QString tooltip)
    : QObject(box)
    , box_(box)
    , tooltip_(ToolTip::wrap(tooltip))
  {
  }

protected:
  bool eventFilter(QObject *watched, QEvent *event) override
  {
    if (watched != box_ || event->type() != QEvent::ToolTip) return false;
    auto *help = static_cast<QHelpEvent *>(event);
    if (box_->childAt(help->pos())) return false;
    QStyleOptionGroupBox opt;
    opt.initFrom(box_);
    opt.text = box_->title();
    opt.lineWidth = 1;
    opt.textAlignment = box_->alignment();
    opt.subControls = QStyle::SC_GroupBoxFrame | QStyle::SC_GroupBoxLabel;
    if (box_->isCheckable()) opt.subControls |= QStyle::SC_GroupBoxCheckBox;
    const QStyle::SubControl hit = box_->style()->hitTestComplexControl(
        QStyle::CC_GroupBox, &opt, help->pos(), box_);
    if (hit == QStyle::SC_GroupBoxCheckBox || hit == QStyle::SC_GroupBoxLabel) {
      QToolTip::showText(help->globalPos(), tooltip_, box_);
      return true;
    }
    return false;
  }

private:
  QGroupBox *box_;
  QString tooltip_;
};
}

QString FeedsSettingsPage::formatPattern(const QComboBox *combo)
{
  const QString text = combo->currentText();
  return text == combo->itemText(0) || text.trimmed().isEmpty() ? QString() : text;
}

FeedsSettingsPage::FeedsSettingsPage(QSqlDatabase db,
                                     std::function<bool()> isPageActive,
                                     QWidget *parent,
                                     QVector<OptionSearchEntry> *searchEntries,
                                     int pageIndex)
  : QTabWidget(parent)
  , db_(std::move(db))
  , isPageActive_(std::move(isPageActive))
{
  OptionsPageBuilder::populateTabs(this, pageIndex, searchEntries, {
    {OptionsDialog::tr("General"), [this](OptionsPageBuilder &b) {
      b.check(updateFeedsStartUp_, OptionsDialog::tr("Automatically update feeds on startup"),
              OptionsDialog::tr("Refresh enabled feeds immediately when the application starts. "
                    "Otherwise, overdue scheduled feeds are checked after one minute."),
              QStringLiteral("refresh sync fetch launch"));
      b.row([this](OptionsRowBuilder &r) {
        r.check(updateFeedsEnable_, OptionsDialog::tr("Automatically update feeds every"),
                OptionsDialog::tr("Time spent with the application closed counts toward the interval. "
                      "Overdue feeds are refreshed after a one-minute startup grace period."),
                QStringLiteral("refresh sync fetch interval timer schedule"));
        r.spin(updateFeedsInterval_, 1, 9999);
        r.combo(updateIntervalType_, {OptionsDialog::tr("seconds"), OptionsDialog::tr("minutes"), OptionsDialog::tr("hours")});
        OptionsPageBuilder::bindEnabled(updateFeedsEnable_, {updateFeedsInterval_, updateIntervalType_});
      }, QMargins(0, 0, 0, 0));
      b.spacing(10);

      b.label(OptionsDialog::tr("Action when opening a feed:"));
      b.grid(QMargins(15, 0, 0, 10), 1, [this](OptionsGridBuilder &g) {
        g.radio(0, 0, positionLastNews_, OptionsDialog::tr("Focus the last opened article"), QStringLiteral("open feed select"));
        g.check(0, 1, openArticleOnFeedSelection_, OptionsDialog::tr("Open the article"), QString(), QStringLiteral("open feed"));
        g.radio(1, 0, positionFirstNews_, OptionsDialog::tr("Focus the first article in the list"), QStringLiteral("open feed select"));
        g.radio(2, 0, positionUnreadNews_, OptionsDialog::tr("Focus the first unread article"), QStringLiteral("open feed select"));
        g.radio(3, 0, nottoOpenNews_, OptionsDialog::tr("Do nothing"), QStringLiteral("open feed"));
        connect(nottoOpenNews_, &QAbstractButton::toggled, openArticleOnFeedSelection_, &QWidget::setDisabled);
      });

      using Action = AppSettings::FeedDoubleClick;
      b.comboRow(feedDoubleClickAction_, OptionsDialog::tr("Double-click action:"), {},
                 QStringLiteral("feed mouse double click update tab homepage browser mark read properties"),
                 OptionsDialog::tr("Applies to feeds. Double-clicking a folder expands or collapses it."));
      feedDoubleClickAction_->addItem(OptionsDialog::tr("Update feed"), int(Action::Update));
      feedDoubleClickAction_->addItem(OptionsDialog::tr("Open in new tab"), int(Action::NewTab));
      feedDoubleClickAction_->addItem(OptionsDialog::tr("Open homepage in browser"), int(Action::Homepage));
      feedDoubleClickAction_->addItem(OptionsDialog::tr("Mark all articles as read"), int(Action::MarkRead));
      feedDoubleClickAction_->addItem(OptionsDialog::tr("Show feed properties"), int(Action::Properties));
      feedDoubleClickAction_->addItem(OptionsDialog::tr("Do nothing"), int(Action::Nothing));

      b.check(markIdenticalNewsRead_, OptionsDialog::tr("Automatically mark identical news as read"), QString(),
              QStringLiteral("duplicate dedup crosspost"));
      b.spacing(15);

      b.group(avoidedOldNewsDateOn_, OptionsDialog::tr("Do not add articles published before this date to the database:"),
              true, [this](OptionsPageBuilder &grp) {
        avoidedOldNewsDate_ = new QCalendarWidget();
        avoidedOldNewsDate_->setSelectedDate(QDate::currentDate());
        avoidedOldNewsDate_->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
        avoidedOldNewsDate_->setHorizontalHeaderFormat(QCalendarWidget::SingleLetterDayNames);
        grp.addWidget(avoidedOldNewsDate_);
        grp.stretch();
      }, Qt::Horizontal, QMargins(5, 5, 5, 5), QStringLiteral("date cutoff filter ignore old"));
      avoidedOldNewsDateOn_->setChecked(false);
      b.stretch();
    }},
    {OptionsDialog::tr("Display"), [this](OptionsPageBuilder &b) {
      b.check(alternatingRowColorsNews_, OptionsDialog::tr("Alternating row background colors"), QString(),
              QStringLiteral("zebra striping"));
      b.spacing(10);
      b.check(simplifiedDateTime_, OptionsDialog::tr("Simplified date and time format"), QString(),
              QStringLiteral("today yesterday relative"));

      const QString dateLabel = OptionsDialog::tr("Date display format:");
      const QString timeLabel = OptionsDialog::tr("Time display format:");
      b.grid(QMargins(15, 0, 5, 0), 2, [&](OptionsGridBuilder &g) {
        const auto addFormat = [&](int row, const QString &title, QComboBox *&box,
                                   FeedDate::Display part, const QStringList &patterns) {
          auto *label = new QLabel(title);
          box = new QComboBox();
          label->setBuddy(box);
          box->setEditable(true);
          box->setInsertPolicy(QComboBox::NoInsert);
          box->setCompleter(nullptr);
          box->addItem(OptionsDialog::tr("System default"), QString());
          for (const QString &pattern : patterns) box->addItem(pattern, pattern);
          auto *preview = new QLabel();
          preview->setTextFormat(Qt::PlainText);
          preview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
          preview->setMinimumWidth(preview->fontMetrics().horizontalAdvance(QStringLiteral("00/00/0000")));
          const auto refresh = [box, preview, part] {
            const QString pattern = formatPattern(box);
            const QString text = FeedDate::display(QDateTime::currentDateTime(), part, pattern, pattern);
            preview->setText(text);
            preview->setToolTip(Qt::convertFromPlainText(text));
          };
          connect(box, &QComboBox::editTextChanged, preview, refresh);
          refresh();
          g.addWidget(row, 0, label);
          g.addWidget(row, 1, box);
          g.addWidget(row, 2, preview);
        };
        addFormat(0, dateLabel, formatDate_, FeedDate::Display::Date,
                  QStringLiteral("M/d/yyyy|MM/dd/yyyy|MMM d, yyyy|MMMM d, yyyy|ddd, MMM d|"
                                 "dd/MM/yyyy|dd.MM.yy|dd.MM.yyyy|dd. MMM. yyyy|dd. MMMM yyyy|"
                                 "yy-MM-dd|yyyy-MM-dd").split(QLatin1Char('|')));
        addFormat(1, timeLabel, formatTime_, FeedDate::Display::Time,
                  QStringLiteral("h:mm AP|h:mm:ss AP|hh:mm AP|hh:mm:ss AP|HH:mm|HH:mm:ss|hh:mm|hh:mm:ss")
                      .split(QLatin1Char('|')));
        auto *help = new QPushButton(OptionsDialog::tr("Formatting help…"));
        connect(help, &QPushButton::clicked, this, [this, help] {
          QMessageBox::information(this, help->text(), OptionsDialog::tr(
              "Choose a preset or type a format. Clear the field to use your system settings.\n\n"
              "d, dd: day (3, 03)\nddd, dddd: weekday (Fri, Friday)\n"
              "M, MM: month (7, 07)\nMMM, MMMM: month name (Jul, July)\n"
              "yy, yyyy: year (26, 2026)\n\n"
              "H, HH: 24-hour clock (9, 09)\nh, hh: use with AP for a 12-hour clock\n"
              "mm: minutes   ss: seconds   AP: AM or PM\n\n"
              "Use single quotes around literal text. Names follow your system locale."));
        });
        g.addWidget(2, 1, help, Qt::AlignLeft);
      });
      b.registerSearch(formatDate_, dateLabel, QString(), QStringLiteral("timestamp date format"));
      b.registerSearch(formatTime_, timeLabel, QString(), QStringLiteral("clock hour time format"));
      b.spacing(10);

      b.comboRow(mainNewsFilter_, OptionsDialog::tr("Default article filter:"), {},
                 QStringLiteral("unread starred"));
      const QPair<QString, const char *> filterItems[] = {
        {OptionsDialog::tr("Show All"), "filterNewsAll_"},
        {OptionsDialog::tr("Show New"), "filterNewsNew_"},
        {OptionsDialog::tr("Show Unread"), "filterNewsUnread_"},
        {OptionsDialog::tr("Show Starred"), "filterNewsStar_"},
        {OptionsDialog::tr("Show Not Starred"), "filterNewsNotStarred_"},
        {OptionsDialog::tr("Show Unread or Starred"), "filterNewsUnreadStar_"},
        {OptionsDialog::tr("Show Last Day"), "filterNewsLastDay_"},
        {OptionsDialog::tr("Show Last 7 Days"), "filterNewsLastWeek_"},
      };
      for (const auto &entry : filterItems) {
        mainNewsFilter_->addItem(entry.first, QLatin1String(entry.second));
      }
      b.spacing(10);

      const QString styleLabel = OptionsDialog::tr("Article style sheet:");
      b.label(styleLabel);
      b.grid(QMargins(15, 0, 5, 10), -1, [this](OptionsGridBuilder &g) {
        styleSheetNewsEdit_ = new LineEdit();
        styleSheetNewsEdit_->setPlaceholderText(OptionsDialog::tr("Built-in stylesheet"));
        auto *styleSheetNewsButton = new QPushButton(OptionsDialog::tr("Browse..."));
        connect(styleSheetNewsButton, &QAbstractButton::clicked,
                this, &FeedsSettingsPage::selectionUserStyleNews);
        g.addWidget(0, 0, styleSheetNewsEdit_);
        g.addWidget(0, 1, styleSheetNewsButton, Qt::AlignRight);
      });
      b.registerSearch(styleSheetNewsEdit_, styleLabel, QString(),
                       QStringLiteral("css theme custom style"));
      b.stretch();
    }},
    {OptionsDialog::tr("Reading"), [this](OptionsPageBuilder &b) {
      b.group(markNewsReadOn_, OptionsDialog::tr("Mark articles as read:"), true, [this](OptionsPageBuilder &grp) {
        grp.row([this, &grp](OptionsRowBuilder &r) {
          markCurNewsRead_ = new QRadioButton(OptionsDialog::tr("when selected, after "), grp.container());
          r.addWidget(markCurNewsRead_);
          r.spin(markNewsReadTime_, 0, 100);
          r.label(OptionsDialog::tr("seconds"));
          OptionsPageBuilder::bindEnabled(markCurNewsRead_, {markNewsReadTime_});
          r.registerSearch(markCurNewsRead_,
                           OptionsDialog::tr("Mark articles as read:") + QLatin1Char(' ') + OptionsDialog::tr("when selected, after "),
                           QString(), QStringLiteral("auto read timer delay"));
        }, QMargins(0, 0, 0, 0));
        grp.radio(markPrevNewsRead_, OptionsDialog::tr("after switching to another article"),
                  QStringLiteral("auto read"));
      }, Qt::Vertical, std::nullopt, QStringLiteral("auto read"));
      b.check(markReadSwitchingFeed_, OptionsDialog::tr("Mark displayed news as read when switching feeds"), QString(),
              QStringLiteral("auto read"));
      b.check(markReadClosingTab_, OptionsDialog::tr("Mark displayed news as read when closing tab"), QString(),
              QStringLiteral("auto read"));
      b.check(markReadMinimize_, OptionsDialog::tr("Mark displayed news as read on minimize"), QString(),
              QStringLiteral("auto read"));
      b.spacing(10);

      b.label(OptionsDialog::tr("Prevent accidental deletion of:"));
      b.indented(QMargins(15, 0, 0, 10), [this](OptionsPageBuilder &sub) {
        sub.check(notDeleteStarred_, OptionsDialog::tr("starred news"), QString(), QStringLiteral("protect keep"));
        sub.check(notDeleteLabeled_, OptionsDialog::tr("labeled news"), QString(), QStringLiteral("protect keep"));
      });
      b.stretch();
    }},
    {OptionsDialog::tr("Clean Up"), [this](OptionsPageBuilder &b) {
      b.group(cleanupOnShutdownBox_, OptionsDialog::tr("Enable cleanup on shutdown"), true, [this](OptionsPageBuilder &grp) {
        cleanupOnShutdownBox_->installEventFilter(new GroupTitleToolTipFilter(
            cleanupOnShutdownBox_,
            OptionsDialog::tr(
                "Removes old or excess articles from the feed database (and your feed\n"
                "lists) when the application exits, using the rules below.\n\n"
                "Does not delete feed subscriptions, disk caches, or downloaded files,\n"
                "and does not run when closing to the system tray.")));
        grp.grid(std::nullopt, 1, [this](OptionsGridBuilder &g) {
          const QString dayCleanUpTip = OptionsDialog::tr(
              "Deletes expired articles from the database on shutdown and ignores\n"
              "expired incoming articles on later updates. The first successful fetch\n"
              "of a new feed is exempt.\n\n"
              "Unread, starred, and labeled articles are preserved according to the\n"
              "options below. Articles without a usable publication date use their\n"
              "received date and keep a minimal database record to prevent reappearance.");
          g.check(0, 0, dayCleanUpOn_, OptionsDialog::tr("Maximum article age to keep (days):"),
                  dayCleanUpTip, QStringLiteral("retention expire prune"));

          auto *maxDayRow = new QHBoxLayout();
          maxDayRow->setContentsMargins(0, 0, 0, 0);
          maxDayCleanUp_ = new QSpinBox();
          maxDayCleanUp_->setRange(0, 9999);
          maxDayCleanUp_->setToolTip(dayCleanUpTip);
          OptionsPageBuilder::bindEnabled(dayCleanUpOn_, {maxDayCleanUp_});

          const QString ageWarningText = OptionsDialog::tr(
              "Raising this limit may cause old articles you have already read or deleted "
              "to reappear as new if a feed still lists them.");
          maxDayCleanUpWarning_ = new QToolButton();
          maxDayCleanUpWarning_->setIcon(AppIcon::icon(QStringLiteral(":/icons/warning")));
          maxDayCleanUpWarning_->setIconSize(QSize(16, 16));
          maxDayCleanUpWarning_->setAutoRaise(true);
          maxDayCleanUpWarning_->setCursor(Qt::PointingHandCursor);
          maxDayCleanUpWarning_->setToolTip(ageWarningText);
          maxDayCleanUpWarning_->setAccessibleName(OptionsDialog::tr("Article age limit warning"));
          maxDayCleanUpWarning_->hide();
          connect(maxDayCleanUpWarning_, &QAbstractButton::clicked, this, [this, ageWarningText]() {
            QMessageBox::warning(this, OptionsDialog::tr("Maximum article age to keep"), ageWarningText, QMessageBox::Ok);
          });
          maxDayRow->addWidget(maxDayCleanUp_);
          maxDayRow->addWidget(maxDayCleanUpWarning_);
          maxDayRow->addStretch();
          g.addLayout(0, 1, maxDayRow);

          const QString newsCleanUpTip = OptionsDialog::tr(
              "Keeps at most this many articles per feed in the database on shutdown,\n"
              "removing the oldest eligible articles first.\n\n"
              "Unread, starred, and labeled articles are preserved according to the\n"
              "options below. Removed articles keep a minimal database record so they\n"
              "do not reappear on later updates.");
          g.check(1, 0, newsCleanUpOn_, OptionsDialog::tr("Maximum number of articles to keep:"),
                  newsCleanUpTip, QStringLiteral("limit count cap retention"));
          maxNewsCleanUp_ = new QSpinBox();
          maxNewsCleanUp_->setRange(0, 9999);
          maxNewsCleanUp_->setToolTip(newsCleanUpTip);
          OptionsPageBuilder::bindEnabled(newsCleanUpOn_, {maxNewsCleanUp_});
          g.addWidget(1, 1, maxNewsCleanUp_, Qt::AlignLeft);

          g.check(2, 0, readCleanUp_, OptionsDialog::tr("Delete read news"), OptionsDialog::tr(
              "Removes all read articles from the database on shutdown, even if they\n"
              "have not reached the age or count limits above.\n\n"
              "Starred and labeled articles are still preserved if the options below are\n"
              "checked. Removed articles keep a minimal database record to prevent\n"
              "reappearance."),
              QStringLiteral("purge prune"));
          g.check(3, 0, neverUnreadCleanUp_, OptionsDialog::tr("Never delete unread news"), QString(), QStringLiteral("preserve keep"));
          g.check(4, 0, neverStarCleanUp_, OptionsDialog::tr("Never delete starred news"), QString(), QStringLiteral("preserve keep"));
          g.check(5, 0, neverLabelCleanUp_, OptionsDialog::tr("Never delete labeled news"), QString(), QStringLiteral("preserve keep"));
        });
        grp.spacing(10);

        grp.check(cleanUpDeleted_, OptionsDialog::tr("Clean up 'Deleted'"), OptionsDialog::tr(
            "Empties the 'Deleted' bin on shutdown by clearing the stored contents of\n"
            "deleted articles from the database, while keeping a minimal record so\n"
            "they do not reappear on later updates."),
            QStringLiteral("trash empty purge"));
        grp.check(optimizeDB_, OptionsDialog::tr("Optimize database on shutdown (slower shutdown)"), OptionsDialog::tr(
            "After cleanup, SQLite VACUUM can shrink the database file by\n"
            "reclaiming space left by deleted articles. The application skips\n"
            "this step if it detects no changes since startup.\n\n"
            "VACUUM rewrites the entire database and can slow down shutdown.\n"
            "Leave this off to let SQLite reuse the space for new articles."),
            QStringLiteral("vacuum sqlite compact defragment"));
        grp.spacing(10);

        grp.row([this](OptionsRowBuilder &r) {
          cleanUpPreviewLabel_ = new QLabel();
          r.addWidget(cleanUpPreviewLabel_);
          cleanUpPreviewButton_ = r.button(OptionsDialog::tr("Preview"));
          cleanUpPreviewButton_->setToolTip(OptionsDialog::tr(
              "Shows which articles would be removed on shutdown, grouped by feed."));
          cleanUpPreviewButton_->setEnabled(false);
          connect(cleanUpPreviewButton_, &QAbstractButton::clicked,
                  this, &FeedsSettingsPage::showCleanUpPreview);
        });
        grp.stretch();
      }, Qt::Vertical, std::nullopt, QStringLiteral("prune purge expire retention exit"));
    }},
  });

  cleanUpPreviewRetry_.setSingleShot(true);
  connect(&cleanUpPreviewRetry_, &QTimer::timeout, this, &FeedsSettingsPage::updateCleanUpPreview);
  connect(cleanupOnShutdownBox_, &QGroupBox::toggled, this, &FeedsSettingsPage::updateCleanUpPreview);
  connect(cleanupOnShutdownBox_, &QGroupBox::toggled, this, &FeedsSettingsPage::updateMaxDayCleanUpWarning);
  connect(dayCleanUpOn_, &QAbstractButton::toggled, this, &FeedsSettingsPage::updateMaxDayCleanUpWarning);
  connect(maxDayCleanUp_, QOverload<int>::of(&QSpinBox::valueChanged),
          this, &FeedsSettingsPage::updateMaxDayCleanUpWarning);
  for (QAbstractButton *btn : {static_cast<QAbstractButton *>(dayCleanUpOn_),
                               static_cast<QAbstractButton *>(newsCleanUpOn_),
                               static_cast<QAbstractButton *>(readCleanUp_),
                               static_cast<QAbstractButton *>(neverUnreadCleanUp_),
                               static_cast<QAbstractButton *>(neverStarCleanUp_),
                               static_cast<QAbstractButton *>(neverLabelCleanUp_),
                               static_cast<QAbstractButton *>(cleanUpDeleted_)}) {
    connect(btn, &QAbstractButton::toggled, this, &FeedsSettingsPage::updateCleanUpPreview);
  }
  for (QSpinBox *spin : {maxDayCleanUp_, maxNewsCleanUp_}) {
    connect(spin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &FeedsSettingsPage::updateCleanUpPreview);
  }
  connect(this, &QTabWidget::currentChanged, this, [this](int index) {
    if (index == 3) updateCleanUpPreview();
  });
}

void FeedsSettingsPage::initCleanupTracking()
{
  initialMaxDayCleanUp_ = maxDayCleanUp_->value();
  updateMaxDayCleanUpWarning();
}

void FeedsSettingsPage::onPageEntered()
{
  if (currentIndex() == 3) {
    updateCleanUpPreview();
  }
}

void FeedsSettingsPage::setOpeningFeed(int action)
{
  switch (action) {
  case 1: positionFirstNews_->setChecked(true); break;
  case 2: nottoOpenNews_->setChecked(true); break;
  case 3: positionUnreadNews_->setChecked(true); break;
  default: positionLastNews_->setChecked(true);
  }
}

int FeedsSettingsPage::getOpeningFeed() const
{
  if (positionLastNews_->isChecked())     return 0;
  if (positionFirstNews_->isChecked())    return 1;
  if (nottoOpenNews_->isChecked())        return 2;
  if (positionUnreadNews_->isChecked())   return 3;
  return 0;
}

void FeedsSettingsPage::selectionUserStyleNews()
{
  const QFileInfo file(mainApp->absolutePath(styleSheetNewsEdit_->text()));
  const QString path = file.isFile() ? file.filePath() : QDir::homePath();
  const QString fileName = QFileDialog::getOpenFileName(
      this, OptionsDialog::tr("Select Style Sheet File"), path, QStringLiteral("*.css"));
  if (!fileName.isEmpty()) styleSheetNewsEdit_->setText(fileName);
}

void FeedsSettingsPage::updateMaxDayCleanUpWarning()
{
  if (!maxDayCleanUpWarning_ || initialMaxDayCleanUp_ < 0) return;
  const bool raised = cleanupOnShutdownBox_->isChecked() &&
      dayCleanUpOn_->isChecked() &&
      maxDayCleanUp_->value() > initialMaxDayCleanUp_;
  maxDayCleanUpWarning_->setVisible(raised);
}

ShutdownCleanUpConfig FeedsSettingsPage::currentCleanUpConfig() const
{
  ShutdownCleanUpConfig config;
  config.cleanupOn = cleanupOnShutdownBox_->isChecked();
  config.dayCleanUpOn = dayCleanUpOn_->isChecked();
  config.maxDayCleanUp = maxDayCleanUp_->value();
  config.newsCleanUpOn = newsCleanUpOn_->isChecked();
  config.maxNewsCleanUp = maxNewsCleanUp_->value();
  config.readCleanUp = readCleanUp_->isChecked();
  config.neverUnreadCleanUp = neverUnreadCleanUp_->isChecked();
  config.neverStarCleanUp = neverStarCleanUp_->isChecked();
  config.neverLabelCleanUp = neverLabelCleanUp_->isChecked();
  config.cleanUpDeleted = cleanUpDeleted_->isChecked();
  return config;
}

void FeedsSettingsPage::updateCleanUpPreview()
{
  cleanUpPreviewRetry_.stop();
  if ((isPageActive_ && !isPageActive_()) || currentIndex() != 3) {
    return;
  }
  QElapsedTimer timer;
  timer.start();
  QString error;
  const auto config = currentCleanUpConfig();
  {
    auto access = Database::tryAccess();
    if (config.cleanupOn && !access.owns_lock()) {
      cleanUpPlanValid_ = false;
      cleanUpPreviewButton_->setEnabled(false);
      cleanUpPreviewLabel_->setText(DatabaseUi::busyMessage());
      cleanUpPreviewRetry_.start(100);
      return;
    }
    cleanUpPlanValid_ = ShutdownCleanUp::evaluate(db_, config, cleanUpPlan_, error);
  }
  qInfo().noquote() << QStringLiteral("[perf] OptionsDialog::updateCleanUpPreview: %1 ms (cleanupOn=%2, valid=%3, total=%4)")
      .arg(timer.elapsed())
      .arg(cleanupOnShutdownBox_->isChecked())
      .arg(cleanUpPlanValid_)
      .arg(cleanUpPlan_.totalArticles());
  if (!cleanUpPlanValid_) {
    cleanUpPreviewLabel_->setText(OptionsDialog::tr("Cannot calculate shutdown cleanup preview: %1").arg(error));
    cleanUpPreviewButton_->setEnabled(false);
    return;
  }

  const int total = cleanUpPlan_.totalArticles();
  cleanUpPreviewLabel_->setText(
      OptionsDialog::tr("On shutdown %n article(s) will be deleted.", nullptr, total));
  cleanUpPreviewButton_->setEnabled(cleanupOnShutdownBox_->isChecked() && total > 0);
}

void FeedsSettingsPage::showCleanUpPreview()
{
  updateCleanUpPreview();
  if (!cleanUpPlanValid_ || cleanUpPlan_.totalArticles() <= 0) return;

  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  CleanUpPreviewDialog dialog(cleanUpPlan_, this);
  access.unlock();
  dialog.exec();
}
