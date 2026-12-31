// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "preferences/languagefonts.h"
#include <QWidget>
#include <functional>

class QTreeWidget;

class LanguageFontsPage : public QWidget
{
  Q_OBJECT
public:
  explicit LanguageFontsPage(std::function<QFont(int)> defaults, QWidget *parent);
  void initialize(const LanguageFonts::Rules &rules, const QSet<QString> &subscriptions);
  const LanguageFonts::Rules &rules() const { return rules_; }

private:
  QString currentTag() const;
  void refresh(const QString &select = {});
  void saveRule(const QString &tag, const LanguageFonts::Rule &rule);
  void editRule(const QString &tag);
  void editCell(int column, bool reset);
  void suggest();

  QTreeWidget *table_;
  std::function<QFont(int)> defaults_;
  LanguageFonts::Rules rules_;
  QSet<QString> subscriptions_;
  QSet<QString> installed_;
  QJsonObject recommendations_;
};
