// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LABELSSETTINGSPAGE_H
#define LABELSSETTINGSPAGE_H

#include <QIcon>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

class QPushButton;
class QSqlDatabase;
class QSqlQuery;
class QTreeWidget;
class QTreeWidgetItem;
struct OptionSearchEntry;

/**
 * Custom article labels management page in OptionsDialog.
 */
class LabelsSettingsPage : public QWidget
{
  Q_OBJECT
public:
  explicit LabelsSettingsPage(QWidget *parent = nullptr,
                              QVector<OptionSearchEntry> *searchEntries = nullptr,
                              int pageIndex = -1);

  bool isLoaded() const { return loadLabelsOk_; }
  [[nodiscard]] bool load(QString &error);
  [[nodiscard]] bool apply(QSqlDatabase &db, QSqlQuery &q, QString &error);
  const QStringList &modifiedIds() const { return idLabels_; }

signals:
  void labelAdded(const QString &id, const QString &name, const QIcon &icon);
  void labelEdited(const QString &id, const QString &name, const QIcon &icon);
  void labelDeleted(const QString &id);
  void labelsSwapped(const QString &idA, const QString &idB);

private slots:
  void newLabel();
  void editLabel();
  void deleteLabel();

private:
  void markModified(const QString &idLabel);

  QTreeWidget *labelsTree_ = nullptr;
  QStringList idLabels_;
  bool loadLabelsOk_ = false;
};

#endif // LABELSSETTINGSPAGE_H
