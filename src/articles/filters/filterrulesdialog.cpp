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
#include "filterrulesdialog.h"
#include "widgets/appicon.h"
#include "database/transaction.h"
#include <utility>

#include "app/mainapplication.h"
#include "preferences/settings.h"
#include "feeds/feedselectiontree.h"
#include <QCheckBox>
#include <QDebug>
#include <QMessageBox>
#include <QSet>
#include <QSignalBlocker>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimer>
#include <QVariant>

FilterRulesDialog::FilterRulesDialog(QWidget *parent, int filterId, int feedId)
  : Dialog(parent, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
           Qt::WindowSystemMenuHint | Qt::WindowMaximizeButtonHint |
           Qt::WindowCloseButtonHint)
  , filterId_(filterId)
{
  setWindowTitle(tr("Filter Rules"));
  setMinimumHeight(300);

  allFeeds_ = new QCheckBox(tr("All feeds (including future feeds)"), this);
  allFeeds_->setToolTip(tr("Apply this rule to every feed, including feeds added later."));
  feedsTree_ = new QTreeWidget(this);
  FeedSelectionTree::configure(feedsTree_, QStringLiteral("feedsTreeFR"),
                               {tr("Feeds"), QStringLiteral("Id")});

  QString treeError;
  if (!FeedSelectionTree::populate(feedsTree_, QSqlDatabase::database(),
                                  mainApp->mainWindow()->defaultIconFeeds_,
                                  tr("Select all current feeds"), feedId, treeError)) {
    loadFailed(treeError);
  }

  if (auto *root = feedsTree_->topLevelItem(0); root && !loadFailed_ && feedId != -1) {
    int rowCount = 0;
    QTreeWidgetItem *childItem = root;
    while (childItem) {
      if (childItem->text(1).toInt() == feedId) break;
      rowCount++;
      childItem = feedsTree_->itemBelow(childItem);
    }
    feedsTree_->verticalScrollBar()->setValue(rowCount);
    root->setCheckState(0, Qt::Unchecked);
  }
  connect(feedsTree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int column) {
    if (column == 0) FeedSelectionTree::cascadeChecks(feedsTree_, item);
  });

  connect(allFeeds_, &QCheckBox::toggled, feedsTree_, &QWidget::setDisabled);

  filterName_ = new LineEdit(this);
  QHBoxLayout *filterNamelayout = new QHBoxLayout();
  filterNamelayout->addWidget(new QLabel(tr("Filter name:")));
  filterNamelayout->addWidget(filterName_);

  matchComboBox_ = new QComboBox(this);

  QStringList itemList;
  itemList << tr("Match all news") << tr("Match all conditions")
           << tr("Match any condition");
  matchComboBox_->addItems(itemList);
  matchComboBox_->setCurrentIndex(1);
  connect(matchComboBox_, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &FilterRulesDialog::selectMatch);

  QHBoxLayout *matchLayout = new QHBoxLayout();
  matchLayout->addWidget(matchComboBox_);
  matchLayout->addStretch();

  conditionScrollArea_ = new QScrollArea(this);
  conditionScrollArea_->setFocusPolicy(Qt::NoFocus);
  conditionScrollArea_->setWidgetResizable(true);

  conditionLayout_ = new QVBoxLayout();
  conditionLayout_->setContentsMargins(1, 1, 1, 1);
  conditionLayout_->setSpacing(1);
  conditionLayout_->addStretch();
  conditionLayout_->addSpacing(25);
  if (filterId_ == -1)
    addCondition();

  conditionWidget_ = new QWidget(this);
  conditionWidget_->setObjectName("infoWidgetFR");
  conditionWidget_->setLayout(conditionLayout_);
  conditionScrollArea_->setWidget(conditionWidget_);

  QVBoxLayout *splitterLayoutV1 = new QVBoxLayout();
  splitterLayoutV1->setContentsMargins(0, 0, 0, 0);
  splitterLayoutV1->addLayout(matchLayout);
  splitterLayoutV1->addWidget(conditionScrollArea_, 1);

  QWidget *splitterWidget1 = new QWidget(this);
  splitterWidget1->setMinimumWidth(400);
  splitterWidget1->setLayout(splitterLayoutV1);

  actionsScrollArea_ = new QScrollArea(this);
  actionsScrollArea_->setWidgetResizable(true);
  actionsScrollArea_->setFocusPolicy(Qt::NoFocus);

  // Snapshot labels with the rule so adding an action needs no further SQL.
  QSqlQuery q;
  if (!q.exec("SELECT id, name, image FROM labels ORDER BY num"))
    loadFailed(q.lastError().text());
  while (q.next()) {
    int idLabel = q.value(0).toInt();
    QString nameLabel = q.value(1).toString();
    if (idLabel >= 1 && idLabel <= 6 && (MainWindow::nameLabels().at(idLabel-1) == nameLabel)) {
      nameLabel = MainWindow::trNameLabels().at(idLabel-1);
    }
    QByteArray byteArray = q.value(2).toByteArray();
    QPixmap imageLabel;
    if (!byteArray.isNull())
      imageLabel.loadFromData(byteArray);

    labels_.append(Label{QIcon(imageLabel), nameLabel, idLabel});
  }

  if (q.lastError().isValid()) loadFailed(q.lastError().text());

  actionsLayout_ = new QVBoxLayout();
  actionsLayout_->setContentsMargins(1, 1, 1, 1);
  actionsLayout_->setSpacing(1);
  actionsLayout_->addStretch();
  actionsLayout_->addSpacing(25);
  if (filterId_ == -1)
    addAction();

  actionsWidget_ = new QWidget(this);
  actionsWidget_->setObjectName("actionsWidgetFR");
  actionsWidget_->setLayout(actionsLayout_);
  actionsScrollArea_->setWidget(actionsWidget_);

  QVBoxLayout *splitterLayoutV2 = new QVBoxLayout();
  splitterLayoutV2->setContentsMargins(0, 0, 0, 0);
  splitterLayoutV2->addWidget(new QLabel(tr("Perform these actions:")));
  splitterLayoutV2->addWidget(actionsScrollArea_, 1);

  QWidget *splitterWidget2 = new QWidget(this);
  splitterWidget2->setLayout(splitterLayoutV2);

  QSplitter *spliter = new QSplitter(Qt::Vertical, this);
  spliter->setChildrenCollapsible(false);
  spliter->addWidget(splitterWidget1);
  spliter->addWidget(splitterWidget2);

  QVBoxLayout *rulesLayout = new QVBoxLayout();
  rulesLayout->setContentsMargins(0, 0, 0, 0);
  rulesLayout->addLayout(filterNamelayout);
  rulesLayout->addWidget(spliter);

  QWidget *rulesWidget = new QWidget(this);
  rulesWidget->setLayout(rulesLayout);

  QSplitter *mainSpliter = new QSplitter(this);
  mainSpliter->setChildrenCollapsible(false);
  mainSpliter->addWidget(rulesWidget);
  auto *scopeWidget = new QWidget(this);
  auto *scopeLayout = new QVBoxLayout(scopeWidget);
  scopeLayout->setContentsMargins(0, 0, 0, 0);
  scopeLayout->addWidget(allFeeds_);
  scopeLayout->addWidget(feedsTree_);
  mainSpliter->addWidget(scopeWidget);

  QLabel *iconWarning = new QLabel(this);
  iconWarning->setPixmap(QPixmap(AppIcon::imagePath(":/icons/warning")));
  textWarning_ = new QLabel(this);
  QFont font = textWarning_->font();
  font.setBold(true);
  textWarning_->setFont(font);

  QHBoxLayout *warningLayout = new QHBoxLayout();
  warningLayout->setContentsMargins(0, 0, 0, 0);
  warningLayout->addWidget(iconWarning);
  warningLayout->addWidget(textWarning_, 1);

  warningWidget_ = new QWidget(this);
  warningWidget_->setLayout(warningLayout);
  warningWidget_->setVisible(false);

  buttonsLayout->insertWidget(0, warningWidget_, 1);
  buttonBox->addButton(QDialogButtonBox::Ok);
  buttonBox->addButton(QDialogButtonBox::Cancel);
  connect(buttonBox, &QDialogButtonBox::accepted, this, &FilterRulesDialog::acceptDialog);

  pageLayout->addWidget(mainSpliter);

  if (!loadFailed_) setData();

  filterName_->setFocus();
  filterName_->selectAll();

  bindGeometrySetting(QStringLiteral("filterRulesDlg/geometry"));

  connect(filterName_, &QLineEdit::textChanged, this, &FilterRulesDialog::filterNameChanged);
}

void FilterRulesDialog::loadFailed(const QString &detail)
{
  if (loadFailed_) return;
  loadFailed_ = true;
  // Feed and label loading can run before the buttons have been created.
  QTimer::singleShot(0, this, [this, detail] {
    buttonBox->button(QDialogButtonBox::Ok)->setEnabled(false);
    QMessageBox::warning(this, tr("Filter Rules"),
                         tr("Could not load the complete filter. Saving is disabled.\n%1").arg(detail));
  });
}

void FilterRulesDialog::setData()
{
  if (filterId_ == -1) return;

  QSqlQuery q;
  QString qStr = QString("SELECT name, type, feeds FROM filters WHERE id=='%1'").
      arg(filterId_);
  if (!q.exec(qStr)) return loadFailed(q.lastError().text());
  if (!q.next())
    return loadFailed(q.lastError().isValid() ? q.lastError().text()
                                              : tr("The filter no longer exists."));
  {
    filterName_->setText(q.value(0).toString());

    matchComboBox_->setCurrentIndex(q.value(1).toInt());

    const QString scope = q.value(2).toString();
    allFeeds_->setChecked(scope == "*");
    const QStringList strIdFeeds = scope.split(",", Qt::SkipEmptyParts);
    QSet<QString> selectedIds;
    for (const QString &strIdFeed : strIdFeeds) selectedIds.insert(strIdFeed);
    const QSignalBlocker blocker(feedsTree_);
    bool allChecked = true;
    QTreeWidgetItem *root = feedsTree_->topLevelItem(0);
    for (QTreeWidgetItemIterator it(feedsTree_); *it; ++it) {
      QTreeWidgetItem *item = *it;
      if (item == root) continue;
      if (selectedIds.contains(item->text(1))) item->setCheckState(0, Qt::Checked);
      if (item->checkState(0) == Qt::Unchecked) allChecked = false;
    }
    if (root && !allChecked) root->setCheckState(0, Qt::Unchecked);

    qStr = QString("SELECT field, condition, content "
                   "FROM filterConditions WHERE idFilter=='%1' ORDER BY content").
        arg(filterId_);
    if (!q.exec(qStr)) return loadFailed(q.lastError().text());
    while (q.next()) {
      ItemCondition *itemCondition = addCondition();
      itemCondition->comboBox1_->setCurrentIndex(q.value(0).toInt());
      itemCondition->comboBox2_->setCurrentIndex(q.value(1).toInt());
      if (q.value(0).toInt() == 4)
        itemCondition->comboBox3_->setCurrentIndex(q.value(2).toInt());
      else
        itemCondition->lineEdit_->setText(q.value(2).toString());
    }
    if (q.lastError().isValid()) return loadFailed(q.lastError().text());
    if (conditionLayout_->count() == 2)
      addCondition();

    qStr = QString("SELECT action, params "
                   "FROM filterActions WHERE idFilter=='%1'").
        arg(filterId_);
    if (!q.exec(qStr)) return loadFailed(q.lastError().text());
    while (q.next()) {
      ItemAction *itemAction = addAction();
      int action = q.value(0).toInt();
      itemAction->comboBox1_->setCurrentIndex(action);
      if (action == 3) {
        const int labelId = q.value(1).toInt();
        int index = itemAction->comboBox2_->findData(labelId);
        if (index < 0) {
          itemAction->comboBox2_->insertItem(
              0, tr("Missing label (#%1)").arg(labelId), QVariant());
          index = 0;
        }
        itemAction->comboBox2_->setCurrentIndex(index);
      } else if (action == 4) {
        itemAction->soundPathEdit_->setText(q.value(1).toString());
      } else if (action == 5) {
        itemAction->setColor(q.value(1).toString());
      }
    }
    if (q.lastError().isValid()) return loadFailed(q.lastError().text());
    if (actionsLayout_->count() == 2)
      addPlaceholderAction();
  }
}

void FilterRulesDialog::acceptDialog()
{
  if (loadFailed_) return;
  if (filterName_->text().isEmpty()) {
    filterName_->setFocus();
    textWarning_->setText(tr("Please enter a name for the filter."));
    warningWidget_->setVisible(true);
    return;
  }

  if (matchComboBox_->currentIndex() != 0) {
    for (int i = 0; i < conditionLayout_->count()-2; i++) {
      ItemCondition *itemCondition =
          qobject_cast<ItemCondition*>(conditionLayout_->itemAt(i)->widget());
      if ((itemCondition->comboBox1_->currentIndex() != 4) &&
          itemCondition->lineEdit_->text().isEmpty()) {
        itemCondition->lineEdit_->setFocus();
        textWarning_->setText(tr("Please enter a search condition for the article filter."));
        warningWidget_->setVisible(true);
        return;
      }
    }
  }

  for (int i = 0; i < actionsLayout_->count() - 2; ++i) {
    ItemAction *itemAction =
        qobject_cast<ItemAction *>(actionsLayout_->itemAt(i)->widget());
    if (!itemAction) continue;
    const int action = itemAction->comboBox1_->currentIndex();
    if (action < 0) {
      itemAction->comboBox1_->setFocus();
      textWarning_->setText(tr("Please select an action for the article filter."));
      warningWidget_->setVisible(true);
      return;
    }
    if (action == 3) {
      const QVariant labelData = itemAction->comboBox2_->currentData();
      if (itemAction->comboBox2_->currentIndex() < 0 ||
          !labelData.isValid() || labelData.toInt() <= 0) {
        itemAction->comboBox2_->setFocus();
        textWarning_->setText(tr("Please select a valid label for the article filter."));
        warningWidget_->setVisible(true);
        return;
      }
    }
  }

  feedsTree_->expandAll();
  QString strIdFeeds;
  QTreeWidgetItem *treeItem = feedsTree_->itemBelow(feedsTree_->topLevelItem(0));
  while (treeItem) {
    if (treeItem->checkState(0) == Qt::Checked) {
      strIdFeeds.append(",");
      strIdFeeds.append(treeItem->text(1));
    }
    treeItem = feedsTree_->itemBelow(treeItem);
  }
  strIdFeeds.append(",");
  // '*' is an explicit dynamic scope; an empty selection still means no feeds.
  if (allFeeds_->isChecked()) strIdFeeds = "*";

  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  QSqlDatabase db = QSqlDatabase::database();
  int targetFilterId = filterId_;
  QString errorText;
  if (!DbTransaction::run(db, "Save article filter", [&](QSqlQuery &q) {
    if (targetFilterId == -1) {
      if (!q.prepare(QStringLiteral("INSERT INTO filters (name, type, feeds) VALUES (?, ?, ?)")))
        return false;
      q.addBindValue(filterName_->text());
      q.addBindValue(matchComboBox_->currentIndex());
      q.addBindValue(strIdFeeds);
      if (!q.exec()) return false;

      bool idOk = false;
      targetFilterId = q.lastInsertId().toInt(&idOk);
      q.finish();
      if (!idOk || targetFilterId <= 0) {
        errorText = tr("Could not obtain the new article filter ID.");
        return false;
      }

      if (!q.prepare(QStringLiteral("UPDATE filters SET num=? WHERE id=?")))
        return false;
      q.addBindValue(targetFilterId);
      q.addBindValue(targetFilterId);
      if (!q.exec()) return false;
      q.finish();
    } else {
      if (!q.prepare(QStringLiteral("UPDATE filters SET name=?, type=?, feeds=? WHERE id=?")))
        return false;
      q.addBindValue(filterName_->text());
      q.addBindValue(matchComboBox_->currentIndex());
      q.addBindValue(strIdFeeds);
      q.addBindValue(targetFilterId);
      if (!q.exec()) return false;
      if (q.numRowsAffected() != 1) {
        errorText = tr("The filter could not be updated.");
        return false;
      }
      q.finish();

      if (!q.prepare(QStringLiteral("DELETE FROM filterConditions WHERE idFilter=?")))
        return false;
      q.addBindValue(targetFilterId);
      if (!q.exec()) return false;
      q.finish();

      if (!q.prepare(QStringLiteral("DELETE FROM filterActions WHERE idFilter=?")))
        return false;
      q.addBindValue(targetFilterId);
      if (!q.exec()) return false;
      q.finish();
    }

    if (!q.prepare(QStringLiteral("INSERT INTO filterConditions "
                                  "(idFilter, field, condition, content) "
                                  "VALUES (?, ?, ?, ?)")))
      return false;
    for (int i = 0; i < conditionLayout_->count() - 2; ++i) {
      ItemCondition *itemCondition =
          qobject_cast<ItemCondition *>(conditionLayout_->itemAt(i)->widget());
      if (!itemCondition) continue;
      q.addBindValue(targetFilterId);
      q.addBindValue(itemCondition->comboBox1_->currentIndex());
      q.addBindValue(itemCondition->comboBox2_->currentIndex());
      if (itemCondition->comboBox1_->currentIndex() == 4)
        q.addBindValue(itemCondition->comboBox3_->currentIndex());
      else
        q.addBindValue(itemCondition->lineEdit_->text());
      if (!q.exec()) return false;
    }
    q.finish();

    if (!q.prepare(QStringLiteral("INSERT INTO filterActions "
                                  "(idFilter, action, params) "
                                  "VALUES (?, ?, ?)")))
      return false;
    for (int i = 0; i < actionsLayout_->count() - 2; ++i) {
      ItemAction *itemAction =
          qobject_cast<ItemAction *>(actionsLayout_->itemAt(i)->widget());
      if (!itemAction) continue;
      const int action = itemAction->comboBox1_->currentIndex();
      q.addBindValue(targetFilterId);
      q.addBindValue(action);
      if (action == 3)
        q.addBindValue(itemAction->comboBox2_->itemData(itemAction->comboBox2_->currentIndex()));
      else if (action == 4)
        q.addBindValue(itemAction->soundPathEdit_->text());
      else if (action == 5)
        q.addBindValue(itemAction->colorButton_->toolTip());
      else
        q.addBindValue(0);
      if (!q.exec()) return false;
    }
    q.finish();
    return true;
  }, &errorText)) {
    access.unlock();
    QMessageBox::warning(
        this, tr("Save Filter"),
        tr("Could not save the article filter:\n%1").arg(errorText));
    return;
  }
  access.unlock();
  filterId_ = targetFilterId;
  accept();
}

void FilterRulesDialog::filterNameChanged(const QString &)
{
  warningWidget_->setVisible(false);
}

void FilterRulesDialog::selectMatch(int index)
{
  if (index == 0) {
    conditionWidget_->setEnabled(false);
  } else {
    conditionWidget_->setEnabled(true);
  }
}

ItemCondition *FilterRulesDialog::addCondition()
{
  ItemCondition *itemCondition = new ItemCondition(this);
  conditionLayout_->insertWidget(conditionLayout_->count() - 2, itemCondition);
  connect(itemCondition->addButton_, &QAbstractButton::clicked, this, &FilterRulesDialog::addCondition);
  connect(itemCondition, &ItemCondition::signalDeleteCondition, this, &FilterRulesDialog::deleteCondition);

  QScrollBar *scrollBar = conditionScrollArea_->verticalScrollBar();
  scrollBar->setValue(scrollBar->maximum() -
                      scrollBar->minimum() +
                      scrollBar->pageStep());
  itemCondition->lineEdit_->setFocus();
  connect(itemCondition->lineEdit_, &QLineEdit::textChanged, this, &FilterRulesDialog::filterNameChanged);
  connect(itemCondition->comboBox1_, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, [this, itemCondition](int) {
    filterNameChanged(itemCondition->comboBox1_->currentText());
  });
  return itemCondition;
}

void FilterRulesDialog::deleteCondition(ItemCondition *item)
{
  delete item;
  if (conditionLayout_->count() == 2) {
    addCondition();
  }
}

ItemAction *FilterRulesDialog::addAction()
{
  ItemAction *itemAction = new ItemAction(this);

  for (const auto &label : std::as_const(labels_))
    itemAction->comboBox2_->addItem(label.icon, label.name, label.id);

  actionsLayout_->insertWidget(actionsLayout_->count() - 2, itemAction);
  connect(itemAction, &ItemAction::signalPlaySound,
          qobject_cast<MainWindow *>(parent()), &MainWindow::slotPlaySound);
  connect(itemAction->addButton_, &QAbstractButton::clicked, this, &FilterRulesDialog::addAction);
  connect(itemAction, &ItemAction::signalDeleteAction, this, &FilterRulesDialog::deleteAction);
  connect(itemAction->comboBox1_, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, [this](int) { warningWidget_->setVisible(false); });
  connect(itemAction->comboBox2_, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, [this](int) { warningWidget_->setVisible(false); });
  return itemAction;
}

void FilterRulesDialog::addPlaceholderAction()
{
  ItemAction *itemAction = addAction();
  itemAction->comboBox1_->setPlaceholderText(tr("Select an action..."));
  itemAction->comboBox1_->setCurrentIndex(-1);
}

void FilterRulesDialog::deleteAction(ItemAction *item)
{
  delete item;
  if (actionsLayout_->count() == 2) {
    addPlaceholderAction();
  }
}
