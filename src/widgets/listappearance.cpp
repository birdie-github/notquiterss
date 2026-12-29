// SPDX-License-Identifier: GPL-3.0-or-later
#include "listappearance.h"
#include "delegatewithoutfocus.h"

#include <QApplication>
#include <QTreeView>

void ListAppearance::apply(QTreeView *view) const
{
  // Use one scoped sheet for overrides. Setting a palette as well would
  // compete with the palette saved and restored by Qt when repolishing QSS.
  const QString selector = QLatin1Char('#') + view->objectName();
  QString properties;
  if (!text.isEmpty()) properties += QStringLiteral("color: %1;").arg(text);
  if (!background.isEmpty()) properties += QStringLiteral("background: %1;").arg(background);
  if (!alternate.isEmpty())
    properties += QStringLiteral("alternate-background-color: %1;").arg(alternate);

  // Qt 5 paints the tree indentation from Highlight independently of ::item.
  if (!selectedBackground.isEmpty())
    properties += QStringLiteral("selection-background-color: %1;").arg(selectedBackground);

  QString sheet;
  if (!properties.isEmpty()) sheet = selector + " {" + properties + "}";
  if (forceSelection || !selectedText.isEmpty() || !selectedBackground.isEmpty()) {
    // Native styles may ignore Highlight. Resolve the fallback here because
    // Qt caches palette(...) expressions across application palette changes.
    const QPalette palette = QApplication::palette();
    const auto selection = [&](QPalette::ColorGroup group, const QString &state) {
      const QString item = selector + "::item:selected" + state;
      const auto color = [&](const QString &custom, QPalette::ColorRole role) {
        return custom.isEmpty() ? palette.color(group, role).name(QColor::HexArgb) : custom;
      };
      return QStringLiteral("%1, %1:hover {background-color: %2; color: %3;}")
          .arg(item, color(selectedBackground, QPalette::Highlight),
               color(selectedText, QPalette::HighlightedText));
    };
    sheet += selection(QPalette::Active, QString());
    if (selectedText.isEmpty() || selectedBackground.isEmpty()) {
      sheet += selection(QPalette::Inactive, QStringLiteral(":!active"));
      sheet += selection(QPalette::Disabled, QStringLiteral(":disabled"));
    }
  }
  if (view->styleSheet() != sheet) view->setStyleSheet(sheet);
  if (auto *delegate = dynamic_cast<DelegateWithoutFocus *>(view->itemDelegate())) {
    delegate->setTintHoveredRows(tintHoveredRows);
    // Fusion does not request hover events. Leave native tracking alone on System.
    if (tintHoveredRows) view->viewport()->setAttribute(Qt::WA_Hover);
  }
  view->viewport()->update();
}
