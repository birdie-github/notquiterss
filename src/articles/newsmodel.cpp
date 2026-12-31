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
#include "feeds/update/feeddate.h"
#include "widgets/appicon.h"
#include "newsmodel.h"
#include "database/database.h"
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
  sortRetry_.setSingleShot(true);
  connect(&sortRetry_, &QTimer::timeout, this, [this] { sort(sortColumn_, sortOrder_); });
}

void NewsModel::setTable(const QString &tableName)
{
  QSqlTableModel::setTable(tableName);
  columns_.read = fieldIndex(QStringLiteral("read"));
  columns_.isNew = fieldIndex(QStringLiteral("new"));
  columns_.starred = fieldIndex(QStringLiteral("starred"));
  columns_.feedId = fieldIndex(QStringLiteral("feedId"));
  columns_.label = fieldIndex(QStringLiteral("label"));
  columns_.title = fieldIndex(QStringLiteral("title"));
  columns_.rights = fieldIndex(QStringLiteral("rights"));
  columns_.published = fieldIndex(QStringLiteral("published"));
  columns_.received = fieldIndex(QStringLiteral("received"));
  columns_.linkHref = fieldIndex(QStringLiteral("link_href"));
  columns_.linkAlternate = fieldIndex(QStringLiteral("link_alternate"));
}

QVariant NewsModel::data(const QModelIndex &index, int role) const
{
  // The view also needs off-screen font metrics to determine variable row heights.
  if (role != Qt::FontRole &&
      index.row() > (view_->verticalScrollBar()->value() + view_->verticalScrollBar()->pageStep()))
    return QSqlTableModel::data(index, role);

  MainWindow *mainWindow = mainApp->mainWindow();
  const auto cell = [this, &index](int column) {
    return QSqlTableModel::data(QSqlTableModel::index(index.row(), column), Qt::EditRole);
  };
  const auto firstLabel = [&]() -> QTreeWidgetItem * {
    const QString ids = cell(columns_.label).toString();
    // IDs are comma-delimited. Removing the last label can leave just ",".
    if (ids.size() < 3) return nullptr;
    const auto labels = mainWindow->categoriesTree_->getLabelListItems();
    for (auto *item : labels) {
      if (ids.contains(QStringLiteral(",%1,").arg(item->text(2))))
        return item;
    }
    return nullptr;
  };

  if (role == Qt::DecorationRole) {
    if (columns_.read == index.column()) {
      static const QIcon bulletNew = AppIcon::icon(QStringLiteral(":/icons/article-new"));
      static const QIcon bulletUnread = AppIcon::icon(QStringLiteral(":/icons/article-unread"));
      static const QIcon bulletRead = AppIcon::icon(QStringLiteral(":/icons/article-read"));
      if (1 == cell(columns_.isNew).toInt())
        return bulletNew;
      else if (0 == QSqlTableModel::data(index, Qt::EditRole).toInt())
        return bulletUnread;
      else return bulletRead;
    } else if (columns_.starred == index.column()) {
      static const QIcon starOff = AppIcon::icon(QStringLiteral(":/icons/article-unstarred"));
      static const QIcon starOn = AppIcon::icon(QStringLiteral(":/icons/article-starred"));
      if (0 == QSqlTableModel::data(index, Qt::EditRole).toInt())
        return starOff;
      else return starOn;
    } else if (columns_.feedId == index.column()) {
      int feedId = cell(columns_.feedId).toInt();
      QModelIndex feedIndex = mainWindow->feedsModel_->indexById(feedId);
      return mainWindow->feedsModel_->feedIcon(feedIndex);
    } else if (columns_.label == index.column()) {
      const auto *label = firstLabel();
      return label ? label->icon(0) : QIcon();
    }
  } else if (role == Qt::ToolTipRole) {
    if (columns_.feedId == index.column()) {
      int feedId = cell(columns_.feedId).toInt();
      QModelIndex feedIndex = mainWindow->feedsModel_->indexById(feedId);
      return ToolTip::wrapAsHtml(mainWindow->feedsModel_->dataField(feedIndex, "text").toString());
    } else if (columns_.title == index.column()) {
      QString title = QSqlTableModel::data(index, Qt::EditRole).toString();
      const QFontMetrics metrics(data(index, Qt::FontRole).value<QFont>());
      if ((view_->header()->sectionSize(index.column()) - 14) < metrics.horizontalAdvance(title))
        return ToolTip::wrapAsHtml(title);
    }
    return QString("");
  } else if (role == Qt::DisplayRole) {
    if (columns_.read == index.column()) {
      return QVariant();
    } else if (columns_.starred == index.column()) {
      return QVariant();
    } else if (columns_.feedId == index.column()) {
      return QVariant();
    } else if (columns_.rights == index.column()) {
      int feedId = cell(columns_.feedId).toInt();
      QModelIndex feedIndex = mainWindow->feedsModel_->indexById(feedId);
      return mainWindow->feedsModel_->dataField(feedIndex, "text").toString();
    } else if (columns_.published == index.column()) {
      const QDateTime dtLocal = FeedDate::articleLocalTime(
          QSqlTableModel::data(index, Qt::EditRole).toString(),
          cell(columns_.received).toString());
      if (simplifiedDateTime_) {
        if (QDateTime::currentDateTime().date() <= dtLocal.date())
          return dtLocal.toString(formatTime_);
        else
          return dtLocal.toString(formatDate_);
      } else {
        return dtLocal.toString(formatDate_ + " " + formatTime_);
      }
    } else if (columns_.received == index.column()) {
      QDateTime dateTime = QDateTime::fromString(
            QSqlTableModel::data(index, Qt::EditRole).toString(),
            Qt::ISODate);
      if (simplifiedDateTime_) {
        if (QDateTime::currentDateTime().date() == dateTime.date()) {
          return dateTime.toString(formatTime_);
        } else return dateTime.toString(formatDate_);
      } else {
        return dateTime.toString(formatDate_ + " " + formatTime_);
      }
    } else if (columns_.label == index.column()) {
      const QString ids = QSqlTableModel::data(index, Qt::EditRole).toString();
      if (ids.size() < 3) return QString();
      QStringList nameLabelList;
      const auto labels = mainWindow->categoriesTree_->getLabelListItems();
      for (auto *item : labels) {
        if (ids.contains(QStringLiteral(",%1,").arg(item->text(2))))
          nameLabelList << item->text(0);
      }
      return nameLabelList.join(", ");
    } else if (columns_.linkHref == index.column()) {
      QString linkStr = QSqlTableModel::data(index, Qt::EditRole).toString();
      if (linkStr.isEmpty()) {
        linkStr = cell(columns_.linkAlternate).toString();
      }
      linkStr = linkStr.simplified();
      linkStr = linkStr.remove("http://");
      linkStr = linkStr.remove("https://");
      return linkStr;
    } else if (columns_.title == index.column()) {
      if (QSqlTableModel::data(index, Qt::EditRole).toString().isEmpty())
        return tr("(no title)");
    }
  } else if (role == Qt::TextAlignmentRole) {
    int feedId = cell(columns_.feedId).toInt();
    QModelIndex feedIndex = mainWindow->feedsModel_->indexById(feedId);
    if (feedIndex.isValid() &&
        mainWindow->feedsModel_->dataField(feedIndex, "layoutDirection").toInt()) {
      return int(Qt::AlignRight | Qt::AlignAbsolute | Qt::AlignVCenter);
    }
  } else if (role == Qt::FontRole) {
    QFont font = view_->font();
    if (index.column() == columns_.title && !mainWindow->feedsModel_->languageRules().isEmpty()) {
      const auto *fonts = mainWindow->feedsModel_->articleFonts(cell(columns_.feedId).toInt());
      if (fonts && (*fonts)[LanguageFonts::List]) font = *(*fonts)[LanguageFonts::List];
    }
    if (0 == cell(columns_.read).toInt())
      font = FontStyle::unread(font);
    return font;
  } else if (role == Qt::BackgroundRole) {
    if (const auto *label = firstLabel()) {
      const QString color = label->data(0, CategoriesTreeWidget::colorBgRole).toString();
      if (!color.isEmpty()) return QColor(color);
    }
  } else if (role == Qt::ForegroundRole) {
    if (const auto *label = firstLabel()) {
      const QString color = label->data(0, CategoriesTreeWidget::colorTextRole).toString();
      if (!color.isEmpty()) return QColor(color);
    }

    if (1 == cell(columns_.isNew).toInt())
      return newNewsTextColor_;

    if (0 == cell(columns_.read).toInt())
      return unreadNewsTextColor_;

    return QVariant();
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

// Mirror bulk and notification actions without bringing finalized articles
// back into views filtered by read < 2. Both actions clear the new flag.
QString NewsModel::markReadSql()
{
  return QStringLiteral("UPDATE news SET read=CASE WHEN read=0 THEN 1 ELSE read END, new=0");
}

bool NewsModel::applyReadState(int row, bool markRead)
{
  const QModelIndex readIndex = index(row, columns_.read);
  const QModelIndex newIndex = index(row, columns_.isNew);
  const bool wasRead = readIndex.data(Qt::EditRole).toInt() != 0;
  const bool clearNew = newIndex.data(Qt::EditRole).toInt() != 0;
  if (clearNew) setData(newIndex, 0);
  if (wasRead != markRead) setData(readIndex, markRead ? 1 : 0);
  return wasRead != markRead || clearNew;
}

/*virtual*/ void NewsModel::setSort(int column, Qt::SortOrder order)
{
  sortRetry_.stop();
  sortColumn_ = column;
  sortOrder_ = order;
  QSqlTableModel::setSort(column, order);
}

/*virtual*/ void NewsModel::sort(int column, Qt::SortOrder order)
{
  if (mainApp->isClosing()) return;
  auto access = Database::tryAccess();
  if (!access.owns_lock()) {
    // Remember the latest header choice without selecting until the worker yields.
    setSort(column, order);
    sortRetry_.start(50);
    return;
  }
  sortRetry_.stop();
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
  // Body columns are placeholders in the list model. Only articleBodies()
  // fetches their content, so a field lookup never initiates a hidden query.
  return index(row, fieldIndex(fieldName)).data(Qt::EditRole);
}

std::optional<QHash<int, QString>> NewsModel::articleBodies(const QVector<int> &newsIds) const
{
  QHash<int, QString> result;
  if (newsIds.isEmpty()) return result;
  auto access = Database::tryAccess();
  if (!access.owns_lock()) return std::nullopt;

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
                .arg(idLiterals.join(QLatin1Char(','))))) {
      qWarning() << "Cannot fetch article bodies:" << q.lastError();
      break;
    }

    while (q.next()) {
      const int id = q.value(0).toInt();
      const QString description = q.value(1).toString();
      const QString content = q.value(2).toString();
      result.insert(id, (content.isEmpty() || (description.length() > content.length()))
                        ? description : content);
    }
    if (q.lastError().isValid()) {
      qWarning() << "Cannot finish fetching article bodies:" << q.lastError();
      break;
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

bool NewsModel::select()
{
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
