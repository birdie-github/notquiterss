// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "languagefonts.h"
#include <QComboBox>
#include <QLocale>

namespace LanguageFonts {
inline QString label(const QString &tag)
{
  const QLocale locale(tag);
  if (locale.language() == QLocale::C || locale.name().section('_', 0, 0) != tag.section('-', 0, 0))
    return tag;
  QString name = QLocale::languageToString(locale.language());
  if (tag == "zh-hans" || tag == "zh-hant")
    name += " (" + QLocale::scriptToString(locale.script()) + ")";
  const auto native = locale.nativeLanguageName();
  if (!native.isEmpty() && native.compare(name, Qt::CaseInsensitive))
    name += " (" + native + ")";
  if (tag.contains('-')) name += " [" + tag + "]";
  return name;
}

inline void addLanguages(QComboBox *box, QSet<QString> preferred = {})
{
  QSet<QString> tags;
  for (const auto &locale : QLocale::matchingLocales(QLocale::AnyLanguage, QLocale::AnyScript,
                                                    QLocale::AnyCountry)) {
    if (locale.language() == QLocale::C) continue;
    const auto base = normalize(locale.name()).section('-', 0, 0);
    tags.insert(base);
    tags.insert(normalize(locale.name()));
    tags.insert(normalize(locale.bcp47Name()));
  }
  tags.remove(QString());
  tags.insert("zh-hant");
  tags.insert("zh-hans");
  const auto append = [box](const QSet<QString> &group) {
    QMap<QString, QString> sorted;
    for (const auto &tag : group) sorted.insert(label(tag), tag);
    for (auto it = sorted.cbegin(); it != sorted.cend(); ++it)
      box->addItem(it.key(), it.value());
  };
  preferred.remove(QString());
  preferred.remove("default");
  if (!preferred.isEmpty()) {
    append(preferred);
    box->insertSeparator(box->count());
  }
  append(tags.subtract(preferred));
  box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  box->setMinimumContentsLength(22);
}
}
