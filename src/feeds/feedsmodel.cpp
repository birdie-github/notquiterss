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
#include "preferences/fontstyle.h"
#include "common/tooltip.h"
#include "update/feeddate.h"
#include "feedsmodel.h"
#include "widgets/appicon.h"
#include "feedhealth.h"
#include "feedsproxymodel.h"

#include <QtCore>
#include <QIcon>
#include <QSet>
#include <QSqlQuery>
#include <QSqlError>

FeedsModel::FeedsModel(QObject *parent)
  : QAbstractItemModel(parent)
  , defaultIconFeeds_(false)
  , rootParentId_(0)
  , indexId_(-1)
  , indexParid_(-1)
  , indexImage_(-1)
{
  setObjectName("FeedsModel");

  refresh();
}

FeedsModel::~FeedsModel()
{
  clear();
}

void FeedsModel::clear()
{
  disabledCounts_.clear();
  disabledCountsDirty_ = true;
  childrenByParent_.clear();
  columnsList_.clear();
  columnIndexByName_.clear();

  qDeleteAll(userDataList_);
  userDataList_.clear();
}

bool FeedsModel::hasSubscriptions() const
{
  for (const UserData *item : userDataList_) {
    if (!item->record.value("xmlUrl").toString().isEmpty()) return true;
  }
  return false;
}

QSet<int> FeedsModel::folderIds(bool expandedOnly) const
{
  QSet<int> ids;
  for (const UserData *item : userDataList_) {
    if (!item->record.value("xmlUrl").toString().isEmpty()) continue;
    if (!expandedOnly || item->record.value("f_Expanded").toInt() == 1)
      ids.insert(item->id);
  }
  return ids;
}

void FeedsModel::refresh()
{
  beginResetModel();
  // Routine successful checks may still be pending in the update worker.
  const auto identity = [](const UserData *feed) {
    return FeedHealth::updateIdentity(feed->id, feed->record.value("xmlUrl").toString(),
                                      feed->record.value("created").toString());
  };
  QHash<QString, QString> live;
  for (const UserData *feed : userDataList_) {
    if (feed->liveUpdate)
      live.insert(identity(feed), feed->record.value("updated").toString());
  }
  clear();

  queryModel_.setQuery("SELECT * FROM feeds ORDER BY parentId, rowToParent");
  while (queryModel_.canFetchMore())
    queryModel_.fetchMore();

  const QSqlRecord baseRecord = queryModel_.record();
  indexId_ = baseRecord.indexOf("id");
  indexParid_ = baseRecord.indexOf("parentId");
  indexImage_ = baseRecord.indexOf("image");
  indexStatus_ = baseRecord.indexOf("status");
  for (int i = 0; i < baseRecord.count(); i++) {
    columnsList_[i] = i;
  }
  const int textIdx = baseRecord.indexOf("text");
  columnsList_[0] = textIdx;
  columnsList_[textIdx] = 0;
  for (int i = 0; i < baseRecord.count(); i++) {
    columnIndexByName_[baseRecord.fieldName(i)] = columnsList_.value(i, i);
  }

  const int rowTotal = queryModel_.rowCount();
  userDataList_.reserve(rowTotal);
  for (int i = 0; i < rowTotal; i++) {
    const QSqlRecord rowRecord = queryModel_.record(i);
    int id = rowRecord.value(indexId_).toInt();
    int parid = rowRecord.value(indexParid_).toInt();
    QVector<UserData*> &siblings = childrenByParent_[parid];
    UserData *userData = new UserData(id, parid, siblings.size(), rowRecord);
    if (rowRecord.value("xmlUrl").toString().isEmpty()) {
      userData->record.setValue("updated", QString());
    } else if (!live.isEmpty()) {
      const auto it = live.constFind(identity(userData));
      if (it != live.constEnd() && it.value() >= rowRecord.value("updated").toString()) {
        userData->record.setValue("updated", it.value());
        userData->liveUpdate = true;
      }
    }
    siblings.append(userData);
    userDataList_[id] = userData;
  }
  languageOverrides_.clear();
  articleFonts_.clear();
  QSqlQuery overrides;
  if (overrides.exec("SELECT feedId, value FROM feeds_ex WHERE name='languageOverride'")) {
    while (overrides.next())
      languageOverrides_.insert(overrides.value(0).toInt(), overrides.value(1).toString());
  } else {
    qWarning() << "Cannot load feed language overrides:" << overrides.lastError().text();
  }
  if (!languageRules_.isEmpty())
    for (const auto *feed : userDataList_) resolveFonts(feed->id);

  // Rebuild folder dates from the current tree, including moved feeds.
  for (UserData *feed : userDataList_) {
    if (!feed->record.value("xmlUrl").toString().isEmpty())
      propagateUpdated(feed, false);
  }
  endResetModel();
}

UserData * FeedsModel::userDataById(int id) const
{
  return userDataList_.value(id, nullptr);
}

int FeedsModel::rowCount(const QModelIndex &parent) const
{
  const int parentId = parent.isValid() ? idByIndex(parent) : rootParentId_;
  const auto it = childrenByParent_.constFind(parentId);
  return it != childrenByParent_.constEnd() ? it.value().count() : 0;
}

int FeedsModel::columnCount(const QModelIndex&) const
{
  return columnsList_.count();
}

QModelIndex FeedsModel::index(int row, int column, const QModelIndex &parent) const
{
  if (row < 0 || column < 0)
    return QModelIndex();

  const int parentId = parent.isValid() ? idByIndex(parent) : rootParentId_;
  const auto it = childrenByParent_.constFind(parentId);
  if (it == childrenByParent_.constEnd() || row >= it.value().count())
    return QModelIndex();

  UserData *userData = it.value().at(row);
  if (userData)
    return createIndex(row, column, userData);
  else
    return QModelIndex();
}

QModelIndex FeedsModel::parent(const QModelIndex &index) const
{
  if (!index.isValid())
    return QModelIndex();

  int parid = paridByIndex(index);
  if (parid == rootParentId_)
    return QModelIndex();

  UserData *userData = userDataById(parid);
  if (userData) {
    return createIndex(userData->rowInParent, 0, userData);
  } else {
    return QModelIndex();
  }
}

QVariant FeedsModel::data(const QModelIndex &index, int role) const
{
  if (!index.isValid() || index.model() != this) return {};

  const auto viewProxy = [this]() -> const FeedsProxyModel * {
    const auto *proxy = view_ ? qobject_cast<FeedsProxyModel *>(view_->model()) : nullptr;
    return proxy && proxy->sourceModel() == this ? proxy : nullptr;
  };
  if (role == Qt::FontRole) {
    QFont font = font_;
    if (indexColumnOf("text") == index.column()) {
      if (0 < indexSibling(index, "unread").data(Qt::EditRole).toInt())
        font = FontStyle::unread(font);
    }
    return font;
  } else if (role == Qt::DisplayRole){
    if (indexColumnOf("unread") == index.column()) {
      int unread = indexSibling(index, "unread").data(Qt::EditRole).toInt();
      if (0 == unread) {
        return QVariant();
      } else {
        QString qStr = QString("(%1)").arg(unread);
        return qStr;
      }
    } else if (indexColumnOf("undeleteCount") == index.column()) {
      QString qStr = QString("(%1)").
          arg(indexSibling(index, "undeleteCount").data(Qt::EditRole).toInt());
      return qStr;
    } else if (indexColumnOf("updated") == index.column()) {
      const QString stored = indexSibling(index, "updated").data(Qt::EditRole).toString();
      const QDateTime local = FeedDate::storedDate(stored).toLocalTime();
      if (!local.isValid()) return QVariant();
      const auto parts = local.date() >= QDate::currentDate() ? FeedDate::Display::Time : FeedDate::Display::Date;
      return FeedDate::display(local, parts, formatDate_, formatTime_);
    }
  } else if (role == Qt::ForegroundRole) {
    if (indexColumnOf("unread") == index.column()) {
      return QColor(countNewsUnreadColor_);
    }

    if (indexColumnOf("text") == index.column()) {
      if (updatesDisabled(index)) return QColor(feedDisabledUpdateColor_);
      if (indexSibling(index, "newCount").data(Qt::EditRole).toInt() > 0)
        return QColor(feedWithNewNewsColor_);
    }
    return QVariant();
  } else if (role == Qt::DecorationRole) {
    if (indexColumnOf("text") == index.column()) {
      if (defaultIconFeeds_ && !isFolder(index)) return AppIcon::feed();
      return feedIcon(index);
    }
  } else if (role == FeedHealth::UpdatingRole) {
    return indexColumnOf("text") == index.column() &&
           static_cast<const UserData *>(index.internalPointer())->updating;
  } else if (role == Qt::TextAlignmentRole) {
    if (indexColumnOf("id") == index.column()) {
      int flag = Qt::AlignRight|Qt::AlignVCenter;
      return flag;
    }
  } else if (role == FeedHealth::DisabledRole) {
    return index.column() == indexColumnOf("text") && updatesDisabled(index);
  } else if (role == FeedHealth::WarningRole) {
    if (index.column() != indexColumnOf("text") || isFolder(index) ||
        indexSibling(index, "disableUpdate").data(Qt::EditRole).toBool())
      return false;
    const auto *userData = static_cast<const UserData *>(index.internalPointer());
    ensureStatusDecoded(userData);
    return userData->warning;
  } else if (role == Qt::ToolTipRole) {
    if (indexColumnOf("text") == index.column()) {
      const QString title = index.data(Qt::EditRole).toString();
      if (isFolder(index)) {
        const auto counts = folderDisabledCounts(idByIndex(index));
        const QString total = QString::number(counts.first);
        if (counts.first > 0 && counts.first == counts.second)
          return ToolTip::wrapAsHtml(tr("%1\nAll %2 feeds in this folder are disabled.").arg(title, total));
        return ToolTip::wrapAsHtml(tr("%1\n%2 of %3 feeds disabled.")
                                   .arg(title, QString::number(counts.second), total));
      }
      const QString failure = FeedHealth::tooltip(title,
          indexSibling(index, "status").data(Qt::EditRole).toString(),
          FeedDate::storedDate(indexSibling(index, "updated").data(Qt::EditRole).toString()));
      if (!failure.isEmpty() && !isFolder(index) &&
          !indexSibling(index, "disableUpdate").data(Qt::EditRole).toBool()) return failure;

      const auto *proxy = viewProxy();
      if (!proxy) return {};
      const QModelIndex visible = proxy->mapFromSource(index);
      if (!visible.isValid()) return {};
      const QRect rectText = view_->visualRect(visible);
      if (rectText.isEmpty()) return {};
      const int width = rectText.width() - view_->iconSize().width() - 12;
      QFont font = font_;
      if (0 < indexSibling(index, "unread").data(Qt::EditRole).toInt())
        font = FontStyle::unread(font);
      QFontMetrics fontMetrics(font);

      if (width < fontMetrics.horizontalAdvance(title))
        return ToolTip::wrapAsHtml(title);
    }
    return QString("");
  }

  if (!((role == Qt::EditRole) || (role == Qt::DisplayRole)))
    return QVariant();

  const QSqlRecord &record = static_cast<const UserData*>(index.internalPointer())->record;
  return record.value(indexColumnOf(index.column()));
}

bool FeedsModel::setData(const QModelIndex &index, const QVariant &value, int)
{
  if (!index.isValid())
    return false;

  UserData *userData = static_cast<UserData*>(index.internalPointer());
  QSqlRecord *record = &userData->record;
  const int field = indexColumnOf(index.column());
  const QString name = record->fieldName(field);
  const bool affectsDisabled =
      (name == "disableUpdate" || name == "xmlUrl" || name == "parentId");
  if (affectsDisabled)
    disabledCountsDirty_ = true;
  if (name == "image" || name == "xmlUrl") {
    userData->iconDecoded = false;
    userData->customIconPixmap = QPixmap();
  }
  if (name == "xmlUrl" && record->value(field).toString() != value.toString()) {
    userData->updating = false;
    userData->liveUpdate = false;
  }
  record->setValue(field, value);
  if (name == "language" && resolveFonts(userData->id)) emit articleFontsChanged({userData->id});
  if (name == "updated" && !record->value("xmlUrl").toString().isEmpty()) {
    userData->liveUpdate = true;
    propagateUpdated(userData, true);
  }
  if (field == indexStatus_) userData->statusDecoded = false;
  if (affectsDisabled) {
    const int lastCol = qMax(0, columnsList_.count() - 1);
    emit dataChanged(this->index(index.row(), 0, index.parent()),
                     this->index(index.row(), lastCol, index.parent()));
    for (QModelIndex ancestor = index.parent(); ancestor.isValid(); ancestor = ancestor.parent()) {
      emit dataChanged(this->index(ancestor.row(), 0, ancestor.parent()),
                       this->index(ancestor.row(), lastCol, ancestor.parent()));
    }
  } else {
    emit dataChanged(index, index);
  }
  return true;
}

Qt::ItemFlags FeedsModel::flags(const QModelIndex &index) const
{
  Qt::ItemFlags defaultFlags = QAbstractItemModel::flags(index);

  if (index.isValid())
    return Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled | defaultFlags;
  else
    return Qt::ItemIsDropEnabled | defaultFlags;
}

Qt::DropActions FeedsModel::supportedDropActions() const
{
  return Qt::MoveAction;
}

QModelIndex FeedsModel::indexById(int id) const
{
  if (id <= 0)
    return QModelIndex();
  UserData *userData = userDataById(id);
  if (!userData)
    return QModelIndex();
  if (userData->parid != rootParentId_ && !userDataById(userData->parid))
    return QModelIndex();
  return createIndex(userData->rowInParent, 0, userData);
}

int FeedsModel::idByIndex(const QModelIndex &index) const
{
  if (index.isValid())
    return static_cast<UserData*>(index.internalPointer())->id;
  return 0;
}

int FeedsModel::paridByIndex(const QModelIndex &index) const
{
  if (index.isValid())
    return static_cast<UserData*>(index.internalPointer())->parid;
  return 0;
}

int FeedsModel::indexColumnOf(int column) const
{
  return columnsList_.value(column, column);
}

int FeedsModel::indexColumnOf(const QString &name) const
{
  const auto it = columnIndexByName_.constFind(name);
  if (it != columnIndexByName_.constEnd())
    return it.value();
  return indexColumnOf(queryModel_.record().indexOf(name));
}

void FeedsModel::propagateUpdated(UserData *feed, bool notify)
{
  const QString stamp = feed->record.value("updated").toString();
  for (UserData *folder = userDataById(feed->parid); folder;
       folder = userDataById(folder->parid)) {
    if (folder->record.value("updated").toString() >= stamp)
      break;
    folder->record.setValue("updated", stamp);
    if (notify) {
      const QModelIndex cell = indexSibling(indexById(folder->id), "updated");
      emit dataChanged(cell, cell);
    }
  }
}

QSet<QString> FeedsModel::subscriptionLanguages() const
{
  QSet<QString> tags;
  for (const auto *feed : userDataList_) {
    const auto tag = LanguageFonts::normalize(
        languageOverrides_.value(feed->id, feed->record.value("language").toString()));
    if (!tag.isEmpty()) tags.insert(tag);
  }
  return tags;
}

void FeedsModel::setLanguageRules(const LanguageFonts::Rules &rules)
{
  languageRules_ = rules;
  articleFonts_.clear();
  if (rules.isEmpty()) return;
  installedFonts_ = LanguageFonts::families();
  for (const auto *feed : userDataList_) resolveFonts(feed->id);
}

void FeedsModel::setLanguageOverrides(const QList<int> &ids, const QString &tag)
{
  QSet<int> changed;
  for (int id : ids) {
    if (tag.isEmpty()) languageOverrides_.remove(id);
    else languageOverrides_.insert(id, tag);
    if (resolveFonts(id)) changed.insert(id);
  }
  if (!changed.isEmpty()) emit articleFontsChanged(changed);
}

bool FeedsModel::resolveFonts(int id)
{
  const auto *feed = userDataById(id);
  if (!feed || languageRules_.isEmpty()) return false;
  const QString tag = languageOverrides_.value(id, feed->record.value("language").toString());
  const auto key = LanguageFonts::match(languageRules_, tag);
  auto rule = languageRules_.value(key, LanguageFonts::Rule{});
  for (auto &font : rule)
    if (font && !LanguageFonts::available(installedFonts_, *font)) font.reset();
  if (articleFonts_.value(id, LanguageFonts::Rule{}) == rule) return false;
  if (rule == LanguageFonts::Rule{}) articleFonts_.remove(id);
  else articleFonts_.insert(id, rule);
  return true;
}

const LanguageFonts::Rule *FeedsModel::articleFonts(int id) const
{
  auto it = articleFonts_.constFind(id);
  return it == articleFonts_.cend() ? nullptr : &it.value();
}

void FeedsModel::setUpdating(int feedId, bool updating)
{
  UserData *feed = userDataById(feedId);
  if (!feed || feed->updating == updating)
    return;
  feed->updating = updating;
  const QModelIndex item = indexById(feedId);
  emit dataChanged(item, item);
}

void FeedsModel::setView(QTreeView *view)
{
  view_ = view;
}

QVariant FeedsModel::dataField(const QModelIndex &index, const QString &fieldName) const
{
  return indexSibling(index, fieldName).data(Qt::EditRole);
}

void FeedsModel::ensureStatusDecoded(const UserData *userData) const
{
  if (userData->statusDecoded) return;
  const QString status = userData->record.value(indexStatus_).toString();
  userData->warning = FeedHealth::read(status).warning;
  userData->statusDecoded = true;
}

void FeedsModel::ensureIconDecoded(const UserData *userData) const
{
  if (!userData || userData->iconDecoded)
    return;
  userData->iconDecoded = true;
  if (indexImage_ < 0)
    return;
  const QByteArray byteArray = userData->record.value(indexImage_).toByteArray();
  if (!byteArray.isNull())
    userData->customIconPixmap.loadFromData(QByteArray::fromBase64(byteArray));
}

QPixmap FeedsModel::customFeedPixmap(const QModelIndex &index) const
{
  if (!index.isValid()) return {};
  const auto *userData = static_cast<const UserData *>(index.internalPointer());
  ensureIconDecoded(userData);
  return userData->customIconPixmap;
}

QIcon FeedsModel::feedIcon(const QModelIndex &index) const
{
  if (!index.isValid()) return {};
  if (isFolder(index)) {
    static const QIcon folder = AppIcon::icon(QStringLiteral(":/icons/folder"));
    return folder;
  }
  return AppIcon::feedPixmap(customFeedPixmap(index));
}

/** @brief Check if item is folder
 *
 *  If xmlUrl field is empty, than item is considered folder
 * @param index Item to check
 * @return Is folder sign
 * @retval true Index item is category
 * @retval false Index item is feed
 *---------------------------------------------------------------------------*/
bool FeedsModel::isFolder(const QModelIndex &index) const
{
  return indexSibling(index, "xmlUrl").data(Qt::EditRole).toString().isEmpty();
}

bool FeedsModel::isFeedInFolder(int feedId, int folderId) const
{
  if (feedId <= 0 || folderId <= 0)
    return false;
  QSet<int> seen;
  const UserData *node = userDataById(feedId);
  while (node && node->parid != 0 && !seen.contains(node->parid)) {
    if (node->parid == folderId)
      return true;
    seen.insert(node->parid);
    node = userDataById(node->parid);
  }
  return false;
}

QModelIndex FeedsModel::indexSibling(const QModelIndex &index, const QString &fieldName) const
{
  return this->index(index.row(), indexColumnOf(fieldName), index.parent());
}

QPair<int, int> FeedsModel::folderDisabledCounts(int folderId) const
{
  if (disabledCountsDirty_) {
    disabledCounts_.clear();
    for (const UserData *feed : userDataList_) {
      if (feed->record.value("xmlUrl").toString().isEmpty()) continue;
      const bool disabled = feed->record.value("disableUpdate").toBool();
      int parent = feed->record.value("parentId").toInt();
      QSet<int> seen;
      while (parent != 0 && !seen.contains(parent)) {
        seen.insert(parent);
        const UserData *folder = userDataList_.value(parent, nullptr);
        if (!folder) break;
        auto &counts = disabledCounts_[parent];
        ++counts.first;
        if (disabled) ++counts.second;
        parent = folder->record.value("parentId").toInt();
      }
    }
    disabledCountsDirty_ = false;
  }
  return disabledCounts_.value(folderId);
}

bool FeedsModel::updatesDisabled(const QModelIndex &index) const
{
  if (!isFolder(index))
    return indexSibling(index, "disableUpdate").data(Qt::EditRole).toBool();
  const auto counts = folderDisabledCounts(idByIndex(index));
  return counts.first > 0 && counts.first == counts.second;
}
