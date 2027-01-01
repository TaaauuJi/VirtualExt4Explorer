#pragma once
#include <algorithm>
#include <cstring>
#include <vector>


extern "C" {
#include <ext4_crc32.h>
}

// Direct, read-only access for standalone VHDX files with a clean log.
// No physical disk is attached and no host volume is mounted.
class VhdxReader {
    HANDLE file = INVALID_HANDLE_VALUE;
    uint64_t fileSize = 0;
    uint32_t block = 0;
    std::vector<uint64_t> bat;

    template<class T> static T field(const uint8_t* p) {
        T value;
        memcpy(&value, p, sizeof(value));
        return value;
    }
    bool read(uint64_t pos, void* dst, DWORD bytes) const {
        if (pos > fileSize || bytes > fileSize - pos) return false;
        LARGE_INTEGER offset;
        offset.QuadPart = pos;
        DWORD done = 0;
        return SetFilePointerEx(file, offset, nullptr, FILE_BEGIN)
            && ReadFile(file, dst, bytes, &done, nullptr) && done == bytes;
    }
    bool checked(uint64_t offset, std::vector<uint8_t>& data, const char* sig) const {
        if (!read(offset, data.data(), (DWORD)data.size()) || memcmp(data.data(), sig, 4)) return false;
        auto expected = field<uint32_t>(&data[4]);
        memset(&data[4], 0, 4);
        return expected == ~ext4_crc32c(~0u, data.data(), (uint32_t)data.size());
    }
public:
    uint64_t size = 0;
    bool open(HANDLE h, uint64_t length, std::string& error) {
        file = h;
        fileSize = length;
        error = "Invalid or unsupported VHDX metadata.";
        char magic[8];
        if (!read(0, magic, 8) || memcmp(magic, "vhdxfile", 8)) return false;
        std::vector<uint8_t> a(4096), b(4096);
        bool first = checked(65536, a, "head"), second = checked(131072, b, "head");
        if (!first && !second) return false;
        auto& header = !second || (first && field<uint64_t>(&a[8]) >= field<uint64_t>(&b[8])) ? a : b;
        if (field<uint16_t>(&header[66]) != 1) return false;
        if (std::any_of(header.begin()+48, header.begin()+64, [](uint8_t v){return v != 0;})) {
            error = "VHDX log needs recovery. Close the emulator and use the administrator build.";
            return false;
        }
        std::vector<uint8_t> table(65536);
        if (!checked(196608, table, "regi") && !checked(262144, table, "regi")) return false;
        uint64_t meta = 0, map = 0;
        uint32_t mapLen = 0, metaLen = 0, count = field<uint32_t>(&table[8]);
        if (count > 2047) return false;
        for (uint32_t i=0; i<count; ++i) {
            auto p = &table[16 + i*32];
            auto id = field<uint32_t>(p);
            if (id == 0x2dc27766) { map = field<uint64_t>(p+16); mapLen = field<uint32_t>(p+24); }
            else if (id == 0x8b7ca206) { meta = field<uint64_t>(p+16); metaLen = field<uint32_t>(p+24); }
            else if (field<uint32_t>(p+28) & 1) return false;
        }
        if (!map || !meta || metaLen < table.size() || meta > length || metaLen > length-meta ||
            !read(meta, table.data(), (DWORD)table.size()) || memcmp(table.data(),"metadata",8)) return false;
        count = field<uint16_t>(&table[10]);
        if (count > 2047) return false;
        uint32_t sector = 0;
        for (uint32_t i=0; i<count; ++i) {
            auto p = &table[32 + i*32];
            auto off = field<uint32_t>(p+16), len = field<uint32_t>(p+20);
            if (off > metaLen || len > metaLen-off) return false;
            uint32_t params[2];
            switch (field<uint32_t>(p)) {
            case 0xcaa16737:
                if (len != 8 || !read(meta+off, params, 8)) return false;
                if (params[1] & 2) { error = "Differencing VHDX requires the administrator build."; return false; }
                block = params[0]; break;
            case 0x2fa54224: if (len != 8 || !read(meta+off, &size, 8)) return false; break;
            case 0x8141bf1d: if (len != 4 || !read(meta+off, &sector, 4)) return false; break;
            case 0xcda348c7: case 0xbeca12ab: break;
            default: if (field<uint32_t>(p+24) & 4) return false;
            }
        }
        if (sector != 512 || block < (1u<<20) || block > (1u<<28) || (block & (block-1))
            || !size || size > (1ULL<<46) || size%512) return false;
        uint64_t blocks = (size+block-1)/block;
        uint64_t entries = blocks+(blocks-1)/((1ULL<<32)/block);
        if (entries*8 > mapLen || entries > (1u<<24)) return false;
        bat.resize((size_t)entries);
        if (!read(map, bat.data(), (DWORD)(entries*8))) return false;
        error.clear();
        return true;
    }
    bool copy(uint64_t pos, uint8_t* out, uint64_t bytes) const {
        if (pos > size || bytes > size-pos) return false;
        while (bytes) {
            uint64_t index = pos/block;
            uint64_t entry = bat[index + index/((1ULL<<32)/block)];
            DWORD take = (DWORD)(std::min)(bytes, block-pos%block);
            switch (entry & 7) {
            case 0: case 1: case 2: case 3: memset(out, 0, take); break;
            case 6: {
                uint64_t base = entry & 0xfffffffffff00000ULL;
                if (base < 1048576 || base > fileSize || block > fileSize-base ||
                    !read(base+pos%block, out, take)) return false;
                break;
            }
            default: return false;
            }
            out += take; pos += take; bytes -= take;
        }
        return true;
    }
};
