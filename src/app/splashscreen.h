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
#ifndef SPLASHSCREEN_H
#define SPLASHSCREEN_H

#include <QtWidgets>

class SplashScreen : public QSplashScreen
{
  Q_OBJECT
public:
  explicit SplashScreen(Qt::WindowFlags flag = Qt::WindowFlags());

  void showStatus(const QString &message);
  void setProgress(int value);

protected:
  bool event(QEvent *e) override;

private:
  QProgressBar splashProgress_;

};

#endif // SPLASHSCREEN_H
