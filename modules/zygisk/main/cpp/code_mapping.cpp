#include "code_mapping.h"

#include <cstdint>
#include <cstring>
#include <link.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// Defined by the linker.  An array without a size, because more than the header
// is read from here.
extern "C" __attribute__((visibility("hidden"))) const ElfW(Ehdr) __ehdr_start[];

namespace {
bool replace_segment(const ElfW(Phdr) &segment, int fd, std::size_t file_size) {
    const std::uintptr_t page = static_cast<std::uintptr_t>(getpagesize());
    const std::uintptr_t start = reinterpret_cast<std::uintptr_t>(__ehdr_start) + segment.p_vaddr;
    const std::uintptr_t skipped = start % page;
    if (segment.p_offset % page != skipped || segment.p_filesz != segment.p_memsz ||
        segment.p_offset + segment.p_filesz > file_size) {
        return false;
    }
    const std::size_t length = (skipped + segment.p_filesz + page - 1) / page * page;
    void *mapping = mmap(nullptr, length, PROT_READ | PROT_EXEC, MAP_PRIVATE, fd,
                         static_cast<off_t>(segment.p_offset - skipped));
    if (mapping == MAP_FAILED) return false;
    // Replaces the running code in one step.
    if (std::memcmp(static_cast<const char *>(mapping) + skipped,
                    reinterpret_cast<const void *>(start), segment.p_filesz) == 0 &&
        mremap(mapping, length, length, MREMAP_MAYMOVE | MREMAP_FIXED,
               reinterpret_cast<void *>(start - skipped)) != MAP_FAILED) {
        return true;
    }
    munmap(mapping, length);
    return false;
}
} // namespace

bool map_code_from_file(int fd) {
    if (fd < 0) return false;
    bool replaced = false;
    struct stat info {};
    if (fstat(fd, &info) == 0) {
        const auto *headers = reinterpret_cast<const ElfW(Phdr) *>(
            reinterpret_cast<const char *>(__ehdr_start) + __ehdr_start->e_phoff);
        for (int i = 0; i < __ehdr_start->e_phnum; ++i) {
            if (headers[i].p_type != PT_LOAD || !(headers[i].p_flags & PF_X)) continue;
            replaced = replace_segment(headers[i], fd, static_cast<std::size_t>(info.st_size));
            if (!replaced) break;
        }
    }
    close(fd);
    return replaced;
}
