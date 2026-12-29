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
#ifndef DELEGATEWITHOUTFOCUS_H
#define DELEGATEWITHOUTFOCUS_H

#include <QStyledItemDelegate>

#include "listappearance.h"

class DelegateWithoutFocus: public QStyledItemDelegate
{
public:
  DelegateWithoutFocus(QObject *parent);
  void setHover(QTreeView *view, ListAppearance::Hover hover);

private:
  QStyle *treeStyle_ = nullptr;
  ListAppearance::Hover hover_ = ListAppearance::Native;

protected:
  void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override;
};

class FeedTreeDelegate : public DelegateWithoutFocus
{
public:
  using DelegateWithoutFocus::DelegateWithoutFocus;

protected:
  void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override;
};

#endif // DELEGATEWITHOUTFOCUS_H
