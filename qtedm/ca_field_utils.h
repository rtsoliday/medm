#pragma once

#include <algorithm>
#include <cstddef>

#include <QStringList>

#include <db_access.h>

namespace CaFieldUtils {

/* A fixed-width CA field can fill its slot. Stop at the first NUL or
 * the field boundary, even when another string follows immediately. */
template<std::size_t N>
QString text(const char (&field)[N])
{
  const char *end = std::find(field, field + N, '\0');
  return QString::fromLatin1(field, static_cast<int>(end - field));
}

inline QStringList enumLabels(const dbr_ctrl_enum &info)
{
  QStringList labels;
  const int count = std::clamp<int>(info.no_str, 0, MAX_ENUM_STATES);
  for (int i = 0; i < count; ++i) {
    labels.append(text(info.strs[i]));
  }
  return labels;
}

} // namespace CaFieldUtils
