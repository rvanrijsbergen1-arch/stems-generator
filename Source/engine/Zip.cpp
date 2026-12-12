#include "Zip.h"

#include <array>
#include <ctime>

namespace sg
{
namespace
{
const std::array<uint32_t, 256>& crcTable()
{
    static const auto table = [] {
        std::array<uint32_t, 256> t {};
        for (uint32_t i = 0; i < 256; ++i)
        {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    return table;
}

void le16 (std::vector<char>& v, uint32_t x) { v.push_back ((char) (x & 0xff)); v.push_back ((char) ((x >> 8) & 0xff)); }
void le32 (std::vector<char>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back ((char) ((x >> (8 * i)) & 0xff)); }
constexpr uint64_t limit = 0xFFFFFFFFull;
} // namespace

uint32_t crc32 (const void* data, size_t n, uint32_t crc)
{
    const auto& t = crcTable();
    crc = ~crc;
    const auto* p = (const unsigned char*) data;
    for (size_t i = 0; i < n; ++i) crc = t[(crc ^ p[i]) & 0xff] ^ (crc >> 8);
    return ~crc;
}

bool ZipWriter::open (const fs::path& file)
{
    entries.clear();
    err.clear();
    os.open (file, std::ios::binary | std::ios::trunc);
    if (! os) { err = "cannot create the zip file"; return false; }
    const std::time_t now = std::time (nullptr);
    std::tm lt {};
   #if defined(_WIN32)
    localtime_s (&lt, &now);
   #else
    localtime_r (&now, &lt);
   #endif
    dosTime = (uint16_t) ((lt.tm_hour << 11) | (lt.tm_min << 5) | (lt.tm_sec / 2));
    dosDate = (uint16_t) (((lt.tm_year - 80) << 9) | ((lt.tm_mon + 1) << 5) | lt.tm_mday);
    return true;
}

bool ZipWriter::beginEntry (const std::string& name, Entry& e)
{
    e.name = name;
    e.offset = (uint64_t) os.tellp();
    if (e.offset > limit) { err = "the zip would be larger than 4 GB (choose 24-bit, or fewer stems)"; return false; }
    std::vector<char> h;
    le32 (h, 0x04034b50); le16 (h, 20); le16 (h, 0x0800 /* UTF-8 names */); le16 (h, 0 /* stored */);
    le16 (h, dosTime); le16 (h, dosDate);
    le32 (h, 0); le32 (h, 0); le32 (h, 0);            // crc, sizes: patched in endEntry
    le16 (h, (uint32_t) name.size()); le16 (h, 0);
    h.insert (h.end(), name.begin(), name.end());
    os.write (h.data(), (std::streamsize) h.size());
    return (bool) os;
}

bool ZipWriter::endEntry (Entry& e)
{
    if (e.size > limit) { err = "a file is larger than 4 GB"; return false; }
    const auto end = os.tellp();
    std::vector<char> v;
    le32 (v, e.crc); le32 (v, (uint32_t) e.size); le32 (v, (uint32_t) e.size);
    os.seekp ((std::streamoff) (e.offset + 14));
    os.write (v.data(), (std::streamsize) v.size());
    os.seekp (end);
    if (! os) { err = "writing the zip failed (disk full?)"; return false; }
    entries.push_back (e);
    return true;
}

bool ZipWriter::addFile (const fs::path& source, const std::string& nameInZip)
{
    std::ifstream is (source, std::ios::binary);
    if (! is) { err = "cannot read " + source.filename().u8string(); return false; }
    Entry e;
    if (! beginEntry (nameInZip, e)) return false;
    std::vector<char> buf (1 << 20);
    while (is)
    {
        is.read (buf.data(), (std::streamsize) buf.size());
        const auto got = (size_t) is.gcount();
        if (got == 0) break;
        e.crc = crc32 (buf.data(), got, e.crc);
        e.size += got;
        os.write (buf.data(), (std::streamsize) got);
        if (! os) { err = "writing the zip failed (disk full?)"; return false; }
    }
    return endEntry (e);
}

bool ZipWriter::addText (const std::string& text, const std::string& nameInZip)
{
    Entry e;
    if (! beginEntry (nameInZip, e)) return false;
    e.crc = crc32 (text.data(), text.size());
    e.size = text.size();
    os.write (text.data(), (std::streamsize) text.size());
    return endEntry (e);
}

bool ZipWriter::close()
{
    if (! os.is_open()) return false;
    const uint64_t cdStart = (uint64_t) os.tellp();
    for (const auto& e : entries)
    {
        std::vector<char> c;
        le32 (c, 0x02014b50); le16 (c, 20); le16 (c, 20); le16 (c, 0x0800); le16 (c, 0);
        le16 (c, dosTime); le16 (c, dosDate);
        le32 (c, e.crc); le32 (c, (uint32_t) e.size); le32 (c, (uint32_t) e.size);
        le16 (c, (uint32_t) e.name.size()); le16 (c, 0); le16 (c, 0); le16 (c, 0); le16 (c, 0);
        le32 (c, 0); le32 (c, (uint32_t) e.offset);
        c.insert (c.end(), e.name.begin(), e.name.end());
        os.write (c.data(), (std::streamsize) c.size());
    }
    const uint64_t cdEnd = (uint64_t) os.tellp();
    if (cdEnd > limit) { err = "the zip would be larger than 4 GB (choose 24-bit, or fewer stems)"; os.close(); return false; }
    std::vector<char> z;
    le32 (z, 0x06054b50); le16 (z, 0); le16 (z, 0);
    le16 (z, (uint32_t) entries.size()); le16 (z, (uint32_t) entries.size());
    le32 (z, (uint32_t) (cdEnd - cdStart)); le32 (z, (uint32_t) cdStart); le16 (z, 0);
    os.write (z.data(), (std::streamsize) z.size());
    const bool ok = (bool) os;
    os.close();
    if (! ok) err = "writing the zip failed (disk full?)";
    return ok;
}
} // namespace sg
