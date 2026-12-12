// make_test_project <folder> [--processed-master] [--prefix "Name_"]
#include "TestProject.h"

int main (int argc, char** argv)
{
    if (argc < 2) { std::printf ("usage: make_test_project <folder> [--processed-master] [--prefix <p>]\n"); return 1; }
    bool processed = false;
    std::string prefix = "Night Rave 150BPM F#m_";
    for (int i = 2; i < argc; ++i)
    {
        if (std::string (argv[i]) == "--processed-master") processed = true;
        if (std::string (argv[i]) == "--prefix" && i + 1 < argc) prefix = argv[++i];
    }
    return sg::testproject::makeTestProject (sg::fs::u8path (argv[1]), processed, prefix);
}
