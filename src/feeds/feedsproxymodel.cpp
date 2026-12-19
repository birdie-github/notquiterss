#include "feedsproxymodel.h"
#include "feedsmodel.h"

FeedsProxyModel::FeedsProxyModel(QObject *parent)
  : QSortFilterProxyModel(parent)
  , filterAct_("filterFeedsAll_")
  , hideDisabled_(false)
{
  setObjectName("FeedsProxyModel");
}

FeedsProxyModel::~FeedsProxyModel()
{

}

void FeedsProxyModel::reset()
{
  QSortFilterProxyModel::beginResetModel();
  QSortFilterProxyModel::endResetModel();
}

void FeedsProxyModel::setFilter(const QString &filterAct, const QList<int> &idList,
                                const QString &findAct, const QString &findText,
                                bool hideDisabled, bool force)
{
  // Counts can change without changing the list of retained feeds. Starred
  // and error filter membership is supplied by the caller in idList.
  const bool usesCounts = filterAct == QLatin1String("filterFeedsNew_") ||
                          filterAct == QLatin1String("filterFeedsUnread_");
  const bool refreshSearch = !findText.isEmpty() && filterAct != QLatin1String("filterFeedsAll_");
  if (force || usesCounts || refreshSearch || (filterAct_ != filterAct) ||
      (findAct_ != findAct) || (findText_ != findText) || (idList_ != idList) ||
      (hideDisabled_ != hideDisabled)) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
#endif
    filterAct_ = filterAct;
    findAct_ = findAct;
    findText_ = findText;
    idList_ = idList;
    hideDisabled_ = hideDisabled;

#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    endFilterChange(Direction::Rows);
#else
    invalidateFilter();
#endif
  }
}

bool FeedsProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
  const auto *model = static_cast<const FeedsModel *>(sourceModel());
  const QModelIndex rowIdx = model->index(sourceRow, 0, sourceParent);
  if (!rowIdx.isValid())
    return false;
  if (hideDisabled_ && model->updatesDisabled(rowIdx))
    return false;

  const bool showNew = filterAct_ == QLatin1String("filterFeedsNew_");
  const bool showUnread = filterAct_ == QLatin1String("filterFeedsUnread_");
  const bool listed = idList_.contains(model->idByIndex(rowIdx));
  if (!listed && filterAct_ != QLatin1String("filterFeedsAll_")) {
    if (!showNew && !showUnread) return false;
    const QString field = showNew ? QStringLiteral("newCount") : QStringLiteral("unread");
    if (model->dataField(rowIdx, field).toInt() <= 0) return false;
  }

  // A folder's count may come from a different feed than the search match.
  // Apply all active criteria together, including inside nested folders.
  const bool checkChildren = hideDisabled_ && !listed && (showNew || showUnread);
  if (findText_.isEmpty() && !checkChildren) return true;
  if (model->isFolder(rowIdx)) {
    const int children = model->rowCount(rowIdx);
    for (int i = 0; i < children; ++i) {
      if (filterAcceptsRow(i, rowIdx)) return true;
    }
    return false;
  }

  if (findText_.isEmpty()) return true;
  const QString field = findAct_ == QLatin1String("findLinkAct")
      ? QStringLiteral("xmlUrl") : QStringLiteral("text");
  return model->dataField(rowIdx, field).toString().contains(findText_, Qt::CaseInsensitive);
}

QModelIndex FeedsProxyModel::mapFromSource(const QModelIndex & sourceIndex) const
{
  return QSortFilterProxyModel::mapFromSource(sourceIndex);
}

QModelIndex FeedsProxyModel::mapFromSource(int id) const
{
  return QSortFilterProxyModel::mapFromSource(static_cast<FeedsModel *>(sourceModel())->indexById(id));
}

QModelIndex FeedsProxyModel::index(int row, int column, const QModelIndex & parent) const
{
  return QSortFilterProxyModel::index(row, column, parent);
}

QModelIndex FeedsProxyModel::index(int row, const QString& fieldName, const QModelIndex & parent) const
{
  int column = static_cast<FeedsModel *>(sourceModel())->indexColumnOf(fieldName);
  return QSortFilterProxyModel::index(row, column, parent);
}
