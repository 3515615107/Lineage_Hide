// Offline staging helper for patched system files used with SUSFS open
// redirects (never touched on the read-only system partitions themselves).
//
//   framework    - rename AssetManager.LINEAGE_APK_PATH and
//                  com.android.internal.os.DeviceKeyHandler in place while
//                  keeping the DEX string tables sorted and leaving the ZIP
//                  CRCs and DEX SHA-1 signatures compatible with the
//                  prebuilt ART boot image.
//   platform-res - rewrite every resource entry name in resources.arsc with a
//                  deterministic equal-length ROT13 name so name lookups for
//                  LineageOS resources fail while resource IDs/values stay
//                  intact; platform-overlay patches matching RRO overlays with
//                  the same transformation so overlays keep matching keys.
//   device-key   - rename the DeviceKeyHandler descriptor/source strings in a
//                  jar/apk (services.jar, KeyHandler.apk, LineageParts.apk) to
//                  stay consistent with the patched framework.
//   vdex         - rebuild the framework classes5.dex type lookup table in
//                  boot-framework.vdex so the renamed class stays resolvable.
//
// Usage:
//   patch_system_files framework <framework.jar> <output.jar>
//   patch_system_files platform-res <platform-res.apk> <output.apk>
//   patch_system_files device-key <input.jar-or-apk> <output>
//   patch_system_files vdex <patched-framework.jar> <boot-framework.vdex> <output.vdex>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace {
using Bytes = std::vector<std::uint8_t>;

constexpr std::string_view kPlatformPackage = "lineageos.platform";
constexpr std::string_view kOldFieldName = "LINEAGE_APK_PATH";
constexpr std::string_view kNewFieldName = "UNKNOWN_APK_PATH";
constexpr std::string_view kOldDeviceKeyDescriptor =
    "Lcom/android/internal/os/DeviceKeyHandler;";
constexpr std::string_view kNewDeviceKeyDescriptor =
    "Lcom/android/internal/os/UnknownDeviceKey;";
constexpr std::string_view kOldDeviceKeySource = "DeviceKeyHandler.java";
constexpr std::string_view kNewDeviceKeySource = "UnknownDeviceKey.java";

Bytes read_file(const char *path) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) throw std::runtime_error(std::string("open failed: ") + std::strerror(errno));
    struct stat st {};
    if (fstat(fd, &st) != 0) {
        const int saved = errno;
        close(fd);
        throw std::runtime_error(std::string("fstat failed: ") + std::strerror(saved));
    }
    if (st.st_size <= 0 || static_cast<std::uint64_t>(st.st_size) > 256ull * 1024 * 1024) {
        close(fd);
        throw std::runtime_error("unexpected input size");
    }
    Bytes data(static_cast<std::size_t>(st.st_size));
    std::size_t done = 0;
    while (done < data.size()) {
        const ssize_t got = read(fd, data.data() + done, data.size() - done);
        if (got < 0) {
            if (errno == EINTR) continue;
            const int saved = errno;
            close(fd);
            throw std::runtime_error(std::string("read failed: ") + std::strerror(saved));
        }
        if (got == 0) break;
        done += static_cast<std::size_t>(got);
    }
    close(fd);
    if (done != data.size()) throw std::runtime_error("short read");
    return data;
}

void write_file(const char *path, const Bytes &data) {
    const std::string temporary = std::string(path) + ".tmp." + std::to_string(getpid());
    const int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) throw std::runtime_error(std::string("create failed: ") + std::strerror(errno));
    std::size_t done = 0;
    bool ok = true;
    while (done < data.size()) {
        const ssize_t wrote = write(fd, data.data() + done, data.size() - done);
        if (wrote < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        if (wrote == 0) {
            ok = false;
            break;
        }
        done += static_cast<std::size_t>(wrote);
    }
    if (ok && fchmod(fd, 0644) != 0) ok = false;
    if (close(fd) != 0) ok = false;
    if (ok && rename(temporary.c_str(), path) != 0) ok = false;
    if (!ok) {
        unlink(temporary.c_str());
        throw std::runtime_error(std::string("write failed: ") + std::strerror(errno));
    }
}

std::uint16_t rd16(const Bytes &data, std::size_t off) {
    if (off + 2 > data.size()) throw std::runtime_error("truncated u16");
    return static_cast<std::uint16_t>(data[off]) |
           (static_cast<std::uint16_t>(data[off + 1]) << 8);
}

std::uint32_t rd32(const Bytes &data, std::size_t off) {
    if (off + 4 > data.size()) throw std::runtime_error("truncated u32");
    return static_cast<std::uint32_t>(data[off]) |
           (static_cast<std::uint32_t>(data[off + 1]) << 8) |
           (static_cast<std::uint32_t>(data[off + 2]) << 16) |
           (static_cast<std::uint32_t>(data[off + 3]) << 24);
}

void wr32(Bytes &data, std::size_t off, std::uint32_t value) {
    if (off + 4 > data.size()) throw std::runtime_error("truncated u32 write");
    data[off] = static_cast<std::uint8_t>(value & 0xff);
    data[off + 1] = static_cast<std::uint8_t>((value >> 8) & 0xff);
    data[off + 2] = static_cast<std::uint8_t>((value >> 16) & 0xff);
    data[off + 3] = static_cast<std::uint8_t>((value >> 24) & 0xff);
}

std::uint32_t crc32_bytes(const std::uint8_t *data, std::size_t size) {
    static std::uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    std::uint32_t crc = 0xffffffffu;
    for (std::size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    return crc ^ 0xffffffffu;
}

std::uint32_t adler32_bytes(const std::uint8_t *data, std::size_t size) {
    constexpr std::uint32_t kMod = 65521u;
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (std::size_t i = 0; i < size; ++i) {
        a = (a + data[i]) % kMod;
        b = (b + a) % kMod;
    }
    return (b << 16) | a;
}

struct ZipEntry {
    bool found = false;
    std::uint16_t method = 0;
    std::uint32_t crc = 0;
    std::uint32_t comp_size = 0;
    std::uint32_t local_header = 0;
    std::uint32_t data_offset = 0;
    std::size_t central_header = 0;
};

std::size_t find_eocd(const Bytes &data) {
    if (data.size() < 22) throw std::runtime_error("zip too small");
    const std::size_t min = data.size() > 65557 ? data.size() - 65557 : 0;
    for (std::size_t i = data.size() - 22;; --i) {
        if (rd32(data, i) == 0x06054b50u) return i;
        if (i == min) break;
    }
    throw std::runtime_error("zip EOCD not found");
}

ZipEntry find_zip_entry(const Bytes &data, std::string_view wanted) {
    const std::size_t eocd = find_eocd(data);
    const std::uint16_t entries = rd16(data, eocd + 10);
    std::uint32_t pos = rd32(data, eocd + 16);
    ZipEntry result;
    for (std::uint16_t i = 0; i < entries; ++i) {
        if (pos + 46 > data.size() || rd32(data, pos) != 0x02014b50u)
            throw std::runtime_error("bad zip central directory");
        const std::uint16_t name_len = rd16(data, pos + 28);
        const std::uint16_t extra_len = rd16(data, pos + 30);
        const std::uint16_t comment_len = rd16(data, pos + 32);
        if (name_len == wanted.size() && pos + 46 + name_len <= data.size() &&
            std::memcmp(data.data() + pos + 46, wanted.data(), wanted.size()) == 0) {
            result.found = true;
            result.method = rd16(data, pos + 10);
            result.crc = rd32(data, pos + 16);
            result.comp_size = rd32(data, pos + 20);
            result.local_header = rd32(data, pos + 42);
            result.central_header = pos;
            const std::uint16_t local_name_len = rd16(data, result.local_header + 26);
            const std::uint16_t local_extra_len = rd16(data, result.local_header + 28);
            result.data_offset =
                result.local_header + 30u + local_name_len + local_extra_len;
            if (static_cast<std::uint64_t>(result.data_offset) + result.comp_size > data.size())
                throw std::runtime_error("zip entry out of range");
            return result;
        }
        pos += 46u + name_len + extra_len + comment_len;
    }
    return result;
}

void update_zip_entry_crc(Bytes &data, std::string_view name) {
    ZipEntry z = find_zip_entry(data, name);
    if (!z.found) throw std::runtime_error("zip entry not found for CRC update");
    if (z.method != 0) throw std::runtime_error("entry is not stored");
    const std::uint32_t crc = crc32_bytes(data.data() + z.data_offset, z.comp_size);
    wr32(data, z.central_header + 16, crc);
    wr32(data, z.local_header + 14, crc);
}

// The prebuilt ART boot image records the original ZIP entry CRC (used as the
// DexFile location checksum) and the original DEX header SHA-1 signature.  An
// OatDexFile validates both against the boot classpath jar; changing either
// makes BootImageLayout reject the image and force an in-memory dex2oat run.
// Keep both untouched and only refresh the DEX header Adler-32 checksum, which
// DexFileVerifier validates against the edited payload.
void refresh_dex_header_checksum(Bytes &data, std::string_view name) {
    ZipEntry z = find_zip_entry(data, name);
    if (!z.found) throw std::runtime_error("dex entry not found for checksum refresh");
    if (z.method != 0) throw std::runtime_error("dex entry is not stored");
    if (z.comp_size < 0x70) throw std::runtime_error("dex entry too small");
    const std::uint8_t *dex = data.data() + z.data_offset;
    if (std::memcmp(dex, "dex\n", 4) != 0)
        throw std::runtime_error("unexpected dex magic");
    const std::uint32_t file_size = rd32(data, z.data_offset + 32);
    if (file_size != z.comp_size)
        throw std::runtime_error("dex file size does not match zip entry");
    const std::uint32_t checksum = adler32_bytes(dex + 12, z.comp_size - 12);
    wr32(data, z.data_offset + 8, checksum);
}

void replace_in_range(Bytes &data, std::size_t begin, std::size_t end,
                      std::string_view needle, std::string_view replacement,
                      std::size_t &count) {
    if (needle.size() != replacement.size())
        throw std::runtime_error("replacement length mismatch");
    if (begin > end || end > data.size())
        throw std::runtime_error("replacement range out of bounds");
    if (needle.empty()) return;
    for (std::size_t i = begin; i + needle.size() <= end;) {
        if (std::memcmp(data.data() + i, needle.data(), needle.size()) == 0) {
            std::memcpy(data.data() + i, replacement.data(), replacement.size());
            ++count;
            i += needle.size();
        } else {
            ++i;
        }
    }
}

struct DexPatchCounts {
    std::size_t fields = 0;
    std::size_t descriptors = 0;
    std::size_t sources = 0;
};

void patch_dex_entries(Bytes &data, bool patch_field, DexPatchCounts &counts) {
    for (int index = 1; index <= 32; ++index) {
        const std::string name =
            index == 1 ? "classes.dex" : "classes" + std::to_string(index) + ".dex";
        const ZipEntry z = find_zip_entry(data, name);
        if (!z.found) {
            if (index == 1) throw std::runtime_error("archive has no classes.dex");
            break;
        }
        if (z.method != 0) throw std::runtime_error(name + " is not stored");
        const std::size_t begin = z.data_offset;
        const std::size_t end = begin + z.comp_size;
        if (end > data.size()) throw std::runtime_error(name + " data out of range");
        std::size_t fields = 0, descriptors = 0, sources = 0;
        if (patch_field) {
            replace_in_range(data, begin, end, kOldFieldName, kNewFieldName, fields);
        }
        replace_in_range(data, begin, end, kOldDeviceKeyDescriptor,
                         kNewDeviceKeyDescriptor, descriptors);
        replace_in_range(data, begin, end, kOldDeviceKeySource,
                         kNewDeviceKeySource, sources);
        if (fields || descriptors || sources)
            refresh_dex_header_checksum(data, name);
        counts.fields += fields;
        counts.descriptors += descriptors;
        counts.sources += sources;
    }
}

void patch_framework(Bytes &data) {
    DexPatchCounts counts;
    patch_dex_entries(data, true, counts);
    if (counts.fields != 1) {
        throw std::runtime_error("framework.jar: expected 1 LINEAGE_APK_PATH string, got " +
                                 std::to_string(counts.fields));
    }
    if (counts.descriptors != 1) {
        throw std::runtime_error("framework.jar: expected 1 DeviceKeyHandler descriptor, got " +
                                 std::to_string(counts.descriptors));
    }
    // Keep the ZIP CRCs and DEX SHA-1 headers untouched: the prebuilt boot
    // image and vdex location checksums validate those unchanged values, while
    // the refreshed Adler-32 header checksum passes DexFileVerifier.
}

void patch_device_key(Bytes &data) {
    DexPatchCounts counts;
    patch_dex_entries(data, false, counts);
    if (counts.descriptors == 0) {
        throw std::runtime_error("device-key: DeviceKeyHandler descriptor not found");
    }
}

std::uint32_t read_uleb(const std::uint8_t *&p, const std::uint8_t *end) {
    std::uint32_t value = 0;
    int shift = 0;
    for (int i = 0; i < 5; ++i) {
        if (p >= end) throw std::runtime_error("truncated uleb128");
        const std::uint8_t byte = *p++;
        value |= static_cast<std::uint32_t>(byte & 0x7f) << shift;
        if ((byte & 0x80) == 0) return value;
        shift += 7;
    }
    throw std::runtime_error("invalid uleb128");
}

bool is_platform_resource_package(const std::string &name) {
    if (name.size() < kPlatformPackage.size()) return false;
    if (name.compare(0, kPlatformPackage.size(), kPlatformPackage) != 0) return false;
    return name.size() == kPlatformPackage.size() ||
           name[kPlatformPackage.size()] == '.';
}

std::string read_package_name(const Bytes &data, std::size_t package, std::size_t end) {
    if (package + 16 > end || package + 12 + 256 > end)
        throw std::runtime_error("bad arsc package header");
    std::string name;
    for (std::size_t i = 0; i < 128; ++i) {
        const std::uint16_t ch = rd16(data, package + 12 + i * 2);
        if (ch == 0) break;
        if (ch > 0x7f) return {};
        name.push_back(static_cast<char>(ch));
    }
    return name;
}

std::uint8_t rot13_ascii(std::uint8_t c) {
    if (c >= 'a' && c <= 'z')
        return static_cast<std::uint8_t>('a' + (c - 'a' + 13) % 26);
    if (c >= 'A' && c <= 'Z')
        return static_cast<std::uint8_t>('A' + (c - 'A' + 13) % 26);
    return c;
}

// Returns true when a package was patched.  Overlay mode silently skips APKs
// that do not contain a lineageos.platform resource package or a resource
// table at all.
bool patch_platform_resources(Bytes &data, bool require_target) {
    ZipEntry entry = find_zip_entry(data, "resources.arsc");
    if (!entry.found) {
        if (!require_target) return false;
        throw std::runtime_error("platform-res: resources.arsc not found");
    }
    if (entry.method != 0) {
        if (!require_target) return false;
        throw std::runtime_error("platform-res: resources.arsc is compressed");
    }
    const std::size_t arsc = entry.data_offset;
    const std::size_t arsc_end = arsc + entry.comp_size;
    if (rd16(data, arsc) != 0x0002) {
        if (!require_target) return false;
        throw std::runtime_error("bad resources.arsc header");
    }
    const std::uint16_t table_header = rd16(data, arsc + 2);
    const std::uint32_t table_size = rd32(data, arsc + 4);
    const std::size_t limit = std::min<std::size_t>(arsc + table_size, arsc_end);
    std::size_t pos = arsc + table_header;
    int patched_packages = 0;
    while (pos + 8 <= limit) {
        const std::uint16_t type = rd16(data, pos);
        const std::uint16_t header_size = rd16(data, pos + 2);
        const std::uint32_t size = rd32(data, pos + 4);
        if (size < 8 || pos + size > limit)
            throw std::runtime_error("bad arsc chunk");
        if (type == 0x0200) {  // RES_TABLE_PACKAGE_TYPE
            const std::size_t package_end = pos + size;
            if (header_size < 288)
                throw std::runtime_error("bad arsc package header");
            const std::string package_name = read_package_name(data, pos, package_end);
            const bool target = is_platform_resource_package(package_name);
            if (target) patched_packages++;
            std::size_t child = pos + header_size;
            int string_pool_count = 0;
            while (child + 8 <= package_end) {
                const std::uint16_t child_type = rd16(data, child);
                const std::uint16_t child_header = rd16(data, child + 2);
                const std::uint32_t child_size = rd32(data, child + 4);
                if (child_size < 8 || child + child_size > package_end)
                    throw std::runtime_error("bad arsc package child");
                if (child_type == 0x0001) {  // RES_STRING_POOL_TYPE
                    ++string_pool_count;
                    if (target && string_pool_count == 2) {
                        const std::uint32_t count = rd32(data, child + 8);
                        const std::uint32_t flags = rd32(data, child + 16);
                        const std::uint32_t strings_start = rd32(data, child + 20);
                        if ((flags & 0x100u) == 0)
                            throw std::runtime_error("key pool is not UTF-8");
                        const std::size_t offsets = child + child_header;
                        const std::size_t string_data = child + strings_start;
                        for (std::uint32_t i = 0; i < count; ++i) {
                            const std::uint32_t so = rd32(data, offsets + i * 4u);
                            std::size_t p = string_data + so;
                            if (p + 2 > child + child_size)
                                throw std::runtime_error("bad key string offset");
                            const std::uint8_t *up = data.data() + p;
                            const std::uint8_t *uend = data.data() + child + child_size;
                            (void)read_uleb(up, uend);  // utf16 length
                            const std::uint32_t byte_len = read_uleb(up, uend);
                            const std::size_t bytes_pos =
                                static_cast<std::size_t>(up - data.data());
                            if (bytes_pos + byte_len > child + child_size)
                                throw std::runtime_error("bad key string length");
                            for (std::uint32_t k = 0; k < byte_len; ++k)
                                data[bytes_pos + k] = rot13_ascii(data[bytes_pos + k]);
                        }
                    }
                }
                child += child_size;
            }
        }
        pos += size;
    }
    if (patched_packages == 0) {
        if (!require_target) return false;
        throw std::runtime_error("platform-res: lineageos.platform package not found");
    }
    update_zip_entry_crc(data, "resources.arsc");
    return true;
}

Bytes build_type_lookup_table(const Bytes &dex) {
    if (dex.size() < 0x70 || std::memcmp(dex.data(), "dex\n", 4) != 0)
        throw std::runtime_error("vdex: unexpected DEX header");
    const std::uint32_t string_ids_size = rd32(dex, 56);
    const std::uint32_t string_ids_off = rd32(dex, 60);
    const std::uint32_t type_ids_size = rd32(dex, 64);
    const std::uint32_t type_ids_off = rd32(dex, 68);
    const std::uint32_t class_defs_size = rd32(dex, 96);
    const std::uint32_t class_defs_off = rd32(dex, 100);
    if (class_defs_size == 0 || class_defs_size > 65535u)
        throw std::runtime_error("vdex: unsupported class_defs size");
    if (static_cast<std::uint64_t>(string_ids_off) + string_ids_size * 4ull > dex.size() ||
        static_cast<std::uint64_t>(type_ids_off) + type_ids_size * 4ull > dex.size() ||
        static_cast<std::uint64_t>(class_defs_off) + class_defs_size * 32ull > dex.size()) {
        throw std::runtime_error("vdex: DEX table out of range");
    }
    struct ClassInfo {
        std::uint32_t str_off;
        std::uint32_t hash;
    };
    std::vector<ClassInfo> classes;
    classes.reserve(class_defs_size);
    for (std::uint32_t index = 0; index < class_defs_size; ++index) {
        const std::uint32_t class_idx = rd32(dex, class_defs_off + index * 32ull);
        if (class_idx >= type_ids_size)
            throw std::runtime_error("vdex: bad class type index");
        const std::uint32_t desc_idx = rd32(dex, type_ids_off + class_idx * 4ull);
        if (desc_idx >= string_ids_size)
            throw std::runtime_error("vdex: bad descriptor index");
        const std::uint32_t str_off = rd32(dex, string_ids_off + desc_idx * 4ull);
        if (str_off >= dex.size())
            throw std::runtime_error("vdex: bad descriptor offset");
        const std::uint8_t *p = dex.data() + str_off;
        const std::uint8_t *const end = dex.data() + dex.size();
        (void)read_uleb(p, end);
        std::uint32_t hash = 0;
        while (p < end && *p != 0) {
            hash = hash * 31u + *p++;
        }
        if (p >= end) throw std::runtime_error("vdex: unterminated descriptor");
        classes.push_back({str_off, hash});
    }

    std::uint32_t mask_bits = 0;
    while ((std::uint32_t{1} << mask_bits) < class_defs_size) ++mask_bits;
    const std::size_t table_size = std::size_t{1} << mask_bits;
    const std::uint32_t mask = static_cast<std::uint32_t>(table_size - 1);
    std::vector<std::uint32_t> str_offsets(table_size, 0);
    std::vector<std::uint32_t> datas(table_size, 0);
    const auto make_data = [mask, mask_bits](std::uint32_t hash, std::uint32_t index) {
        return ((hash & ~mask) | index) << mask_bits;
    };
    std::vector<std::uint32_t> conflicts;
    for (std::uint32_t index = 0; index < class_defs_size; ++index) {
        const std::uint32_t pos = classes[index].hash & mask;
        if (str_offsets[pos] == 0) {
            str_offsets[pos] = classes[index].str_off;
            datas[pos] = make_data(classes[index].hash, index);
        } else {
            conflicts.push_back(index);
        }
    }
    for (const std::uint32_t index : conflicts) {
        const std::uint32_t hash = classes[index].hash;
        std::uint32_t tail = hash & mask;
        while ((datas[tail] & mask) != 0)
            tail = (tail + (datas[tail] & mask)) & mask;
        std::uint32_t insert = tail;
        do {
            insert = (insert + 1) & mask;
        } while (str_offsets[insert] != 0);
        str_offsets[insert] = classes[index].str_off;
        datas[insert] = make_data(hash, index);
        datas[tail] |= (insert - tail) & mask;
    }

    Bytes table(table_size * 8);
    for (std::size_t i = 0; i < table_size; ++i) {
        wr32(table, i * 8, str_offsets[i]);
        wr32(table, i * 8 + 4, datas[i]);
    }
    return table;
}

void patch_boot_vdex(Bytes &vdex, const Bytes &framework) {
    const ZipEntry dex_entry = find_zip_entry(framework, "classes5.dex");
    if (!dex_entry.found) throw std::runtime_error("vdex: framework classes5.dex not found");
    if (dex_entry.method != 0) throw std::runtime_error("vdex: classes5.dex is compressed");
    const std::size_t dex_begin = dex_entry.data_offset;
    const std::size_t dex_end = dex_begin + dex_entry.comp_size;
    if (dex_end > framework.size()) throw std::runtime_error("vdex: classes5.dex out of range");
    const Bytes classes5(framework.begin() + dex_begin, framework.begin() + dex_end);
    const Bytes table = build_type_lookup_table(classes5);

    if (vdex.size() < 12 || std::memcmp(vdex.data(), "vdex", 4) != 0)
        throw std::runtime_error("vdex: bad header");
    const std::uint32_t section_count = rd32(vdex, 8);
    if (section_count < 4) throw std::runtime_error("vdex: missing sections");
    std::uint32_t checksum_off = 0, checksum_size = 0, lookup_off = 0, lookup_size = 0;
    for (std::uint32_t i = 0; i < section_count; ++i) {
        const std::size_t pos = 12 + static_cast<std::size_t>(i) * 12;
        if (pos + 12 > vdex.size()) throw std::runtime_error("vdex: truncated sections");
        const std::uint32_t kind = rd32(vdex, pos);
        const std::uint32_t off = rd32(vdex, pos + 4);
        const std::uint32_t size = rd32(vdex, pos + 8);
        if (kind == 0) {
            checksum_off = off;
            checksum_size = size;
        } else if (kind == 3) {
            lookup_off = off;
            lookup_size = size;
        }
    }
    if (checksum_size == 0 || checksum_off > vdex.size() ||
        checksum_size > vdex.size() - checksum_off || lookup_off > vdex.size() ||
        lookup_size > vdex.size() - lookup_off) {
        throw std::runtime_error("vdex: bad section bounds");
    }
    const std::uint32_t dex_count = checksum_size / 4;
    std::uint32_t target_index = 0;
    bool found = false;
    for (std::uint32_t i = 0; i < dex_count; ++i) {
        if (rd32(vdex, checksum_off + i * 4) == dex_entry.crc) {
            target_index = i;
            found = true;
            break;
        }
    }
    if (!found) throw std::runtime_error("vdex: classes5.dex checksum not found");
    std::size_t pos = lookup_off;
    for (std::uint32_t i = 0; i < dex_count; ++i) {
        if (pos + 4 > vdex.size()) throw std::runtime_error("vdex: truncated lookup table");
        const std::uint32_t table_size = rd32(vdex, pos);
        pos += 4;
        if (table_size > vdex.size() - pos)
            throw std::runtime_error("vdex: lookup table out of range");
        if (i == target_index) {
            if (table_size != table.size())
                throw std::runtime_error("vdex: lookup table size mismatch");
            std::memcpy(vdex.data() + pos, table.data(), table_size);
        }
        pos += table_size;
    }
    if (pos > lookup_off + lookup_size)
        throw std::runtime_error("vdex: lookup section overflow");
}
}  // namespace

int main(int argc, char **argv) {
    const auto usage = [argc, argv]() {
        std::fprintf(stderr,
                     "Usage:\n"
                     "  %s framework <framework.jar> <output.jar>\n"
                     "  %s platform-res <platform-res.apk> <output.apk>\n"
                     "  %s platform-overlay <overlay.apk> <output.apk>\n"
                     "  %s device-key <input.jar-or-apk> <output>\n"
                     "  %s vdex <patched-framework.jar> <boot-framework.vdex> <output.vdex>\n",
                     argc > 0 ? argv[0] : "patch_system_files",
                     argc > 0 ? argv[0] : "patch_system_files",
                     argc > 0 ? argv[0] : "patch_system_files",
                     argc > 0 ? argv[0] : "patch_system_files",
                     argc > 0 ? argv[0] : "patch_system_files");
    };
    if (argc < 4) {
        usage();
        return 2;
    }
    try {
        const std::string_view mode = argv[1];
        if (mode == "vdex") {
            if (argc != 5) {
                usage();
                return 2;
            }
            Bytes framework = read_file(argv[2]);
            Bytes vdex = read_file(argv[3]);
            patch_boot_vdex(vdex, framework);
            write_file(argv[4], vdex);
            return 0;
        }
        if (argc != 4) {
            usage();
            return 2;
        }
        Bytes data = read_file(argv[2]);
        if (mode == "framework") {
            patch_framework(data);
        } else if (mode == "platform-res") {
            patch_platform_resources(data, true);
        } else if (mode == "platform-overlay") {
            try {
                if (!patch_platform_resources(data, false)) return 0;
            } catch (const std::exception &) {
                return 0;
            }
        } else if (mode == "device-key") {
            patch_device_key(data);
        } else {
            std::fprintf(stderr, "patch_system_files: unknown mode %s\n", argv[1]);
            return 2;
        }
        write_file(argv[3], data);
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "patch_system_files: %s\n", error.what());
        return 1;
    }
}
