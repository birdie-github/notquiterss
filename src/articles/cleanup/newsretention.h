#ifndef NEWSRETENTION_H
#define NEWSRETENTION_H

#include <QSqlQuery>
#include <QVariant>
#include <QTimeZone>
#include <QDateTime>
#include <QString>
#include <QStringList>

namespace NewsRetention {
struct Policy
{
  bool dayCleanUpOn = true;
  int maxDayCleanUp = 30;
  bool newsCleanUpOn = true;
  int maxNewsCleanUp = 200;
  bool readCleanUp = false;
  bool neverUnreadCleanUp = true;
  bool neverStarCleanUp = true;
  bool neverLabelCleanUp = true;
};

enum class Disposition
{
  Keep,
  Remove,
  RemoveIfRead,
};

// parseDate() normalizes publisher dates to this UTC format. Older versions
// stored a synthetic receipt timestamp with a trailing Z when no date existed.
// Do not mistake those synthetic dates for publisher dates during cleanup.
inline QDateTime publicationDate(const QString &value)
{
  if (value.size() != 19 || value.at(10) != QLatin1Char('T')) return QDateTime();
  // Parse in UTC from the outset; constructing a local date first can reject
  // valid UTC wall-clock fields during the machine's spring DST gap.
  return QDateTime::fromString(value + QLatin1Char('Z'), Qt::ISODate);
}

inline QDateTime cutoff(int days)
{
  return QDateTime::currentDateTimeUtc().addDays(-qMax(0, days));
}

inline bool expired(const QString &published, const QDateTime &limit)
{
  const QDateTime date = publicationDate(published);
  return limit.isValid() && date.isValid() && date < limit;
}

inline bool isDeleteProtected(bool protectStarred, bool protectLabeled,
                              int starred, const QString &label)
{
  if (protectStarred && starred != 0) return true;
  if (protectLabeled && !label.isEmpty() && label != QLatin1String(",")) return true;
  return false;
}

inline bool isEligible(const Policy &policy, int read, int starred, const QString &label)
{
  if (policy.neverUnreadCleanUp && read == 0) return false;
  if (isDeleteProtected(policy.neverStarCleanUp, policy.neverLabelCleanUp, starred, label))
    return false;
  return true;
}

inline QString unprotectedSql(bool protectStarred, bool protectLabeled)
{
  QStringList clauses;
  if (protectStarred) clauses.append(QStringLiteral("starred==0"));
  if (protectLabeled) {
    clauses.append(QStringLiteral("(label=='' OR label==',' OR label IS NULL)"));
  }
  return clauses.join(QLatin1String(" AND "));
}

inline QString eligibilitySql(const Policy &policy)
{
  QStringList clauses;
  if (policy.neverUnreadCleanUp) clauses.append(QStringLiteral("read!=0"));
  const QString protectionSql = unprotectedSql(policy.neverStarCleanUp, policy.neverLabelCleanUp);
  if (!protectionSql.isEmpty()) clauses.append(protectionSql);
  return clauses.join(QLatin1String(" AND "));
}

// Only automatic retention filters future downloads, so the wizard must
// leave the Deleted bin and duplicate records alone during the age scan.
inline QString publicationCandidatesSql(const QString &eligible, bool isShutdown)
{
  QString where = isShutdown ? QStringLiteral("deleted<2") : QStringLiteral("deleted==0");
  if (!eligible.isEmpty()) where += QStringLiteral(" AND ") + eligible;
  if (isShutdown) where = QStringLiteral("deleted>=2 OR (") + where + QLatin1Char(')');
  return QStringLiteral("SELECT id, published FROM news WHERE feedId=? AND (") +
      where + QLatin1Char(')');
}

inline Disposition evaluateArticle(const Policy &policy,
                                   int countAllNews, int &countDelNews,
                                   const QString &received, const QString &published,
                                   const QDateTime &now)
{
  if (policy.newsCleanUpOn && (countDelNews < (countAllNews - policy.maxNewsCleanUp))) {
    ++countDelNews;
    return Disposition::Remove;
  }

  // Both modes have already handled dated articles before applying the count limit.
  if (policy.dayCleanUpOn && !publicationDate(published).isValid() &&
      QDateTime::fromString(received, Qt::ISODate).daysTo(now) > policy.maxDayCleanUp) {
    ++countDelNews;
    return Disposition::Remove;
  }

  if (policy.readCleanUp) {
    ++countDelNews;
    return Disposition::RemoveIfRead;
  }

  return Disposition::Keep;
}

inline QString clearArticleSql()
{
  return QStringLiteral(
      "UPDATE news SET description='', content='', received='', "
      "author_name='', author_uri='', author_email='', "
      "category='', new='', read='', starred='', label='', "
      "deleteDate='', feedParentId='', deleted=2");
}

// The caller owns the cleanup transaction. Match extension rows against
// exactly the articles being removed, including any read-state constraint.
inline bool removeMatching(QSqlQuery &q, const QString &where, const QVariantList &values,
                           bool hardDelete)
{
  const auto execute = [&](const QString &sql) {
    if (!q.prepare(sql)) return false;
    for (const QVariant &value : values) q.addBindValue(value);
    if (!q.exec()) return false;
    q.finish();
    return true;
  };
  if (!hardDelete) return execute(clearArticleSql() + where);
  return execute(QStringLiteral("DELETE FROM news_ex WHERE newsId IN (SELECT id FROM news") +
                 where + QLatin1Char(')')) &&
         execute(QStringLiteral("DELETE FROM news") + where);
}

inline bool cleanWizardDeleted(QSqlQuery &q, const QStringList &feedIds,
                               bool cleanDeleted, bool purge)
{
  if (!cleanDeleted && !purge) return true;
  // With both options selected, purge the Deleted bin directly in the same pass.
  QString where = QStringLiteral(" WHERE feedId=? AND ");
  if (purge)
    where += cleanDeleted ? QStringLiteral("deleted>=1") : QStringLiteral("deleted>=2");
  else
    where += QStringLiteral("deleted==1");
  for (const QString &feedId : feedIds) {
    if (!removeMatching(q, where, {feedId}, purge)) return false;
  }
  return true;
}

inline QString purgeDeletedSql()
{
  return clearArticleSql() + QStringLiteral(" WHERE deleted==1");
}
}

#endif // NEWSRETENTION_H
