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
#include "common/tooltip.h"
#include "newsfiltersdialog.h"

#include "app/mainapplication.h"
#include "database/transaction.h"
#include <QPointer>
#include <QSignalBlocker>
#include <QTimer>
#include "filterrulesdialog.h"
#include "feeds/update/parseobject.h"
#include "preferences/settings.h"
#include "widgets/reorderabletreecontroller.h"

NewsFiltersDialog::NewsFiltersDialog(QWidget *parent)
  : Dialog(parent, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint |
           Qt::WindowSystemMenuHint | Qt::WindowMaximizeButtonHint |
           Qt::WindowCloseButtonHint)
{
  setWindowTitle(tr("News Filters"));
  setMinimumWidth(500);
  setMinimumHeight(300);

  filtersTree_ = new QTreeWidget(this);
  filtersTree_->setObjectName("filtersTree");
  filtersTree_->setColumnCount(4);
  filtersTree_->setColumnHidden(0, true);
  filtersTree_->setColumnHidden(3, true);
  filtersTree_->setSortingEnabled(false);
  filtersTree_->header()->resizeSection(1, 150);
  filtersTree_->header()->setSectionsMovable(false);

  QStringList treeItem;
  treeItem << "Id" << tr("Filter Name") << tr("Feeds") << "Num";
  filtersTree_->setHeaderLabels(treeItem);

  QSqlQuery q;
  // Match execution order even before legacy positions have been repaired.
  bool needsOrderRepair = false;
  qint64 previous = 0;
  bool loaded = q.exec("SELECT id, name, feeds, enable, num FROM filters "
                       "ORDER BY COALESCE(NULLIF(num, 0), id), id");
  while (loaded && q.next()) {
    const qint64 position = q.value(4).toLongLong();
    if (position <= previous) needsOrderRepair = true;
    previous = position;
    const QString strNameFeeds = feedScopeText(q.value(2).toString());

    treeItem.clear();
    treeItem << q.value(0).toString()
             << q.value(1).toString()
             << strNameFeeds
             << QString::number(position);
    QTreeWidgetItem *treeWidgetItem = new QTreeWidgetItem(treeItem);
    if (q.value(3).toInt() == 1)
      treeWidgetItem->setCheckState(1, Qt::Checked);
    else
      treeWidgetItem->setCheckState(1, Qt::Unchecked);
    treeWidgetItem->setToolTip(2, ToolTip::wrapAsHtml(strNameFeeds));
    filtersTree_->addTopLevelItem(treeWidgetItem);
  }
  QString listError;
  if (!loaded || q.lastError().isValid()) {
    loaded = false;
    listError = q.lastError().text();
  } else if (needsOrderRepair) {
    q.finish();
    QSqlDatabase db = QSqlDatabase::database();
    loaded = DbTransaction::run(db, "Repair article filter order", [&](QSqlQuery &update) {
      if (!update.prepare(QStringLiteral("UPDATE filters SET num=? WHERE id=?"))) return false;
      for (int row = 0; row < filtersTree_->topLevelItemCount(); ++row) {
        auto *item = filtersTree_->topLevelItem(row);
        if (item->text(3).toLongLong() == row + 1) continue;
        update.bindValue(0, row + 1);
        update.bindValue(1, item->text(0).toInt());
        if (!update.exec() || update.numRowsAffected() != 1) return false;
      }
      return true;
    }, &listError);
    if (loaded) {
      for (int row = 0; row < filtersTree_->topLevelItemCount(); ++row)
        filtersTree_->topLevelItem(row)->setText(3, QString::number(row + 1));
    }
  }
  if (!loaded) {
    filtersTree_->clear();
    filtersTree_->setDisabled(true);
    QTimer::singleShot(0, this, [this, listError] {
      QMessageBox::warning(this, tr("News Filters"), listError);
    });
  }

  QPushButton *newButton = new QPushButton(tr("Create..."), this);
  newButton->setEnabled(filtersTree_->isEnabled());
  connect(newButton, &QAbstractButton::clicked, this, &NewsFiltersDialog::newFilter);
  QPushButton *editButton = new QPushButton(tr("Edit..."), this);
  connect(editButton, &QAbstractButton::clicked, this, &NewsFiltersDialog::editFilter);
  QPushButton *deleteButton = new QPushButton(tr("Delete..."), this);
  connect(deleteButton, &QAbstractButton::clicked, this, &NewsFiltersDialog::deleteFilter);

  QPushButton *moveUpButton = new QPushButton(tr("Move up"), this);
  QPushButton *moveDownButton = new QPushButton(tr("Move down"), this);

  QPushButton *runFilterButton = new QPushButton(tr("Apply Filter"), this);
  connect(runFilterButton, &QAbstractButton::clicked, this, &NewsFiltersDialog::applyFilter);

  QVBoxLayout *buttonsVLayout = new QVBoxLayout();
  buttonsVLayout->addWidget(newButton);
  buttonsVLayout->addWidget(editButton);
  buttonsVLayout->addWidget(deleteButton);
  buttonsVLayout->addSpacing(10);
  buttonsVLayout->addWidget(moveUpButton);
  buttonsVLayout->addWidget(moveDownButton);
  buttonsVLayout->addStretch();
  buttonsVLayout->addWidget(runFilterButton);

  QHBoxLayout *mainlayout = new QHBoxLayout();
  mainlayout->setContentsMargins(0, 0, 0, 0);
  mainlayout->addWidget(filtersTree_);
  mainlayout->addLayout(buttonsVLayout);

  pageLayout->addLayout(mainlayout);

  buttonBox->addButton(QDialogButtonBox::Close);

  filtersTree_->setCurrentIndex(QModelIndex());

  new ReorderableTreeController(
      filtersTree_, moveUpButton, moveDownButton, nullptr,
      {editButton, deleteButton, runFilterButton},
      [this](QTreeWidgetItem *moved, QTreeWidgetItem *other) {
        auto access = DatabaseUi::tryAccess(this);
        if (!access.owns_lock()) return false;
        QSqlDatabase db = QSqlDatabase::database();
        QString error;
        if (!DbTransaction::run(db, "Reorder article filters", [&](QSqlQuery &q) {
          if (!q.prepare(QStringLiteral("UPDATE filters SET num=? WHERE id=?"))) return false;
          for (QTreeWidgetItem *item : {moved, other}) {
            q.bindValue(0, (item == moved ? other : moved)->text(3).toLongLong());
            q.bindValue(1, item->text(0).toInt());
            if (!q.exec() || q.numRowsAffected() != 1) return false;
          }
          return true;
        }, &error)) {
          access.unlock();
          QMessageBox::warning(this, tr("News Filters"),
                               tr("Could not reorder the filters.\n%1").arg(error));
          return false;
        }
        const QString numMoved = moved->text(3);
        moved->setText(3, other->text(3));
        other->setText(3, numMoved);
        return true;
      });
  connect(filtersTree_, &QAbstractItemView::doubleClicked, this, &NewsFiltersDialog::editFilter);
  connect(filtersTree_, &QTreeWidget::itemChanged, this, &NewsFiltersDialog::slotItemChanged);
  bindGeometrySetting(QStringLiteral("newsFiltersDlg/geometry"), QSizeF(2, 2));
}

void NewsFiltersDialog::newFilter()
{
  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  QPointer<FilterRulesDialog> filterRulesDialog = new FilterRulesDialog(
        parentWidget(), -1);

  access.unlock();
  int result = filterRulesDialog->exec();
  // The parent may have been destroyed by tray Exit during the modal loop.
  if (!filterRulesDialog) return;
  if (result == QDialog::Rejected) {
    delete filterRulesDialog.data();
    return;
  }

  int filterId = filterRulesDialog->filterId_;
  delete filterRulesDialog.data();

  reloadFilter(filterId, true);
}

void NewsFiltersDialog::editFilter()
{
  const QPersistentModelIndex selected(filtersTree_->currentIndex());
  if (!selected.isValid()) return;
  const int filterId = selected.sibling(selected.row(), 0).data().toInt();

  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  QPointer<FilterRulesDialog> filterRulesDialog = new FilterRulesDialog(
        parentWidget(), filterId);

  access.unlock();
  int result = filterRulesDialog->exec();
  // The parent may have been destroyed by tray Exit during the modal loop.
  if (!filterRulesDialog) return;
  if (result == QDialog::Rejected) {
    delete filterRulesDialog.data();
    return;
  }

  delete filterRulesDialog.data();

  reloadFilter(filterId, false);
}

void NewsFiltersDialog::reloadFilter(int filterId, bool added)
{
  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    QTimer::singleShot(50, this, [this, filterId, added] { reloadFilter(filterId, added); });
    return;
  }
  QSqlQuery q;
  if (!q.exec(QStringLiteral("SELECT name, feeds, enable, num FROM filters WHERE id=%1").arg(filterId)) ||
      !q.next()) {
    access.unlock();
    if (q.lastError().isValid() || added)
      QMessageBox::warning(this, tr("News Filters"),
                           tr("The filter was saved but could not be reloaded.\n%1").arg(q.lastError().text()));
    return;
  }
  const QString scope = feedScopeText(q.value(1).toString());
  const QString id = QString::number(filterId);
  const auto matches = filtersTree_->findItems(id, Qt::MatchExactly, 0);
  if (matches.isEmpty() && !added) return;
  auto *item = matches.isEmpty() ? new QTreeWidgetItem() : matches.first();
  {
    const QSignalBlocker blocker(filtersTree_);
    item->setText(0, id);
    item->setText(1, q.value(0).toString());
    item->setText(2, scope);
    item->setText(3, q.value(3).toString());
    item->setCheckState(1, q.value(2).toBool() ? Qt::Checked : Qt::Unchecked);
    item->setToolTip(2, ToolTip::wrapAsHtml(scope));
  }
  if (matches.isEmpty()) {
    filtersTree_->addTopLevelItem(item);
    filtersTree_->setCurrentItem(item);
  }
}

void NewsFiltersDialog::deleteFilter()
{
  const QPersistentModelIndex selected(filtersTree_->currentIndex());
  if (!selected.isValid()) return;
  const int filterId = selected.sibling(selected.row(), 0).data().toInt();
  QPointer<QMessageBox> msgBox = new QMessageBox(this);
  msgBox->setIcon(QMessageBox::Question);
  msgBox->setWindowTitle(tr("Delete Filter"));
  msgBox->setText(QString(tr("Are you sure you want to delete the filter '%1'?")).
                 arg(selected.sibling(selected.row(), 1).data().toString()));
  msgBox->setStandardButtons(QMessageBox::Yes | QMessageBox::No);
  msgBox->setDefaultButton(QMessageBox::No);

  const int result = msgBox->exec();
  if (!msgBox) return;
  delete msgBox.data();
  if (result != QMessageBox::Yes) return;

  if (!selected.isValid()) return;

  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  QSqlDatabase db = QSqlDatabase::database();
  QString error;
  if (!DbTransaction::run(db, "Delete article filter", [&](QSqlQuery &q) {
    return q.exec(QStringLiteral("DELETE FROM filterConditions WHERE idFilter=%1").arg(filterId))
        && q.exec(QStringLiteral("DELETE FROM filterActions WHERE idFilter=%1").arg(filterId))
        && q.exec(QStringLiteral("DELETE FROM filters WHERE id=%1").arg(filterId))
        && q.numRowsAffected() == 1;
  }, &error)) {
    access.unlock();
    QMessageBox::warning(this, tr("Delete Filter"),
                         tr("Could not delete the filter.\n%1").arg(error));
    return;
  }

  delete filtersTree_->takeTopLevelItem(selected.row());
}

void NewsFiltersDialog::applyFilter()
{
  auto *item = filtersTree_->currentItem();
  if (!item) return;
  const int filterId = item->text(0).toInt();
  auto access = DatabaseUi::tryAccess(this);
  if (!access.owns_lock()) return;
  QApplication::setOverrideCursor(QCursor(Qt::WaitCursor));
  QSqlQuery q;
  QString qStr = QString("SELECT feeds FROM filters WHERE id='%1'").
      arg(filterId);
  q.exec(qStr);
  if (q.first()) {
    const QString scope = q.value(0).toString();
    q.finish();
    // Resolve a global rule against the subscriptions that exist at execution.
    // Folder IDs in older selections are harmless and are not execution targets.
    if (!q.prepare("SELECT id FROM feeds WHERE xmlUrl!='' "
                   "AND (?='*' OR instr(?, ',' || id || ',')>0)")) {
      access.unlock();
      QApplication::restoreOverrideCursor();
      QMessageBox::warning(this, tr("Could not load feeds"), q.lastError().text());
      return;
    }
    q.addBindValue(scope);
    q.addBindValue(scope);
    if (!q.exec()) {
      access.unlock();
      QApplication::restoreOverrideCursor();
      QMessageBox::warning(this, tr("Could not load feeds"), q.lastError().text());
      return;
    }
    QList<int> feedIds;
    while (q.next()) feedIds.append(q.value(0).toInt());
    if (q.lastError().isValid()) {
      access.unlock();
      QApplication::restoreOverrideCursor();
      QMessageBox::warning(this, tr("Could not load feeds"), q.lastError().text());
      return;
    }
    q.finish();
    for (int id : feedIds)
      mainApp->runUserFilter(id, filterId);
  }

  QApplication::restoreOverrideCursor();
}

void NewsFiltersDialog::slotItemChanged(QTreeWidgetItem *item, int column)
{
  if (column == 1) {
    int enable = 0;
    if (item->checkState(1) == Qt::Checked) enable = 1;

    QSqlQuery q;
    QString qStr = QString("UPDATE filters SET enable='%1' WHERE id=='%2'").
        arg(enable).arg(item->text(0).toInt());
    auto access = Database::tryAccess();
    if (access.owns_lock() && q.exec(qStr) && q.numRowsAffected() == 1) return;

    const QSignalBlocker blocker(filtersTree_);
    item->setCheckState(1, enable ? Qt::Unchecked : Qt::Checked);
    const QString error = access.owns_lock() ? q.lastError().text() : DatabaseUi::busyMessage();
    QTimer::singleShot(0, this, [this, error] {
      QMessageBox::warning(this, tr("News Filters"),
                           tr("Could not change the filter state.\n%1").arg(error));
    });
  }
}

QString NewsFiltersDialog::feedScopeText(const QString &scope) const
{
  if (scope == "*") return tr("All feeds (including future feeds)");
  QStringList names;
  QSqlQuery q;
  q.prepare("SELECT text FROM feeds WHERE id=? AND xmlUrl!=''");
  for (const QString &id : scope.split(",", Qt::SkipEmptyParts)) {
    q.bindValue(0, id.toInt());
    if (q.exec() && q.next()) names.append(q.value(0).toString());
    q.finish();
  }
  return names.isEmpty() ? tr("No feeds") : names.join("; ");
}
