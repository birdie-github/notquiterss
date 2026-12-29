// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPalette>

namespace TextColors {
inline QColor error(const QPalette &palette)
{
  return qGray(palette.color(QPalette::Base).rgb()) < 128
      ? QColor("#ff9999") : QColor("#ad2020");
}
}
