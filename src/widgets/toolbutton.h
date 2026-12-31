#ifndef TOOLBUTTON_H
#define TOOLBUTTON_H

#include <QPushButton>
#include <QToolButton>

#ifdef Q_OS_MAC
class ToolButton : public QPushButton
{
  Q_OBJECT
public:
  explicit ToolButton(QWidget *parent = nullptr);

  void setIconSize(const QSize &size);

  void setAutoRaise(bool enable);

private:
  QSize buttonFixedSize_;

};
#else
class ToolButton : public QToolButton
{
  Q_OBJECT
public:
  explicit ToolButton(QWidget *parent = nullptr);

};
#endif

#endif // TOOLBUTTON_H
