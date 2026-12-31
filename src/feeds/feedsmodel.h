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
#ifndef FEEDSMODEL_H
#define FEEDSMODEL_H

#include "preferences/languagefonts.h"
#include <QHash>
#include <QSet>
#include <QIcon>
#include <QPixmap>
#include <QPointer>
#include <QSqlRecord>
#include <QSqlQueryModel>
#include <QTreeView>
#include <QVector>

struct UserData
{
  UserData(int id, int parid, int rowInParent, const QSqlRecord &record)
    : id(id)
    , parid(parid)
    , rowInParent(rowInParent)
    , record(record) {
  }
  ~UserData() {
  }
  int id;
  int parid;
  int rowInParent;
  QSqlRecord record;
  mutable bool statusDecoded = false;
  bool updating = false;
  bool liveUpdate = false;
  mutable bool warning = false;
  mutable bool iconDecoded = false;
  mutable QPixmap customIconPixmap;
};

class FeedsModel : public QAbstractItemModel
{
  Q_OBJECT
public:
  explicit FeedsModel(QObject *parent = nullptr);
  ~FeedsModel();

  void setLanguageRules(const LanguageFonts::Rules &rules);
  const LanguageFonts::Rules &languageRules() const { return languageRules_; }
  QSet<QString> subscriptionLanguages() const;
  QString languageOverride(int id) const { return languageOverrides_.value(id); }
  void setLanguageOverrides(const QList<int> &ids, const QString &tag);
  const LanguageFonts::Rule *articleFonts(int id) const;

  void setUpdating(int feedId, bool updating);
  void setView(QTreeView *view);

  QVariant dataField(const QModelIndex &index, const QString &fieldName) const;
  QIcon feedIcon(const QModelIndex &index) const;
  QPixmap customFeedPixmap(const QModelIndex &index) const;
  bool hasSubscriptions() const;
  QSet<int> folderIds(bool expandedOnly) const;
  bool isFolder(const QModelIndex &index) const;
  bool isFeedInFolder(int feedId, int folderId) const;
  // Total and disabled descendant feeds; no stored folder restriction.
  QPair<int, int> folderDisabledCounts(int folderId) const;
  bool updatesDisabled(const QModelIndex &index) const;
  QModelIndex indexSibling(const QModelIndex &index, const QString &fieldName) const;

  int rowCount(const QModelIndex &parent = QModelIndex()) const;
  int columnCount(const QModelIndex &parent = QModelIndex()) const;
  QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const;
  QModelIndex parent(const QModelIndex &index) const;
  QVariant data(const QModelIndex &index, int role) const;
  bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole);
  Qt::ItemFlags flags(const QModelIndex &index) const;
  Qt::DropActions supportedDropActions() const;

  int idByIndex(const QModelIndex &index) const;
  QModelIndex indexById(int id) const;
  int paridByIndex(const QModelIndex &index) const;

  int indexColumnOf(int column) const;
  int indexColumnOf(const QString &name) const;

  QFont font_;
  QString formatDate_;
  QString formatTime_;
  bool defaultIconFeeds_;
  QString feedWithNewNewsColor_;
  QString countNewsUnreadColor_;
  QString feedDisabledUpdateColor_;

signals:
  void articleFontsChanged(const QSet<int> &ids);

public slots:
  void refresh();

private:
  void propagateUpdated(UserData *feed, bool notify);
  void ensureStatusDecoded(const UserData *userData) const;
  void ensureIconDecoded(const UserData *userData) const;
  mutable bool disabledCountsDirty_ = true;
  mutable QHash<int, QPair<int, int>> disabledCounts_;
  void clear();
  UserData * userDataById(int id) const;

  QPointer<QTreeView> view_;
  bool resolveFonts(int id);
  LanguageFonts::Rules languageRules_;
  QSet<QString> installedFonts_;
  QHash<int, QString> languageOverrides_;
  QHash<int, LanguageFonts::Rule> articleFonts_;
  QSqlQueryModel queryModel_;
  int rootParentId_;
  int indexId_;
  int indexParid_;
  int indexImage_;
  int indexStatus_ = -1;

  QHash<int, QVector<UserData*>> childrenByParent_;
  QHash<int, UserData*> userDataList_;
  QHash<int, int> columnsList_;
  QHash<QString, int> columnIndexByName_;


};

#endif  // FEEDSMODEL_H
