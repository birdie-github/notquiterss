// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "languagefonts.h"
#include <QComboBox>
#include <QCoreApplication>

namespace LanguageFonts {
QString label(const QString &tag);

class Picker : public QWidget
{
  Q_DECLARE_TR_FUNCTIONS(LanguageFonts::Picker)
public:
  Picker(QWidget *parent, const QSet<QString> &preferred, const QString &fixedTag = {});
  QString selected() const;
  QComboBox *box;
};

class FeedBox : public QComboBox
{
  Q_DECLARE_TR_FUNCTIONS(LanguageFonts::FeedBox)
public:
  explicit FeedBox(QWidget *parent);
  void initialize(const QStringList &configured, const QString &detected, const QString &selected, bool bulk = false);

private:
  int previous_ = 0;
};
}
