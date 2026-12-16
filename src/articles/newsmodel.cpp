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
#include "feeds/update/feeddate.h"
#include "widgets/appicon.h"
#include "newsmodel.h"
#include <utility>

#include "app/mainapplication.h"

NewsModel::NewsModel(QObject *parent, QTreeView *view)
  : QSqlTableModel(parent)
  , simplifiedDateTime_(true)
  , view_(view)
  , sortColumn_(-1)
  , sortOrder_(Qt::AscendingOrder)
{
  setEditStrategy(QSqlTableModel::OnManualSubmit);
}

QVariant NewsModel::data(const QModelIndex &index, int role) const
{
  if (index.row() > (view_->verticalScrollBar()->value() + view_->verticalScrollBar()->pageStep()))
    return QSqlTableModel::data(index, role);

  MainWindow *mainWindow = mainApp->mainWindow();

  if (role == Qt::DecorationRole) {
    if (QSqlTableModel::fieldIndex("read") == index.column()) {
      static const QIcon bulletNew = AppIcon::icon(QStringLiteral(":/icons/article-new"));
      static const QIcon bulletUnread = AppIcon::icon(QStringLiteral(":/icons/article-unread"));
      static const QIcon bulletRead = AppIcon::icon(QStringLiteral(":/icons/article-read"));
      if (1 == QSqlTableModel::index(index.row(), fieldIndex("new")).data(Qt::EditRole).toInt())
        return bulletNew;
      else if (0 == index.data(Qt::EditRole).toInt())
        return bulletUnread;
      else return bulletRead;
    } else if (QSqlTableModel::fieldIndex("starred") == index.column()) {
      static const QIcon starOff = AppIcon::icon(QStringLiteral(":/icons/article-unstarred"));
      static const QIcon starOn = AppIcon::icon(QStringLiteral(":/icons/article-starred"));
      if (0 == index.data(Qt::EditRole).toInt())
        return starOff;
      else return starOn;
    } else if (QSqlTableModel::fieldIndex("feedId") == index.column()) {
      int feedId = QSqlTableModel::index(index.row(), fieldIndex("feedId")).data(Qt::EditRole).toInt();
      QModelIndex feedIndex = mainWindow->feedsModel_->indexById(feedId);
      return mainWindow->feedsModel_->feedIcon(feedIndex);
    } else if (QSqlTableModel::fieldIndex("label") == index.column()) {
      QIcon icon;
      QString strIdLabels = index.data(Qt::EditRole).toString();
      QList<QTreeWidgetItem *> labelListItems = mainApp->mainWindow()->
          categoriesTree_->getLabelListItems();
      for (QTreeWidgetItem *item : std::as_const(labelListItems)) {
        if (strIdLabels.contains(QString(",%1,").arg(item->text(2)))) {
          icon = item->icon(0);
          break;
        }
      }
      return icon;
    }
  } else if (role == Qt::ToolTipRole) {
    if (QSqlTableModel::fieldIndex("feedId") == index.column()) {
      int feedId = QSqlTableModel::index(index.row(), fieldIndex("feedId")).data(Qt::EditRole).toInt();
      QModelIndex feedIndex = mainWindow->feedsModel_->indexById(feedId);
      return mainWindow->feedsModel_->dataField(feedIndex, "text").toString();
    } else if (QSqlTableModel::fieldIndex("title") == index.column()) {
      QString title = index.data(Qt::EditRole).toString();
      if ((view_->header()->sectionSize(index.column()) - 14) < view_->header()->fontMetrics().horizontalAdvance(title))
        return title;
    }
    return QString("");
  } else if (role == Qt::DisplayRole) {
    if (QSqlTableModel::fieldIndex("read") == index.column()) {
      return QVariant();
    } else if (QSqlTableModel::fieldIndex("starred") == index.column()) {
      return QVariant();
    } else if (QSqlTableModel::fieldIndex("feedId") == index.column()) {
      return QVariant();
    } else if (QSqlTableModel::fieldIndex("rights") == index.column()) {
      int feedId = QSqlTableModel::index(index.row(), fieldIndex("feedId")).data(Qt::EditRole).toInt();
      QModelIndex feedIndex = mainWindow->feedsModel_->indexById(feedId);
      return mainWindow->feedsModel_->dataField(feedIndex, "text").toString();
    } else if (QSqlTableModel::fieldIndex("published") == index.column()) {
      const QDateTime dtLocal = FeedDate::articleLocalTime(
          index.data(Qt::EditRole).toString(),
          QSqlTableModel::index(index.row(), fieldIndex("received")).data(Qt::EditRole).toString());
      if (simplifiedDateTime_) {
        if (QDateTime::currentDateTime().date() <= dtLocal.date())
          return dtLocal.toString(formatTime_);
        else
          return dtLocal.toString(formatDate_);
      } else {
        return dtLocal.toString(formatDate_ + " " + formatTime_);
      }
    } else if (QSqlTableModel::fieldIndex("received") == index.column()) {
      QDateTime dateTime = QDateTime::fromString(
            index.data(Qt::EditRole).toString(),
            Qt::ISODate);
      if (simplifiedDateTime_) {
        if (QDateTime::currentDateTime().date() == dateTime.date()) {
          return dateTime.toString(formatTime_);
        } else return dateTime.toString(formatDate_);
      } else {
        return dateTime.toString(formatDate_ + " " + formatTime_);
      }
    } else if (QSqlTableModel::fieldIndex("label") == index.column()) {
      QStringList nameLabelList;
      QString strIdLabels = index.data(Qt::EditRole).toString();
      QList<QTreeWidgetItem *> labelListItems = mainApp->mainWindow()->
          categoriesTree_->getLabelListItems();
      for (QTreeWidgetItem *item : std::as_const(labelListItems)) {
        if (strIdLabels.contains(QString(",%1,").arg(item->text(2)))) {
          nameLabelList << item->text(0);
        }
      }
      return nameLabelList.join(", ");
    } else if (QSqlTableModel::fieldIndex("link_href") == index.column()) {
      QString linkStr = index.data(Qt::EditRole).toString();
      if (linkStr.isEmpty()) {
        linkStr = QSqlTableModel::index(index.row(), fieldIndex("link_alternate")).
            data(Qt::EditRole).toString();
      }
      linkStr = linkStr.simplified();
      linkStr = linkStr.remove("http://");
      linkStr = linkStr.remove("https://");
      return linkStr;
    } else if (QSqlTableModel::fieldIndex("title") == index.column()) {
      if (index.data(Qt::EditRole).toString().isEmpty())
        return tr("(no title)");
    }
  } else if (role == Qt::TextAlignmentRole) {
    int feedId = QSqlTableModel::index(index.row(), fieldIndex("feedId"))
        .data(Qt::EditRole).toInt();
    QModelIndex feedIndex = mainWindow->feedsModel_->indexById(feedId);
    if (feedIndex.isValid() &&
        mainWindow->feedsModel_->dataField(feedIndex, "layoutDirection").toInt()) {
      return int(Qt::AlignRight | Qt::AlignAbsolute | Qt::AlignVCenter);
    }
  } else if (role == Qt::FontRole) {
    QFont font = view_->font();
    if (0 == QSqlTableModel::index(index.row(), fieldIndex("read")).data(Qt::EditRole).toInt())
      font.setBold(true);
    return font;
  } else if (role == Qt::BackgroundRole) {
    if (index.row() == view_->currentIndex().row()) {
      if (!focusedNewsBGColor_.isEmpty())
        return QColor(focusedNewsBGColor_);
    }

    if (QSqlTableModel::index(index.row(), fieldIndex("label")).data(Qt::EditRole).isValid()) {
      QString strIdLabels = QSqlTableModel::index(index.row(), fieldIndex("label")).data(Qt::EditRole).toString();
      QList<QTreeWidgetItem *> labelListItems = mainApp->mainWindow()->
          categoriesTree_->getLabelListItems();
      for (QTreeWidgetItem *item : std::as_const(labelListItems)) {
        if (strIdLabels.contains(QString(",%1,").arg(item->text(2)))) {
          QString strColor = item->data(0, CategoriesTreeWidget::colorBgRole).toString();
          if (!strColor.isEmpty())
            return QColor(strColor);
          break;
        }
      }
    }
  } else if (role == Qt::ForegroundRole) {
    if (index.row() == view_->currentIndex().row()) {
      return QColor(focusedNewsTextColor_);
    }

    if (QSqlTableModel::index(index.row(), fieldIndex("label")).data(Qt::EditRole).isValid()) {
      QString strIdLabels = QSqlTableModel::index(index.row(), fieldIndex("label")).data(Qt::EditRole).toString();
      QList<QTreeWidgetItem *> labelListItems = mainApp->mainWindow()->
          categoriesTree_->getLabelListItems();
      for (QTreeWidgetItem *item : std::as_const(labelListItems)) {
        if (strIdLabels.contains(QString(",%1,").arg(item->text(2)))) {
          QString strColor = item->data(0, CategoriesTreeWidget::colorTextRole).toString();
          if (!strColor.isEmpty())
            return QColor(strColor);
          break;
        }
      }
    }

    if (1 == QSqlTableModel::index(index.row(), fieldIndex("new")).data(Qt::EditRole).toInt())
      return QColor(newNewsTextColor_);

    if (0 == QSqlTableModel::index(index.row(), fieldIndex("read")).data(Qt::EditRole).toInt())
      return QColor(unreadNewsTextColor_);

    return QColor(textColor_);
  }
  return QSqlTableModel::data(index, role);
}

/*virtual*/ QVariant NewsModel::headerData(int section,
                                           Qt::Orientation orientation,
                                           int role) const
{
  if (role == Qt::DisplayRole) {
    QString text = QSqlTableModel::headerData(section, orientation, role).toString();
    if (text.isEmpty()) return QVariant();

    int stopColFix = 0;
    for (int i = view_->header()->count()-1; i >= 0; i--) {
      int lIdx = view_->header()->logicalIndex(i);
      if (!view_->header()->isSectionHidden(lIdx)) {
        stopColFix = lIdx;
        break;
      }
    }
    int padding = 8;
    if (stopColFix == section) padding = padding + 20;
    text = view_->header()->fontMetrics().elidedText(
          text, Qt::ElideRight, view_->header()->sectionSize(section)-padding);
    return text;
  }
  return QSqlTableModel::headerData(section, orientation, role);
}

/*virtual*/ bool NewsModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
  return QSqlTableModel::setData(index, value, role);
}

/*virtual*/ void NewsModel::setSort(int column, Qt::SortOrder order)
{
  sortColumn_ = column;
  sortOrder_ = order;
  QSqlTableModel::setSort(column, order);
}

/*virtual*/ void NewsModel::sort(int column, Qt::SortOrder order)
{
  int newsId = index(view_->currentIndex().row(), fieldIndex("id")).data().toInt();

  QSqlTableModel::sort(column, order);

  while (canFetchMore())
    fetchMore();

  if (newsId > 0) {
    QModelIndex startIndex = index(0, fieldIndex("id"));
    QModelIndexList indexList = match(startIndex, Qt::EditRole, newsId);
    if (indexList.count()) {
      int newsRow = indexList.first().row();
      view_->setCurrentIndex(index(newsRow, fieldIndex("title")));
    }
  }
}

/*virtual*/ QModelIndexList NewsModel::match(
    const QModelIndex &start, int role, const QVariant &value, int hits,
    Qt::MatchFlags flags) const
{
  return QSqlTableModel::match(start, role, value, hits, flags);
}

// ----------------------------------------------------------------------------
QVariant NewsModel::dataField(int row, const QString &fieldName) const
{
  if (fieldName == QLatin1String("description") ||
      fieldName == QLatin1String("content")) {
    const int newsId = index(row, fieldIndex(QStringLiteral("id"))).data(Qt::EditRole).toInt();
    if (newsId <= 0)
      return QVariant();

    QSqlQuery q(database());
    q.setForwardOnly(true);
    q.prepare(QStringLiteral("SELECT %1 FROM news WHERE id = ?").arg(fieldName));
    q.addBindValue(newsId);
    if (q.exec() && q.next())
      return q.value(0);
    return QVariant();
  }
  return index(row, fieldIndex(fieldName)).data(Qt::EditRole);
}

QString NewsModel::articleBody(int row) const
{
  const int newsId = index(row, fieldIndex(QStringLiteral("id"))).data(Qt::EditRole).toInt();
  if (newsId <= 0)
    return QString();

  QSqlQuery q(database());
  q.setForwardOnly(true);
  q.prepare(QStringLiteral("SELECT description, content FROM news WHERE id = ?"));
  q.addBindValue(newsId);
  if (!q.exec() || !q.next())
    return QString();

  const QString description = q.value(0).toString();
  const QString content = q.value(1).toString();
  if (content.isEmpty() || (description.length() > content.length()))
    return description;
  return content;
}

QHash<int, QString> NewsModel::articleBodies(const QVector<int> &newsIds) const
{
  QHash<int, QString> result;
  if (newsIds.isEmpty())
    return result;

  result.reserve(newsIds.size());
  constexpr int batchSize = 256;
  QSqlQuery q(database());
  q.setForwardOnly(true);

  for (int offset = 0; offset < newsIds.size(); offset += batchSize) {
    const int count = qMin(batchSize, newsIds.size() - offset);
    QStringList idLiterals;
    idLiterals.reserve(count);
    for (int i = 0; i < count; ++i) {
      const int id = newsIds.at(offset + i);
      if (id > 0)
        idLiterals.append(QString::number(id));
    }
    if (idLiterals.isEmpty())
      continue;

    if (!q.exec(QStringLiteral("SELECT id, description, content FROM news WHERE id IN (%1)")
                .arg(idLiterals.join(QLatin1Char(',')))))
      continue;

    while (q.next()) {
      const int id = q.value(0).toInt();
      const QString description = q.value(1).toString();
      const QString content = q.value(2).toString();
      result.insert(id, (content.isEmpty() || (description.length() > content.length()))
                        ? description : content);
    }
  }
  return result;
}

QString NewsModel::selectStatement() const
{
  const QSqlRecord rec = record();
  if (tableName().isEmpty() || rec.isEmpty())
    return QSqlTableModel::selectStatement();

  QSqlDriver *drv = database().driver();
  QStringList columns;
  columns.reserve(rec.count());
  for (int i = 0; i < rec.count(); ++i) {
    if (!rec.isGenerated(i))
      continue;
    const QString fieldName = rec.fieldName(i);
    const QString escapedField = drv
        ? drv->escapeIdentifier(fieldName, QSqlDriver::FieldName)
        : QStringLiteral("\"%1\"").arg(fieldName);
    if (fieldName == QLatin1String("description") ||
        fieldName == QLatin1String("content")) {
      columns.append(QStringLiteral("'' AS ") + escapedField);
    } else {
      columns.append(escapedField);
    }
  }
  if (columns.isEmpty())
    return QSqlTableModel::selectStatement();

  const QString escapedTable = drv
      ? drv->escapeIdentifier(tableName(), QSqlDriver::TableName)
      : QStringLiteral("\"%1\"").arg(tableName());

  QString query = QStringLiteral("SELECT ") + columns.join(QLatin1String(", ")) +
                  QStringLiteral(" FROM ") + escapedTable;
  if (!filter().isEmpty())
    query += QStringLiteral(" WHERE ") + filter();
  const QString order = orderByClause();
  if (!order.isEmpty())
    query += QLatin1Char(' ') + order;
  return query;
}

QString NewsModel::orderByClause() const
{
  if (sortColumn_ < 0)
    return QSqlTableModel::orderByClause();

  const QString dir = (sortOrder_ == Qt::AscendingOrder)
      ? QStringLiteral("ASC")
      : QStringLiteral("DESC");

  if (sortColumn_ == fieldIndex(QStringLiteral("read"))) {
    return QStringLiteral("ORDER BY CASE WHEN news.read = 0 THEN 0 ELSE 1 END %1, news.published DESC, news.id DESC").arg(dir);
  }
  if (sortColumn_ == fieldIndex(QStringLiteral("starred"))) {
    return QStringLiteral("ORDER BY news.starred %1, news.published DESC, news.id DESC").arg(dir);
  }
  if (sortColumn_ == fieldIndex(QStringLiteral("rights"))) {
    return QStringLiteral("ORDER BY (SELECT text FROM feeds WHERE id = news.feedId) COLLATE NOCASE %1, news.published DESC, news.id DESC").arg(dir);
  }

  return QSqlTableModel::orderByClause();
}

void NewsModel::setFilter(const QString &filter)
{
  QPalette palette = view_->palette();
  palette.setColor(QPalette::AlternateBase, mainApp->mainWindow()->alternatingRowColors_);
  view_->setPalette(palette);

  QSqlTableModel::setFilter(filter);
}

bool NewsModel::select()
{
  QPalette palette = view_->palette();
  palette.setColor(QPalette::AlternateBase, mainApp->mainWindow()->alternatingRowColors_);
  view_->setPalette(palette);

  const bool selected = QSqlTableModel::select();
  if (selected) {
    // A partially fetched result holds an active SQLite read snapshot/lock:
    // blocking RAM commits, and causing BEGIN IMMEDIATE to fail with
    // SQLITE_BUSY_SNAPSHOT in WAL mode after another connection commits.
    // Keep the cached rows, and drain all rows before the GUI goes idle.
    while (canFetchMore()) fetchMore();
    return !lastError().isValid();
  }
  return selected;
}
