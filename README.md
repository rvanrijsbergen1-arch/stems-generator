# Stems Generator (EPH SAMPLES)

Turns a messy FL Studio "Split mixer tracks" export into clean, named stems in one zip.

- Drop the export folder: every track is put in a stem (kick, bass, drums & perc, hats & cymbals, claps & snares,
  leads, screeches, chords, pads, piano, vocals, FX, atmos, sends) by its name (hard dance vocabulary, English +
  Dutch) and, when the name says nothing ("Insert 12"), by its sound. Sound-only guesses are marked for a look.
- Recognised for you: the master (also unnamed, by its sound), buses (a bus of one kind of sound is used instead of
  its tracks so its processing stays; a mixed bus is replaced by its tracks), send effects, silent tracks,
  sidechain/ghost triggers, doubled tracks.
- Review list: change stems, switch tracks on/off, listen, pick the master. Corrections are learned per name.
- Templates: Full, Label delivery, DJ edit (5 stems), Ghostproduction (+ master), Remix pack; tick stems off,
  kick + bass together, sends with their stem / own stem / in FX; save your own.
- Export: same length and start for every stem, "Artist - Title - 01 KICK - 150 BPM - F#m.wav" (BPM and key from
  the project name or from the audio), 24-bit (TPDF dither) or 32-bit float, clipping warning, sum check against the
  master (perfect / master has its own processing / what is missing or doubled), info.txt, one zip.
- Licensing: 3-day trial, serial SGEN-..., product 7 on www.ephoric.nl (same server as the other plugins).

Code: `Source/engine` (pure C++17: WAV, analysis, classifier, project, zip), `Source/app` (JUCE standalone), `Source/plugin` (the same window as VST3/AU, pass-through, preview through the plugin output),
`tools` (sg_cli, test project generator). Tests: `sg_tests` (engine), `sg_app_check` (real window, screenshots).

    cmake -S . -B build -DSG_BUILD_APP=OFF && cmake --build build && ./build/sg_tests
    ./build/sg_make_test_project /tmp/demo && ./build/sg_cli /tmp/demo
