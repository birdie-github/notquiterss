// SPDX-License-Identifier: GPL-3.0-or-later
#include "languagechoices.h"
#include <QApplication>
#include <QCheckBox>
#include <QCompleter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontMetrics>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

namespace LanguageFonts {
namespace {
// Preserve the supplied subtags. QLocale::bcp47Name() can omit a default
// territory, and Qt can interpret a lowercase script as the default script.
QString displayTag(const QString &tag)
{
  auto parts = tag.split('-');
  int region = 1;
  if (parts.value(1).size() == 4) {
    parts[1][0] = parts.at(1).at(0).toUpper();
    ++region;
  }
  if (parts.value(region).size() == 2) parts[region] = parts.at(region).toUpper();
  return parts.join('-');
}

QString formatLabel(const QString &tag, bool compact)
{
  const auto code = displayTag(tag);
  const QLocale locale(code);
  if (locale.language() == QLocale::C || locale.name().section('_', 0, 0) != tag.section('-', 0, 0))
    return code;
  QString name = QLocale::languageToString(locale.language());
  if (compact) return tag.contains('-') ? QStringLiteral("%1, %2").arg(name, code) : name;
  const bool script = tag.section('-', 1, 1).size() == 4 && tag.count('-') == 1;
  if (script) name += " (" + QLocale::scriptToString(locale.script()) + ")";
  const auto native = locale.nativeLanguageName();
  if (!native.isEmpty() && native.compare(name, Qt::CaseInsensitive)) {
    const auto points = native.toUcs4();
    const QFontMetrics metrics(QApplication::font());
    if (std::all_of(points.cbegin(), points.cend(), [&](uint c) { return metrics.inFontUcs4(c); }))
      name += " (" + native + ")";
  }
  if (!script && tag.contains('-')) name += " [" + code + "]";
  return name;
}

struct Catalogue {
  QSet<QString> compact, full;
  Catalogue()
  {
    QMap<QString, QSet<QString>> scripts;
    for (const auto &locale : QLocale::matchingLocales(QLocale::AnyLanguage, QLocale::AnyScript,
                                                      QLocale::AnyCountry)) {
      if (locale.language() == QLocale::C) continue;
      const auto base = normalize(locale.name()).section('-', 0, 0);
      if (base.isEmpty()) continue;
      full.insert(base);
      full.insert(normalize(locale.name()));
      full.insert(normalize(locale.bcp47Name()));
      const auto script = scriptTag(locale);
      if (!script.isEmpty()) scripts[base].insert(script);
      compact.insert(base);
    }
    full.remove(QString());
    for (auto it = scripts.cbegin(); it != scripts.cend(); ++it) {
      if (it.value().size() < 2) continue;
      compact.remove(it.key());
      compact.unite(it.value());
      full.unite(it.value());
    }
    // Romanized Chinese remains available in the expanded catalogue.
    compact.remove("zh-latn");
  }
};

void append(QComboBox *box, const QSet<QString> &tags, bool compact = false)
{
  QMultiMap<QString, QString> sorted;
  for (const auto &tag : tags) sorted.insert(formatLabel(tag, compact), tag);
  for (auto it = sorted.cbegin(); it != sorted.cend(); ++it) {
    box->addItem(it.key(), it.value());
    if (compact) box->setItemData(box->count() - 1, label(it.value()), Qt::ToolTipRole);
  }
}
}

QString label(const QString &tag)
{
  return formatLabel(tag, false);
}

Picker::Picker(QWidget *parent, const QSet<QString> &preferred, const QString &fixedTag)
  : QWidget(parent), box(new QComboBox(this))
{
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(box);
  box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  box->setMinimumContentsLength(26);
  if (!fixedTag.isEmpty()) {
    box->addItem(label(fixedTag), fixedTag);
    box->setEnabled(false);
    return;
  }
  box->setEditable(true);
  box->setInsertPolicy(QComboBox::NoInsert);
  box->setMaxVisibleItems(12);
  box->completer()->setFilterMode(Qt::MatchContains);
  box->completer()->setCompletionMode(QCompleter::PopupCompletion);
  box->lineEdit()->setPlaceholderText(tr("Search for a language"));
  auto *regional = new QCheckBox(tr("Show regional variants"), this);
  layout->addWidget(regional);
  const auto populate = [this, preferred](bool expanded) {
    static const Catalogue catalogue;
    auto tags = expanded ? catalogue.full : catalogue.compact;
    QSet<QString> first;
    for (const auto &tag : preferred) {
      if (tag.isEmpty()) continue;
      if (expanded || tags.contains(tag)) first.insert(tag);
      else {
        const auto script = scriptTag(QLocale(tag));
        const auto base = tag.section('-', 0, 0);
        if (tags.contains(script)) first.insert(script);
        else if (tags.contains(base)) first.insert(base);
      }
    }
    const auto current = selected();
    const auto search = box->currentText();
    box->clear();
    append(box, first);
    if (!first.isEmpty()) box->insertSeparator(box->count());
    append(box, tags.subtract(first));
    box->setCurrentIndex(current.isEmpty() ? -1 : box->findData(current));
    if (current.isEmpty()) box->setEditText(search);
  };
  populate(false);
  connect(regional, &QCheckBox::toggled, this, populate);
}

QString Picker::selected() const
{
  // A selected row already has an unambiguous tag. Only look up typed text.
  if (box->currentIndex() >= 0 && box->currentText() == box->itemText(box->currentIndex()))
    return box->currentData().toString();
  return box->itemData(box->findText(box->currentText(), Qt::MatchFixedString)).toString();
}

FeedBox::FeedBox(QWidget *parent) : QComboBox(parent)
{
  setSizeAdjustPolicy(AdjustToContents);
  connect(this, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int row) {
    setToolTip(itemData(row, Qt::ToolTipRole).toString());
  });
  connect(this, QOverload<int>::of(&QComboBox::activated), this, [this](int row) {
    if (row != count() - 1) {
      previous_ = row;
      return;
    }
    setCurrentIndex(previous_);
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Content language"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *picker = new Picker(&dialog, {});
    layout->addWidget(picker);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    auto *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setEnabled(false);
    connect(picker->box, &QComboBox::currentTextChanged, &dialog, [picker, ok] {
      ok->setEnabled(!picker->selected().isEmpty());
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    picker->box->setFocus();
    if (dialog.exec() != QDialog::Accepted) return;
    const auto tag = picker->selected();
    if (tag.isEmpty()) return;
    if (findData(tag) < 0) {
      const int index = count() - 2;
      insertItem(index, formatLabel(tag, true), tag);
      setItemData(index, label(tag), Qt::ToolTipRole);
    }
    previous_ = findData(tag);
    setCurrentIndex(previous_);
  });
}

void FeedBox::initialize(const QStringList &configured, const QString &detected, const QString &selected, bool bulk)
{
  clear();
  if (bulk) {
    addItem(tr("Leave unchanged")); // Invalid data distinguishes this from Automatic.
    addItem(tr("Automatic"), QString());
  } else {
    const auto tag = normalize(detected);
    addItem(tag.isEmpty() ? tr("Automatic (unknown)") : tr("Automatic (%1)").arg(formatLabel(tag, true)), QString());
    if (!tag.isEmpty()) setItemData(0, label(tag), Qt::ToolTipRole);
  }
  addItem(tr("Use default fonts"), QStringLiteral("default"));
  QSet<QString> tags(configured.cbegin(), configured.cend());
  if (!selected.isEmpty() && selected != "default") tags.insert(selected);
  if (!tags.isEmpty()) {
    insertSeparator(count());
    append(this, tags, true);
  }
  insertSeparator(count());
  addItem(tr("Other language…"));
  previous_ = bulk ? 0 : qMax(0, findData(selected));
  setCurrentIndex(previous_);
  setToolTip(currentData(Qt::ToolTipRole).toString());
}
}
