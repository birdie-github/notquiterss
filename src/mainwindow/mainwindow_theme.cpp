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
#include "mainwindow.h"
#include "downloads/downloadmanager.h"
#include "widgets/listappearance.h"
#include "trayiconcontroller.h"
#include "preferences/applicationstyle.h"
#include "app/mainapplication.h"
#include "preferences/settings.h"
#include <algorithm>
#include <QElapsedTimer>

namespace {
QString colorName(const QColor &color)
{
  return color.name(color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb);
}

QColor mixColor(const QColor &a, const QColor &b, int aPercent)
{
  const int bPercent = 100 - aPercent;
  return QColor((a.red() * aPercent + b.red() * bPercent) / 100,
                (a.green() * aPercent + b.green() * bPercent) / 100,
                (a.blue() * aPercent + b.blue() * bPercent) / 100);
}
}

/** @brief Set application style
 *---------------------------------------------------------------------------*/
void MainWindow::rebuildStyleMenu()
{
  const auto styles = mainApp->applicationStyles();
  const QString activeId = mainApp->applicationStyle().id;
  bool available = false;
  for (const ApplicationStyle &style : styles) available = available || style.id == activeId;
  if (!available) {
    qWarning() << "Selected application style no longer available:" << activeId;
    mainApp->applyApplicationStyle(ApplicationStyles::automaticId());
    // This is a fallback, not an explicit user theme choice. Preserve color
    // overrides rather than discarding them without the confirmation dialog.
    applyThemeColors(false);
  }
  // Actions belong only to this menu/group, never to toolbar customization.
  styleMenu_->clear();
  const auto oldActions = styleGroup_->actions();
  for (QAction *action : oldActions) delete action;

  const QString language = mainApp->language();
  auto addStyleAction = [this, &language](const ApplicationStyle &style) {
    QAction *action = new QAction(style.displayName(language).replace("&", "&&"), styleGroup_);
    action->setObjectName(style.id);
    action->setData(style.id);
    action->setCheckable(true);
    action->setChecked(style.id == mainApp->applicationStyle().id);
    styleGroup_->addAction(action);
    styleMenu_->addAction(action);
  };

  QList<ApplicationStyle> otherStyles;
  for (const ApplicationStyle &style : styles) {
    if (style.builtIn) addStyleAction(style);
    else otherStyles.append(style);
  }
  std::sort(otherStyles.begin(), otherStyles.end(),
            [&language](const ApplicationStyle &a, const ApplicationStyle &b) {
              return QString::localeAwareCompare(a.displayName(language), b.displayName(language)) < 0;
            });

  if (!otherStyles.isEmpty() && !styleMenu_->actions().isEmpty())
    styleMenu_->addSeparator();
  for (const ApplicationStyle &style : otherStyles) addStyleAction(style);
}

void MainWindow::setStyleApp(QAction *action)
{
  const QString id = action->data().toString();
  if (id == mainApp->applicationStyle().id) return;

  if (!customColorRows_.isEmpty()) {
    const int answer = QMessageBox::question(
          this, tr("Change application theme"),
          tr("Changing the application theme will reset your custom colors. Continue?"),
          QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) {
      for (QAction *candidate : styleGroup_->actions())
        candidate->setChecked(candidate->data().toString() == mainApp->applicationStyle().id);
      return;
    }
  }

  QElapsedTimer timer;
  timer.start();
  mainApp->applyApplicationStyle(id);
  const qint64 applyStyleMs = timer.restart();
  applyThemeColors(true);
  const qint64 applyColorsMs = timer.elapsed();
  qInfo().noquote() << QStringLiteral(
      "[perf] MainWindow::setStyleApp(%1): total=%2 ms (applyStyle=%3, applyThemeColors=%4)")
      .arg(id).arg(applyStyleMs + applyColorsMs).arg(applyStyleMs).arg(applyColorsMs);
  for (QAction *candidate : styleGroup_->actions())
    candidate->setChecked(candidate->data().toString() == mainApp->applicationStyle().id);
}

struct MainWindow::ThemeBindings {
  enum DefaultColorKind {
    PaletteText,
    EmptyBackground,
    PaletteHighlightedText,
    PaletteHighlight,
    PaletteLink,
    MutedText,
    PaletteBase,
    PaletteAlternateBase,
    PaletteWindowText,
    PaletteWindow,
  };

  struct ColorSpec {
    const char *key;
    QString MainWindow::*mwMember;
    QString FeedsModel::*fmMember;
    DefaultColorKind defaultKind;
  };

  struct FontSpec {
    const char *familyKey;
    const char *sizeKey;
    QString MainWindow::*familyMember;
    int MainWindow::*sizeMember;
    int defaultSizeDelta;
  };

  static const ColorSpec kColors[MainWindow::kColorOptionCount];
  static const FontSpec kFonts[MainWindow::kFontOptionCount];
};

const MainWindow::ThemeBindings::ColorSpec MainWindow::ThemeBindings::kColors[MainWindow::kColorOptionCount] = {
  { "feedsListTextColor",       &MainWindow::feedsListTextColor_,        nullptr,                                PaletteText },
  { "feedsListBackgroundColor", &MainWindow::feedsListBackgroundColor_,  nullptr,                                EmptyBackground },
  { "newsListTextColor",        &MainWindow::newsListTextColor_,         nullptr,                                PaletteText },
  { "newsListBackgroundColor",  &MainWindow::newsListBackgroundColor_,   nullptr,                                EmptyBackground },
  { "focusedNewsTextColor",     &MainWindow::focusedNewsTextColor_,      nullptr,                                PaletteHighlightedText },
  { "focusedNewsBGColor",       &MainWindow::focusedNewsBGColor_,        nullptr,                                PaletteHighlight },
  { "linkColor",                &MainWindow::linkColor_,                 nullptr,                                PaletteLink },
  { "titleColor",               &MainWindow::titleColor_,                nullptr,                                PaletteLink },
  { "dateColor",                &MainWindow::dateColor_,                 nullptr,                                MutedText },
  { "authorColor",              &MainWindow::authorColor_,               nullptr,                                MutedText },
  { "newsTextColor",            &MainWindow::newsTextColor_,             nullptr,                                PaletteText },
  { "newsTitleBackgroundColor", &MainWindow::newsTitleBackgroundColor_,  nullptr,                                PaletteBase },
  { "newsBackgroundColor",      &MainWindow::newsBackgroundColor_,       nullptr,                                PaletteBase },
  { "feedWithNewNewsColor",     nullptr,                                 &FeedsModel::feedWithNewNewsColor_,     PaletteLink },
  { "countNewsUnreadColor",     nullptr,                                 &FeedsModel::countNewsUnreadColor_,     PaletteLink },
  { "newNewsTextColor",         &MainWindow::newNewsTextColor_,          nullptr,                                PaletteText },
  { "unreadNewsTextColor",      &MainWindow::unreadNewsTextColor_,       nullptr,                                PaletteText },
  { "focusedFeedTextColor",     &MainWindow::focusedFeedTextColor_,      nullptr,                                PaletteHighlightedText },
  { "focusedFeedBGColor",       &MainWindow::focusedFeedBGColor_,        nullptr,                                PaletteHighlight },
  { "feedDisabledUpdateColor",  nullptr,                                 &FeedsModel::feedDisabledUpdateColor_,  MutedText },
  { "alternatingRowColors",     &MainWindow::alternatingRowColors_,      nullptr,                                PaletteAlternateBase },
  { "notifierTextColor",        &MainWindow::notifierTextColor_,         nullptr,                                PaletteWindowText },
  { "notifierBackgroundColor",  &MainWindow::notifierBackgroundColor_,   nullptr,                                PaletteWindow },
};

const MainWindow::ThemeBindings::FontSpec MainWindow::ThemeBindings::kFonts[MainWindow::kFontOptionCount] = {
  { "feedsFontFamily",        "feedsFontSize",        nullptr,                               nullptr,                              0 },
  { "newsFontFamily",         "newsFontSize",         &MainWindow::newsListFontFamily_,      &MainWindow::newsListFontSize_,       0 },
  { "newsTitleFontFamily",    "newsTitleFontSize",    &MainWindow::newsTitleFontFamily_,     &MainWindow::newsTitleFontSize_,      2 },
  { "newsTextFontFamily",     "newsTextFontSize",     &MainWindow::newsTextFontFamily_,      &MainWindow::newsTextFontSize_,       2 },
  { "notificationFontFamily", "notificationFontSize", &MainWindow::notificationFontFamily_,  &MainWindow::notificationFontSize_,   0 },
};

const char *MainWindow::colorSettingKey(int row)
{
  return (row >= 0 && row < kColorOptionCount) ? ThemeBindings::kColors[row].key : "";
}

const char *MainWindow::fontFamilySettingKey(int row)
{
  return (row >= 0 && row < kFontOptionCount) ? ThemeBindings::kFonts[row].familyKey : "";
}

const char *MainWindow::fontSizeSettingKey(int row)
{
  return (row >= 0 && row < kFontOptionCount) ? ThemeBindings::kFonts[row].sizeKey : "";
}

QString MainWindow::defaultColorForOption(int row) const
{
  if (row < 0 || row >= kColorOptionCount)
    return qApp->palette().color(QPalette::Text).name();

  const QPalette palette = qApp->palette();
  const QColor text = palette.color(QPalette::Text);
  const QColor base = palette.color(QPalette::Base);

  switch (ThemeBindings::kColors[row].defaultKind) {
  case ThemeBindings::EmptyBackground:
    // Empty means "let the active theme/QSS paint the view background".
    return QString();
  case ThemeBindings::PaletteHighlightedText:
    return colorName(palette.color(QPalette::HighlightedText));
  case ThemeBindings::PaletteHighlight:
    return colorName(palette.color(QPalette::Highlight));
  case ThemeBindings::PaletteLink:
    return colorName(palette.color(QPalette::Link));
  case ThemeBindings::MutedText:
    return mixColor(text, base, 62).name();
  case ThemeBindings::PaletteBase:
    return base.name();
  case ThemeBindings::PaletteAlternateBase:
    return colorName(palette.color(QPalette::AlternateBase));
  case ThemeBindings::PaletteWindowText:
    return palette.color(QPalette::WindowText).name();
  case ThemeBindings::PaletteWindow:
    return palette.color(QPalette::Window).name();
  case ThemeBindings::PaletteText:
  default:
    return colorName(text);
  }
}

QString MainWindow::colorValueForOption(int row) const
{
  if (row < 0 || row >= kColorOptionCount) return QString();
  const auto &spec = ThemeBindings::kColors[row];
  return spec.mwMember ? this->*(spec.mwMember) : feedsModel_->*(spec.fmMember);
}

void MainWindow::setColorValueForOption(int row, const QString &value)
{
  if (row < 0 || row >= kColorOptionCount) return;
  const auto &spec = ThemeBindings::kColors[row];
  if (spec.mwMember)
    this->*(spec.mwMember) = value;
  else
    feedsModel_->*(spec.fmMember) = value;
}

QFont MainWindow::defaultFontForOption(int row, const QFont &base)
{
  const int delta = (row >= 0 && row < kFontOptionCount)
      ? ThemeBindings::kFonts[row].defaultSizeDelta : 0;
  return QFont(base.family(), base.pointSize() + delta);
}

QFont MainWindow::fontForOption(int row) const
{
  if (row == 0) return feedsModel_->font_;
  if (row < 0 || row >= kFontOptionCount) return qApp->font();
  const auto &spec = ThemeBindings::kFonts[row];
  return QFont(this->*(spec.familyMember), this->*(spec.sizeMember));
}

void MainWindow::setFontForOption(int row, const QFont &font)
{
  if (row == 0) {
    feedsView_->setFont(font);
    feedsModel_->font_ = feedsView_->font();
    categoriesTree_->setFont(font);
    // Avoid blurring 16 px favicons for small increases in font height.
    const int side = qBound(16, feedsView_->fontMetrics().height() / 8 * 8, 64);
    feedsView_->setIconSize(QSize(side, side));
    categoriesTree_->setIconSize(QSize(side, side));
    return;
  }
  if (row < 0 || row >= kFontOptionCount) return;
  const auto &spec = ThemeBindings::kFonts[row];
  this->*(spec.familyMember) = font.family();
  this->*(spec.sizeMember) = font.pointSize();
}

void MainWindow::setThemeColorDefaults()
{
  for (int row = 0; row < kColorOptionCount; ++row) {
    if (!customColorRows_.contains(row))
      setColorValueForOption(row, defaultColorForOption(row));
  }
}

QString MainWindow::customColor(QString MainWindow::*member) const
{
  for (int row : customColorRows_) {
    if (ThemeBindings::kColors[row].mwMember == member)
      return this->*member;
  }
  return {};
}

void MainWindow::applyFeedViewStyle(QTreeView *view) const
{
  ListAppearance colors;
  if (!mainApp->applicationStyle().followsSystem()) colors.hover = ListAppearance::Tree;
  colors.text = customColor(&MainWindow::feedsListTextColor_);
  colors.background = feedsListBackgroundColor_;
  colors.selectedText = customColor(&MainWindow::focusedFeedTextColor_);
  colors.selectedBackground = customColor(&MainWindow::focusedFeedBGColor_);
  colors.apply(view);
}

void MainWindow::applyNewsViewStyle(NewsView *view, NewsModel *model) const
{
  model->formatDate_ = formatDate_;
  model->formatTime_ = formatTime_;
  model->simplifiedDateTime_ = simplifiedDateTime_;
  view->setFont(QFont(newsListFontFamily_, newsListFontSize_));
  view->setAlternatingRowColors(alternatingRowColorsNews_);

  ListAppearance colors;
  if (!mainApp->applicationStyle().followsSystem()) colors.hover = ListAppearance::Cells;
  colors.text = customColor(&MainWindow::newsListTextColor_);
  // Leave default System text to the view so foreground and background
  // change together. A custom ordinary text color must stay independent
  // of the new/unread colors, even when those still use their defaults.
  const auto foreground = [&](QString MainWindow::*member) -> QVariant {
    if (mainApp->applicationStyle().followsSystem() && colors.text.isEmpty() &&
        customColor(member).isEmpty()) return {};
    return QColor(this->*member);
  };
  model->newNewsTextColor_ = foreground(&MainWindow::newNewsTextColor_);
  model->unreadNewsTextColor_ = foreground(&MainWindow::unreadNewsTextColor_);
  colors.background = newsListBackgroundColor_;
  colors.alternate = customColor(&MainWindow::alternatingRowColors_);
  colors.selectedText = customColor(&MainWindow::focusedNewsTextColor_);
  colors.selectedBackground = customColor(&MainWindow::focusedNewsBGColor_);
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  // Windows 11 can use the same subtle fill for hover and selection when
  // alternating rows are off. Keep selection distinct in both modes.
  colors.forceSelection = mainApp->applicationStyle().id == ApplicationStyles::automaticId();
#endif
  colors.apply(view);
}

void MainWindow::applyCategoriesTreeStyle()
{
  categoriesTree_->setStyleSheet(
        QStringLiteral("#newsCategoriesTree_ {border-top: 1px solid %1;}")
            .arg(qApp->palette().color(QPalette::Mid).name()));
  ListAppearance::applyHover(categoriesTree_, mainApp->applicationStyle().followsSystem()
                             ? ListAppearance::Native : ListAppearance::Tree);
}

void MainWindow::applyStatusBarStyle()
{
#ifdef Q_OS_UNIX
  statusBar()->setStyleSheet(
        QStringLiteral("QStatusBar::item {border-right: 1px solid %1; margin: 1px;}")
            .arg(qApp->palette().color(QPalette::Mid).name()));
#endif
}

void MainWindow::applyPanelStyles()
{
  const QString divider = qApp->palette().color(QPalette::Mid).name();

  feedsPanel_->setStyleSheet(
        QString("#feedsPanel_ {border-bottom: 1px solid %1;}").arg(divider));
  feedsSplitter_->setStyleSheet(
        QString("QSplitter::handle {background: %1;}").arg(divider));

  mainSplitter_->setStyleSheet(
        QString("QSplitter::handle {background: qlineargradient("
                "x1: 0, y1: 0, x2: 0, y2: 1,"
                "stop: 0 %1, stop: 0.07 %2);}").
        arg(feedsPanel_->palette().window().color().name()).
        arg(divider));
}

void MainWindow::refreshApplicationAppearance()
{
  downloadManager_->refreshAppearance();
  applyPanelStyles();
  applyFeedViewStyle(feedsView_);
  applyCategoriesTreeStyle();
  // Repolishing the application stylesheet can reset widget fonts.
  const QFont feedFont = feedsModel_->font_;
  setFontForOption(0, feedFont);
  applyStatusBarStyle();

  for (int i = 0; i < stackedWidget_->count(); ++i) {
    NewsTabWidget *tab = qobject_cast<NewsTabWidget*>(stackedWidget_->widget(i));
    if (tab) tab->refreshAppearance(true);
  }

  refreshMenuIcons();
  updateTrayIconAppearance();
}

void MainWindow::updateTrayIconAppearance()
{
  if (!trayIconController_) return;

  const QPalette pal = qApp->palette();
  const bool paletteDark =
      pal.color(QPalette::Window).lightness() < pal.color(QPalette::WindowText).lightness();

  TrayIconController::IconAppearance appearance = TrayIconController::IconAppearance::ColorLight;
  switch (trayIconStyle_) {
  case 1: // Color (Light)
    appearance = TrayIconController::IconAppearance::ColorLight;
    break;
  case 2: // Color (Dark)
    appearance = TrayIconController::IconAppearance::ColorDark;
    break;
  case 3: // Monochrome (Automatic)
    appearance = paletteDark ? TrayIconController::IconAppearance::MonochromeDark
                             : TrayIconController::IconAppearance::MonochromeLight;
    break;
  case 4: // Monochrome (Light)
    appearance = TrayIconController::IconAppearance::MonochromeLight;
    break;
  case 5: // Monochrome (Dark)
    appearance = TrayIconController::IconAppearance::MonochromeDark;
    break;
  case 6: // Monochrome (Transparent)
    appearance = TrayIconController::IconAppearance::MonochromeTransparent;
    break;
  case 7: // Classic
    appearance = TrayIconController::IconAppearance::Classic;
    break;
  default: // 0: Color (Automatic)
    appearance = paletteDark ? TrayIconController::IconAppearance::ColorDark
                             : TrayIconController::IconAppearance::ColorLight;
    break;
  }
  trayIconController_->setIconAppearance(appearance);
}

void MainWindow::applyThemeColors(bool clearOverrides)
{
  if (clearOverrides) {
    Settings colors("Color");
    for (int row = 0; row < kColorOptionCount; ++row) {
      const QString key = QString::fromLatin1(colorSettingKey(row));
      if (colors.contains(key)) colors.remove(key);
    }
    customColorRows_.clear();
  }
  setThemeColorDefaults();
  refreshApplicationAppearance();
}
