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
#ifndef DATABASESTATISTICS_H
#define DATABASESTATISTICS_H

#include <QList>
#include <QString>
#include <QThread>

// One read-only scan per Information page. Read results only after finished().
class DatabaseStatistics final : public QThread
{
public:
  struct Feed {
    qint64 id = 0;
    QString name;
    qint64 articles = 0;
    qint64 bytes = 0;
    bool unknown = false;
  };

  DatabaseStatistics(const QString &databaseName, bool inMemory, QObject *parent);
  ~DatabaseStatistics() override;

  bool complete = false;
  qint64 databaseBytes = 0;
  qint64 reusableBytes = 0;
  qint64 subscriptions = 0;
  qint64 articles = 0;
  qint64 articleBytes = 0;
  QList<Feed> largest;

private:
  void run() override;
  const QString databaseName_;
  const bool inMemory_;
};

#endif
