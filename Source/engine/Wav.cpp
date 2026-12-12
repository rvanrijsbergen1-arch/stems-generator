#include "Wav.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sg
{
namespace
{
uint32_t rd32 (const unsigned char* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
uint16_t rd16 (const unsigned char* p) { return (uint16_t) (p[0] | (p[1] << 8)); }

void put32 (std::vector<char>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back ((char) ((x >> (8 * i)) & 0xff)); }
void put16 (std::vector<char>& v, uint16_t x) { v.push_back ((char) (x & 0xff)); v.push_back ((char) (x >> 8)); }

bool parseHeader (std::ifstream& is, WavInfo& info, std::string& error)
{
    unsigned char h[12];
    if (! is.read ((char*) h, 12)) { error = "file too short"; return false; }
    if (std::memcmp (h, "RIFF", 4) != 0 || std::memcmp (h + 8, "WAVE", 4) != 0) { error = "not a WAV file"; return false; }

    bool haveFmt = false, haveData = false;
    int formatTag = 0;
    while (! haveData)
    {
        unsigned char ch[8];
        if (! is.read ((char*) ch, 8)) break;
        const uint32_t size = rd32 (ch + 4);
        const auto chunkStart = (uint64_t) is.tellg();
        if (std::memcmp (ch, "fmt ", 4) == 0)
        {
            std::vector<unsigned char> f (std::max<uint32_t> (size, 16));
            if (! is.read ((char*) f.data(), size)) { error = "broken fmt chunk"; return false; }
            formatTag = rd16 (f.data());
            info.channels = rd16 (f.data() + 2);
            info.sampleRate = (int) rd32 (f.data() + 4);
            info.bitsPerSample = rd16 (f.data() + 14);
            if (formatTag == 0xFFFE && size >= 40) formatTag = rd16 (f.data() + 24);   // extensible: sub-format GUID
            haveFmt = true;
        }
        else if (std::memcmp (ch, "data", 4) == 0)
        {
            info.dataOffset = chunkStart;
            info.dataBytes = size;
            // some writers put 0 or 0xFFFFFFFF for streamed files: use the rest of the file
            is.seekg (0, std::ios::end);
            const auto fileEnd = (uint64_t) is.tellg();
            if (size == 0 || size == 0xFFFFFFFFu || chunkStart + size > fileEnd) info.dataBytes = fileEnd - chunkStart;
            haveData = true;
            break;
        }
        is.seekg ((std::streamoff) (chunkStart + size + (size & 1)), std::ios::beg);
    }
    if (! haveFmt || ! haveData) { error = "no audio data in the file"; return false; }
    if (formatTag == 3) info.isFloat = true;
    else if (formatTag != 1) { error = "unsupported WAV encoding (" + std::to_string (formatTag) + ")"; return false; }
    if (info.channels < 1 || info.sampleRate < 1000) { error = "invalid WAV header"; return false; }
    const int b = info.bitsPerSample;
    if (info.isFloat ? (b != 32 && b != 64) : (b != 8 && b != 16 && b != 24 && b != 32)) { error = "unsupported bit depth"; return false; }
    info.frames = info.dataBytes / (uint64_t) (info.channels * (b / 8));
    return true;
}

float decode (const unsigned char* p, int bits, bool isFloat)
{
    if (isFloat)
    {
        if (bits == 32) { float f; std::memcpy (&f, p, 4); return std::isfinite (f) ? f : 0.0f; }
        double d; std::memcpy (&d, p, 8); return std::isfinite (d) ? (float) d : 0.0f;
    }
    switch (bits)
    {
        case 8:  return ((int) p[0] - 128) / 128.0f;
        case 16: return (int16_t) rd16 (p) / 32768.0f;
        case 24: { int32_t v = (int32_t) ((uint32_t) p[0] << 8 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 24) >> 8; return (float) v / 8388608.0f; }
        default: return (float) ((double) (int32_t) rd32 (p) / 2147483648.0);
    }
}
} // namespace

bool readWavInfo (const fs::path& file, WavInfo& info, std::string& error)
{
    std::ifstream is (file, std::ios::binary);
    if (! is) { error = "cannot open the file"; return false; }
    return parseHeader (is, info, error);
}

bool readWav (const fs::path& file, Audio& out, std::string& error)
{
    std::ifstream is (file, std::ios::binary);
    if (! is) { error = "cannot open the file"; return false; }
    WavInfo info;
    if (! parseHeader (is, info, error)) return false;
    is.seekg ((std::streamoff) info.dataOffset, std::ios::beg);

    out.sampleRate = info.sampleRate;
    out.sourceChannels = info.channels;
    out.left.assign ((size_t) info.frames, 0.0f);
    out.right.assign ((size_t) info.frames, 0.0f);

    const int bytes = info.bitsPerSample / 8;
    const size_t frameBytes = (size_t) bytes * (size_t) info.channels;
    const size_t chunkFrames = 65536;
    std::vector<unsigned char> buf (chunkFrames * frameBytes);
    size_t done = 0;
    while (done < info.frames)
    {
        const size_t n = std::min<size_t> (chunkFrames, (size_t) info.frames - done);
        is.read ((char*) buf.data(), (std::streamsize) (n * frameBytes));
        const size_t got = (size_t) is.gcount() / frameBytes;
        for (size_t i = 0; i < got; ++i)
        {
            const unsigned char* p = buf.data() + i * frameBytes;
            const float l = decode (p, info.bitsPerSample, info.isFloat);
            const float r = info.channels > 1 ? decode (p + bytes, info.bitsPerSample, info.isFloat) : l;
            out.left[done + i] = l;
            out.right[done + i] = r;
        }
        done += got;
        if (got < n) { out.left.resize (done); out.right.resize (done); break; }
    }
    return true;
}

WavWriter::~WavWriter() { if (os.is_open()) close(); }

bool WavWriter::open (const fs::path& file, int sampleRate, SampleFormat format)
{
    fmt = format;
    frames = 0;
    os.open (file, std::ios::binary | std::ios::trunc);
    if (! os) return false;
    const uint16_t bits = format == SampleFormat::Pcm24 ? 24 : 32;
    const uint16_t blockAlign = (uint16_t) (2 * bits / 8);
    std::vector<char> h;
    h.insert (h.end(), { 'R', 'I', 'F', 'F' }); put32 (h, 0);
    h.insert (h.end(), { 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ' }); put32 (h, 16);
    put16 (h, format == SampleFormat::Pcm24 ? 1 : 3); put16 (h, 2);
    put32 (h, (uint32_t) sampleRate); put32 (h, (uint32_t) sampleRate * blockAlign);
    put16 (h, blockAlign); put16 (h, bits);
    h.insert (h.end(), { 'd', 'a', 't', 'a' }); put32 (h, 0);
    os.write (h.data(), (std::streamsize) h.size());
    return (bool) os;
}

bool WavWriter::write (const float* left, const float* right, size_t n)
{
    const size_t bpf = fmt == SampleFormat::Pcm24 ? 6 : 8;
    scratch.resize (n * bpf);
    char* p = scratch.data();
    for (size_t i = 0; i < n; ++i)
    {
        const float s[2] = { left[i], right[i] };
        for (float v : s)
        {
            if (fmt == SampleFormat::Float32)
            {
                std::memcpy (p, &v, 4);
                p += 4;
            }
            else
            {
                // TPDF dither of +-1 LSB, then clip
                ditherState = ditherState * 1664525u + 1013904223u;
                const float r1 = (float) (ditherState >> 8) / 16777216.0f;
                ditherState = ditherState * 1664525u + 1013904223u;
                const float r2 = (float) (ditherState >> 8) / 16777216.0f;
                double x = (double) v * 8388608.0 + (double) (r1 - r2);
                x = std::floor (x + 0.5);
                const int32_t q = (int32_t) std::clamp (x, -8388608.0, 8388607.0);
                p[0] = (char) (q & 0xff); p[1] = (char) ((q >> 8) & 0xff); p[2] = (char) ((q >> 16) & 0xff);
                p += 3;
            }
        }
    }
    os.write (scratch.data(), (std::streamsize) scratch.size());
    frames += n;
    return (bool) os;
}

bool WavWriter::close()
{
    if (! os.is_open()) return false;
    const uint64_t dataBytes = frames * (fmt == SampleFormat::Pcm24 ? 6u : 8u);
    bool ok = (bool) os;
    if (dataBytes & 1) { os.put (0); }
    const uint32_t riff = (uint32_t) std::min<uint64_t> (0xFFFFFFFFu, 36 + dataBytes + (dataBytes & 1));
    const uint32_t data = (uint32_t) std::min<uint64_t> (0xFFFFFFFFu, dataBytes);
    std::vector<char> v;
    put32 (v, riff);
    os.seekp (4); os.write (v.data(), 4);
    v.clear(); put32 (v, data);
    os.seekp (40); os.write (v.data(), 4);
    ok = ok && (bool) os;
    os.close();
    return ok;
}

bool writeWav (const fs::path& file, const Audio& audio, SampleFormat format)
{
    WavWriter w;
    if (! w.open (file, audio.sampleRate, format)) return false;
    if (! w.write (audio.left.data(), audio.right.data(), audio.frames())) return false;
    return w.close();
}
} // namespace sg
