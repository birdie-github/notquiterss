// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef FONTSCOLORSSETTINGSPAGE_H
#define FONTSCOLORSSETTINGSPAGE_H

#include "languagefontspage.h"
#include <QFont>
#include <QString>
#include <QTabWidget>
#include <QVector>

class QCheckBox;
class QComboBox;
class QTreeWidget;
class QTreeWidgetItem;
struct OptionSearchEntry;

/**
 * Appearance configuration tabs in OptionsDialog.
 */
class FontsColorsSettingsPage : public QTabWidget
{
  Q_OBJECT
public:
  explicit FontsColorsSettingsPage(QWidget *parent = nullptr,
                                   QVector<OptionSearchEntry> *searchEntries = nullptr,
                                   int pageIndex = -1);

  enum Tab { General, Fonts, ByLanguage, Colors };
  LanguageFontsPage *languageFonts_ = nullptr;
  QComboBox *theme_ = nullptr;
  QComboBox *iconStyle_ = nullptr;
  QCheckBox *defaultIconFeeds_ = nullptr;
  QCheckBox *sharpenFavicons_ = nullptr;
#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
  QCheckBox *useGdiFonts_ = nullptr;
#endif

  QFont fontOptionValue(int optionId) const;
  void setFontOptionValue(int optionId, const QFont &font);
  QString colorOptionValue(int optionId) const;
  bool isCustomColor(int optionId) const;
  void setColorOptionValue(int optionId, const QString &colorName, bool custom);

  void selectFontItem(int row);
  void selectColorOption(int optionId);

private slots:
  void slotFontChange();
  void slotFontReset();
  void slotFontResetAll();
  void slotColorChange();
  void slotColorReset();
  void slotColorResetAll();

private:
  void resetFontOption(QTreeWidgetItem *item);

  QTreeWidget *fontsTree_ = nullptr;
  QTreeWidget *colorsTree_ = nullptr;
  QVector<QTreeWidgetItem *> fontOptionItems_;
  QVector<QTreeWidgetItem *> colorOptionItems_;
};

#endif // FONTSCOLORSSETTINGSPAGE_H
