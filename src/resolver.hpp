#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <link.h>
namespace levifix {
constexpr unsigned char buildId[] = {0xaf, 0xa6, 0x2b, 0xd3, 0x38, 0x51, 0x61,
                                     0xf1, 0xfa, 0xcf, 0xe3, 0x6a, 0xad, 0x58,
                                     0xac, 0x63, 0x99, 0x8f, 0x46, 0xd2};
struct Query {
  const unsigned char *signature;
  size_t length;
  uintptr_t va;
  uintptr_t base;
  const unsigned char *expectedId;
};
bool matchesBuild(const dl_phdr_info &image, const unsigned char *expectedId) {
  for (int i = 0; i < image.dlpi_phnum; ++i) {
    const auto &segment = image.dlpi_phdr[i];
    if (segment.p_type != PT_NOTE)
      continue;
    bool readable = false;
    for (int j = 0; j < image.dlpi_phnum; ++j) {
      const auto &load = image.dlpi_phdr[j];
      if (load.p_type != PT_LOAD || !(load.p_flags & PF_R) ||
          segment.p_vaddr < load.p_vaddr)
        continue;
      const auto offset = segment.p_vaddr - load.p_vaddr;
      if (offset <= load.p_memsz && segment.p_filesz <= load.p_memsz - offset) {
        readable = true;
        break;
      }
    }
    if (!readable)
      continue;
    auto p = reinterpret_cast<const unsigned char *>(image.dlpi_addr +
                                                     segment.p_vaddr);
    size_t remaining = segment.p_filesz;
    while (remaining >= sizeof(Elf64_Nhdr)) {
      Elf64_Nhdr header;
      memcpy(&header, p, sizeof header);
      size_t names = (size_t(header.n_namesz) + 3) & ~size_t(3);
      size_t desc = (size_t(header.n_descsz) + 3) & ~size_t(3);
      size_t length = sizeof header + names + desc;
      if (length > remaining)
        break;
      auto name = p + sizeof header;
      if (header.n_type == NT_GNU_BUILD_ID && header.n_namesz == 4 &&
          !memcmp(name, "GNU", 4) && header.n_descsz == sizeof buildId &&
          !memcmp(name + names, expectedId, sizeof buildId))
        return true;
      remaining -= length;
      p += length;
    }
  }
  return false;
}

int locate(dl_phdr_info *image, size_t, void *context) {
  if (!image->dlpi_name)
    return 0;
  const char *slash = strrchr(image->dlpi_name, '/');
  if (strcmp(slash ? slash + 1 : image->dlpi_name, "libminecraftpe.so"))
    return 0;
  auto &query = *static_cast<Query *>(context);
  if (!matchesBuild(*image, query.expectedId))
    return 1;
  unsigned matches = 0;
  uintptr_t entry = 0;
  for (int i = 0; i < image->dlpi_phnum; ++i) {
    const auto &s = image->dlpi_phdr[i];
    if (s.p_type != PT_LOAD || (s.p_flags & (PF_R | PF_X)) != (PF_R | PF_X))
      continue;
    auto p =
        reinterpret_cast<const unsigned char *>(image->dlpi_addr + s.p_vaddr);
    auto end = p + s.p_filesz;
    while (end - p >= static_cast<ptrdiff_t>(query.length)) {
      auto hit = static_cast<const unsigned char *>(
          memmem(p, end - p, query.signature, query.length));
      if (!hit)
        break;
      ++matches;
      entry = reinterpret_cast<uintptr_t>(hit);
      p = hit + 1;
    }
  }
  if (matches == 1 && entry - image->dlpi_addr == query.va) {
    query.base = image->dlpi_addr;
  }
  return 1;
}

template <size_t N>
uintptr_t resolve(const unsigned char (&bytes)[N], uintptr_t va,
                  const unsigned char (&expectedId)[20] = buildId) {
  Query query{bytes, N, va, 0, expectedId};
  dl_iterate_phdr(locate, &query);
  return query.base;
}
} // namespace levifix
