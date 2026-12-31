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
#include "splashscreen.h"

SplashScreen::SplashScreen(Qt::WindowFlags flag)
  : QSplashScreen(QPixmap(), flag)
{
  const QSize logicalSize(420, 140);
  const qreal dpr = devicePixelRatioF();
  QPixmap pixmap(logicalSize * dpr);
  pixmap.setDevicePixelRatio(dpr);
  pixmap.fill(palette().color(QPalette::Window));
  QPainter painter(&pixmap);
  QPixmap icon = QPixmap(":/icons/application-256").scaled(
        QSize(80, 80) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  icon.setDevicePixelRatio(dpr);
  painter.drawPixmap(16, 24, icon);
  QFont titleFont = font();
  titleFont.setPixelSize(28);
  titleFont.setBold(true);
  painter.setFont(titleFont);
  painter.setPen(palette().color(QPalette::WindowText));
  painter.drawText(QRect(112, 24, 292, 80), Qt::AlignVCenter, QCoreApplication::applicationName());
  painter.end();
  setPixmap(pixmap);
  setFixedSize(logicalSize);
  setContentsMargins(5, 0, 5, 0);
  setEnabled(false);
  showStatus(QStringLiteral("Prepare loading...   %1").arg(QCoreApplication::applicationVersion()));
  setAttribute(Qt::WA_DeleteOnClose);

  QFont font = this->font();
  font.setPixelSize(12);
  setFont(font);

  splashProgress_.setObjectName("splashProgress");
  splashProgress_.setTextVisible(false);
  splashProgress_.setFixedHeight(10);
  splashProgress_.setMaximum(100);
  splashProgress_.setValue(10);

  QVBoxLayout *layout = new QVBoxLayout();
  layout->addStretch(1);
  layout->addWidget(&splashProgress_);
  setLayout(layout);
}

void SplashScreen::showStatus(const QString &message)
{
  // The splash is disabled, but the status is normal informational text.
  showMessage(message, Qt::AlignRight | Qt::AlignTop,
              palette().color(QPalette::Active, QPalette::WindowText));
}

void SplashScreen::setProgress(int value)
{
  splashProgress_.setValue(value);
  showStatus(QStringLiteral("Loading: %1%   %2").arg(value).arg(QCoreApplication::applicationVersion()));
}

bool SplashScreen::event(QEvent *e)
{
  if (e->type() == QEvent::Show) {
    // Qt 6.11's QSplashScreen::event(QEvent::Show) waits up to 1000 ms for
    // windowHandle()->isVisible(), which cannot become true while
    // QWidgetPrivate::show_helper() is still inside sendEvent(Show) before
    // show_sys(). Forward Show directly to QWidget.
    return QWidget::event(e);
  }
  return QSplashScreen::event(e);
}
