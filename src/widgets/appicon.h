// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef APPICON_H
#define APPICON_H

#include <QIcon>
#include <QLabel>

namespace AppIcon {
void initialize(const QString &id);
void setFaviconSharpening(bool enabled);
QIcon icon(const QString &path);
QIcon icon(const QString &svgPath, const QString &pngPath);
QIcon feed(const QByteArray &favicon = {});
QIcon feedPixmap(const QPixmap &favicon);
QPixmap pixmap(const QIcon &icon, const QSize &size, qreal dpr);

// Paint against the current screen even when the label moves between windows.
class Label final : public QLabel
{
public:
  explicit Label(QWidget *parent = nullptr);
  void setIcon(const QIcon &icon);
protected:
  void paintEvent(QPaintEvent *event) override;
private:
  QIcon icon_;
};

QString labelPath(int index);
QIcon label(const QByteArray &data, QString *presetPath = nullptr);
QString styleSheet(const QString &sheet);
}
#endif
