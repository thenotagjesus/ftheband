FtheBand - quick install and demo
=================================

INSTALL (pick one)
------------------
Installer: run FtheBand-Setup.exe. It installs for your user only (no admin
password), puts a shortcut on the Desktop, and can launch FtheBand at the end.
Zip: unzip anywhere (for example Documents\FtheBand) and run FtheBand.exe.
Keep FtheBand.exe and the samples folder together.

Windows may show a SmartScreen warning because the app is not code-signed yet.
Choose "More info" then "Run anyway" if you trust where you got it.

FIRST DEMO (2 minutes, no guitar needed)
----------------------------------------
1. Launch FtheBand. First run opens with the full band already seated:
   Drums, Bass, Keys/EP and Percussion.
2. Audio tab: leave the device as picked. With no ASIO driver installed it
   uses built-in low-latency Windows Audio (WASAPI), which is fine for a demo.
   Check the output is your speakers/headphones.
3. Jam tab: press Start session, then play guitar if you have one plugged in.
   Count in with four even strums and the band locks to your tempo and chords.
   No guitar? Import a MIDI file instead (below) and the band plays the song.
4. Band tab: try the Drummer selector (nine named drummers) and chair roles.

MIDI SONGS
----------
Jam tab, below Record stems / Open takes: Import MIDI Arrangement.
The MIDI file is the authority - tempo, bars and chords come from the file and
the band locks to it. Modes: Exact Song (plays the file), Hybrid (mix file and
generative chairs), MIDI-guided jam (band improvises over the song form).
"Mute my part" silences the guitar/lead track so you play it.

INSERTS (effects)
-----------------
Inserts tab: Input is your guitar, Insert 2-5 are the four band chairs.
Load a VST3 plug-in into any of them (scan first with Plug-ins...).
No third-party plug-ins are bundled; add your own free ones if you want.

GOOD TO KNOW
------------
- Everything needed is in the package: sample packs (CC0, credits in
  CREDITS.md and samples\CREDITS.txt).
- Settings and session live in %APPDATA%\Ftheband\session.xml.
- Record stems writes per-chair WAVs to Music\Ftheband Takes.
- Free software, AGPL-3.0. Source: https://github.com/thenotagjesus/ftheband
