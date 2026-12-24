// rename_symbol.cpp
//
// Automatically locates a defined symbol in an ELF shared object and renames
// its name bytes in place (same length, no offset/size changes), without
// breaking dynamic-linker symbol lookups. Supports:
//   - ELF32 and ELF64, little-endian (Android ABIs)
//   - GNU hash (.gnu.hash): keeps the same bucket, updates chain hash + bloom
//   - SysV hash (.hash): moves the symbol to the new bucket chain
//   - .dynsym and .symtab (so file-based symbol scans also stop matching)
//   - stripped libraries that have no .symtab
//   - libraries with no section headers (as long as PT_DYNAMIC is intact)
//
// Default target symbol is DuckDetector's libstagefright signature:
//   _ZN7android15ANetworkSession10threadLoopEv
//
// Built as the rename_symbol_arm / rename_symbol_arm64 executable targets in
// modules/zygisk/main/cpp/CMakeLists.txt for arm64-v8a and armeabi-v7a.

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/xattr.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace {

constexpr const char *kDefaultSymbol = "_ZN7android15ANetworkSession10threadLoopEv";

struct Rng {
    uint64_t state;
    explicit Rng(uint64_t seed) : state(seed ? seed : 0x9e3779b97f4a7c15ULL) {}
    uint64_t next() {
        uint64_t x = state;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        state = x;
        return x * 0x2545F4914F6CDD1DULL;
    }
};

struct Section {
    uint32_t name = 0;
    uint32_t type = 0;
    uint64_t flags = 0;
    uint64_t addr = 0;
    uint64_t offset = 0;
    uint64_t size = 0;
    uint32_t link = 0;
    uint32_t info = 0;
    uint64_t align = 0;
    uint64_t entsize = 0;
};

struct Segment {
    uint64_t offset = 0;
    uint64_t vaddr = 0;
    uint64_t filesz = 0;
    uint64_t memsz = 0;
};

struct ElfImage {
    std::vector<uint8_t> data;
    bool is64 = false;
    size_t sym_size = 0;
    size_t shdr_size = 0;
    size_t phdr_size = 0;
    size_t word_size = 0;

    // Section headers (may be absent).
    std::vector<Section> sections;
    bool has_sections = false;

    // Program headers / PT_LOAD.
    std::vector<Segment> loads;
    bool has_dynamic = false;
    size_t dynamic_off = 0;
    size_t dynamic_size = 0;

    // Dynamic table resolved file locations.
    bool has_dynsym = false;
    size_t dynsym_off = 0;
    size_t dynsym_count = 0;
    size_t dynsym_entsize = 0;
    bool has_dynstr = false;
    size_t dynstr_off = 0;
    size_t dynstr_size = 0;

    bool has_gnu_hash = false;
    size_t gnu_hash_off = 0;
    uint32_t gnu_nbuckets = 0;
    uint32_t gnu_symoffset = 0;
    uint32_t gnu_bloom_size = 0;
    uint32_t gnu_bloom_shift = 0;
    size_t gnu_bloom_off = 0;
    size_t gnu_buckets_off = 0;
    size_t gnu_chain_off = 0;

    bool has_sysv_hash = false;
    size_t sysv_hash_off = 0;
    uint32_t sysv_nbuckets = 0;
    uint32_t sysv_nchain = 0;
    size_t sysv_buckets_off = 0;
    size_t sysv_chains_off = 0;

    explicit ElfImage(std::vector<uint8_t> bytes) : data(std::move(bytes)) {
        parse();
    }

    bool in_range(size_t off, size_t len) const {
        return off <= data.size() && len <= data.size() - off;
    }

    uint16_t u16(size_t off) const {
        if (!in_range(off, 2)) throw std::runtime_error("ELF truncated (u16)");
        return static_cast<uint16_t>(data[off]) |
               (static_cast<uint16_t>(data[off + 1]) << 8);
    }

    uint32_t u32(size_t off) const {
        if (!in_range(off, 4)) throw std::runtime_error("ELF truncated (u32)");
        return static_cast<uint32_t>(data[off]) |
               (static_cast<uint32_t>(data[off + 1]) << 8) |
               (static_cast<uint32_t>(data[off + 2]) << 16) |
               (static_cast<uint32_t>(data[off + 3]) << 24);
    }

    uint64_t u64(size_t off) const {
        uint64_t lo = u32(off);
        uint64_t hi = u32(off + 4);
        return lo | (hi << 32);
    }

    void w32(size_t off, uint32_t v) {
        if (!in_range(off, 4)) throw std::runtime_error("ELF truncated (w32)");
        data[off] = static_cast<uint8_t>(v & 0xff);
        data[off + 1] = static_cast<uint8_t>((v >> 8) & 0xff);
        data[off + 2] = static_cast<uint8_t>((v >> 16) & 0xff);
        data[off + 3] = static_cast<uint8_t>((v >> 24) & 0xff);
    }

    void w64(size_t off, uint64_t v) {
        w32(off, static_cast<uint32_t>(v & 0xffffffffULL));
        w32(off + 4, static_cast<uint32_t>(v >> 32));
    }

    uint64_t read_word(size_t off) const {
        return is64 ? u64(off) : static_cast<uint64_t>(u32(off));
    }

    void write_word(size_t off, uint64_t v) {
        if (is64) {
            w64(off, v);
        } else {
            w32(off, static_cast<uint32_t>(v));
        }
    }

    uint64_t vaddr_to_offset(uint64_t va, size_t len = 1) const {
        for (const auto &seg : loads) {
            if (va >= seg.vaddr && len <= seg.filesz &&
                (va - seg.vaddr) <= seg.filesz - len) {
                uint64_t off = seg.offset + (va - seg.vaddr);
                if (off <= data.size() && len <= data.size() - static_cast<size_t>(off)) {
                    return off;
                }
            }
        }
        return static_cast<uint64_t>(-1);
    }

    void parse() {
        if (data.size() < 16 || data[0] != 0x7f || data[1] != 'E' ||
            data[2] != 'L' || data[3] != 'F') {
            throw std::runtime_error("not an ELF file");
        }
        if (data[4] != 1 && data[4] != 2) {
            throw std::runtime_error("unsupported ELF class");
        }
        if (data[5] != 1) {
            throw std::runtime_error("only little-endian ELF is supported");
        }
        is64 = (data[4] == 2);
        sym_size = is64 ? 24 : 16;
        shdr_size = is64 ? 64 : 40;
        phdr_size = is64 ? 56 : 32;
        word_size = is64 ? 8 : 4;

        if (data.size() < (is64 ? 64u : 52u)) {
            throw std::runtime_error("ELF header truncated");
        }

        uint64_t phoff = is64 ? u64(0x20) : u32(0x1c);
        uint16_t phentsize = u16(is64 ? 0x36 : 0x2a);
        uint16_t phnum = u16(is64 ? 0x38 : 0x2c);
        uint64_t shoff = is64 ? u64(0x28) : u32(0x20);
        uint16_t shentsize = u16(is64 ? 0x3a : 0x2e);
        uint16_t shnum = u16(is64 ? 0x3c : 0x30);

        // Program headers.
        if (phnum > 0) {
            if (phentsize < phdr_size) throw std::runtime_error("bad e_phentsize");
            if (phoff > data.size() ||
                static_cast<uint64_t>(phnum) > (data.size() - phoff) / phentsize) {
                throw std::runtime_error("program headers out of bounds");
            }
            for (uint16_t i = 0; i < phnum; ++i) {
                size_t p = static_cast<size_t>(phoff + static_cast<uint64_t>(i) * phentsize);
                uint32_t type = u32(p);
                if (is64) {
                    uint64_t offset = u64(p + 8);
                    uint64_t vaddr = u64(p + 16);
                    uint64_t filesz = u64(p + 32);
                    uint64_t memsz = u64(p + 40);
                    if (type == 1) loads.push_back({offset, vaddr, filesz, memsz});
                    if (type == 2) {
                        has_dynamic = true;
                        dynamic_off = static_cast<size_t>(offset);
                        dynamic_size = static_cast<size_t>(filesz);
                    }
                } else {
                    uint64_t offset = u32(p + 4);
                    uint64_t vaddr = u32(p + 8);
                    uint64_t filesz = u32(p + 16);
                    uint64_t memsz = u32(p + 20);
                    if (type == 1) loads.push_back({offset, vaddr, filesz, memsz});
                    if (type == 2) {
                        has_dynamic = true;
                        dynamic_off = static_cast<size_t>(offset);
                        dynamic_size = static_cast<size_t>(filesz);
                    }
                }
            }
        }

        // Section headers.
        if (shoff != 0 && shnum != 0) {
            if (shentsize < shdr_size) throw std::runtime_error("bad e_shentsize");
            if (shoff > data.size() ||
                static_cast<uint64_t>(shnum) > (data.size() - shoff) / shentsize) {
                throw std::runtime_error("section headers out of bounds");
            }
            sections.resize(shnum);
            for (uint16_t i = 0; i < shnum; ++i) {
                size_t p = static_cast<size_t>(shoff + static_cast<uint64_t>(i) * shentsize);
                Section s;
                s.name = u32(p + 0);
                s.type = u32(p + 4);
                if (is64) {
                    s.flags = u64(p + 8);
                    s.addr = u64(p + 16);
                    s.offset = u64(p + 24);
                    s.size = u64(p + 32);
                    s.link = u32(p + 40);
                    s.info = u32(p + 44);
                    s.align = u64(p + 48);
                    s.entsize = u64(p + 56);
                } else {
                    s.flags = u32(p + 8);
                    s.addr = u32(p + 12);
                    s.offset = u32(p + 16);
                    s.size = u32(p + 20);
                    s.link = u32(p + 24);
                    s.info = u32(p + 28);
                    s.align = u32(p + 32);
                    s.entsize = u32(p + 36);
                }
                sections[i] = s;
            }
            has_sections = true;
        }

        // Dynamic section.
        uint64_t dt_hash = 0, dt_strtab = 0, dt_symtab = 0, dt_strsz = 0;
        uint64_t dt_syment = 0, dt_gnu_hash = 0;
        if (has_dynamic && dynamic_off <= data.size() &&
            dynamic_size <= data.size() - dynamic_off) {
            const size_t ent = is64 ? 16 : 8;
            for (size_t p = dynamic_off; p + ent <= dynamic_off + dynamic_size; p += ent) {
                uint64_t tag = is64 ? u64(p) : u32(p);
                uint64_t val = is64 ? u64(p + 8) : u32(p + 4);
                if (tag == 0) break;
                switch (tag) {
                    case 4: dt_hash = val; break;       // DT_HASH
                    case 5: dt_strtab = val; break;     // DT_STRTAB
                    case 6: dt_symtab = val; break;     // DT_SYMTAB
                    case 10: dt_strsz = val; break;     // DT_STRSZ
                    case 11: dt_syment = val; break;    // DT_SYMENT
                    case 0x6ffffef5ULL: dt_gnu_hash = val; break; // DT_GNU_HASH
                    default: break;
                }
            }
        }

        // Locate dynsym / dynstr from dynamic tags or section headers.
        size_t dynsym_sec = static_cast<size_t>(-1);
        size_t dynstr_sec = static_cast<size_t>(-1);
        for (size_t i = 0; i < sections.size(); ++i) {
            if (sections[i].type == 11 && dynsym_sec == static_cast<size_t>(-1)) {
                dynsym_sec = i;
            }
            if (sections[i].type == 3 && dynstr_sec == static_cast<size_t>(-1)) {
                dynstr_sec = i;
            }
        }
        if (dynsym_sec != static_cast<size_t>(-1) && sections[dynsym_sec].link < sections.size()) {
            dynstr_sec = sections[dynsym_sec].link;
        }

        if (dt_symtab != 0) {
            uint64_t off = vaddr_to_offset(dt_symtab);
            if (off == static_cast<uint64_t>(-1)) throw std::runtime_error("DT_SYMTAB not in PT_LOAD");
            has_dynsym = true;
            dynsym_off = static_cast<size_t>(off);
        } else if (dynsym_sec != static_cast<size_t>(-1)) {
            has_dynsym = true;
            dynsym_off = static_cast<size_t>(sections[dynsym_sec].offset);
        }

        if (dt_strtab != 0) {
            uint64_t off = vaddr_to_offset(dt_strtab);
            if (off == static_cast<uint64_t>(-1)) throw std::runtime_error("DT_STRTAB not in PT_LOAD");
            has_dynstr = true;
            dynstr_off = static_cast<size_t>(off);
            if (dt_strsz != 0) dynstr_size = static_cast<size_t>(dt_strsz);
            else if (dynstr_sec != static_cast<size_t>(-1)) dynstr_size = static_cast<size_t>(sections[dynstr_sec].size);
        } else if (dynstr_sec != static_cast<size_t>(-1)) {
            has_dynstr = true;
            dynstr_off = static_cast<size_t>(sections[dynstr_sec].offset);
            dynstr_size = static_cast<size_t>(sections[dynstr_sec].size);
        }

        if (has_dynsym) {
            if (dt_syment != 0) dynsym_entsize = static_cast<size_t>(dt_syment);
            else if (dynsym_sec != static_cast<size_t>(-1)) dynsym_entsize = static_cast<size_t>(sections[dynsym_sec].entsize);
            else dynsym_entsize = sym_size;
            if (dynsym_entsize != sym_size) throw std::runtime_error("unexpected ELF symbol entry size");
        }
        if (has_dynstr) {
            if (dynstr_off > data.size() || dynstr_size > data.size() - dynstr_off) {
                throw std::runtime_error("dynamic string table out of bounds");
            }
        }

        // Hash tables.
        if (dt_gnu_hash != 0) {
            uint64_t off = vaddr_to_offset(dt_gnu_hash, 16);
            if (off == static_cast<uint64_t>(-1)) throw std::runtime_error("DT_GNU_HASH not in PT_LOAD");
            has_gnu_hash = true;
            gnu_hash_off = static_cast<size_t>(off);
        } else {
            for (const auto &s : sections) {
                if (s.type == 0x6ffffff6u && s.size >= 16) { // SHT_GNU_HASH
                    has_gnu_hash = true;
                    gnu_hash_off = static_cast<size_t>(s.offset);
                    break;
                }
            }
        }
        if (dt_hash != 0) {
            uint64_t off = vaddr_to_offset(dt_hash, 8);
            if (off == static_cast<uint64_t>(-1)) throw std::runtime_error("DT_HASH not in PT_LOAD");
            has_sysv_hash = true;
            sysv_hash_off = static_cast<size_t>(off);
        } else {
            for (const auto &s : sections) {
                if (s.type == 5 && s.size >= 8) { // SHT_HASH
                    has_sysv_hash = true;
                    sysv_hash_off = static_cast<size_t>(s.offset);
                    break;
                }
            }
        }

        if (has_sysv_hash) {
            if (!in_range(sysv_hash_off, 8)) throw std::runtime_error("SYSV hash header out of bounds");
            sysv_nbuckets = u32(sysv_hash_off);
            sysv_nchain = u32(sysv_hash_off + 4);
            if (sysv_nbuckets == 0 || sysv_nchain == 0) {
                has_sysv_hash = false;
            } else {
                uint64_t need = 8ULL + static_cast<uint64_t>(sysv_nbuckets) * 4ULL +
                                static_cast<uint64_t>(sysv_nchain) * 4ULL;
                if (need > data.size() - sysv_hash_off) {
                    throw std::runtime_error("SYSV hash table out of bounds");
                }
                sysv_buckets_off = sysv_hash_off + 8;
                sysv_chains_off = sysv_buckets_off + static_cast<size_t>(sysv_nbuckets) * 4;
            }
        }

        if (has_gnu_hash) {
            if (!in_range(gnu_hash_off, 16)) throw std::runtime_error("GNU hash header out of bounds");
            gnu_nbuckets = u32(gnu_hash_off);
            gnu_symoffset = u32(gnu_hash_off + 4);
            gnu_bloom_size = u32(gnu_hash_off + 8);
            gnu_bloom_shift = u32(gnu_hash_off + 12);
            if (gnu_nbuckets == 0 || gnu_bloom_size == 0 || word_size == 0) {
                throw std::runtime_error("invalid GNU hash header");
            }
            uint64_t bloom_bytes = static_cast<uint64_t>(gnu_bloom_size) * word_size;
            uint64_t buckets_bytes = static_cast<uint64_t>(gnu_nbuckets) * 4;
            uint64_t off = gnu_hash_off + 16;
            if (bloom_bytes > data.size() - off) throw std::runtime_error("GNU hash bloom out of bounds");
            gnu_bloom_off = static_cast<size_t>(off);
            off += bloom_bytes;
            if (buckets_bytes > data.size() - off) throw std::runtime_error("GNU hash buckets out of bounds");
            gnu_buckets_off = static_cast<size_t>(off);
            off += buckets_bytes;
            gnu_chain_off = static_cast<size_t>(off);
        }

        // Determine dynsym count.
        bool count_set = false;
        if (has_dynsym && dynsym_sec != static_cast<size_t>(-1)) {
            const Section &s = sections[dynsym_sec];
            if (s.entsize == sym_size && s.size % sym_size == 0 && s.size > 0) {
                dynsym_count = static_cast<size_t>(s.size / sym_size);
                count_set = true;
            }
        }
        if (!count_set && has_sysv_hash) {
            dynsym_count = sysv_nchain;
            count_set = true;
        }
        if (!count_set && has_gnu_hash) {
            // Derive dynsym count from GNU hash bucket chains.
            uint64_t max_index =
                gnu_symoffset > 0 ? static_cast<uint64_t>(gnu_symoffset - 1) : 0;
            size_t max_chain_entries = 0;
            if (gnu_chain_off <= data.size()) max_chain_entries = (data.size() - gnu_chain_off) / 4;
            for (uint32_t b = 0; b < gnu_nbuckets; ++b) {
                uint32_t n = u32(gnu_buckets_off + static_cast<size_t>(b) * 4);
                if (n < gnu_symoffset) continue;
                size_t steps = 0;
                while (n >= gnu_symoffset &&
                       static_cast<uint64_t>(n - gnu_symoffset) < max_chain_entries &&
                       steps <= max_chain_entries) {
                    if (n > max_index) max_index = n;
                    uint32_t ch = u32(gnu_chain_off + static_cast<size_t>(n - gnu_symoffset) * 4);
                    if (ch & 1u) break;
                    ++n;
                    ++steps;
                }
            }
            dynsym_count = static_cast<size_t>(max_index + 1);
            count_set = true;
        }
        if (has_dynsym) {
            if (!count_set || dynsym_count == 0) {
                throw std::runtime_error("unable to determine dynamic symbol count");
            }
            if (dynsym_off > data.size() ||
                dynsym_count > (data.size() - dynsym_off) / sym_size) {
                throw std::runtime_error("dynamic symbol table out of bounds");
            }
            if (has_gnu_hash && dynsym_count > gnu_symoffset) {
                size_t chain_entries = dynsym_count - gnu_symoffset;
                if (chain_entries > (data.size() - gnu_chain_off) / 4) {
                    throw std::runtime_error("GNU hash chain out of bounds");
                }
            }
        }
    }

    bool symbol_name_at(size_t str_off, size_t str_size, uint32_t name_off,
                        const std::string &target) const {
        if (name_off >= str_size) return false;
        uint64_t abs = static_cast<uint64_t>(str_off) + name_off;
        if (abs >= data.size()) return false;
        size_t avail = data.size() - static_cast<size_t>(abs);
        if (avail > str_size - name_off) avail = str_size - name_off;
        const void *nul = std::memchr(data.data() + abs, 0, avail);
        if (!nul) return false;
        size_t len = static_cast<const uint8_t *>(nul) - (data.data() + abs);
        return len == target.size() && std::memcmp(data.data() + abs, target.data(), len) == 0;
    }

    bool cstr_exists(size_t str_off, size_t str_size, const std::string &s) const {
        if (s.empty() || str_off > data.size() || str_size > data.size() - str_off) return false;
        const uint8_t *base = data.data() + str_off;
        size_t pos = 0;
        while (pos < str_size) {
            const void *hit = std::memchr(base + pos, s[0], str_size - pos);
            if (!hit) return false;
            size_t at = static_cast<const uint8_t *>(hit) - base;
            if (at + s.size() + 1 <= str_size &&
                std::memcmp(base + at, s.data(), s.size()) == 0 &&
                base[at + s.size()] == 0 &&
                (at == 0 || base[at - 1] == 0)) {
                return true;
            }
            pos = at + 1;
        }
        return false;
    }
};

uint32_t gnu_hash(const std::string &s) {
    uint32_t h = 5381;
    for (unsigned char c : s) h = h * 33u + c;
    return h;
}

uint32_t elf_hash(const std::string &s) {
    uint32_t h = 0;
    for (unsigned char c : s) {
        h = (h << 4) + c;
        uint32_t g = h & 0xf0000000u;
        if (g) h ^= g >> 24;
        h &= ~g;
    }
    return h;
}

uint64_t make_seed(const std::string &symbol) {
    uint64_t seed = 0x9e3779b97f4a7c15ULL ^ static_cast<uint64_t>(gnu_hash(symbol)) ^
                    (static_cast<uint64_t>(symbol.size()) << 32);

    const int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        uint64_t entropy = 0;
        uint8_t *out = reinterpret_cast<uint8_t *>(&entropy);
        size_t done = 0;
        while (done < sizeof(entropy)) {
            const ssize_t n = read(fd, out + done, sizeof(entropy) - done);
            if (n < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (n == 0) break;
            done += static_cast<size_t>(n);
        }
        close(fd);
        if (done == sizeof(entropy)) seed ^= entropy;
    }

    struct timespec now {};
    if (clock_gettime(CLOCK_REALTIME, &now) == 0) {
        seed ^= static_cast<uint64_t>(now.tv_sec);
        seed ^= static_cast<uint64_t>(now.tv_nsec) << 20;
    }
    seed ^= static_cast<uint64_t>(getpid());
    return seed;
}

std::string make_random_name(Rng &rng, size_t len) {
    static const char alphabet[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    std::string out(len, 'A');
    for (size_t i = 0; i < len; ++i) {
        out[i] = alphabet[rng.next() % (sizeof(alphabet) - 1)];
    }
    return out;
}

// Read an ELF symbol's name offset, section index, and value.
void read_dynsym_entry(const ElfImage &elf, size_t entry_off, uint32_t &st_name,
                       uint16_t &st_shndx, uint64_t &st_value) {
    st_name = elf.u32(entry_off);
    if (elf.is64) {
        st_shndx = elf.u16(entry_off + 6);
        st_value = elf.u64(entry_off + 8);
    } else {
        st_value = elf.u32(entry_off + 4);
        st_shndx = elf.u16(entry_off + 14);
    }
}

void update_gnu_hash_for_symbol(ElfImage &elf, uint32_t sym_index,
                                const std::string &old_name, uint32_t old_hash,
                                const std::string &new_name, uint32_t new_hash) {
    uint32_t old_bucket = old_hash % elf.gnu_nbuckets;
    uint32_t new_bucket = new_hash % elf.gnu_nbuckets;
    if (old_bucket != new_bucket) {
        throw std::runtime_error("internal error: GNU hash bucket mismatch");
    }
    if (sym_index < elf.gnu_symoffset) {
        // Symbol is below the GNU hash range: it is not discoverable via GNU hash.
        return;
    }
    size_t chain_index = static_cast<size_t>(sym_index - elf.gnu_symoffset);
    if (chain_index >= (elf.data.size() - elf.gnu_chain_off) / 4) {
        throw std::runtime_error("GNU hash chain index out of bounds");
    }
    size_t chain_pos = elf.gnu_chain_off + chain_index * 4;
    uint32_t old_chain = elf.u32(chain_pos);
    if ((old_chain & ~1u) != (old_hash & ~1u)) {
        throw std::runtime_error("GNU hash chain entry does not match the symbol name");
    }

    // Validate bloom filter formula with the old hash.
    uint32_t bits = static_cast<uint32_t>(elf.word_size * 8);
    auto bloom_parts = [&](uint32_t h, uint32_t &wi, uint64_t &mask) {
        wi = static_cast<uint32_t>((static_cast<uint64_t>(h) / bits) % elf.gnu_bloom_size);
        uint32_t b1 = h % bits;
        uint32_t b2 = (h >> elf.gnu_bloom_shift) % bits;
        mask = (uint64_t{1} << b1) | (uint64_t{1} << b2);
    };
    uint32_t old_wi = 0, new_wi = 0;
    uint64_t old_mask = 0, new_mask = 0;
    bloom_parts(old_hash, old_wi, old_mask);
    bloom_parts(new_hash, new_wi, new_mask);
    size_t old_bloom_pos = elf.gnu_bloom_off + static_cast<size_t>(old_wi) * elf.word_size;
    if (!elf.in_range(old_bloom_pos, elf.word_size)) {
        throw std::runtime_error("GNU hash bloom entry out of bounds");
    }
    uint64_t old_word = elf.read_word(old_bloom_pos);
    if ((old_word & old_mask) != old_mask) {
        throw std::runtime_error("GNU hash bloom filter does not match the old symbol");
    }

    // Update chain entry: new hash, preserving the end-of-chain bit.
    uint32_t new_chain = (new_hash & ~1u) | (old_chain & 1u);
    elf.w32(chain_pos, new_chain);

    // OR the new name's bloom bits into the bloom word.
    size_t new_bloom_pos = elf.gnu_bloom_off + static_cast<size_t>(new_wi) * elf.word_size;
    if (!elf.in_range(new_bloom_pos, elf.word_size)) {
        throw std::runtime_error("GNU hash bloom entry out of bounds");
    }
    uint64_t new_word = elf.read_word(new_bloom_pos);
    new_word |= new_mask;
    elf.write_word(new_bloom_pos, new_word);
    (void)old_name;
    (void)new_name;
}

void update_sysv_hash_for_symbol(ElfImage &elf, uint32_t sym_index,
                                 const std::string &old_name, const std::string &new_name) {
    if (!elf.has_sysv_hash) return;
    if (sym_index >= elf.sysv_nchain) {
        throw std::runtime_error("symbol index outside SYSV hash chain table");
    }
    uint32_t old_bucket = elf_hash(old_name) % elf.sysv_nbuckets;
    size_t bucket_pos = elf.sysv_buckets_off + static_cast<size_t>(old_bucket) * 4;
    uint32_t head = elf.u32(bucket_pos);
    uint32_t own_next = elf.u32(elf.sysv_chains_off + static_cast<size_t>(sym_index) * 4);
    bool removed = false;
    if (head == sym_index) {
        elf.w32(bucket_pos, own_next);
        removed = true;
    } else if (head != 0) {
        uint32_t prev = head;
        for (uint32_t guard = 0; guard <= elf.sysv_nchain; ++guard) {
            if (prev == 0 || prev >= elf.sysv_nchain) break;
            uint32_t next = elf.u32(elf.sysv_chains_off + static_cast<size_t>(prev) * 4);
            if (next == sym_index) {
                elf.w32(elf.sysv_chains_off + static_cast<size_t>(prev) * 4, own_next);
                removed = true;
                break;
            }
            prev = next;
        }
    }
    if (!removed) {
        if (elf.has_gnu_hash) return; // GNU hash is the primary lookup table.
        throw std::runtime_error("symbol not found in SYSV hash chain");
    }
    uint32_t new_bucket = elf_hash(new_name) % elf.sysv_nbuckets;
    size_t new_bucket_pos = elf.sysv_buckets_off + static_cast<size_t>(new_bucket) * 4;
    uint32_t new_head = elf.u32(new_bucket_pos);
    elf.w32(elf.sysv_chains_off + static_cast<size_t>(sym_index) * 4, new_head);
    elf.w32(new_bucket_pos, sym_index);
}

struct PatchStats {
    size_t dynsym_patched = 0;
    size_t symtab_patched = 0;
    size_t dynsym_section_patched = 0;
    std::vector<std::string> renamed;
};

std::string pick_new_name(ElfImage &elf, Rng &rng, const std::string &old_name,
                          uint32_t old_gnu_hash) {
    bool need_gnu_bucket = elf.has_gnu_hash;
    uint32_t gnu_bucket = need_gnu_bucket ? (old_gnu_hash % elf.gnu_nbuckets) : 0;
    const uint64_t max_tries = 50000000ULL;
    for (uint64_t tries = 0; tries < max_tries; ++tries) {
        std::string cand = make_random_name(rng, old_name.size());
        if (cand == old_name) continue;
        if (need_gnu_bucket) {
            uint32_t h = gnu_hash(cand);
            if (h % elf.gnu_nbuckets != gnu_bucket) continue;
            if ((h & ~1u) == (old_gnu_hash & ~1u)) continue;
        }
        if (elf.has_dynstr && elf.cstr_exists(elf.dynstr_off, elf.dynstr_size, cand)) {
            continue;
        }
        return cand;
    }
    throw std::runtime_error("failed to generate a suitable replacement symbol name");
}

void patch_dynsym(ElfImage &elf, const std::string &target, Rng &rng, PatchStats &stats,
                  std::unordered_map<uint32_t, std::string> &renamed_by_index) {
    if (!elf.has_dynsym || !elf.has_dynstr) return;
    if (!elf.has_gnu_hash && !elf.has_sysv_hash) {
        // If a symbol is defined and potentially referenced by relocations,
        // renaming without updating a hash table would break symbol resolution.
        // Still allow a pure rename only if there is nothing to resolve? Safer
        // to refuse so we never produce a broken library.
        // Check first whether there is any matching symbol; if not, no-op.
        bool any = false;
        for (size_t i = 0; i < elf.dynsym_count; ++i) {
            uint32_t st_name; uint16_t st_shndx; uint64_t st_value;
            read_dynsym_entry(elf, elf.dynsym_off + i * elf.sym_size, st_name, st_shndx, st_value);
            if (st_shndx != 0 && st_value != 0 &&
                elf.symbol_name_at(elf.dynstr_off, elf.dynstr_size, st_name, target)) {
                any = true;
                break;
            }
        }
        if (any) throw std::runtime_error("no GNU or SYSV hash table found; refusing unsafe rename");
        return;
    }

    uint32_t old_gnu_hash = elf.has_gnu_hash ? gnu_hash(target) : 0;
    for (size_t i = 0; i < elf.dynsym_count; ++i) {
        size_t entry_off = elf.dynsym_off + i * elf.sym_size;
        uint32_t st_name; uint16_t st_shndx; uint64_t st_value;
        read_dynsym_entry(elf, entry_off, st_name, st_shndx, st_value);
        if (st_shndx == 0 || st_value == 0) continue; // detector ignores undefined/zero symbols
        if (!elf.symbol_name_at(elf.dynstr_off, elf.dynstr_size, st_name, target)) continue;

        std::string new_name = pick_new_name(elf, rng, target, old_gnu_hash);
        uint32_t new_gnu_hash = elf.has_gnu_hash ? gnu_hash(new_name) : 0;

        // Update hash tables before writing the name bytes.
        if (elf.has_gnu_hash) {
            update_gnu_hash_for_symbol(elf, static_cast<uint32_t>(i), target, old_gnu_hash,
                                       new_name, new_gnu_hash);
        }
        if (elf.has_sysv_hash) {
            update_sysv_hash_for_symbol(elf, static_cast<uint32_t>(i), target, new_name);
        }

        size_t name_pos = elf.dynstr_off + st_name;
        if (!elf.in_range(name_pos, target.size()) ||
            std::memcmp(elf.data.data() + name_pos, target.data(), target.size()) != 0) {
            throw std::runtime_error("dynamic symbol name changed unexpectedly");
        }
        std::memcpy(elf.data.data() + name_pos, new_name.data(), new_name.size());
        renamed_by_index[static_cast<uint32_t>(i)] = new_name;
        stats.renamed.push_back(target + " -> " + new_name);
        stats.dynsym_patched++;
    }
}

void patch_section_symbol_tables(ElfImage &elf, const std::string &target, Rng &rng,
                                 PatchStats &stats,
                                 const std::unordered_map<uint32_t, std::string> &renamed_by_index) {
    if (!elf.has_sections) return;
    std::string fallback_name;
    for (size_t si = 0; si < elf.sections.size(); ++si) {
        const Section &sec = elf.sections[si];
        if (sec.type != 2 && sec.type != 11) continue; // SHT_SYMTAB / SHT_DYNSYM
        if (sec.entsize != elf.sym_size || sec.size == 0 || sec.size % elf.sym_size != 0) continue;
        if (sec.offset > elf.data.size() || sec.size > elf.data.size() - sec.offset) continue;
        if (sec.link >= elf.sections.size()) continue;
        const Section &strsec = elf.sections[sec.link];
        if (strsec.offset > elf.data.size() || strsec.size > elf.data.size() - strsec.offset) continue;
        size_t count = static_cast<size_t>(sec.size / elf.sym_size);
        for (size_t i = 0; i < count; ++i) {
            size_t entry_off = static_cast<size_t>(sec.offset) + i * elf.sym_size;
            uint32_t st_name; uint16_t st_shndx; uint64_t st_value;
            read_dynsym_entry(elf, entry_off, st_name, st_shndx, st_value);
            if (st_shndx == 0 || st_value == 0) continue;
            if (!elf.symbol_name_at(static_cast<size_t>(strsec.offset),
                                    static_cast<size_t>(strsec.size), st_name, target)) {
                continue;
            }
            std::string rep;
            auto it = renamed_by_index.find(static_cast<uint32_t>(i));
            if (sec.type == 11 && it != renamed_by_index.end() && it->second.size() == target.size()) {
                rep = it->second;
            } else {
                if (fallback_name.empty()) {
                    fallback_name = make_random_name(rng, target.size());
                    while (fallback_name == target) fallback_name = make_random_name(rng, target.size());
                }
                rep = fallback_name;
            }
            size_t pos = static_cast<size_t>(strsec.offset) + st_name;
            if (!elf.in_range(pos, rep.size()) ||
                std::memcmp(elf.data.data() + pos, target.data(), target.size()) != 0) {
                continue;
            }
            std::memcpy(elf.data.data() + pos, rep.data(), rep.size());
            if (sec.type == 2) stats.symtab_patched++;
            else stats.dynsym_section_patched++;
        }
    }
}

void ensure_parent_dirs(const std::string &path) {
    size_t slash = path.find_last_of('/');
    if (slash == std::string::npos || slash == 0) return;
    std::string dir = path.substr(0, slash);
    for (size_t i = 1; i <= dir.size(); ++i) {
        if (i == dir.size() || dir[i] == '/') {
            std::string part = dir.substr(0, i);
            if (part.empty()) continue;
            if (mkdir(part.c_str(), 0755) != 0 && errno != EEXIST) {
                throw std::runtime_error("mkdir failed for " + part + ": " + std::strerror(errno));
            }
        }
    }
}

std::vector<uint8_t> read_file(const std::string &path, struct stat &st_out) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) throw std::runtime_error("open " + path + " failed: " + std::strerror(errno));
    std::memset(&st_out, 0, sizeof(st_out));
    if (fstat(fd, &st_out) != 0) {
        int e = errno;
        close(fd);
        throw std::runtime_error("fstat " + path + " failed: " + std::strerror(e));
    }
    if (st_out.st_size <= 0) {
        close(fd);
        throw std::runtime_error("empty input file: " + path);
    }
    std::vector<uint8_t> data(static_cast<size_t>(st_out.st_size));
    size_t done = 0;
    while (done < data.size()) {
        ssize_t n = read(fd, data.data() + done, data.size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            close(fd);
            throw std::runtime_error("read " + path + " failed: " + std::strerror(e));
        }
        if (n == 0) break;
        done += static_cast<size_t>(n);
    }
    close(fd);
    if (done != data.size()) {
        data.resize(done);
        if (data.empty()) throw std::runtime_error("short read: " + path);
    }
    return data;
}

size_t copy_xattrs(const std::string &src, const std::string &dst) {
    ssize_t list_len = listxattr(src.c_str(), nullptr, 0);
    if (list_len <= 0) return 0;
    std::vector<char> names(static_cast<size_t>(list_len));
    ssize_t got = listxattr(src.c_str(), names.data(), names.size());
    if (got <= 0) return 0;
    size_t copied = 0;
    size_t pos = 0;
    while (pos < static_cast<size_t>(got)) {
        const char *name = names.data() + pos;
        size_t name_len = std::strlen(name);
        if (name_len == 0) {
            ++pos;
            continue;
        }
        pos += name_len + 1;
        ssize_t val_len = getxattr(src.c_str(), name, nullptr, 0);
        if (val_len < 0) continue;
        std::vector<char> value(static_cast<size_t>(val_len));
        if (val_len > 0) {
            ssize_t r = getxattr(src.c_str(), name, value.data(), value.size());
            if (r != val_len) continue;
        }
        if (setxattr(dst.c_str(), name, val_len > 0 ? value.data() : nullptr,
                     static_cast<size_t>(val_len), 0) == 0) {
            ++copied;
        }
        // Best-effort: filesystem / SELinux policy may reject some xattrs.
    }
    return copied;
}

void write_file_atomic(const std::string &path, const std::vector<uint8_t> &data,
                       const std::string &input_path, const struct stat &in_st,
                       size_t *xattr_count_out = nullptr) {
    ensure_parent_dirs(path);
    mode_t mode = static_cast<mode_t>(in_st.st_mode & 07777);
    if (mode == 0) mode = 0644;
    std::string tmp = path + ".tmp." + std::to_string(static_cast<long long>(getpid()));
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0) throw std::runtime_error("create " + tmp + " failed: " + std::strerror(errno));
    size_t done = 0;
    while (done < data.size()) {
        ssize_t n = write(fd, data.data() + done, data.size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            close(fd);
            unlink(tmp.c_str());
            throw std::runtime_error("write " + tmp + " failed: " + std::strerror(e));
        }
        done += static_cast<size_t>(n);
    }

    // Ownership: may fail with EPERM when not running as root; keep going.
    if (fchown(fd, in_st.st_uid, in_st.st_gid) != 0) {
        // best effort
    }
    // Apply mode after chown because chown can clear setuid/setgid bits.
    if (fchmod(fd, mode) != 0) {
        int e = errno;
        close(fd);
        unlink(tmp.c_str());
        throw std::runtime_error("chmod " + tmp + " failed: " + std::strerror(e));
    }

    // Copy extended attributes (including SELinux context where permitted).
    size_t xattrs = copy_xattrs(input_path, tmp);

    // Preserve atime/mtime from input (ctime cannot be set by user space).
    struct timespec times[2];
#if defined(__APPLE__)
    times[0] = in_st.st_atimespec;
    times[1] = in_st.st_mtimespec;
#else
    times[0] = in_st.st_atim;
    times[1] = in_st.st_mtim;
#endif
    if (futimens(fd, times) != 0) {
        // best effort
    }
    if (xattr_count_out) *xattr_count_out = xattrs;

    if (close(fd) != 0) {
        int e = errno;
        unlink(tmp.c_str());
        throw std::runtime_error("close " + tmp + " failed: " + std::strerror(e));
    }
    if (rename(tmp.c_str(), path.c_str()) != 0) {
        int e = errno;
        unlink(tmp.c_str());
        throw std::runtime_error("rename to " + path + " failed: " + std::strerror(e));
    }
}

void print_usage(const char *prog) {
    std::fprintf(stderr,
                 "Usage: %s <input.so> -o <output.so> [options]\n"
                 "  -o, --output <file>   output ELF path (required)\n"
                 "  --symbol <name>       symbol to rename (default: %s)\n"
                 "  --skip-unchanged      do not write an output if the target is absent\n"
                 "  -q, --quiet           suppress normal output\n"
                 "  -h, --help            show this help\n",
                 prog, kDefaultSymbol);
}

} // namespace

int main(int argc, char **argv) {
    std::string input;
    std::string output;
    std::string symbol = kDefaultSymbol;
    bool quiet = false;
    bool skip_unchanged = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-o" || arg == "--output") {
            if (i + 1 >= argc) {
                print_usage(argv[0]);
                return 2;
            }
            output = argv[++i];
        } else if (arg.rfind("--output=", 0) == 0) {
            output = arg.substr(9);
        } else if (arg == "--symbol") {
            if (i + 1 >= argc) {
                print_usage(argv[0]);
                return 2;
            }
            symbol = argv[++i];
        } else if (arg.rfind("--symbol=", 0) == 0) {
            symbol = arg.substr(9);
        } else if (arg == "--skip-unchanged") {
            skip_unchanged = true;
        } else if (arg == "-q" || arg == "--quiet") {
            quiet = true;
        } else if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "rename_symbol: unknown option: %s\n", arg.c_str());
            print_usage(argv[0]);
            return 2;
        } else if (input.empty()) {
            input = arg;
        } else {
            std::fprintf(stderr, "rename_symbol: multiple input files specified\n");
            print_usage(argv[0]);
            return 2;
        }
    }
    if (input.empty() || output.empty()) {
        print_usage(argv[0]);
        return 2;
    }
    if (symbol.empty()) {
        std::fprintf(stderr, "rename_symbol: empty symbol name\n");
        return 2;
    }

    try {
        struct stat in_st{};
        std::vector<uint8_t> bytes = read_file(input, in_st);
        ElfImage elf(std::move(bytes));
        Rng rng(make_seed(symbol));

        PatchStats stats;
        std::unordered_map<uint32_t, std::string> renamed_by_index;
        patch_dynsym(elf, symbol, rng, stats, renamed_by_index);
        patch_section_symbol_tables(elf, symbol, rng, stats, renamed_by_index);
        const bool unchanged = stats.dynsym_patched == 0 && stats.symtab_patched == 0 &&
                               stats.dynsym_section_patched == 0;
        if (unchanged && skip_unchanged) {
            if (!quiet) {
                std::fprintf(stderr,
                             "rename_symbol: target symbol not found in %s; no output written\n",
                             input.c_str());
            }
            return 0;
        }

        size_t xattr_count = 0;
        write_file_atomic(output, elf.data, input, in_st, &xattr_count);

        if (!quiet) {
            if (unchanged) {
                std::fprintf(stderr,
                             "rename_symbol: target symbol not found; wrote unchanged copy to %s "
                             "(mode=%04o uid=%u gid=%u xattrs=%zu)\n",
                             output.c_str(), static_cast<unsigned>(in_st.st_mode & 07777),
                             static_cast<unsigned>(in_st.st_uid),
                             static_cast<unsigned>(in_st.st_gid), xattr_count);
            } else {
                std::fprintf(stderr,
                             "rename_symbol: wrote %s (ELF%d, dynsym=%zu, symtab=%zu, dynsym-section=%zu, "
                             "mode=%04o uid=%u gid=%u xattrs=%zu)\n",
                             output.c_str(), elf.is64 ? 64 : 32, stats.dynsym_patched,
                             stats.symtab_patched, stats.dynsym_section_patched,
                             static_cast<unsigned>(in_st.st_mode & 07777),
                             static_cast<unsigned>(in_st.st_uid),
                             static_cast<unsigned>(in_st.st_gid), xattr_count);
                if (!stats.renamed.empty()) {
                    std::fprintf(stderr, "rename_symbol: %s\n", stats.renamed.front().c_str());
                }
            }
        }
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "rename_symbol: error: %s\n", e.what());
        return 1;
    }
}
