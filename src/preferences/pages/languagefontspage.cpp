// SPDX-License-Identifier: GPL-3.0-or-later
#include "languagefontspage.h"
#include "preferences/languagechoices.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFontDialog>
#include <QFontInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QShortcut>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace LanguageFonts;

namespace {
QDialogButtonBox *buttons(QDialog &dialog)
{
  auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
  QObject::connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  QObject::connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  return box;
}
}

LanguageFontsPage::LanguageFontsPage(std::function<QFont(int)> defaults, QWidget *parent)
  : QWidget(parent), defaults_(std::move(defaults))
{
  auto *layout = new QVBoxLayout(this);
  auto *hint = new QLabel(tr("Choose fonts by feed language. Default follows the Fonts tab. "
                             "You can set the language in Feed Properties → Display."), this);
  hint->setWordWrap(true);
  layout->addWidget(hint);
  table_ = new QTreeWidget(this);
  table_->setRootIsDecorated(false);
  table_->setHeaderLabels({tr("Language"), tr("Article list"), tr("Article title"), tr("Article text")});
  table_->header()->setStretchLastSection(false);
  table_->header()->setSectionResizeMode(QHeaderView::Stretch);
  table_->setContextMenuPolicy(Qt::CustomContextMenu);
  layout->addWidget(table_, 1);
  auto *actions = new QHBoxLayout();
  layout->addLayout(actions);
  auto *add = new QPushButton(tr("Add…"), this);
  auto *edit = new QPushButton(tr("Edit…"), this);
  auto *remove = new QPushButton(tr("Remove"), this);
  auto *suggestions = new QPushButton(tr("Suggest fonts…"), this);
  actions->addWidget(add);
  actions->addWidget(edit);
  actions->addWidget(remove);
  actions->addStretch();
  actions->addWidget(suggestions);
  edit->setEnabled(false);
  remove->setEnabled(false);
  connect(table_, &QTreeWidget::currentItemChanged, this, [edit, remove](QTreeWidgetItem *item) {
    edit->setEnabled(item);
    remove->setEnabled(item);
  });
  connect(add, &QPushButton::clicked, this, [this] { editRule({}); });
  connect(edit, &QPushButton::clicked, this, [this] { editRule(currentTag()); });
  connect(remove, &QPushButton::clicked, this, [this] {
    rules_.remove(currentTag());
    refresh();
  });
  auto *del = new QShortcut(QKeySequence::Delete, table_);
  del->setContext(Qt::WidgetShortcut);
  connect(del, &QShortcut::activated, remove, &QPushButton::click);
  connect(suggestions, &QPushButton::clicked, this, &LanguageFontsPage::suggest);
  connect(table_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *, int column) {
    if (column) editCell(column, false);
    else editRule(currentTag());
  });
  connect(table_, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
    const int column = table_->columnAt(pos.x());
    auto *item = table_->itemAt(pos);
    if (!item || column < 1) return;
    table_->setCurrentItem(item, column);
    QMenu menu(this);
    auto *change = menu.addAction(tr("Change…"));
    auto *reset = menu.addAction(tr("Reset to default"));
    auto *action = menu.exec(table_->viewport()->mapToGlobal(pos));
    if (action == change || action == reset) editCell(column, action == reset);
  });
  QFile file(":/file/language-fonts.json");
  if (file.open(QIODevice::ReadOnly))
    recommendations_ = QJsonDocument::fromJson(file.readAll()).object();
}

void LanguageFontsPage::initialize(const Rules &rules, const QSet<QString> &subscriptions)
{
  rules_ = rules;
  subscriptions_ = subscriptions;
  if (!rules.isEmpty()) installed_ = families();
  refresh();
}

QString LanguageFontsPage::currentTag() const
{
  const auto *item = table_->currentItem();
  return item ? item->data(0, Qt::UserRole).toString() : QString();
}

void LanguageFontsPage::refresh(const QString &select)
{
  table_->clear();
  if (!rules_.isEmpty() && installed_.isEmpty()) installed_ = families();
  for (auto it = rules_.cbegin(); it != rules_.cend(); ++it) {
    auto *item = new QTreeWidgetItem(table_);
    item->setText(0, label(it.key()));
    item->setToolTip(0, label(it.key()) + " · " + it.key());
    item->setData(0, Qt::UserRole, it.key());
    for (int i = 0; i < Count; ++i) {
      const auto &font = it.value()[i];
      const bool missing = font && !available(installed_, *font);
      const auto name = font ? FontStyle::description(*font) : tr("Default");
      item->setText(i+1, missing ? tr("%1 (unavailable)").arg(name) : name);
      item->setToolTip(i+1, item->text(i+1));
      if (font && !missing) item->setFont(i+1, FontStyle::preview(*font));
      else item->setForeground(i+1, palette().brush(QPalette::Disabled, QPalette::Text));
    }
    if (it.key() == select) table_->setCurrentItem(item);
  }
  if (!table_->currentItem()) table_->setCurrentItem(table_->topLevelItem(0));
}

void LanguageFontsPage::saveRule(const QString &tag, const Rule &rule)
{
  if (hasFonts(rule)) rules_.insert(tag, rule);
  else rules_.remove(tag);
  refresh(tag);
}

void LanguageFontsPage::editCell(int column, bool reset)
{
  const auto tag = currentTag();
  if (tag.isEmpty()) return;
  auto draft = rules_.value(tag);
  auto &font = draft[column-1];
  if (reset) font.reset();
  else {
    bool ok = false;
    const auto selected = QFontDialog::getFont(&ok, font.value_or(defaults_(column-1)), this);
    if (!ok) return;
    font = selected;
  }
  saveRule(tag, draft);
}

void LanguageFontsPage::editRule(const QString &tag)
{
  QDialog dialog(this);
  dialog.setWindowTitle(tag.isEmpty() ? tr("Add language fonts") : tr("Edit language fonts"));
  auto *grid = new QGridLayout(&dialog);
  auto *language = new Picker(&dialog, subscriptions_, tag);
  grid->addWidget(new QLabel(tr("Language:"), &dialog), 0, 0, Qt::AlignTop);
  grid->addWidget(language, 0, 1, 1, 3);
  Rule draft = rules_.value(tag);
  std::array<QLabel *, Count> names;
  auto *sample = new QLineEdit(&dialog);
  sample->setObjectName("fontSample");
  sample->setPlaceholderText(tr("Enter your text"));
  sample->setClearButtonEnabled(true);
  sample->setAccessibleName(tr("Font preview text"));
  auto *box = buttons(dialog);
  box->button(QDialogButtonBox::Ok)->setDefault(true);
  auto *notice = new QLabel(&dialog);
  notice->setWordWrap(true);
  grid->addWidget(notice, 6, 0, 1, 4);
  const auto redraw = [&] {
    const auto key = language->selected();
    const bool duplicate = tag.isEmpty() && rules_.contains(key);
    const bool empty = !hasFonts(draft);
    box->button(QDialogButtonBox::Ok)->setEnabled(
        !key.isEmpty() && !duplicate && (!tag.isEmpty() || !empty));
    if (duplicate)
      notice->setText(tr("This language already has a rule. Edit it in the table."));
    else if (empty)
      notice->setText(tag.isEmpty() ? tr("Choose at least one font.")
                                    : tr("Click OK to remove this language rule."));
    notice->setVisible(!key.isEmpty() && (duplicate || empty));
    for (int i = 0; i < Count; ++i) {
      const auto font = draft[i].value_or(defaults_(i));
      const auto face = FontStyle::description(font);
      const auto caption = draft[i] ? face : tr("Default (%1)").arg(face);
      names[i]->setFont(FontStyle::preview(font));
      names[i]->setToolTip(caption);
      names[i]->setText(sample->text().isEmpty() ? caption : sample->text());
    }
  };
  for (int i = 0; i < Count; ++i) {
    names[i] = new QLabel(&dialog);
    names[i]->setTextFormat(Qt::PlainText);
    // Keep the dialog width independent of pasted text.
    names[i]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    names[i]->setMinimumWidth(dialog.fontMetrics().averageCharWidth() * 34);
    auto *change = new QPushButton(tr("Change…"), &dialog);
    auto *reset = new QPushButton(tr("Reset"), &dialog);
    grid->addWidget(new QLabel(table_->headerItem()->text(i+1), &dialog), i+1, 0);
    grid->addWidget(names[i], i+1, 1);
    grid->addWidget(change, i+1, 2);
    grid->addWidget(reset, i+1, 3);
    connect(change, &QPushButton::clicked, &dialog, [&, i] {
      bool ok = false;
      const auto font = QFontDialog::getFont(&ok, draft[i].value_or(defaults_(i)), &dialog);
      if (ok) draft[i] = font;
      redraw();
    });
    connect(reset, &QPushButton::clicked, &dialog, [&, i] { draft[i].reset(); redraw(); });
  }
  auto *copy = new QPushButton(tr("Apply article list font to all"), &dialog);
  grid->addWidget(copy, 4, 1, 1, 3, Qt::AlignLeft);
  connect(copy, &QPushButton::clicked, &dialog, [&] {
    QFont font = draft[List].value_or(defaults_(List));
    // Resolve system aliases only when turning an inherited font into a
    // concrete choice. Keep explicit families intact across machines.
    if (!draft[List]) {
      if (installed_.isEmpty()) installed_ = families();
      if (!available(installed_, font)) {
        font.setFamily(QFontInfo(font).family());
        if (!available(installed_, font)) {
          notice->setText(tr("Cannot copy the default font. Choose an article list font first."));
          notice->show();
          return;
        }
      }
    }
    draft.fill(font);
    redraw();
  });
  grid->addWidget(sample, 5, 0, 1, 4);
  connect(sample, &QLineEdit::textChanged, &dialog, redraw);
  grid->setColumnStretch(1, 1);
  grid->addWidget(box, 7, 0, 1, 4);
  connect(language->box, &QComboBox::currentTextChanged, &dialog, redraw);
  redraw();
  if (dialog.exec() != QDialog::Accepted) return;
  const auto key = language->selected();
  if (key.isEmpty() || (tag.isEmpty() && rules_.contains(key))) return;
  saveRule(key, draft);
}

void LanguageFontsPage::suggest()
{
  installed_ = families();
  QDialog dialog(this);
  dialog.setWindowTitle(tr("Suggested fonts"));
  auto *layout = new QVBoxLayout(&dialog);
  auto *hint = new QLabel(tr("Add installed fonts for all three article fields using the sizes "
                             "from the Fonts tab. Existing rules are kept."), &dialog);
  hint->setWordWrap(true);
  layout->addWidget(hint);
  auto *list = new QTreeWidget(&dialog);
  list->setRootIsDecorated(false);
  list->setHeaderLabels({tr("Language"), tr("Font")});
  layout->addWidget(list);
  Rules candidates;
  const auto choices = suggestions(recommendations_, rules_, installed_);
  for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
    auto *item = new QTreeWidgetItem(list, {label(it.key()), it.value()});
    item->setData(0, Qt::UserRole, it.key());
    item->setFont(1, QFont(it.value()));
    item->setCheckState(0, Qt::Unchecked);
    for (int i = 0; i < Count; ++i) {
      auto font = defaults_(i);
      font.setStyleName(QString());
      font.setFamily(it.value());
      candidates[it.key()][i] = font;
    }
  }
  if (candidates.isEmpty()) {
    QMessageBox::information(this, dialog.windowTitle(), tr("No additional suggested fonts are installed."));
    return;
  }
  QSet<QString> used;
  for (const auto &tag : subscriptions_) used.insert(match(candidates, tag));
  for (int i = 0; i < list->topLevelItemCount(); ++i) {
    auto *item = list->topLevelItem(i);
    if (used.contains(item->data(0, Qt::UserRole).toString())) item->setCheckState(0, Qt::Checked);
  }
  layout->addWidget(buttons(dialog));

  // Measure both columns before stretching the last one. Replace the default
  // tree height with the actual rows, allowing the hint to wrap at this width.
  dialog.ensurePolished();
  list->header()->setStretchLastSection(false);
  list->resizeColumnToContents(0);
  list->resizeColumnToContents(1);
  const int frame = 2 * list->frameWidth();
  const int tableWidth = list->header()->length() + frame;
  int tableHeight = list->header()->sizeHint().height() + frame;
  for (int i = 0; i < list->topLevelItemCount(); ++i)
    tableHeight += list->sizeHintForRow(i);
  // During the initial layout a horizontal scrollbar can trigger a vertical
  // one, leaving both visible even when the content would fit without them.
  tableHeight += list->horizontalScrollBar()->sizeHint().height();
  list->header()->setStretchLastSection(true);

  const auto margins = layout->contentsMargins();
  const QSize limit = screen()->availableGeometry().size() * 0.9;
  const int width = qMin(limit.width(), qMax(dialog.sizeHint().width(),
                                             tableWidth + margins.left() + margins.right()));
  const int height = layout->totalHeightForWidth(width) - list->sizeHint().height() + tableHeight;
  dialog.resize(width, qMin(height, limit.height()));
  if (dialog.exec() != QDialog::Accepted) return;
  for (int i = 0; i < list->topLevelItemCount(); ++i) {
    const auto *item = list->topLevelItem(i);
    const auto key = item->data(0, Qt::UserRole).toString();
    if (item->checkState(0) == Qt::Checked) rules_.insert(key, candidates.value(key));
  }
  refresh();
}
