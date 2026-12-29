# FtheBand

Free software under the GNU AGPL v3. Source code: https://github.com/thenotagjesus/ftheband (see `SOURCE.txt`).

Version 0.2.2-beta. On first run FtheBand copies your saved settings, session and log from the old `%APPDATA%\SessionJam\` folder (`~/.config/SessionJam/` on Linux) into `Ftheband\`; the old folder is left untouched. Recordings now go to `Music/Ftheband Takes`; takes already saved in `Music/SessionJam Takes` are not moved.

A play-along jam app with an adaptive backing band and per-track stem recording. See DESIGN.md for the architecture and roadmap.

**Public beta:** download the Windows build from the [v0.1.0-beta release](https://github.com/thenotagjesus/ftheband/releases/tag/v0.1.0-beta). Ideas and suggestions go in [Discussions](https://github.com/thenotagjesus/ftheband/discussions), bugs in [Issues](https://github.com/thenotagjesus/ftheband/issues). FtheBand is free and open source (AGPL-3.0-only); pay what you want (suggested $3), and 50% of earnings go to cancer charities. The exe is not code-signed yet, so Windows SmartScreen or Smart App Control may warn about it.

## Build (Windows 11, VS Build Tools 2022, CMake, Ninja, git)
```powershell
.\build.ps1            # Release, ASIO ON (Steinberg ASIO SDK auto-downloaded), log in build.log
.\build.ps1 -NoAsio    # WASAPI/DirectSound only
.\build.ps1 -AsioSdk C:\sdk\ASIOSDK   # use a local SDK
```
The output is `build\Ftheband_artefacts\Release\FtheBand.exe`. To make a release zip (`dist\FtheBand-0.2.2-beta-win-x64.zip`) run `.\tools\package-win.ps1 -Commit <git-hash>` (the hash is stamped into `SOURCE.txt`; it is read from git if you omit it): it builds, downloads the nine CC0 sample packs listed in `catalog\packs.json` (cached in `%LOCALAPPDATA%\Ftheband-pack-cache`, every file checked against its SHA-256) and lays everything out next to `FtheBand.exe` (see "What is in the zip" below). Use `-NoBaseSamples` to leave out the base drum/bass/keys set, or `-PackCache <dir>` to choose the cache folder. JUCE 8.0.8 is fetched by CMake FetchContent. The ASIO SDK comes from Steinberg's official download (https://www.steinberg.net/asiosdk, dual GPLv3/proprietary licence), pinned to 2.3.4 with a SHA-256 check.

### Plug-in hosting (VST3 / VST2 / VST1)
- **VST3** hosting is always built in, on Windows and Linux.
- **VST2** hosting is optional because Steinberg no longer distributes the VST2 SDK. If you have a copy, use `.\build.ps1 -Vst2Sdk C:\path\to\vst2sdk`, or `-DENABLE_VST2=ON -DVST2_SDK_DIR=...` with CMake. The folder must contain `pluginterfaces/vst2.x/aeffect.h`.
- **VST1** plug-ins are loaded through the same VST2 host, since VST 1.x is a subset of the 2.x ABI. They therefore need `ENABLE_VST2` too.

## Build (Linux)
```bash
sudo apt install build-essential cmake libasound2-dev libjack-jackd2-dev libfreetype6-dev libfontconfig1-dev \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libgl1-mesa-dev libcurl4-openssl-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
```
ASIO is always off on Linux.

## Credits and licence notes

- Wurlitzer EP200 samples by Greg Sullivan (http://www.sullivang.net/), SFZ mapping by kinwie, from https://github.com/sfzinstruments/GregSullivan.E-Pianos, licensed under **Creative Commons Attribution 3.0 Unported** (https://creativecommons.org/licenses/by/3.0/). Full credit in `CREDITS.md` and `samples\CREDITS.txt` in the zip.
- Drums, bass, organ, strings and the other packs are CC0 1.0 (Karoryfer Samples, Versilian Studios and others, see `CREDITS.md`).
- Built with JUCE 8.0.8 (AGPLv3). Bundled-library notices are in `THIRD-PARTY-NOTICES.md`.
- Source offer (AGPLv3): `SOURCE.txt` and https://github.com/thenotagjesus/ftheband

## What is in the zip
```
FtheBand.exe
README.md  DEMO-README.txt  LICENSE  LICENSING.md  CREDITS.md  THIRD-PARTY-NOTICES.md  SOURCE.txt
samples\            base sample set + samples.map          (loaded automatically, no download needed)
samples\packs\<id>\ the 9 bundled CC0 packs, each with pack.map + pack.json + its licence/credits
```
Unzip anywhere and run `FtheBand.exe`; it finds `samples\` next to itself. There is also a per-user installer (`FtheBand-<version>-Setup.exe`, no admin rights) built from `tools\installer.iss`. Plain install/demo steps are in `DEMO-README.txt`. First run seats the four-chair band (Drums, Bass, Keys/EP, Percussion) and works with no ASIO driver via built-in low-latency Windows Audio. The **Get more sounds** tab lists the bundled packs as *installed, bundled*. Packs you download later go to `%APPDATA%\Ftheband\samples` and never replace a bundled pack with the same id. The CC0 packs need no attribution, but their credits are kept in `CREDITS.md` and shown in the app's About tab anyway.

## Audio setup: pick one (Windows)
FtheBand never needs a third-party driver. In order of preference when you have not chosen anything yet:
1. **ASIO4ALL**, if it is installed (see below): lowest latency with USB guitar cables.
2. **Built-in low-latency mode** (Audio tab → *Low latency (built-in, no ASIO needed)*): FtheBand's own ASIO alternative. It opens Windows Audio **Exclusive Mode** on the output at the smallest buffer that stays clean (starts at 128 samples at 48 kHz and steps up to 256/512/1024 by itself if it glitches during the first 30 seconds), and falls back to *Windows Audio (Low Latency Mode)* and then ordinary shared Windows Audio. The guitar input runs on its own clock and is drift-corrected into the output clock, exactly as with the shared mode, so a USB cable and a separate sound card still work together. Exclusive mode takes the output device for itself, so other programs are silent on it while FtheBand runs.
3. **Shared Windows Audio**: always works, but with the most delay. It uses the real Windows default output; if that device cannot be opened (for example an HDMI/DisplayPort monitor output), FtheBand tries every other output in turn (monitors last) and writes what it chose to the log.

### Free ASIO drivers
- **ASIO4ALL v2**: download from **https://asio4all.org** (https://asio4all.eu redirects there). It is freeware but its licence does not allow redistribution, so it is **not** included in this zip.
- **FlexASIO** (MIT licence, https://github.com/dechamps/FlexASIO): FtheBand does **not** bundle any installer. The Setup check (Audio tab, and once at first start) lists what is missing; its button can download the official `FlexASIO-1.10b.exe` from the FlexASIO GitHub release (SHA-256 checked) after you confirm. It is **optional and never installed automatically**. To use it, click **Setup check** on the Audio tab, then the FlexASIO download button, and confirm. FtheBand does not change anything on your system otherwise. Its licence and those of the libraries it is built from are in `THIRD-PARTY-NOTICES.md`.

*ASIO is a trademark and software of Steinberg Media Technologies GmbH. FtheBand is not ASIO-certified, and is not endorsed by or affiliated with Steinberg, ASIO4ALL or FlexASIO. It hosts third-party ASIO drivers using Steinberg's ASIO SDK, which is used under its GPLv3 option (see LICENSING.md).*

*VST is a registered trademark of Steinberg Media Technologies GmbH. FtheBand is not endorsed by or affiliated with Steinberg.*

## ASIO4ALL setup (recommended on Windows if you already use it)
1. Download and install **ASIO4ALL v2** from https://asio4all.org (https://asio4all.eu redirects there).
2. Close any other app that uses audio, then launch FtheBand. It picks the "ASIO4ALL v2" device automatically at 48 kHz with a 64–128 sample buffer (Windows only; ASIO code is behind `JUCE_WINDOWS`).
3. Open the ASIO4ALL panel: FtheBand → **Audio** tab → **Control Panel**, or the green ASIO4ALL tray icon.
4. Click the wrench icon to switch to *Advanced view*, then:
   - Enable (power button on) your **USB guitar interface** (e.g. a USB guitar cable) and expand it. Enable its **input** (mono, 48 kHz).
   - Enable **Realtek(R) Audio** and enable only its **outputs** (speakers/headphones). Disable Realtek inputs so the mic doesn't take input channel 1.
   - Disable every other device.
5. Set **ASIO Buffer Size** to 128 samples (try 64 if you hear no crackles). If you get crackles, raise it to 256. Leave "Allow Pull Mode" on, and try "Always Resample 44.1kHz <-> 48kHz" off.
6. On FtheBand's **Audio** tab, make sure **input channel 1** is the USB guitar interface and outputs 1+2 are the Realtek.

The cable and the Realtek have separate clocks, so expect a possible occasional click on long takes. FlexASIO is an alternative (optional download from the Setup check). Without any ASIO driver, the app uses the built-in low-latency mode above (or shared WASAPI if that cannot open) with the USB guitar interface as input.

## Amp sims, effects and VST instruments (two slots per chair)

There is no inserts page. Every chair card on the **Band** tab has **two VST slots (A, then B)**
under it — including the **Guitar** card, which is your own instrument as a chair.

1. On the **Band** tab, click **Plug-ins...**, then **Options... → Scan for new or updated VST3
   plug-ins** (or use "Scan for VST3 plug-ins..." in any slot's menu). The scan starts with the
   default folders (`C:\\Program Files\\Common Files\\VST3`; on Linux `~/.vst3`, `/usr/lib/vst3`,
   `/usr/local/lib/vst3`). Add your own folders in that prompt; they are remembered. On a VST2
   build there is also a VST scan option, so you can add your `VstPlugins` folder.
2. The plug-in list is saved to `%APPDATA%\\Ftheband\\plugins.xml`. A plug-in that crashes the
   scanner is blacklisted on the next scan.
3. Click a slot (A/B under a chair), choose **Load plug-in**, and pick an effect or instrument.
   Its editor opens in its own window; **Edit** reopens it; each slot has a **Bypass** toggle.
   No third-party plug-ins are bundled.
4. **Guitar chair = audio effects** (e.g. NAM in A, delay in B). Signal: guitar → Guitar A → B →
   monitor and the **GuitarFX stem (wet, stereo)**. The **GuitarDI stem is always dry**, so you
   can re-amp it later.
5. **Band chairs = MIDI instruments or effects.** A slot can host a VST3 *instrument*: it receives
   that chair's MIDI (the exact notes the chair plays, generative or from an imported arrangement)
   and generates the chair's audio, replacing the built-in sampler. Put the instrument in **A**
   and an effect under it in **B** — e.g. an acoustic-guitar instrument + chorus, or a bass
   instrument + compressor. Compatible examples: **Ample Guitar M series** and **Ample Bass**
   (VST3; licensed separately from Ample Sound, **not bundled** — install and activate your own
   copy, then scan). Any VST3 instrument that accepts MIDI note on/off works the same way.
   With no instrument loaded, the instrument bypassed, or a load failure, the chair falls back
   to its built-in sampler automatically. An instrument loaded on the Guitar chair receives no
   MIDI (that chair is audio-only).

   **Modern free VST instruments that fit the chairs** (examples, not endorsements; each is
   **user-licensed and not bundled** — download, install and activate your own copy from the
   maker, then scan; FtheBand's built-in samples remain the fallback):

   | Chair | Free instruments |
   |---|---|
   | Bass | **Ample Bass P Lite** (Ample Bass series) |
   | Acoustic / electric guitar | **Ample Guitar M Lite** (Ample Guitar M series), Ample Guitar LP Lite |
   | Keys / EP / piano | **Spitfire LABS**, **Keyzone Classic**, **Dexed** (FM EP/synth) |
   | Organ | **CollaB3** (tonewheel organ) |
   | Synth (incl. dark industrial) | **Vital**, **Surge XT**, Dexed |
   | Strings / pads | Spitfire LABS, Vital, Surge XT |
   | Drums | **MT Power Drum Kit**, **Steven Slate Drums Free (SSD Free)** |
   | Guitar amp (Guitar chair effect) | **Neural Amp Modeler (NAM)** |
6. Chair stems are **stereo** (per-drum pan + room layer, post-plug-ins); GuitarFX is stereo wet,
   GuitarDI mono dry, Mic mono. Guitar plug-in latency is shown on the Band tab and compensated
   in the stems; a chair plug-in with latency delays only that chair. While a plug-in is being
   swapped, the dry signal is delayed by the same latency so the sound does not jump.
7. Loaded plug-ins, their full state, instrument/effect kind and bypass settings are saved in
   `%APPDATA%\\Ftheband\\session.xml` and restored at launch. Old sessions migrate: the old
   **Input** insert becomes **Guitar A** and **Insert 2–5** become each chair's **A** slot,
   bypass and order preserved; B slots start empty.

**Groove library:** the Band tab's **Groove** selector and **Library blend** crossfade the
authored drum groove with patterns derived from the Groove MIDI Dataset (CC BY 4.0; see
`docs/groove-library.md` and CREDITS.md). Auto picks a source performance by style + named
drummer; blend 0 is the authored groove only.

## Use
**Jam tab.** Pick your instrument (**Bass VI** is the default; also Guitar, Guitar drop D and 4-string bass) and your
**Tuning** (Standard, -1 semitone, -2 semitones, Drop D, or Custom cents). Then press **Start session**:
1. **Learn noise** (about 1 s): keep your hands off the strings. The app measures the noise floor and sets the noise gate
   and up to 3 hum notches (mains hum and its harmonics). You can rerun this any time with **Learn noise**.
2. **Count in:** play four even strums or hits. The band locks to that tempo and phase (tempos above 160 BPM are
   read as eighth notes and halved). If you don't count in, the band uses the **fallback tempo** from the Band tab.
3. Play. The band follows your chords (it lands changes on the next beat), your tempo and your intensity. It breaks
   down when you stop and comes back in on the next downbeat.

- **Tuning** only sets the display ("Shape as fingered" names the chord shape you are fingering) and the pitch-search
  range. Chord and key detection always use the *sounding* pitch, so a mis-set tuning never changes what the band plays.
- **Strangle** (Bass VI only) is for heavy low-string playing; it is also auto-detected and the status line shows the
  result.
- **Bass VI** is treated as a super-low *guitar*: the low pitch range is used for detection, and chords, low power chords
  and riffs are all expected. The band's bass chair plays normally by default. Two optional toggles, both off by default:
  **Bass chair octave up** (the bass moves up an octave and plays sparse roots and fifths) and **Mute bass chair**.

**Band tab:** this holds the style (Rock, Funk, Blues, Ballad, or Metal: tight double-kick and root-locked chug bass that follow how hard you pick), fallback tempo, master, band and input level, auto-level, humanize/swing/layback, a **Drummer** selector (nine named drummers: kit + groove + personality, from Vintage and Rusty Rock to Brushes and Jazz Ride), the **Guitar** chair card (your instrument: level, monitor, two VST slots), and up to 4 **band chairs** (Drums, Bass, Keys/EP, Percussion), each with a role, gain, mute, solo and two VST slots (instrument and/or effects, see above), plus the Groove selector and Library blend. **Audio tab:** device setup.

**MIDI arrangements:** on the Jam tab below Record stems / Open takes, **Import MIDI Arrangement** loads a .mid song. The MIDI file is the authority: tempo, bars and chords come from the file and the band locks to it instead of following the guitar away from the song. Modes are Exact Song, Hybrid (per-chair MIDI/generative/off) and MIDI-guided jam (the band improvises over the song form), with loop, count-in, tempo scale, transpose, seek and **Mute my part** for the guitar/lead track.
**About tab:** version, licence, credits, and a Donate link if one is configured.

**Record stems** writes aligned 24-bit WAVs (GuitarDI mono dry, GuitarFX stereo wet, one stereo stem per chair, Mic mono when present) to `Music/Ftheband Takes`.
All settings are saved in `session.xml` (`%APPDATA%\Ftheband\` on Windows, `~/.config/Ftheband/` on Linux):
instrument, tuning, cents, strangle, mute-bass-chair, style, fallback BPM, monitor, gains, UI scale, the chairs,
the audio device and the plug-in chain. To show a Donate link on the About tab, set `donateUrl="https://..."` on the root
`<Session>` element. It is empty (hidden) by default.

**4K / scaling:** the window is 1280x720 logical pixels, which is 3840x2160 at 300 %. Every tab scrolls rather than
clipping when the window is smaller. Set `uiScale="0.8"` in session.xml to force a scale (0 = automatic).

## Sample library
CMake downloads the band samples at configure time from pinned commits (see CREDITS.md) into `assets/samples/`. If the
download fails, the band falls back to synthesised voices.

## Command-line tools (offline, no audio device)
| Command | What it does |
|---|---|
| `FtheBandCli --eval [csv]` | Chord-follow evaluation on synthesised guitar (tunings x tempos x noise/hum); `SJ_QUICK=1` runs a small subset. |
| `FtheBandCli [--instrument bassvi] [--tuning down1\|--cents -30] --analyze take.wav` | Report on a real take: level, learned noise and hum notches, strangle detection, tempo, key, and the chord timeline. |
| `FtheBandCli --render-demo <style> <bpm> <key> <sec> out.wav` | Render a synthesised player and the band, plus `.log.txt`, `.truth.txt` and stems. |
| `FtheBandCli --instrument bassvi --jam take.wav <style> out.wav [bpm]` | Render the band jamming to a real take. |
| `"FtheBand" --engine-test take.wav outdir <block>` | Stream a take through the **real** audio callback (AudioEngine) at the given block size; writes stems and `mix.wav` and reports drops. |
| `"FtheBand" --screens dir` | Render every tab to PNG at 1280x720, 1280x720@3x, 1920x1080 and 960x600 (use `xvfb-run -a` on headless Linux). |
| `tools/check_mix.py mix.wav stems/ log.txt [--key "F minor"]` | Objective checks: clicks, drum timing vs the grid, and bass notes vs the sounding chord (and key). |
| `tools/follow_check.py demos/demo-rock 120` | Band chord accuracy and latency vs the truth file of a rendered demo. |

## Code signing policy
Releases are **not code-signed yet**, so Windows SmartScreen or Smart App Control may warn about `FtheBand.exe` or block it until signing is in place.
Free code signing through [SignPath Foundation](https://signpath.org/) (certificate by SignPath Foundation, service by [SignPath.io](https://about.signpath.io/)) is planned.
Once it is in place, only `FtheBand.exe`, built from this repository by [GitHub Actions](.github/workflows/release.yml), will be signed, and every release will be approved by hand.
Team roles (author, reviewer, approver): [thenotagjesus](https://github.com/thenotagjesus). Planned policy, including how releases are built and verified: [docs/CODE-SIGNING.md](docs/CODE-SIGNING.md).
Privacy: this program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it
(the only network use is the *Get more sounds* tab, when you press Refresh catalog or Install).

## Licence
AGPL-3.0-only (see LICENSE and LICENSING.md). Sample credits are in CREDITS.md and on the About tab.

## Windows: USB guitar interface + ASIO4ALL (clock drift)

The USB guitar cable and the PC's Realtek output run on separate clocks. If one ASIO4ALL device aggregates
both, the clocks drift apart and after a few minutes you hear static. FtheBand avoids this by keeping
the two devices separate:

* **Output:** ASIO4ALL, output only. In the ASIO4ALL panel, **enable Realtek only and disable the USB guitar interface
  cable**. (WASAPI output works too, with more latency.)
* **Input:** the USB guitar cable opens as its own WASAPI input-only device (shared mode, 48 kHz) on its own
  thread ("split input"). A drift-tracking resampler bridges it to the output clock. It uses a FIFO
  at about 2-3 blocks, a PI-controlled ratio within ±500 ppm, 6-point Lagrange interpolation and
  phase-aligned crossfades for recovery. It never inserts silence.
* Split input turns on automatically whenever the input and output are different physical devices
  (Settings → Audio → "Split input (auto)"). The status line shows the FIFO fill, the ppm estimate and the xrun count.
* The drift log is at `%APPDATA%\Ftheband\drift.log` (1 line/s; it rotates at 4 MB). A steady ppm of a few
  tens to hundreds is normal. A warning appears if the estimate stays above 450 ppm for more than 10 s.
* The split input adds about 27-35 ms of latency (offline test: 28 ms at a 128-sample output block).

## Latency and microphone (v0.4)

* Split-input FIFO is adaptive: it starts safe, learns the input jitter for ~8 s, then settles at the smallest safe target
  (e.g. ~17 ms instead of 28 ms with a 480-sample WASAPI input). Audio tab: "Low-latency input mode" tries WASAPI
  IAudioClient3 at the smallest period first (falls back automatically); "Output buffer" picks the ASIO/WASAPI buffer (64-128 recommended).
* The Jam tab shows FIFO + driver in/out + insert latency = total. Recorded stems are delay-compensated for plug-in (PDC) and round-trip latency;
  Use "Recording trim" if your takes are still offset.
* Microphone: pick it on the Audio tab; gain, meter and "Monitor mic" (default off) on the Jam tab. It is recorded as its own
  sample-aligned "Mic" stem and never feeds the chord/tempo follower.
