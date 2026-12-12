#pragma once
// WAV reading and writing (pure C++17, no JUCE).
// Reads PCM 8/16/24/32-bit and float 32/64-bit, plain and WAVE_FORMAT_EXTENSIBLE, any channel count
// (more than 2 channels: the first two are used). Writes stereo 24-bit PCM or 32-bit float, streamed.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace sg
{
namespace fs = std::filesystem;

struct WavInfo
{
    int sampleRate = 0;
    int channels = 0;
    int bitsPerSample = 0;
    bool isFloat = false;
    uint64_t frames = 0;
    uint64_t dataOffset = 0;
    uint64_t dataBytes = 0;
};

/** Stereo audio in memory (mono files are duplicated to both sides). */
struct Audio
{
    int sampleRate = 0;
    int sourceChannels = 0;
    std::vector<float> left, right;
    size_t frames() const { return left.size(); }
};

bool readWavInfo (const fs::path& file, WavInfo& info, std::string& error);
bool readWav (const fs::path& file, Audio& out, std::string& error);

enum class SampleFormat { Pcm24, Float32 };

/** Streams a stereo WAV to disk; the header sizes are patched on close(). */
class WavWriter
{
public:
    ~WavWriter();
    bool open (const fs::path& file, int sampleRate, SampleFormat format);
    /** Writes n frames; returns false on a disk error. 24-bit: values are clipped to [-1, 1) with TPDF dither. */
    bool write (const float* left, const float* right, size_t n);
    bool close();
    uint64_t framesWritten() const { return frames; }

private:
    std::ofstream os;
    SampleFormat fmt = SampleFormat::Pcm24;
    uint64_t frames = 0;
    uint32_t ditherState = 0x12345678u;
    std::vector<char> scratch;
};

bool writeWav (const fs::path& file, const Audio& audio, SampleFormat format);
} // namespace sg
