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
#include "itemaction.h"
#include "app/mainapplication.h"
#include "mainwindow/mainwindow.h"
#include "widgets/appicon.h"
#include "widgets/dialog.h"

ItemAction::ItemAction(QWidget * parent)
  : QWidget(parent)
{
  QStringList itemList;
  comboBox1_ = new QComboBox(this);
  itemList /*<< tr("Move News to")  << tr("Copy News to")*/
      << tr("Mark News as Read") << tr("Add Star")
      << tr("Delete") << tr("Add Label")
      << tr("Play Sound") << tr("Show Article in a Notification");
  comboBox1_->addItems(itemList);

  comboBox2_ = new QComboBox(this);
  comboBox2_->setVisible(false);

  soundPathEdit_ = new QLineEdit(this);
  selectionSound_ = new ToolButton(this);
  selectionSound_->setText("...");
  selectionSound_->setToolTip(tr("Browse"));
  selectionSound_->setAutoRaise(true);
  playSound_ = new ToolButton(this);
  playSound_->setIcon(AppIcon::icon(":/icons/sound-preview"));
  playSound_->setToolTip(tr("Play"));
  playSound_->setAutoRaise(true);
  QHBoxLayout *soundLayout = new QHBoxLayout();
  soundLayout->setContentsMargins(0, 0, 0, 0);
  soundLayout->setSpacing(1);
  soundLayout->addWidget(soundPathEdit_, 1);
  soundLayout->addWidget(selectionSound_);
  soundLayout->addWidget(playSound_);
  soundWidget_ = new QWidget(this);
  soundWidget_->setLayout(soundLayout);
  soundWidget_->setVisible(false);

  colorButton_ = new QPushButton(this);
  colorButton_->setAutoDefault(false);
  colorButton_->setToolTip(tr("Notification text color"));
  auto *colorMenu = new QMenu(colorButton_);
  colorMenu->addAction(tr("Automatic"), this, [this] { setColor(QString()); });
  colorMenu->addAction(tr("Choose Color..."), this, &ItemAction::selectColorText);
  colorButton_->setMenu(colorMenu);
  setColor(QString());
  colorButton_->setVisible(false);

  addButton_ = new ToolButton(this);
  addButton_->setIcon(AppIcon::icon(":/icons/item-add-small"));
  addButton_->setToolTip(tr("Add Action"));
  addButton_->setAutoRaise(true);
  deleteButton_ = new ToolButton(this);
  deleteButton_->setIcon(AppIcon::icon(":/icons/filter-row-remove"));
  deleteButton_->setToolTip(tr("Delete Action"));
  deleteButton_->setAutoRaise(true);

  QHBoxLayout *buttonsLayout = new QHBoxLayout();
  buttonsLayout->setAlignment(Qt::AlignCenter);
  buttonsLayout->setContentsMargins(0, 0, 0, 0);
  buttonsLayout->setSpacing(5);
  buttonsLayout->addWidget(comboBox1_);
  buttonsLayout->addWidget(comboBox2_);
  buttonsLayout->addWidget(soundWidget_, 1);
  buttonsLayout->addWidget(colorButton_);
  buttonsLayout->addStretch();
  buttonsLayout->addWidget(addButton_);
  buttonsLayout->addWidget(deleteButton_);

  setLayout(buttonsLayout);

  connect(playSound_, &QAbstractButton::clicked, this, &ItemAction::slotPlaySound);
  connect(deleteButton_, &QAbstractButton::clicked, this, &ItemAction::deleteFilterAction);
  connect(comboBox1_, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &ItemAction::currentIndexChanged);
  connect(selectionSound_, &QAbstractButton::clicked, this, &ItemAction::selectionSound);
}

void ItemAction::deleteFilterAction()
{
  emit signalDeleteAction(this);
}

void ItemAction::currentIndexChanged(int index)
{
  if (index == 3) comboBox2_->setVisible(true);
  else comboBox2_->setVisible(false);
  if (index == 4) soundWidget_->setVisible(true);
  else soundWidget_->setVisible(false);
  if (index == 5) colorButton_->setVisible(true);
  else colorButton_->setVisible(false);
}

void ItemAction::selectionSound()
{
  const QFileInfo file(mainApp->absolutePath(soundPathEdit_->text()));
  const QString path = file.isFile() ? file.filePath() : file.path();

  QString fileName = QFileDialog::getOpenFileName(this,
                                                  tr("Open File..."),
                                                  path,
                                                  tr("Audio Files (*.wav *.flac *.mp3);;All Files (*)")
                                                  );
  if (!fileName.isEmpty())
    soundPathEdit_->setText(fileName);
}

void ItemAction::slotPlaySound()
{
  if (!soundPathEdit_->text().isEmpty())
    emit signalPlaySound(soundPathEdit_->text());
}

void ItemAction::setColor(const QString &colorName)
{
  const QColor color(colorName);
  colorName_ = color.isValid() ? colorName : QStringLiteral("");
  colorButton_->setText(colorName_.isEmpty() ? tr("Automatic") : colorName_);
  colorButton_->setIcon(color.isValid() ? Dialog::colorSwatchIcon(color) : QIcon());
}

void ItemAction::selectColorText()
{
  const QColor initial(colorName_.isEmpty() ? mainApp->mainWindow()->notifierTextColor_ : colorName_);
  const QColor color = Dialog::pickColor(this, initial);
  if (color.isValid()) setColor(color.name());
}
