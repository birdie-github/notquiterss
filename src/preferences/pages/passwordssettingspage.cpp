// SPDX-License-Identifier: GPL-3.0-or-later
#include "passwordssettingspage.h"

#include "database/credentialstore.h"
#include "preferences/optionsdialog.h"
#include "preferences/optionspagebuilder.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QSqlDatabase>
#include <QTreeWidget>
#include <QVBoxLayout>

PasswordsSettingsPage::PasswordsSettingsPage(QWidget *parent,
                                             QVector<OptionSearchEntry> *searchEntries,
                                             int pageIndex)
  : QWidget(parent)
{
  passTree_ = new QTreeWidget(this);
  passTree_->setObjectName(QStringLiteral("labelsTree_"));
  passTree_->setFrameStyle(QFrame::StyledPanel | QFrame::Plain);
  passTree_->setColumnCount(4);
  passTree_->setColumnHidden(0, true);
  passTree_->setColumnHidden(3, true);
  passTree_->setColumnWidth(1, 250);
  passTree_->header()->setMinimumSectionSize(22);
  passTree_->setHeaderLabels({QStringLiteral("Id"), OptionsDialog::tr("Site"), OptionsDialog::tr("User"), OptionsDialog::tr("Password")});

  auto *deletePass = new QPushButton(OptionsDialog::tr("Delete"), this);
  connect(deletePass, &QAbstractButton::clicked, this, &PasswordsSettingsPage::deleteSelected);
  auto *deleteAllPass = new QPushButton(OptionsDialog::tr("Delete All"), this);
  connect(deleteAllPass, &QAbstractButton::clicked, this, &PasswordsSettingsPage::deleteAll);
  auto *showPass = new QPushButton(OptionsDialog::tr("Show Passwords"), this);
  connect(showPass, &QAbstractButton::clicked, this, &PasswordsSettingsPage::showPasswords);

  auto *passButtonLayout = new QVBoxLayout();
  passButtonLayout->addWidget(deletePass);
  passButtonLayout->addWidget(deleteAllPass);
  passButtonLayout->addSpacing(10);
  passButtonLayout->addWidget(showPass);
  passButtonLayout->addStretch(1);

  auto *passLayout = new QHBoxLayout(this);
  passLayout->setContentsMargins(0, 0, 0, 0);
  passLayout->addWidget(passTree_);
  passLayout->addLayout(passButtonLayout);

  if (searchEntries && pageIndex >= 0) {
    searchEntries->append({
        pageIndex, -1, OptionsDialog::tr("Passwords"), QString(),
        OptionsDialog::tr("Site") + QLatin1Char(' ') + OptionsDialog::tr("User") + QLatin1Char(' ') + OptionsDialog::tr("Show Passwords")
            + QStringLiteral(" credentials login auth"),
        passTree_});
  }
}

bool PasswordsSettingsPage::load(QString &error)
{
  if (loadPasswordsOk_) return true;

  QList<CredentialStore::Entry> entries;
  if (!CredentialStore::loadAll(entries, error)) return false;
  for (const auto &entry : entries) {
    passTree_->addTopLevelItem(new QTreeWidgetItem(
        QStringList{QString::number(entry.id), entry.server, entry.username, entry.password}));
  }
  loadPasswordsOk_ = true;
  return true;
}

bool PasswordsSettingsPage::hasChanges() const
{
  for (int i = 0; i < passTree_->topLevelItemCount(); ++i) {
    if (passTree_->topLevelItem(i)->isHidden()) return true;
  }
  return false;
}

bool PasswordsSettingsPage::apply(QSqlQuery &q)
{
  if (!loadPasswordsOk_) return true;
  for (int i = 0; i < passTree_->topLevelItemCount(); ++i) {
    const auto *item = passTree_->topLevelItem(i);
    if (item->isHidden() && !CredentialStore::removeById(q, item->text(0).toInt()))
      return false;
  }
  return true;
}

void PasswordsSettingsPage::deleteSelected()
{
  if (QTreeWidgetItem *item = passTree_->currentItem()) {
    item->setHidden(true);
  }
}

void PasswordsSettingsPage::deleteAll()
{
  for (int i = 0; i < passTree_->topLevelItemCount(); ++i) {
    passTree_->topLevelItem(i)->setHidden(true);
  }
}

void PasswordsSettingsPage::showPasswords()
{
  if (passTree_->isColumnHidden(3)) {
    passTree_->showColumn(3);
    passTree_->setColumnWidth(1, passTree_->columnWidth(1) - passTree_->columnWidth(3));
  }
}
