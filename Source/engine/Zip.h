#pragma once
// Minimal ZIP writer: stored entries (WAV hardly compresses), UTF-8 names, CRC-32 computed while copying.
// Archives up to 4 GB (no ZIP64).
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace sg
{
namespace fs = std::filesystem;

uint32_t crc32 (const void* data, size_t n, uint32_t crc = 0);

class ZipWriter
{
public:
    bool open (const fs::path& file);
    /** Adds a file from disk as `nameInZip` (use '/' for folders). */
    bool addFile (const fs::path& source, const std::string& nameInZip);
    bool addText (const std::string& text, const std::string& nameInZip);
    bool close();
    const std::string& error() const { return err; }

private:
    struct Entry { std::string name; uint32_t crc = 0; uint64_t size = 0; uint64_t offset = 0; };
    bool beginEntry (const std::string& name, Entry& e);
    bool endEntry (Entry& e);
    std::ofstream os;
    std::vector<Entry> entries;
    uint16_t dosTime = 0, dosDate = 0;
    std::string err;
};
} // namespace sg
