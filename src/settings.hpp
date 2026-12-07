#pragma once
#include "pl/legacy/LegacyMod.h"
#include <cstdio>
#include <cstring>
#include <limits.h>
namespace levifix {
inline bool readEnabled(const PLModInfo *info, bool &enabled) {
  if (!info || info->size < sizeof(PLModInfo) || !info->mod_root_path)
    return false;
  char path[PATH_MAX];
  int written = snprintf(path, sizeof path, "%s/config/settings.ini",
                         info->mod_root_path);
  if (written < 0 || static_cast<size_t>(written) >= sizeof path)
    return false;
  auto file = fopen(path, "r");
  if (!file)
    return false;
  char line[64]{};
  bool read = fgets(line, sizeof line, file) != nullptr;
  fclose(file);
  line[strcspn(line, "\r\n")] = 0;
  enabled = !strcmp(line, "enabled=1");
  return read && (enabled || !strcmp(line, "enabled=0"));
}
} // namespace levifix
