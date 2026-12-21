# Zyobyte FM1 Open V14

8 tracks, 8 sample slots, 16 FX demos; binary SDK included.

[Workbench and development kit](https://open.m-vave.com/fm1-workbench) · [Official forum](https://forum.m-vave.com)

Use the workbench to update firmware, preview the instrument and manage projects, samples and DX7 voices. Select "Source + SDK" to download the development kit matching the online release. Back up projects, voices and samples before updating, and keep the device powered during writes.

## V14 features

- **DX7 library:** 128 voices in four groups of 32, with the M-VAVE FM1 original V15 factory voices and order. Saved user banks take priority. DX7 single-voice and 32-voice bank SysEx import/export is supported; extension parameters are not handled. Changing the library does not change patches already saved in projects.
- **Track roles:** on SEQ **8/9 TRACK ROLE**, K1 selects NORMAL, PLAY or OFF; K2 selects input MIDI channel 1–16. PLAY retains the track's timbre and held notes across project changes. MUTE/SOLO use the existing controls, with independent NORMAL and PLAY solo groups. PLAY timbre edits are not saved with projects: export a timbre file, or save DX7 voices to the independent library.
- **Step recording:** with the track set to NORMAL, press REC while stopped and play notes. Releasing all played keys advances to the next step, including DRUM 808 and SAMPLER. Overlapping notes share a step; during playback, REC records in time. PLAY tracks are for live performance and do not record notes.
- **Sections and chains:** each track can have up to three sections, A, B and C, and a chain that sets their playback order. See [Steps, pages, sections and chains](#steps-pages-sections-and-chains) for a beginner's guide.
- **Tempo and delay:** internal tempo is 30–300 BPM. Tap Tempo is available on the workbench, with SEQ on the FX DELAY page, or with HOME held while tapping SEQ elsewhere. Delay supports tempo synchronization and fixed times of about 30–2040 ms.

## Steps, pages, sections and chains

The sequencer can play a repeating pattern on each of the eight tracks. A
track might contain a bass line, for example, while another contains drums.
Each track has its own sections, length and chain, so a change to track 1
does not change the chain on track 2.

### From a step to a section

These are the building blocks, from smallest to largest:

1. **Step:** one position where a note or drum hit can be placed. At the
   normal sequencer rate, a step is a sixteenth note: four steps make one
   quarter-note beat. A step can also be empty.
2. **Pattern page:** 16 consecutive steps. In 4/4 time, that is four beats,
   or one bar. The four possible pages cover steps **1–16**, **17–32**,
   **33–48** and **49–64**.
3. **Section:** one version of a track's pattern, named **A**, **B** or
   **C**. A section plays for the track's selected length: 1, 2, 3 or 4
   pattern pages (16, 32, 48 or 64 steps).
4. **Chain:** a playlist of sections for one track. Its entries, called
   **slots**, say which section to play and how many times to play it.

For example, with a two-page length, section A contains steps 1–32. Section B
also contains steps 1–32, but can have different notes. A chain can play A
twice and then B once: that is six pattern pages in total.

**Pattern pages are not the same as SEQ menu pages.** The 16-step ranges
above are parts of the music. Labels such as **3/9 RHYTHM/REC** and
**9/9 SECTIONS / CHAIN** are screens containing controls.

### Set the track's pattern length

1. Press **SEQ** and use **SELECT** to choose a track.
2. Turn **ALGORITHM** to SEQ **3/9 RHYTHM/REC**.
3. Turn **K4 LENGTH** to 16, 32, 48 or 64 steps.

All sections on that track share this length; you cannot set A to 16 steps
and B to 32 on the same track. A different track can have a different length.
While playing, a length change is applied at that track's next loop start;
while stopped, it applies immediately. Shortening a pattern hides the later
steps rather than clearing them.

Use **OCT− / OCT+** on the SEQ screen to move between the available 16-step
pattern pages. The 16 white keys correspond to the steps on the displayed
page. On SEQ **1/9 BASIC**, with recording off, pressing a white key toggles
its step on or off.

### Add and edit sections

A new track starts with **A**. Add B and then C when you want variations;
there can be at most three sections per track.

1. Stop playback, press **SEQ**, and select the track with **SELECT**.
2. Turn **ALGORITHM** to **9/9 SECTIONS / CHAIN**. **K1 EDIT SEC** selects
   the section to edit; initially, only A is available.
3. Hold **SEQ** to open the actions menu. Turn **SELECT** to **ADD SECTION**
   and press **SAVE once**.
4. The new section is selected for editing. It starts as a copy of the
   previously selected section, so you can change a few steps rather than
   build a variation from scratch.
5. Press **SEQ** to return to the sequencer. To choose another edit section,
   turn **ALGORITHM** back to **9/9** and use **K1**.

If A was the only section, the first addition creates B; another addition
creates C. **ADD SECTION** does not ask for a second confirmation: pressing
SAVE twice can add both B and C. **COPY SECTION** in the same menu also
creates a new section from the selected one; it does not overwrite an
existing section, and needs a free section position.

To delete a section, select it with K1, hold SEQ, choose **REMOVE SECTION**
and press SAVE twice to confirm. A cannot be removed. If B is removed while C
exists, C becomes B. Chain entries referring to the removed section are
changed to A; check the chain afterward.

### Chains and slots

A **chain** is an ordered list, like a playlist. Each **slot** is one entry
in that list, not a step or a pattern page. A slot contains a section letter
and a repeat count from 1 to 16. The count is the number of **whole section
plays**, including the first play. A track's chain can have up to 16 slots;
it need not use them all.

On SEQ **9/9 SECTIONS / CHAIN**:

| Control | Meaning |
|---|---|
| **K1 EDIT SEC** | Which existing section receives step edits. This does not select a chain slot. |
| **K2 CHAIN SLOT** | Which playlist entry you are inspecting or editing. `1/16` means position 1 of a possible 16, not that 16 entries exist. |
| **K3 SLOT SEC** | Which existing section the selected slot plays. |
| **K4 REPEATS** | How many times that slot plays its section before advancing. |

For example, with a two-page section length:

| Slot | Section | Repeats | Result |
|---|---|---:|---|
| 1 | A | 2 | Play both pages of A twice: four pages. |
| 2 | B | 1 | Play both pages of B once: two pages. |

In LOOP mode, the resulting order is **A, A, B, A, A, B, ...**. One slot
can therefore represent several section plays; a chain can also contain
multiple slots referring to the same section.

To add the next slot, select its position with K2 and turn K3 to assign a
section. Slots must be added in order: you cannot skip directly from slot 1
to slot 4. Alternatively, hold SEQ and choose **INSERT CHAIN SLOT**: it
inserts the currently selected edit section before the selected slot, or at
the end if the next empty position is selected. Use **REMOVE CHAIN SLOT** to
remove the selected entry; press SAVE twice to confirm. Later entries move
forward to close the gap. These actions change the playlist, not the section
patterns themselves.

### Chain modes

The mode controls what happens to the playlist. Hold **SEQ**, choose
**CYCLE CHAIN MODE**, and press **SAVE once** to advance to the next mode.
Press SAVE again to continue cycling. The menu item shows the current mode in
brackets; it is also shown at the top of SEQ 9/9.

| Mode | Behavior | Example with slots A × 1, B × 1 |
|---|---|---|
| **SINGLE** | Repeat the active section rather than advance through the chain. On playback start, the first slot determines the starting section; with an empty chain, it is A. | A, A, A, ... |
| **LOOP** | Play each slot in order, then return to the first slot. | A, B, A, B, ... |
| **HOLD** | Play each slot in order, then keep repeating the final section. | A, B, B, B, ... |

If SINGLE is selected while a section is already playing, that active
section is the one repeated. The slot repeat counts control advancement in
LOOP and HOLD; SINGLE keeps repeating its active section.

### Try an A/B loop

Starting with a track containing only A and its default one-slot chain:

1. Stop playback, select the track, and set its length to **16 steps** on
   SEQ 3/9. Make a few steps in A on SEQ 1/9.
2. Hold SEQ, choose **ADD SECTION**, and press SAVE once. B is created as a
   copy of A and selected for editing.
3. Press SEQ to return, then change a few steps to make B different.
4. Turn ALGORITHM to **9/9**. Set **K2 CHAIN SLOT** to `2/16`; turn
   **K3 SLOT SEC** to B. This adds the second slot. Leave **K4 REPEATS** at
   1; the default first slot is A with one repeat.
5. Hold SEQ, choose **CYCLE CHAIN MODE**, and press SAVE until it shows
   **(LOOP)**. Press SEQ to return, then press **PLAY**.

You should hear one 16-step page of A, then one of B, repeating. To hear
**A, A, B, B**, set each slot's K4 repeat count to 2. To hear **A, B, B,
B, ...**, leave both counts at 1 and choose HOLD instead.

### What is playing, and what am I editing?

On SEQ 9/9, the top line shows **EDIT**, **PLAY** and **NEXT**:

- **EDIT** is the section selected by K1 for step edits.
- **PLAY** is the active section.
- **NEXT** is the section planned for the next section boundary. It can be
  the same letter when a section is repeating.

These can differ. Selecting B for editing does not by itself put B in the
chain or make it play. While playback runs, the step display follows the
playing section; stop playback to inspect the selected edit section. Section
changes occur at the end of the track's full configured length, not after
every 16-step page unless the length is 16. Tracks with different lengths
can therefore change sections at different times.

Sections and chains are part of the project. Save the project when you want
to keep your changes, and export a backup before updating firmware; see
[Updates and compatibility](#updates-and-compatibility).

## MIDI

FM1 accepts DIN, USB and BLE MIDI input, with USB/BLE output. Default input channels 1–7 address tracks 1–7; channel 10 addresses track 8. Change each input channel on TRACK ROLE.

- **5/9 SYNC / LOOP:** select internal or external clock, tempo, loop length and clock input.
- **6/9 MIDI TRACK:** select SEQ/ARP LOCAL, BOTH or MIDI output, output channel, output ports and physical KEY OUT.
- **7/9 MIDI ROUTING:** configure LOCAL, CLK OUT and MIDI Thru. For DAW monitoring with Local Off, enable KEY OUT and select the output ports.

MIDI preferences are saved independently of projects. The browser simulator previews these settings without sending performance MIDI to external ports; configure the instrument on its panel. MIDI Clock, Start, Continue, Stop and Song Position Pointer input are supported. Clock loss stops synchronized playback.

## Updates and compatibility

V13 can update to V14. The workbench supports returning to original V15 and migrating from compatible third-party firmware. The standard FM1 update protocol remains available. Compatibility has been checked with selected firmware versions; it is not a guarantee for every third-party release.

Firmware switching does not make project and sample formats interchangeable. Keep exported backups for rollback. Older firmware may not support V14 track preferences, the independent voice library or synchronized/extended delay settings.

The three-section project format is not compatible with older project records. Updating replaces the previous project/sample Flash layout; export projects and back up samples before installing it.

To back up the independent voice library, read and export groups A–D separately. Project files do not contain sample audio. Restore custom samples from their sample bank backup; writing the built-in sample bank replaces the current samples.

The eight sample slots share about 17.4 seconds of new sample storage. Back up existing samples before updating because the sample Flash offset changes. Banks larger than the writable limit remain readable at the new offset and may need to be reduced before writing the independent DX7 library.

The three-section build adds 13,568 bytes of static BSS versus the single-section baseline; runtime heap is 234,348 bytes (minimum required: 49,152). Each added section stores 2,048 bytes of step data and 512 bytes of parameter locks per eight-track project, plus the same 2,560 bytes in the runtime section buffers. The serialized project grows from 4,064 to 9,464 bytes and uses three 4 KiB sectors. Eight save slots are retained. The sample region is reduced by 49,152 bytes to fit the firmware image and new records.

## Build

Requires Windows x64, PowerShell, `curl.exe` and `tar.exe`. Firmware builds require **JieLi Windows toolchain 2.5.3**, which includes PI32v2 clang 4.0.1. [Download the 2.5.3 installer from JieLi](https://jl-update.oss-cn-shenzhen.aliyuncs.com/2.5.3.exe) and follow the [installation guide](https://doc.zh-jieli.com/Tools/zh-cn/dev_tools/dev_env/jl_toolchain.html). Set `FM1_PI32_TOOLCHAIN` to its `pi32` folder containing `bin/clang.exe` (normally `C:\JL\pi32`). FM1 continues to use the `r3` CPU target.

The build checks all 22 toolchain files against `sdk/manifest.json`. Older V14 kits were pinned to 2.5.2 and reject 2.5.3; update the complete source + SDK kit together, keeping the manifest checks enabled. For this revision, the expected SHA-256 of `pi32/bin/clang.exe` is `d4bc97cf421c1ccc373dd8924ce88720ff7457b3f1478d15df4aeda6ae923bce`.

For a local web preview:

~~~powershell
.\tools\Build-Web.ps1 -LocalPreview
~~~

For distribution builds, first set `FM1_SOURCE_URL` to the HTTPS URL of the matching source archive, including your changes, licenses and build/install scripts. Then run:

~~~powershell
.\build.bat --web
$env:FM1_PI32_TOOLCHAIN = 'C:\JL\pi32'
.\build.bat --package
~~~

In VS Code, run **Terminal → Run Task** and choose **Build web preview** or **Build package**.

For a local firmware build without a distribution source URL, run `./sdk/Build.ps1 -FirmwareOnly -Toolchain 'C:\JL\pi32'`. A moving GitHub `tree/main` page is not a matching source archive for distribution.

The web version builds from the included C sources. Its first build downloads WASI SDK 27; set `FM1_WASI_SDK` to reuse an installation. Outputs are `build/preview/index.html`, `build/dx7/generated/FM1_ZYOBYTE_OPEN.fwsc` and `build/zyobyte-web/FM1-Zyobyte-Open-Source.html`.

The [per-track tuning API](app/instrument.h) supports custom tuning; a dedicated tuning editor is not included.

## License

APP: [GPLv3 with the FM1 SDK linking exception](LICENSE.md). The device engine is supplied as a binary SDK with separate terms. Retain the applicable [SDK terms, third-party licenses and contributor notices](THIRD_PARTY.md) when distributing builds.
