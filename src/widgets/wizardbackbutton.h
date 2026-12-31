// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef WIZARDBACKBUTTON_H
#define WIZARDBACKBUTTON_H

#include <QAbstractButton>
#include <QWizard>

namespace WizardBackButton {
// On Windows, switching to ModernStyle can leave the Aero title-bar arrow
// over the heading. It inherits QAbstractButton without its own Q_OBJECT.
// The normal Back button has a distinct QPushButton meta-object.
inline void hide(QWizard *wizard)
{
#ifdef Q_OS_WIN
  const auto buttons = wizard->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly);
  for (QAbstractButton *button : buttons)
    if (button->metaObject() == &QAbstractButton::staticMetaObject)
      button->hide();
#else
  Q_UNUSED(wizard);
#endif
}
}

#endif // WIZARDBACKBUTTON_H
