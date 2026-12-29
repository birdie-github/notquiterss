// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDialog>
#include <QDateTime>
#include <QStringList>
#include <QList>
#include <QHash>
#include <QSet>
#include <QUrl>

class QTreeWidget;
class QDialogButtonBox;
class QPushButton;

// Uses the wizard's existing RequestFeed worker, one probe at a time.
class FeedDiscovery final : public QDialog
{
  Q_OBJECT
public:
  FeedDiscovery(const QByteArray &html, const QString &charset, const QUrl &page, const QUrl &enteredUrl, int scanId,
                const QSet<QString> &subscriptions, bool blockedPage, QWidget *parent);
  QStringList selection() const;

  void received(int result, int id, QString requested, QString error, QByteArray data,
                QDateTime date, QString charset, QUrl effective, QString mimeType, QString verificationKey);
signals:
  void stopRequests();
  void requestUrl(int id, QString url, QDateTime date, QString credentials);

private:
  void next();
  void finishScan();
  void offerRedirect(const QUrl &url, const QUrl &target);
  void checkDirectory(const QByteArray &data, const QString &charset, const QUrl &page);
  void addResult(const QUrl &url, QString title, const QString &detail = {});
  const QSet<QString> subscriptions_;
  QSet<QUrl> advertised_;
  QHash<QUrl, QString> names_;
  const int scanId_;
  QList<QUrl> pending_;
  QSet<QUrl> found_;
  QSet<QUrl> tried_;
  QSet<QUrl> guesses_;
  QHash<QString, int> challenges_;
  QHash<QUrl, QString> directoryNames_;
  bool verification_ = false;
  bool rateLimited_ = false;
  bool offeredRedirect_ = false;
  QTreeWidget *list_;
  QDialogButtonBox *buttons_;
  QPushButton *selectAllButton_ = nullptr;
  class QLabel *status_;
  class ProbeUrlLabel;
  ProbeUrlLabel *probeUrl_;
  int probed_ = 0;
  int total_ = 0;
  bool incomplete_ = false;
  bool finished_ = false;
};
