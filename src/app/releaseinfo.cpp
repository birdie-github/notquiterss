#include "releaseinfo.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVersionNumber>
#include <QStringList>

namespace {
QVersionNumber numericVersion(const QString &text)
{
  static const QRegularExpression pattern(QStringLiteral("^[vV]?([0-9]+(?:\\.[0-9]+){1,3})$"));
  const auto match = pattern.match(text);
  if (!match.hasMatch()) return QVersionNumber();
  const QString number = match.captured(1);
  const QStringList components = number.split(QLatin1Char('.'));
  for (const QString &component : components) {
    bool ok = false;
    const int segment = component.toInt(&ok);
    if (!ok || segment < 0) return QVersionNumber();
  }
  return QVersionNumber::fromString(number);
}
}

ReleaseInfo parseReleaseInfo(const QByteArray &json, const QString &installedVersion)
{
  ReleaseInfo result;
  const QJsonDocument document = QJsonDocument::fromJson(json);
  if (!document.isObject()) return result;
  const QJsonObject object = document.object();
  if (!object.value("draft").isBool() || object.value("draft").toBool() ||
      !object.value("prerelease").isBool() || object.value("prerelease").toBool() ||
      !object.value("tag_name").isString()) return result;
  // Candidates can upgrade to the matching final release. The update
  // endpoint still offers only stable versions, never other candidates.
  static const QRegularExpression candidate(
      QStringLiteral(R"(^([0-9]+\.[0-9]+\.[0-9]+)-rc(?:0|[1-9][0-9]*)\z)"));
  const auto rc = candidate.match(installedVersion);
  const QVersionNumber installed = numericVersion(rc.hasMatch() ? rc.captured(1) : installedVersion);
  const QString tag = object.value("tag_name").toString();
  const QVersionNumber offered = numericVersion(tag);
  if (installed.isNull() || offered.isNull()) return result;
  result.valid = true;
  const int order = QVersionNumber::compare(offered.normalized(), installed.normalized());
  result.newer = order > 0 || (order == 0 && rc.hasMatch());
  result.version = offered.toString();
  result.tag = tag;
  result.notes = object.value("body").toString();
  return result;
}
