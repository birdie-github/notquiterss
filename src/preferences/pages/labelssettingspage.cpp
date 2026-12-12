// SPDX-License-Identifier: GPL-3.0-or-later
#include "labelssettingspage.h"

#include "articles/labeldialog.h"
#include "mainwindow/mainwindow.h"
#include "preferences/optionsdialog.h"
#include "preferences/optionspagebuilder.h"
#include "widgets/reorderabletreecontroller.h"

#include <QBuffer>
#include <QDebug>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QList>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <utility>

namespace {
struct DependentFilter {
  int id = 0;
  QString name;
  bool hasOtherActions = false;
};

bool findDependentFilters(const QSqlDatabase &db, int labelId,
                          QList<DependentFilter> &dependents, QString &error)
{
  dependents.clear();
  QSqlQuery q(db);
  if (!q.exec(QStringLiteral(
          "SELECT f.id, f.name, fa.action, fa.params "
          "FROM filters f "
          "JOIN filterActions fa ON fa.idFilter = f.id "
          "ORDER BY f.num, f.id"))) {
    error = q.lastError().text();
    return false;
  }

  struct FilterInfo {
    int id = 0;
    QString name;
    bool usesLabel = false;
    bool hasOtherActions = false;
  };
  QList<int> order;
  QHash<int, FilterInfo> byId;
  while (q.next()) {
    const int filterId = q.value(0).toInt();
    auto it = byId.find(filterId);
    if (it == byId.end()) {
      it = byId.insert(filterId, FilterInfo{filterId, q.value(1).toString(), false, false});
      order.append(filterId);
    }
    const bool matchesLabel = (q.value(2).toInt() == 3 && q.value(3).toInt() == labelId);
    if (matchesLabel)
      it->usesLabel = true;
    else
      it->hasOtherActions = true;
  }
  if (q.lastError().isValid()) {
    error = q.lastError().text();
    return false;
  }

  for (int filterId : std::as_const(order)) {
    const FilterInfo &info = byId.value(filterId);
    if (info.usesLabel)
      dependents.append(DependentFilter{info.id, info.name, info.hasOtherActions});
  }
  return true;
}

bool removeLabelFilterActions(QSqlDatabase &db, int labelId, QSet<int> &affectedFilterIds)
{
  QSqlQuery q(db);
  if (!q.exec(QStringLiteral("SELECT id, idFilter, action, params FROM filterActions")))
    return false;

  QList<int> actionIdsToDelete;
  while (q.next()) {
    // Compare in C++ so SQLite varchar affinity cannot hide integer/text mismatches.
    if (q.value(2).toInt() == 3 && q.value(3).toInt() == labelId) {
      actionIdsToDelete.append(q.value(0).toInt());
      affectedFilterIds.insert(q.value(1).toInt());
    }
  }
  if (q.lastError().isValid()) return false;
  q.finish();

  if (actionIdsToDelete.isEmpty()) return true;

  if (!q.prepare(QStringLiteral("DELETE FROM filterActions WHERE id=?")))
    return false;
  for (int actionId : std::as_const(actionIdsToDelete)) {
    q.addBindValue(actionId);
    if (!q.exec()) return false;
  }
  return true;
}

bool disableEmptyFilters(QSqlDatabase &db, const QSet<int> &affectedFilterIds)
{
  if (affectedFilterIds.isEmpty()) return true;

  QSqlQuery checkQuery(db);
  if (!checkQuery.prepare(QStringLiteral("SELECT 1 FROM filterActions WHERE idFilter=? LIMIT 1")))
    return false;

  QSqlQuery disableQuery(db);
  if (!disableQuery.prepare(QStringLiteral("UPDATE filters SET enable=0 WHERE id=?")))
    return false;

  for (int filterId : affectedFilterIds) {
    checkQuery.addBindValue(filterId);
    if (!checkQuery.exec()) return false;
    const bool hasRemainingActions = checkQuery.next();
    if (checkQuery.lastError().isValid()) return false;
    checkQuery.finish();

    if (!hasRemainingActions) {
      disableQuery.addBindValue(filterId);
      if (!disableQuery.exec()) return false;
    }
  }
  return true;
}
} // namespace

LabelsSettingsPage::LabelsSettingsPage(QWidget *parent,
                                       QVector<OptionSearchEntry> *searchEntries,
                                       int pageIndex)
  : QWidget(parent)
{
  labelsTree_ = new QTreeWidget(this);
  labelsTree_->setObjectName(QStringLiteral("labelsTree_"));
  labelsTree_->setFrameStyle(QFrame::StyledPanel | QFrame::Plain);
  labelsTree_->setColumnCount(5);
  labelsTree_->setColumnHidden(0, true);
  labelsTree_->setColumnHidden(2, true);
  labelsTree_->setColumnHidden(3, true);
  labelsTree_->setColumnHidden(4, true);
  labelsTree_->header()->hide();

  auto *newLabelButton = new QPushButton(OptionsDialog::tr("Create..."), this);
  connect(newLabelButton, &QAbstractButton::clicked, this, &LabelsSettingsPage::newLabel);
  auto *editLabelButton = new QPushButton(OptionsDialog::tr("Edit..."), this);
  connect(editLabelButton, &QAbstractButton::clicked, this, &LabelsSettingsPage::editLabel);
  auto *deleteLabelButton = new QPushButton(OptionsDialog::tr("Delete..."), this);
  connect(deleteLabelButton, &QAbstractButton::clicked, this, &LabelsSettingsPage::deleteLabel);

  auto *moveUpLabelButton = new QPushButton(OptionsDialog::tr("Move up"), this);
  auto *moveDownLabelButton = new QPushButton(OptionsDialog::tr("Move down"), this);

  auto *buttonsLayout = new QVBoxLayout();
  buttonsLayout->addWidget(newLabelButton);
  buttonsLayout->addWidget(editLabelButton);
  buttonsLayout->addWidget(deleteLabelButton);
  buttonsLayout->addSpacing(10);
  buttonsLayout->addWidget(moveUpLabelButton);
  buttonsLayout->addWidget(moveDownLabelButton);
  buttonsLayout->addStretch();

  auto *labelsLayout = new QHBoxLayout(this);
  labelsLayout->setContentsMargins(0, 0, 0, 0);
  labelsLayout->addWidget(labelsTree_);
  labelsLayout->addLayout(buttonsLayout);

  new ReorderableTreeController(
      labelsTree_, moveUpLabelButton, moveDownLabelButton, nullptr,
      {editLabelButton, deleteLabelButton},
      [this](QTreeWidgetItem *moved, QTreeWidgetItem *other) {
        const QString movedId = moved->text(0);
        const QString otherId = other->text(0);
        markModified(movedId);
        markModified(otherId);
        emit labelsSwapped(movedId, otherId);
        const QString numMoved = moved->text(4);
        moved->setText(4, other->text(4));
        other->setText(4, numMoved);
      });
  connect(labelsTree_, &QAbstractItemView::doubleClicked,
          this, &LabelsSettingsPage::editLabel);

  if (searchEntries && pageIndex >= 0) {
    searchEntries->append({
        pageIndex, -1, OptionsDialog::tr("Labels"), QString(),
        OptionsDialog::tr("Create...") + QLatin1Char(' ') + OptionsDialog::tr("Edit...") + QStringLiteral(" tags categories"),
        labelsTree_});
  }
}

void LabelsSettingsPage::load()
{
  if (loadLabelsOk_) return;
  QElapsedTimer timer;
  timer.start();
  loadLabelsOk_ = true;
  idLabels_.clear();

  QSqlQuery q;
  q.exec(QStringLiteral("SELECT id, name, image, color_text, color_bg, num FROM labels ORDER BY num"));
  while (q.next()) {
    const int idLabel = q.value(0).toInt();
    QString nameLabel = q.value(1).toString();
    if (idLabel <= 6 && MainWindow::nameLabels().at(idLabel - 1) == nameLabel) {
      nameLabel = MainWindow::trNameLabels().at(idLabel - 1);
    }
    const QByteArray byteArray = q.value(2).toByteArray();
    const QString colorText = q.value(3).toString();
    const QString colorBg = q.value(4).toString();
    const int numLabel = q.value(5).toInt();
    QPixmap imageLabel;
    if (!byteArray.isNull()) imageLabel.loadFromData(byteArray);

    auto *treeWidgetItem = new QTreeWidgetItem(QStringList{
        QString::number(idLabel), nameLabel, colorText, colorBg, QString::number(numLabel)});
    treeWidgetItem->setIcon(1, QIcon(imageLabel));
    if (!colorText.isEmpty()) treeWidgetItem->setForeground(1, QColor(colorText));
    if (!colorBg.isEmpty()) treeWidgetItem->setBackground(1, QColor(colorBg));
    labelsTree_->addTopLevelItem(treeWidgetItem);
  }
  labelsTree_->setCurrentIndex(QModelIndex());
  qInfo().noquote() << QStringLiteral("[perf] OptionsDialog::loadLabels: %1 ms").arg(timer.elapsed());
}

void LabelsSettingsPage::newLabel()
{
  LabelDialog labelDialog(this);
  if (labelDialog.exec() == QDialog::Rejected) return;

  const QString nameLabel = labelDialog.nameEdit_->text();
  const QString colorText = labelDialog.colorTextStr_;
  const QString colorBg = labelDialog.colorBgStr_;

  int idLabel = 0;
  for (int i = 0; i < labelsTree_->topLevelItemCount(); ++i) {
    idLabel = qMax(idLabel, labelsTree_->topLevelItem(i)->text(0).toInt());
  }
  // Keep IDs reserved until pending deletions and their article updates are saved,
  // and reserve IDs still referenced by existing filter Add Label actions.
  for (const QString &pendingId : std::as_const(idLabels_)) {
    idLabel = qMax(idLabel, pendingId.toInt());
  }
  QSqlQuery q;
  if (!q.exec(QStringLiteral("SELECT action, params FROM filterActions"))) {
    qWarning() << "Could not check filterActions for reserved label IDs:" << q.lastError();
    QMessageBox::warning(
        this, tr("Create Label"),
        tr("Could not check existing article filter label references:\n%1").arg(q.lastError().text()));
    return;
  }
  while (q.next()) {
    if (q.value(0).toInt() == 3)
      idLabel = qMax(idLabel, q.value(1).toInt());
  }
  if (q.lastError().isValid()) {
    qWarning() << "Could not read filterActions for reserved label IDs:" << q.lastError();
    QMessageBox::warning(
        this, tr("Create Label"),
        tr("Could not check existing article filter label references:\n%1").arg(q.lastError().text()));
    return;
  }
  ++idLabel;

  const QString idStr = QString::number(idLabel);
  auto *treeWidgetItem = new QTreeWidgetItem(QStringList{
      idStr, nameLabel, colorText, colorBg, idStr});
  treeWidgetItem->setIcon(1, labelDialog.icon_);
  if (!colorText.isEmpty()) treeWidgetItem->setForeground(1, QColor(colorText));
  if (!colorBg.isEmpty()) treeWidgetItem->setBackground(1, QColor(colorBg));
  labelsTree_->addTopLevelItem(treeWidgetItem);
  markModified(idStr);

  emit labelAdded(idStr, nameLabel, labelDialog.icon_);
}

void LabelsSettingsPage::editLabel()
{
  QTreeWidgetItem *treeWidgetItem = labelsTree_->currentItem();
  if (!treeWidgetItem) return;

  const QString idLabelStr = treeWidgetItem->text(0);
  LabelDialog labelDialog(this);
  labelDialog.nameEdit_->setText(treeWidgetItem->text(1));
  labelDialog.icon_ = treeWidgetItem->icon(1);
  labelDialog.colorTextStr_ = treeWidgetItem->text(2);
  labelDialog.colorBgStr_ = treeWidgetItem->text(3);
  labelDialog.loadData();

  if (labelDialog.exec() == QDialog::Rejected) return;

  const QString nameLabel = labelDialog.nameEdit_->text();
  const QString colorText = labelDialog.colorTextStr_;
  const QString colorBg = labelDialog.colorBgStr_;

  treeWidgetItem->setText(1, nameLabel);
  treeWidgetItem->setText(2, colorText);
  treeWidgetItem->setText(3, colorBg);
  treeWidgetItem->setIcon(1, labelDialog.icon_);
  if (!colorText.isEmpty()) treeWidgetItem->setForeground(1, QColor(colorText));
  if (!colorBg.isEmpty()) treeWidgetItem->setBackground(1, QColor(colorBg));
  markModified(idLabelStr);

  emit labelEdited(idLabelStr, nameLabel, labelDialog.icon_);
}

void LabelsSettingsPage::deleteLabel()
{
  const int labelRow = labelsTree_->currentIndex().row();
  if (labelRow < 0) return;
  QTreeWidgetItem *item = labelsTree_->topLevelItem(labelRow);
  const QString idLabelStr = item->text(0);
  const QString labelName = item->text(1);

  QList<DependentFilter> dependents;
  QString queryError;
  if (!findDependentFilters(QSqlDatabase::database(), idLabelStr.toInt(), dependents, queryError)) {
    QMessageBox::warning(
        this, tr("Delete Label"),
        tr("Could not check article filters for label '%1':\n%2").arg(labelName, queryError));
    return;
  }

  if (!dependents.isEmpty()) {
    constexpr int kMaxListedFilters = 10;
    QStringList lines;
    const int listedCount = qMin(dependents.size(), kMaxListedFilters);
    for (int i = 0; i < listedCount; ++i) {
      const DependentFilter &filter = dependents.at(i);
      lines.append(filter.hasOtherActions
                       ? QStringLiteral("• %1").arg(filter.name)
                       : tr("• %1 (will be disabled)").arg(filter.name));
    }
    if (dependents.size() > kMaxListedFilters)
      lines.append(tr("...and %1 more").arg(dependents.size() - kMaxListedFilters));

    QPointer<QMessageBox> msgBox = new QMessageBox(this);
    msgBox->setIcon(QMessageBox::Warning);
    msgBox->setWindowTitle(tr("Delete Label"));
    msgBox->setText(
        tr("Label '%1' is assigned by the following article filter(s):\n\n%2\n\n"
           "Deleting this label will remove its 'Add Label' action from those filters "
           "and disable any filter left with no actions. Delete '%1' anyway?")
            .arg(labelName, lines.join(QLatin1Char('\n'))));
    msgBox->setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    msgBox->setDefaultButton(QMessageBox::No);
    const int result = msgBox->exec();
    if (!msgBox) return;
    delete msgBox.data();
    if (result != QMessageBox::Yes) return;
  }

  markModified(idLabelStr);
  emit labelDeleted(idLabelStr);
  delete labelsTree_->takeTopLevelItem(labelRow);
}

void LabelsSettingsPage::apply(QSqlDatabase &db)
{
  if (!loadLabelsOk_ || idLabels_.isEmpty()) return;
  if (!db.transaction()) {
    qWarning() << "Cannot start label settings transaction:" << db.lastError();
    return;
  }
  QSqlQuery q(db);
  QSet<int> affectedFilterIds;
  bool ok = true;

  for (const QString &idLabel : std::as_const(idLabels_)) {
    const QList<QTreeWidgetItem *> treeItems =
        labelsTree_->findItems(idLabel, Qt::MatchFixedString, 0);
    if (treeItems.isEmpty()) {
      const int idLabelInt = idLabel.toInt();
      if (!q.prepare(QStringLiteral("DELETE FROM labels WHERE id=?"))) {
        ok = false;
        break;
      }
      q.addBindValue(idLabelInt);
      if (!q.exec()) {
        ok = false;
        break;
      }
      q.finish();

      if (!q.prepare(QStringLiteral("SELECT id, label FROM news WHERE label LIKE ?"))) {
        ok = false;
        break;
      }
      q.addBindValue(QStringLiteral("%,%1,%").arg(idLabel));
      if (!q.exec()) {
        ok = false;
        break;
      }
      QSqlQuery q1(db);
      if (!q1.prepare(QStringLiteral("UPDATE news SET label=? WHERE id=?"))) {
        ok = false;
        break;
      }
      while (q.next()) {
        QString strIdLabels = q.value(1).toString();
        strIdLabels.replace(QStringLiteral(",%1,").arg(idLabel), QStringLiteral(","));
        q1.addBindValue(strIdLabels);
        q1.addBindValue(q.value(0).toInt());
        if (!q1.exec()) {
          ok = false;
          break;
        }
      }
      if (!ok || q.lastError().isValid()) {
        ok = false;
        break;
      }
      q1.finish();
      q.finish();

      if (!removeLabelFilterActions(db, idLabelInt, affectedFilterIds)) {
        ok = false;
        break;
      }
    } else {
      QString nameLabel = treeItems.at(0)->text(1);
      if (idLabel.toInt() <= 6 && MainWindow::trNameLabels().at(idLabel.toInt() - 1) == nameLabel) {
        nameLabel = MainWindow::nameLabels().at(idLabel.toInt() - 1);
      }
      const QPixmap icon = treeItems.at(0)->icon(1).pixmap(16, 16);
      QByteArray iconData;
      QBuffer buffer(&iconData);
      buffer.open(QIODevice::WriteOnly);
      icon.save(&buffer, "PNG");
      buffer.close();
      const QString colorText = treeItems.at(0)->text(2);
      const QString colorBg = treeItems.at(0)->text(3);
      const int numLabel = treeItems.at(0)->text(4).toInt();

      if (!q.prepare(QStringLiteral("SELECT id FROM labels WHERE id=?"))) {
        ok = false;
        break;
      }
      q.addBindValue(idLabel.toInt());
      if (!q.exec()) {
        ok = false;
        break;
      }
      const bool exists = q.next();
      if (q.lastError().isValid()) {
        ok = false;
        break;
      }
      q.finish();

      if (exists) {
        if (!q.prepare(QStringLiteral("UPDATE labels SET name=?, image=?, color_text=?, color_bg=?, num=? WHERE id=?"))) {
          ok = false;
          break;
        }
        q.addBindValue(nameLabel);
        q.addBindValue(iconData);
        q.addBindValue(colorText);
        q.addBindValue(colorBg);
        q.addBindValue(numLabel);
        q.addBindValue(idLabel.toInt());
      } else {
        if (!q.prepare(QStringLiteral("INSERT INTO labels(id, name, image, color_text, color_bg, num) "
                                      "VALUES (:id, :name, :image, :color_text, :color_bg, :num)"))) {
          ok = false;
          break;
        }
        q.bindValue(QStringLiteral(":id"), idLabel.toInt());
        q.bindValue(QStringLiteral(":name"), nameLabel);
        q.bindValue(QStringLiteral(":image"), iconData);
        q.bindValue(QStringLiteral(":color_text"), colorText);
        q.bindValue(QStringLiteral(":color_bg"), colorBg);
        q.bindValue(QStringLiteral(":num"), numLabel);
      }
      if (!q.exec()) {
        ok = false;
        break;
      }
      q.finish();
    }
  }

  if (ok && !disableEmptyFilters(db, affectedFilterIds))
    ok = false;

  q.finish();
  if (ok && db.commit()) {
    idLabels_.clear();
    return;
  }

  qWarning() << "Failed to apply label settings:" << q.lastError() << db.lastError();
  if (!db.rollback())
    qCritical() << "Label settings rollback failed:" << db.lastError();
}

void LabelsSettingsPage::markModified(const QString &idLabel)
{
  if (!idLabels_.contains(idLabel)) idLabels_.append(idLabel);
}
