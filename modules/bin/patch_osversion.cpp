// patch_osversion.cpp
//
// Patch TEESimulator-RS classes.dex to change the Tag 705 osVersion fallback.
//
// The getter is obfuscated in release builds (currently z4.f.h:()I). It reads:
//   1. cached TEE osVersion
//   2. Build.VERSION.SDK_INT -> osVersion map
//   3. a const fallback (160000 in the current release)
//
// This tool finds the fallback `const v0, 160000` in that getter and rewrites
// it, then fixes the DEX header signature and checksum.
//
// Usage:
//   patch_osversion <classes.dex> --value 170000 --in-place
//   patch_osversion <classes.dex> --value 170000 --output patched.dex

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <optional>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

struct Sha1 {
    uint32_t h[5] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u,
                     0xc3d2e1f0u};

    static uint32_t rol(uint32_t v, int n) {
        return (v << n) | (v >> (32 - n));
    }

    void process(const uint8_t *block) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) {
                f = (b & c) | ((~b) & d);
                k = 0x5a827999u;
            } else if (i < 40) {
                f = b ^ c ^ d;
                k = 0x6ed9eba1u;
            } else if (i < 60) {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8f1bbcdcu;
            } else {
                f = b ^ c ^ d;
                k = 0xca62c1d6u;
            }
            uint32_t temp = rol(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rol(b, 30);
            b = a;
            a = temp;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }

    void finish(const uint8_t *data, size_t len, uint8_t out[20]) {
        std::vector<uint8_t> msg(data, data + len);
        const uint64_t bit_len = static_cast<uint64_t>(len) * 8;
        msg.push_back(0x80);
        while (msg.size() % 64 != 56) msg.push_back(0);
        for (int i = 7; i >= 0; --i) {
            msg.push_back(static_cast<uint8_t>((bit_len >> (i * 8)) & 0xff));
        }
        for (size_t off = 0; off < msg.size(); off += 64) {
            process(msg.data() + off);
        }
        for (int i = 0; i < 5; ++i) {
            out[i * 4] = static_cast<uint8_t>(h[i] >> 24);
            out[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
            out[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
            out[i * 4 + 3] = static_cast<uint8_t>(h[i]);
        }
    }
};

static void sha1(const std::vector<uint8_t> &data, size_t offset,
                 uint8_t out[20]) {
    Sha1 ctx;
    ctx.finish(data.data() + offset, data.size() - offset, out);
}

static uint32_t rotr(uint32_t v, int n) {
    return (v >> n) | (v << (32 - n));
}

struct Sha256 {
    uint32_t h[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                     0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};

    void process(const uint8_t *block) {
        static const uint32_t k[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
            0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
            0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
            0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
            0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
            0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
        };
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^
                          (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^
                          (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t temp1 = hh + s1 + ch + k[i] + w[i];
            uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t temp2 = s0 + maj;
            hh = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }

    void finish(const std::vector<uint8_t> &data, uint8_t out[32]) {
        std::vector<uint8_t> msg = data;
        const uint64_t bit_len = static_cast<uint64_t>(data.size()) * 8;
        msg.push_back(0x80);
        while (msg.size() % 64 != 56) msg.push_back(0);
        for (int i = 7; i >= 0; --i) {
            msg.push_back(static_cast<uint8_t>((bit_len >> (i * 8)) & 0xff));
        }
        for (size_t off = 0; off < msg.size(); off += 64) {
            process(msg.data() + off);
        }
        for (int i = 0; i < 8; ++i) {
            out[i * 4] = static_cast<uint8_t>(h[i] >> 24);
            out[i * 4 + 1] = static_cast<uint8_t>(h[i] >> 16);
            out[i * 4 + 2] = static_cast<uint8_t>(h[i] >> 8);
            out[i * 4 + 3] = static_cast<uint8_t>(h[i]);
        }
    }
};

static std::string sha256_hex(const std::vector<uint8_t> &data) {
    Sha256 ctx;
    uint8_t digest[32];
    ctx.finish(data, digest);
    static const char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (uint8_t b : digest) {
        out.push_back(hex[b >> 4]);
        out.push_back(hex[b & 0x0f]);
    }
    return out;
}

static uint32_t adler32(const std::vector<uint8_t> &data, size_t offset) {
    uint32_t a = 1;
    uint32_t b = 0;
    for (size_t i = offset; i < data.size(); ++i) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

static uint16_t u16_at(const std::vector<uint8_t> &data, size_t off) {
    if (off > data.size() || data.size() - off < 2) {
        throw std::runtime_error("unexpected end of DEX file");
    }
    return static_cast<uint16_t>(data[off]) |
           (static_cast<uint16_t>(data[off + 1]) << 8);
}

static uint32_t u32_at(const std::vector<uint8_t> &data, size_t off) {
    if (off > data.size() || data.size() - off < 4) {
        throw std::runtime_error("unexpected end of DEX file");
    }
    return static_cast<uint32_t>(data[off]) |
           (static_cast<uint32_t>(data[off + 1]) << 8) |
           (static_cast<uint32_t>(data[off + 2]) << 16) |
           (static_cast<uint32_t>(data[off + 3]) << 24);
}

static void write_u32_at(std::vector<uint8_t> &data, size_t off,
                         uint32_t value) {
    if (off > data.size() || data.size() - off < 4) {
        throw std::runtime_error("unexpected end of DEX file");
    }
    data[off] = static_cast<uint8_t>(value & 0xff);
    data[off + 1] = static_cast<uint8_t>((value >> 8) & 0xff);
    data[off + 2] = static_cast<uint8_t>((value >> 16) & 0xff);
    data[off + 3] = static_cast<uint8_t>((value >> 24) & 0xff);
}

class Dex {
  public:
    explicit Dex(const std::vector<uint8_t> &data) : data_(data) {
        if (data_.size() < 4 || data_[0] != 'd' || data_[1] != 'e' ||
            data_[2] != 'x' || data_[3] != '\n') {
            throw std::runtime_error("not a DEX file");
        }
        if (data_.size() < 0x68) {
            throw std::runtime_error("unexpected end of DEX file");
        }
        string_ids_size_ = u32_at(data_, 0x38);
        string_ids_off_ = u32_at(data_, 0x3c);
        type_ids_size_ = u32_at(data_, 0x40);
        type_ids_off_ = u32_at(data_, 0x44);
        proto_ids_size_ = u32_at(data_, 0x48);
        proto_ids_off_ = u32_at(data_, 0x4c);
        method_ids_size_ = u32_at(data_, 0x58);
        method_ids_off_ = u32_at(data_, 0x5c);
        class_defs_size_ = u32_at(data_, 0x60);
        class_defs_off_ = u32_at(data_, 0x64);
    }

    std::string string(uint32_t idx) const {
        if (idx >= string_ids_size_) {
            throw std::runtime_error("string index out of range");
        }
        size_t entry = static_cast<size_t>(string_ids_off_) +
                       static_cast<size_t>(idx) * 4;
        size_t off = u32_at(data_, entry);
        (void)uleb128(off);
        if (off > data_.size()) {
            throw std::runtime_error("unexpected end of DEX file");
        }
        const void *nul = std::memchr(data_.data() + off, 0, data_.size() - off);
        if (!nul) throw std::runtime_error("unterminated string");
        size_t end = static_cast<const uint8_t *>(nul) - data_.data();
        return std::string(reinterpret_cast<const char *>(data_.data() + off),
                           end - off);
    }

    std::string type(uint32_t idx) const {
        if (idx >= type_ids_size_) {
            throw std::runtime_error("type index out of range");
        }
        size_t entry = static_cast<size_t>(type_ids_off_) +
                       static_cast<size_t>(idx) * 4;
        return string(u32_at(data_, entry));
    }

    std::string proto(uint32_t idx) const {
        if (idx >= proto_ids_size_) {
            throw std::runtime_error("proto index out of range");
        }
        size_t entry = static_cast<size_t>(proto_ids_off_) +
                       static_cast<size_t>(idx) * 12;
        uint32_t return_type_idx = u32_at(data_, entry + 4);
        uint32_t params_off = u32_at(data_, entry + 8);
        std::string params;
        uint32_t count = params_off ? u32_at(data_, params_off) : 0;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t type_idx =
                u16_at(data_, static_cast<size_t>(params_off) + 4 + i * 2);
            params += type(type_idx);
        }
        return "(" + params + ")" + type(return_type_idx);
    }

    struct MethodRef {
        std::string cls;
        std::string name;
        std::string proto;
    };

    MethodRef method(uint32_t idx) const {
        if (idx >= method_ids_size_) {
            throw std::runtime_error("method index out of range");
        }
        size_t entry = static_cast<size_t>(method_ids_off_) +
                       static_cast<size_t>(idx) * 8;
        uint32_t class_idx = u16_at(data_, entry);
        uint32_t proto_idx = u16_at(data_, entry + 2);
        uint32_t name_idx = u32_at(data_, entry + 4);
        return MethodRef{type(class_idx), string(name_idx), proto(proto_idx)};
    }

    std::vector<std::pair<uint32_t, uint32_t>> class_data(
        size_t class_data_off) const {
        size_t off = class_data_off;
        uint32_t static_fields = uleb128(off);
        uint32_t instance_fields = uleb128(off);
        uint32_t direct_methods = uleb128(off);
        uint32_t virtual_methods = uleb128(off);

        uint64_t field_count = static_cast<uint64_t>(static_fields) +
                               static_cast<uint64_t>(instance_fields);
        for (uint64_t i = 0; i < field_count; ++i) {
            (void)uleb128(off);
            (void)uleb128(off);
        }

        std::vector<std::pair<uint32_t, uint32_t>> methods;
        uint32_t counts[2] = {direct_methods, virtual_methods};
        for (uint32_t count : counts) {
            uint32_t method_idx = 0;
            for (uint32_t i = 0; i < count; ++i) {
                uint32_t diff = uleb128(off);
                (void)uleb128(off);
                uint32_t code_off = uleb128(off);
                method_idx += diff;
                methods.emplace_back(method_idx, code_off);
            }
        }
        return methods;
    }

    bool find_method(const std::string &class_name,
                     const std::string &method_name,
                     const std::string &proto_name, uint32_t &code_off) const {
        for (uint32_t i = 0; i < class_defs_size_; ++i) {
            size_t entry = static_cast<size_t>(class_defs_off_) +
                           static_cast<size_t>(i) * 32;
            uint32_t class_idx = u32_at(data_, entry);
            if (type(class_idx) != class_name) continue;
            uint32_t class_data_off = u32_at(data_, entry + 24);
            if (class_data_off == 0) continue;
            for (const auto &item : class_data(class_data_off)) {
                MethodRef ref = method(item.first);
                if (ref.cls == class_name && ref.name == method_name &&
                    ref.proto == proto_name) {
                    code_off = item.second;
                    return true;
                }
            }
        }
        return false;
    }

  private:
    const std::vector<uint8_t> &data_;
    uint32_t string_ids_size_ = 0;
    uint32_t string_ids_off_ = 0;
    uint32_t type_ids_size_ = 0;
    uint32_t type_ids_off_ = 0;
    uint32_t proto_ids_size_ = 0;
    uint32_t proto_ids_off_ = 0;
    uint32_t method_ids_size_ = 0;
    uint32_t method_ids_off_ = 0;
    uint32_t class_defs_size_ = 0;
    uint32_t class_defs_off_ = 0;

    uint32_t uleb128(size_t &off) const {
        uint32_t result = 0;
        int shift = 0;
        for (;;) {
            if (off >= data_.size()) {
                throw std::runtime_error("truncated uleb128");
            }
            uint8_t b = data_[off++];
            if (shift >= 32) {
                throw std::runtime_error("invalid uleb128");
            }
            result |= static_cast<uint32_t>(b & 0x7f) << shift;
            if (!(b & 0x80)) return result;
            shift += 7;
            if (shift > 28) {
                throw std::runtime_error("invalid uleb128");
            }
        }
    }
};

static std::optional<size_t> find_const_160000(
    const std::vector<uint8_t> &data, size_t code_off) {
    if (code_off == 0 || code_off > data.size() || data.size() - code_off < 16) {
        return std::nullopt;
    }
    uint32_t insns_size = u32_at(data, code_off + 12);
    uint64_t insns_off = static_cast<uint64_t>(code_off) + 16;
    if (insns_size > (data.size() - insns_off) / 2) {
        return std::nullopt;
    }
    size_t candidate = 0;
    bool found = false;
    for (uint32_t i = 0; i < insns_size; ++i) {
        uint16_t unit = u16_at(data, static_cast<size_t>(insns_off) +
                                         static_cast<size_t>(i) * 2);
        if (unit == 0x0014) {
            if (i + 2 >= insns_size) break;
            uint32_t literal = u32_at(
                data, static_cast<size_t>(insns_off) +
                          (static_cast<size_t>(i) + 1) * 2);
            if (literal == 160000) {
                candidate = static_cast<size_t>(insns_off) +
                            static_cast<size_t>(i) * 2;
                found = true;
            }
        }
    }
    if (!found) return std::nullopt;
    return candidate;
}

static std::vector<size_t> raw_const_offsets(const std::vector<uint8_t> &data,
                                             uint32_t value) {
    std::vector<uint8_t> pattern = {
        0x14, 0x00,
        static_cast<uint8_t>(value & 0xff),
        static_cast<uint8_t>((value >> 8) & 0xff),
        static_cast<uint8_t>((value >> 16) & 0xff),
        static_cast<uint8_t>((value >> 24) & 0xff),
    };
    std::vector<size_t> out;
    if (data.size() < pattern.size()) return out;
    for (size_t pos = 0; pos + pattern.size() <= data.size(); ++pos) {
        if (std::memcmp(data.data() + pos, pattern.data(), pattern.size()) == 0) {
            out.push_back(pos);
        }
    }
    return out;
}

static void fix_header(std::vector<uint8_t> &data) {
    if (data.size() < 32) throw std::runtime_error("DEX header truncated");
    uint8_t signature[20];
    sha1(data, 32, signature);
    std::memcpy(data.data() + 12, signature, 20);
    uint32_t checksum = adler32(data, 12);
    write_u32_at(data, 8, checksum);
}

static bool is_file(const std::string &path) {
    struct stat st {};
    if (stat(path.c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

static bool path_exists(const std::string &path) {
    struct stat st {};
    return stat(path.c_str(), &st) == 0;
}

static std::vector<uint8_t> read_bytes(const std::string &path) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        throw std::runtime_error("open " + path + " failed: " +
                                 std::strerror(errno));
    }
    std::vector<uint8_t> data;
    uint8_t buf[65536];
    for (;;) {
        ssize_t n = read(fd, buf, sizeof(buf));
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            close(fd);
            throw std::runtime_error("read " + path + " failed: " +
                                     std::strerror(e));
        }
        if (n == 0) break;
        data.insert(data.end(), buf, buf + n);
    }
    close(fd);
    return data;
}

static void write_bytes(const std::string &path,
                        const std::vector<uint8_t> &data) {
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) {
        throw std::runtime_error("open " + path + " failed: " +
                                 std::strerror(errno));
    }
    size_t done = 0;
    while (done < data.size()) {
        ssize_t n = write(fd, data.data() + done, data.size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            int e = errno;
            close(fd);
            throw std::runtime_error("write " + path + " failed: " +
                                     std::strerror(e));
        }
        if (n == 0) {
            close(fd);
            throw std::runtime_error("write " + path + " failed");
        }
        done += static_cast<size_t>(n);
    }
    if (close(fd) != 0) {
        throw std::runtime_error("close " + path + " failed: " +
                                 std::strerror(errno));
    }
}

static std::string default_output_path(const std::string &source) {
    size_t slash = source.find_last_of('/');
    std::string dir = (slash == std::string::npos) ? "" : source.substr(0, slash + 1);
    std::string name = (slash == std::string::npos) ? source : source.substr(slash + 1);
    size_t dot = name.find_last_of('.');
    std::string stem = name;
    std::string suffix;
    if (dot != std::string::npos && dot > 0) {
        stem = name.substr(0, dot);
        suffix = name.substr(dot);
    }
    return dir + stem + ".osver" + suffix;
}

static void print_usage(const char *prog) {
    std::fprintf(stderr,
                 "Usage: %s <dex> [options]\n"
                 "\n"
                 "Patch TEESimulator-RS osVersion fallback\n"
                 "\n"
                 "positional arguments:\n"
                 "  dex                   input classes.dex\n"
                 "\n"
                 "options:\n"
                 "  -h, --help            show this help message and exit\n"
                 "  --value VALUE         new Tag 705 osVersion value (default 170000)\n"
                 "  --class CLASS         obfuscated class descriptor (default Lz4/f;)\n"
                 "  --method METHOD       method name (default h)\n"
                 "  --proto PROTO         method prototype (default ()I)\n"
                 "  --output OUTPUT       output file (default: next to input)\n"
                 "  --in-place            write back to input, keep .orig backup\n",
                 prog);
}

static bool parse_u32(const std::string &text, uint32_t &value) {
    if (text.empty() || text[0] == '-') return false;
    errno = 0;
    char *end = nullptr;
    unsigned long long parsed = std::strtoull(text.c_str(), &end, 0);
    if (errno != 0 || end == text.c_str() || *end != '\0' ||
        parsed > 0xffffffffULL) {
        return false;
    }
    value = static_cast<uint32_t>(parsed);
    return true;
}

} // namespace

int main(int argc, char **argv) {
    std::string source;
    uint32_t value = 170000;
    std::string class_name = "Lz4/f;";
    std::string method_name = "h";
    std::string proto_name = "()I";
    std::string output;
    bool output_set = false;
    bool in_place = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--in-place") {
            in_place = true;
        } else if (arg == "--value" || arg.rfind("--value=", 0) == 0) {
            std::string val_text;
            if (arg == "--value") {
                if (++i >= argc) {
                    std::fprintf(stderr, "%s: error: argument --value: expected one argument\n",
                                 argv[0]);
                    return 2;
                }
                val_text = argv[i];
            } else {
                val_text = arg.substr(8);
            }
            if (!parse_u32(val_text, value)) {
                std::fprintf(stderr,
                             "%s: error: --value must be a 32-bit unsigned integer\n",
                             argv[0]);
                return 2;
            }
        } else if (arg == "--class" || arg.rfind("--class=", 0) == 0) {
            if (arg == "--class") {
                if (++i >= argc) {
                    std::fprintf(stderr, "%s: error: argument --class: expected one argument\n",
                                 argv[0]);
                    return 2;
                }
                class_name = argv[i];
            } else {
                class_name = arg.substr(8);
            }
        } else if (arg == "--method" || arg.rfind("--method=", 0) == 0) {
            if (arg == "--method") {
                if (++i >= argc) {
                    std::fprintf(stderr, "%s: error: argument --method: expected one argument\n",
                                 argv[0]);
                    return 2;
                }
                method_name = argv[i];
            } else {
                method_name = arg.substr(9);
            }
        } else if (arg == "--proto" || arg.rfind("--proto=", 0) == 0) {
            if (arg == "--proto") {
                if (++i >= argc) {
                    std::fprintf(stderr, "%s: error: argument --proto: expected one argument\n",
                                 argv[0]);
                    return 2;
                }
                proto_name = argv[i];
            } else {
                proto_name = arg.substr(8);
            }
        } else if (arg == "--output" || arg.rfind("--output=", 0) == 0) {
            if (arg == "--output") {
                if (++i >= argc) {
                    std::fprintf(stderr, "%s: error: argument --output: expected one argument\n",
                                 argv[0]);
                    return 2;
                }
                output = argv[i];
            } else {
                output = arg.substr(9);
            }
            output_set = true;
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "%s: error: unrecognized arguments: %s\n",
                         argv[0], arg.c_str());
            print_usage(argv[0]);
            return 2;
        } else if (source.empty()) {
            source = arg;
        } else {
            std::fprintf(stderr, "%s: error: unrecognized arguments: %s\n",
                         argv[0], arg.c_str());
            print_usage(argv[0]);
            return 2;
        }
    }
    if (source.empty()) {
        std::fprintf(stderr, "%s: error: the following arguments are required: dex\n",
                     argv[0]);
        return 2;
    }
    if (!is_file(source)) {
        std::fprintf(stderr, "error: no such file: %s\n", source.c_str());
        return 1;
    }

    try {
        std::vector<uint8_t> data = read_bytes(source);
        std::vector<uint8_t> original = data;
        Dex dex(data);
        (void)raw_const_offsets(data, value);

        std::optional<size_t> target_off;
        uint32_t code_off = 0;
        if (dex.find_method(class_name, method_name, proto_name, code_off)) {
            target_off = find_const_160000(data, code_off);
            if (!target_off.has_value()) {
                uint64_t end = 0;
                if (code_off <= data.size() && data.size() - code_off >= 16) {
                    end = static_cast<uint64_t>(code_off) + 16 +
                          static_cast<uint64_t>(u32_at(data, code_off + 12)) * 2;
                }
                for (size_t off : raw_const_offsets(data, value)) {
                    if (off >= code_off && off < end) {
                        std::printf("already patched: %s->%s%s = %u\n",
                                    class_name.c_str(), method_name.c_str(),
                                    proto_name.c_str(), value);
                        return 0;
                    }
                }
            }
        } else {
            std::vector<size_t> raw = raw_const_offsets(data, 160000);
            if (raw.size() != 1) {
                std::string list = "[";
                size_t limit = std::min<size_t>(raw.size(), 10);
                for (size_t i = 0; i < limit; ++i) {
                    char buf[32];
                    std::snprintf(buf, sizeof(buf), "0x%zx", raw[i]);
                    if (i) list += ", ";
                    list += buf;
                }
                list += "]";
                std::fprintf(stderr,
                             "error: method %s->%s%s not found; raw const 160000 "
                             "candidates: %zu at %s\n",
                             class_name.c_str(), method_name.c_str(),
                             proto_name.c_str(), raw.size(), list.c_str());
                return 2;
            }
            target_off = raw[0];
            std::printf(
                "warning: exact method not found, using unique raw const 160000 pattern\n");
        }

        if (!target_off.has_value()) {
            std::fprintf(stderr,
                         "error: no const 160000 fallback in %s->%s%s; maybe already "
                         "patched or a different version\n",
                         class_name.c_str(), method_name.c_str(),
                         proto_name.c_str());
            return 2;
        }

        size_t patch_off = *target_off;
        uint32_t old_value = u32_at(data, patch_off + 2);
        write_u32_at(data, patch_off + 2, value);
        fix_header(data);

        std::string out =
            in_place ? source : (output_set ? output : default_output_path(source));
        if (in_place) {
            std::string backup = source + ".orig";
            if (!path_exists(backup)) write_bytes(backup, original);
        }
        write_bytes(out, data);

        std::printf("patched: %s -> %s\n", source.c_str(), out.c_str());
        std::printf("  method: %s->%s%s\n", class_name.c_str(),
                    method_name.c_str(), proto_name.c_str());
        char offset_buf[32];
        std::snprintf(offset_buf, sizeof(offset_buf), "0x%zx", patch_off);
        std::printf("  const offset: %s\n", offset_buf);
        std::printf("  value: %u -> %u\n", old_value, value);
        std::string digest = sha256_hex(data);
        std::printf("  sha256: %s\n", digest.c_str());
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
