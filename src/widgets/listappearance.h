// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

class QTreeView;

// Empty values inherit the theme's brushes, including inactive/disabled groups.
struct ListAppearance
{
  QString text;
  QString background;
  QString alternate;
  QString selectedText;
  QString selectedBackground;
  bool tintHoveredRows = false;
  bool forceSelection = false;

  void apply(QTreeView *view) const;
};
