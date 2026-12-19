/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "internal.h"
#include <string.h>

static struct groove_step pattern[NUM_SECTIONS][GROOVE_TRACKS][GROOVE_STEPS];
static uint8_t lengths[NUM_SECTIONS][GROOVE_TRACKS];
static uint64_t active[NUM_SECTIONS][GROOVE_TRACKS];
static struct groove_parameter_lock section_locks[NUM_SECTIONS - 1][GROOVE_LOCKS];
static uint8_t edit_section[GROOVE_TRACKS];
static uint8_t chain_slots[GROOVE_TRACKS][GROOVE_CHAIN_SLOTS];
static uint8_t chain_lengths[GROOVE_TRACKS], chain_modes[GROOVE_TRACKS];
static unsigned tempo = 120, clock_mode;
static struct {
    uint32_t last;
    uint16_t interval[4];
    uint8_t armed, count, next;
} tap_tempo; /* Control-owned; never consulted by the audio owners. */
static struct groove_sequence_options options;
static struct clock_state {
    uint32_t phase, age, intervals, random;
    uint32_t gate[GROOVE_TRACKS];
    uint16_t measured_tempo, click;
    uint8_t playing, first, seen, lost, measured, tick, pulse, countdown;
    uint8_t next[GROOVE_TRACKS], current[GROOVE_TRACKS], length[GROOVE_TRACKS];
    uint8_t section[GROOVE_TRACKS], chain_index[GROOVE_TRACKS], started[GROOVE_TRACKS];
    uint8_t tied[GROOVE_TRACKS], held[GROOVE_TRACKS][8];
} sequence_clock, saved_clock;
static struct {
    uint32_t word;
    uint8_t positions[GROOVE_TRACKS];
    uint8_t sections[GROOVE_TRACKS], next_sections[GROOVE_TRACKS];
} published;
enum { PERIOD = FM1_SAMPLE_RATE * 60U };
static const uint8_t common_chords[][8] = {
    {3, 4, 7}, {3, 3, 7}, {4, 4, 7, 11}, {4, 3, 7, 10},
    {4, 4, 7, 10}, {3, 2, 7}, {3, 5, 7}, {3, 3, 6},
    {3, 4, 8}, {2, 7}, {2, 12}, {4, 4, 7, 14}
};

__attribute__((cold, minsize)) const char *groove_sequence_chord_name(unsigned id)
{
    static const char *const names[] = {
        "MAJOR", "MINOR", "MAJ7", "MIN7", "DOM7", "SUS2",
        "SUS4", "DIM", "AUG", "FIFTH", "OCTAVE", "ADD9"
    };
    if (!id || id > GROOVE_CHORDS || !options.chord[id - 1][0]) return "SINGLE";
    for (unsigned i = 0; i < sizeof common_chords / sizeof common_chords[0]; ++i)
        if (!memcmp(options.chord[id - 1], common_chords[i], 8)) return names[i];
    return "CUSTOM";
}

void groove_sequence_defaults(struct groove_sequence_options *o)
{
    memset(o, 0, sizeof *o);
    o->version = 4;
    memcpy(o->chord, common_chords, sizeof common_chords);
    memset(o->lock, 255, sizeof o->lock);
}
static struct groove_parameter_lock *locks_for_section(unsigned section)
{
    return section ? section_locks[section - 1] : options.lock;
}
static FM1_DSP_CODE const struct groove_parameter_lock *const_locks_for_section(unsigned section)
{
    return section ? section_locks[section - 1] : options.lock;
}
void groove_sequence_sections_init(struct groove_project *p)
{
    if (!p)
        return;
    memset(&p->sections, 0, sizeof p->sections);
    p->sections.version = 1;
    for (unsigned section = 1; section < NUM_SECTIONS; ++section) {
        memcpy(p->sections.step[section - 1], p->step, sizeof p->step);
        for (unsigned track = 0; track < GROOVE_TRACKS; ++track)
            p->sections.sequence_pages[section - 1][track] =
                p->preset[track].sequence_pages;
        memcpy(p->sections.lock[section - 1], p->sequence.lock,
               sizeof p->sequence.lock);
    }
    for (unsigned track = 0; track < GROOVE_TRACKS; ++track) {
        p->sections.chain_length[track] = 1;
        p->sections.chain_mode[track] = GROOVE_CHAIN_SINGLE_LOOP;
    }
}
static int sequence_locks_valid(const struct groove_project *p,
                                const struct groove_parameter_lock *locks)
{
    for (unsigned i = 0; i < GROOVE_LOCKS; ++i) {
        const struct groove_parameter_lock *l = &locks[i];
        if (l->track == 255)
            continue;
        if (l->track >= GROOVE_TRACKS || l->step >= GROOVE_STEPS || l->value > 127)
            return 0;
        unsigned type = p->preset[l->track].type;
        unsigned limit = type == GROOVE_DX7 ? 145
                         : type == GROOVE_303 ? 12
                         : type == GROOVE_SAMPLE ? SAMPLE_DRUM_PADS * SAMPLE_DRUM_PARAMS
                         : type == GROOVE_808 ? 1 : 4;
        if (l->parameter >= limit)
            return 0;
        for (unsigned j = 0; j < i; ++j)
            if (locks[j].track == l->track && locks[j].step == l->step)
                return 0;
    }
    return 1;
}
__attribute__((cold, minsize)) int groove_sequence_valid(const struct groove_project *p)
{
    const struct groove_sequence_options *o = &p->sequence;
    if (o->version != 4 || o->swing > 50 || o->metronome > 2 || o->count_in > 1 ||
        p->sections.version != 1)
        return 0;
    for (unsigned c = 0; c < GROOVE_CHORDS; ++c) {
        unsigned n = o->chord[c][0];
        if (n == 1 || n > 8)
            return 0;
        for (unsigned i = 1; i < 8; ++i) {
            if (i < n && (!o->chord[c][i] || o->chord[c][i] > 127 ||
                          (i > 1 && o->chord[c][i] <= o->chord[c][i - 1])))
                return 0;
            if (i >= n && o->chord[c][i])
                return 0;
        }
    }
    for (unsigned section = 0; section < NUM_SECTIONS; ++section) {
        const struct groove_parameter_lock *locks = section
            ? p->sections.lock[section - 1] : p->sequence.lock;
        if (!sequence_locks_valid(p, locks))
            return 0;
        for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
            unsigned pages = section ? p->sections.sequence_pages[section - 1][t]
                                     : p->preset[t].sequence_pages;
            if (pages > 3)
                return 0;
            for (unsigned s = 0; s < GROOVE_STEPS; ++s) {
                const struct groove_step *v = section ? &p->sections.step[section - 1][t][s]
                                                       : &p->step[t][s];
                if (v->note > 127 || v->velocity > 127)
                    return 0;
                if (p->preset[t].type == GROOVE_808 || p->preset[t].type == GROOVE_SAMPLE) {
                    if (v->note & 15U)
                        return 0;
                    if (p->preset[t].type == GROOVE_SAMPLE &&
                        (v->drums >> SAMPLE_DRUM_PADS))
                        return 0;
                } else {
                    unsigned chord = v->drums & 31U;
                    if ((v->drums & 0xc000U) || chord > GROOVE_CHORDS ||
                        (chord && !o->chord[chord - 1][0]))
                        return 0;
                    if (chord && v->note + o->chord[chord - 1][o->chord[chord - 1][0] - 1] > 127)
                        return 0;
                }
            }
        }
    }
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        if (!p->sections.chain_length[t] ||
            p->sections.chain_length[t] > GROOVE_CHAIN_SLOTS ||
            p->sections.chain_mode[t] > GROOVE_CHAIN_HOLD_LAST)
            return 0;
        for (unsigned slot = 0; slot < p->sections.chain_length[t]; ++slot)
            if (p->sections.chain_slots[t][slot] >= NUM_SECTIONS)
                return 0;
    }
    return 1;
}
static __attribute__((noinline, minsize)) void masks(unsigned track)
{
    unsigned pads = groove_pad_count(track);
    for (unsigned section = 0; section < NUM_SECTIONS; ++section) {
        active[section][track] = 0;
        uint64_t bit = 1;
        for (unsigned s = 0; s < GROOVE_STEPS; ++s, bit <<= 1)
            if (pads ? pattern[section][track][s].drums != 0
                     : pattern[section][track][s].velocity != 0)
                active[section][track] |= bit;
    }
}
static FM1_DSP_CODE void release_track(struct clock_state *c, unsigned i)
{
    unsigned track = i;
    for (unsigned d = 0; d < groove_pad_count(track); ++d)
        groove_note(track, groove_pad_note(track, d), 0, 1);
    for (unsigned n = 0; n < 8; ++n)
        if (c->held[i][n] != 255) {
            groove_note(track, c->held[i][n], 0, 1);
            c->held[i][n] = 255;
        }
    c->gate[i] = 0;
    c->tied[i] = 0;
}
static FM1_DSP_CODE void release(struct clock_state *c)
{
    for (unsigned i = 0; i < GROOVE_TRACKS; ++i) {
        release_track(c, i);
        groove_lock_restore(i);
    }
}
static FM1_DSP_CODE void clock_publish(void)
{
    const struct clock_state *c = &sequence_clock;
    for (unsigned i = 0; i < GROOVE_TRACKS; ++i) {
        published.positions[i] = (uint8_t)(c->current[i] | ((c->length[i] / 16U - 1U) << 6));
        unsigned section = c->started[i] ? c->section[i] : chain_slots[i][0];
        unsigned next_slot = c->chain_index[i];
        if (chain_modes[i] == GROOVE_CHAIN_LOOP)
            next_slot = (next_slot + 1U) % chain_lengths[i];
        else if (chain_modes[i] == GROOVE_CHAIN_HOLD_LAST &&
                 next_slot + 1U < chain_lengths[i])
            ++next_slot;
        published.sections[i] = (uint8_t)section;
        published.next_sections[i] = chain_modes[i] == GROOVE_CHAIN_SINGLE_LOOP
            ? (uint8_t)section : chain_slots[i][next_slot];
    }
    published.word = c->tick | (c->playing ? 128U : 0U) | (c->seen ? 256U : 0U) |
                            (c->lost ? 512U : 0U) | ((uint32_t)c->countdown << 10) |
                            (c->first && !c->tick ? 32768U : 0U) |
                            ((uint32_t)c->measured_tempo << 16);
}
static FM1_DSP_CODE unsigned step_period(const struct clock_state *c)
{
    return PERIOD / 100U *
           (unsigned)(100 + (c->tick & 1U ? -(int)options.swing : (int)options.swing));
}
static FM1_DSP_CODE unsigned step_pulses(const struct clock_state *c)
{
    unsigned shift = (options.swing * 3U + 25U) / 50U;
    return c->tick & 1U ? 6U - shift : 6U + shift;
}
static FM1_DSP_CODE unsigned gate_value(const struct groove_step *v)
{
    unsigned g = (v->drums >> 5) & 15U;
    return g ? g == 15 ? 16 : g : 8;
}
static FM1_DSP_CODE void chain_advance(struct clock_state *c, unsigned track)
{
    unsigned count = chain_lengths[track];
    if (chain_modes[track] == GROOVE_CHAIN_SINGLE_LOOP) {
        c->chain_index[track] = 0;
        c->section[track] = chain_slots[track][0];
    } else {
        if (chain_modes[track] == GROOVE_CHAIN_LOOP)
            c->chain_index[track] = (uint8_t)((c->chain_index[track] + 1U) % count);
        else if (c->chain_index[track] + 1U < count)
            ++c->chain_index[track];
        c->section[track] = chain_slots[track][c->chain_index[track]];
    }
}
static FM1_DSP_CODE void sequence_event(void)
{
    struct clock_state *c = &sequence_clock;
    if (!(c->tick & 3U) &&
        (c->countdown || options.metronome == 2 ||
         (options.metronome == 1 && groove_edit_recording())))
        c->click = 384;
    if (c->countdown && --c->countdown) {
        clock_publish();
        return;
    }
    for (unsigned i = 0; i < GROOVE_TRACKS; ++i) {
        unsigned track = i, s = c->next[i];
        if (!c->started[i]) {
            c->chain_index[i] = 0;
            c->section[i] = chain_slots[track][0];
            c->started[i] = 1;
            c->length[i] = lengths[c->section[i]][track];
        } else if (!s) {
            chain_advance(c, track);
            c->length[i] = lengths[c->section[i]][track];
        }
        c->current[i] = (uint8_t)s;
        c->next[i] = (uint8_t)((s + 1U) % c->length[i]);
        if (groove_track_role(track) != GROOVE_TRACK_NORMAL) continue;
        const struct groove_step *v = &pattern[c->section[i]][track][s];
        unsigned pads = groove_pad_count(track);
        unsigned probability = pads ? v->note >> 4 : (v->drums >> 9) & 7U;
        c->random ^= c->random << 13;
        c->random ^= c->random >> 17;
        c->random ^= c->random << 5;
        groove_lock_restore(track);
        const struct groove_parameter_lock *locks = const_locks_for_section(c->section[i]);
        for (unsigned l = 0; l < GROOVE_LOCKS; ++l)
            if (locks[l].track == track && locks[l].step == s)
                groove_lock_apply(track, locks[l].parameter, locks[l].value);
        if (probability && (c->random & 7U) >= probability) {
            release_track(c, i);
            continue;
        }
        if (pads) {
            release_track(c, i);
            for (unsigned d = 0; d < pads; ++d)
                if (v->drums & (1U << d))
                    groove_note(track, groove_pad_note(track, d), v->velocity ? v->velocity : 100,
                                1);
            c->gate[i] = clock_mode == GROOVE_CLOCK_MIDI ? (step_pulses(c) + 1U) / 2U : step_period(c) / 2U;
            continue;
        }
        unsigned chord = v->drums & 31U, count = chord ? options.chord[chord - 1][0] : 1;
        if (!v->velocity) {
            if (!c->tied[i])
                release_track(c, i);
            continue;
        }
        uint8_t notes[8];
        memset(notes, 255, sizeof notes);
        for (unsigned n = 0; n < count; ++n) {
            unsigned note = v->note + (n && chord ? options.chord[chord - 1][n] : 0);
            if (note < 128)
                notes[n] = (uint8_t)note;
        }
        for (unsigned n = 0; n < 8; ++n)
            if (c->held[i][n] != 255) {
                unsigned keep = 0;
                if (c->tied[i])
                    for (unsigned k = 0; k < 8; ++k)
                        keep |= notes[k] == c->held[i][n];
                if (!keep) {
                    groove_note(track, c->held[i][n], 0, 1);
                    c->held[i][n] = 255;
                }
            }
        for (unsigned n = 0; n < count; ++n)
            if (notes[n] != 255) {
                unsigned held = 0;
                for (unsigned k = 0; k < 8; ++k)
                    held |= c->held[i][k] == notes[n];
                if (!held)
                    groove_note_ex(track, notes[n], v->velocity, 1, (v->drums >> 13) & 1U);
            }
        memcpy(c->held[i], notes, sizeof notes);
        c->tied[i] = (v->drums >> 12) & 1U;
        c->gate[i] = clock_mode == GROOVE_CLOCK_MIDI ? (step_pulses(c) * gate_value(v) + 15U) / 16U
                                                     : step_period(c) / 16U * gate_value(v);
    }
    clock_publish();
}
__attribute__((cold, minsize)) void groove_sequence_init(void)
{
    memset(pattern, 0, sizeof pattern);
    memset(active, 0, sizeof active);
    memset(&sequence_clock, 0, sizeof sequence_clock);
    memset(lengths, 64, sizeof lengths);
    memset(edit_section, 0, sizeof edit_section);
    memset(chain_slots, 0, sizeof chain_slots);
    memset(chain_lengths, 1, sizeof chain_lengths);
    memset(chain_modes, GROOVE_CHAIN_SINGLE_LOOP, sizeof chain_modes);
    memset(section_locks, 255, sizeof section_locks);
    tempo = 120;
    memset(&tap_tempo, 0, sizeof tap_tempo);
    groove_sequence_defaults(&options);
    sequence_clock.first = 1;
    sequence_clock.random = 0x6d2b79f5U;
    memset(sequence_clock.held, 255, sizeof sequence_clock.held);
    memset(sequence_clock.length, 64, sizeof sequence_clock.length);
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t)
        for (unsigned s = 0; s < GROOVE_STEPS; ++s)
            pattern[0][t][s].note = groove_pad_count(t) ? 0 : 60;
    for (unsigned section = 1; section < NUM_SECTIONS; ++section)
        memcpy(pattern[section], pattern[0], sizeof pattern[0]);
    clock_publish();
}
FM1_DSP_CODE unsigned groove_clock_mode(void)
{
    return clock_mode;
}
__attribute__((cold, minsize)) void groove_clock_set(unsigned mode)
{
    if (mode > GROOVE_CLOCK_MIDI || mode == clock_mode)
        return;
    fm1_web_pause();
    groove_midi_transport(0,0xfc);
    groove_midi_clock_reset();
    release(&sequence_clock);
    groove_arp_reset(1);
    memset(&sequence_clock, 0, sizeof sequence_clock);
    sequence_clock.first = 1;
    sequence_clock.random = 0x6d2b79f5U;
    memset(sequence_clock.held, 255, sizeof sequence_clock.held);
    for (unsigned i = 0; i < GROOVE_TRACKS; ++i)
        sequence_clock.length[i] = lengths[chain_slots[i][0]][i];
    clock_publish();
    clock_mode = mode;
    tap_tempo.armed = 0;
    fm1_web_resume();
}
FM1_DSP_CODE void groove_sequence_position(unsigned position)
{
    if (clock_mode != GROOVE_CLOCK_MIDI)
        return;
    struct clock_state *c = &sequence_clock;
    release(c);
    groove_arp_reset(0);
    c->tick = (uint8_t)(position & 63U);
    c->phase = c->pulse = 0;
    c->countdown = 0;
    c->first = 1;
    for (unsigned i = 0; i < GROOVE_TRACKS; ++i) {
        c->started[i] = 0;
        c->chain_index[i] = 0;
        c->length[i] = lengths[chain_slots[i][0]][i];
        c->next[i] = c->current[i] = (uint8_t)(position % c->length[i]);
    }
    clock_publish();
}
FM1_DSP_CODE void groove_sequence_transport(uint8_t status)
{
    groove_midi_transport(0, status);
    struct clock_state *c = &sequence_clock;
    if (status == 0xfa || status == 0xff) {
        release(c);
        groove_arp_reset(status == 0xff);
        c->phase = c->tick = c->pulse = 0;
        c->first = 1;
        c->playing = status == 0xfa;
        c->countdown = status == 0xfa && options.count_in && groove_edit_recording() ? 17 : 0;
        for (unsigned i = 0; i < GROOVE_TRACKS; ++i) {
            c->next[i] = c->current[i] = 0;
            c->started[i] = 0;
            c->chain_index[i] = 0;
            c->length[i] = lengths[chain_slots[i][0]][i];
        }
    } else if (status == 0xfb)
        c->playing = 1;
    else if (status == 0xfc) {
        c->playing = 0;
        c->countdown = c->click = 0;
        release(c);
        groove_arp_reset(1);
    }
    if (!c->playing)
        for (unsigned i = 0; i < GROOVE_TRACKS; ++i) {
            if (!c->started[i])
                c->length[i] = lengths[chain_slots[i][0]][i];
            c->next[i] %= c->length[i];
            c->current[i] %= c->length[i];
        }
    if (status == 0xfa || status == 0xfb || status == 0xff) {
        c->lost = 0;
        c->age = 0;
    }
    clock_publish();
}
FM1_DSP_CODE void groove_sequence_clock(void)
{
    if (clock_mode != GROOVE_CLOCK_MIDI)
        return;
    struct clock_state *c = &sequence_clock;
    if (c->seen && c->age < FM1_SAMPLE_RATE * 2U) {
        c->intervals += c->age;
        if (++c->measured == 24) {
            unsigned bpm = c->intervals ? (PERIOD + c->intervals / 2U) / c->intervals : 0;
            c->measured_tempo = (uint16_t)(bpm > 999 ? 999 : bpm);
            c->intervals = c->measured = 0;
        }
    } else {
        c->intervals = c->measured = c->measured_tempo = 0;
    }
    c->seen = 1;
    c->age = 0;
    if (c->playing) {
        groove_arp_clock();
        if (c->first) {
            c->first = 0;
            sequence_event();
        } else {
            for (unsigned i = 0; i < GROOVE_TRACKS; ++i)
                if (c->gate[i] && !c->tied[i] && !--c->gate[i])
                    release_track(c, i);
            if (++c->pulse >= step_pulses(c)) {
                c->pulse = 0;
                c->tick = (uint8_t)((c->tick + 1U) & 63U);
                sequence_event();
            }
        }
    }
    clock_publish();
}
FM1_DSP_CODE void groove_sequence_render(void)
{
    groove_midi_clock(0, tempo);
    struct clock_state *c = &sequence_clock;
    if (clock_mode == GROOVE_CLOCK_MIDI) {
        if (c->age < FM1_SAMPLE_RATE * 2U)
            c->age += FM1_BLOCK_FRAMES;
        if (c->age >= FM1_SAMPLE_RATE * 2U && (c->playing || c->seen)) {
            c->seen = 0;
            c->lost = 1;
            c->measured_tempo = 0;
            groove_sequence_transport(0xfc);
        }
        return;
    }
    groove_arp_render(tempo);
    if (!c->playing) return;
    if (c->first || c->phase >= step_period(c)) {
        if (c->first)
            c->first = 0;
        else {
            c->phase -= step_period(c);
            c->tick = (uint8_t)((c->tick + 1U) & 63U);
        }
        sequence_event();
    }
    for (unsigned i = 0; i < GROOVE_TRACKS; ++i)
        if (c->gate[i] && !c->tied[i] && c->phase >= c->gate[i])
            release_track(c, i);
    c->phase += tempo * 4U * FM1_BLOCK_FRAMES;
}
FM1_DSP_CODE void groove_sequence_click(int32_t *out, unsigned frames)
{
    struct clock_state *c = &sequence_clock;
    for (unsigned i = 0; i < frames && c->click; ++i, --c->click) {
        int32_t v = (c->click & 8U ? 1 : -1) * (int32_t)c->click * 384;
        for (unsigned ch = 0; ch < 2; ++ch) {
            int64_t s = (int64_t)out[i * 2 + ch] + v;
            out[i * 2 + ch] = s > INT32_MAX ? INT32_MAX : s < INT32_MIN ? INT32_MIN : (int32_t)s;
        }
    }
}
unsigned groove_sequence_count_in(void)
{
    return (published.word >> 10) & 31U;
}
unsigned groove_sequence_rewound(void)
{
    return (published.word & 32768U) != 0;
}
FM1_DSP_CODE unsigned groove_sequence_record_position(unsigned track)
{
    const struct clock_state *c = &sequence_clock;
    unsigned i = track;
    if (!c->playing)
        return 255;
    if (c->countdown)
        return 254;
    if (c->first)
        return c->next[i];
    unsigned late = clock_mode == GROOVE_CLOCK_MIDI ? c->pulse * 2U >= step_pulses(c)
                                                    : c->phase >= step_period(c) / 2U;
    return late ? c->next[i] : c->current[i];
}
__attribute__((cold, minsize)) void groove_sequence_keep_transport(unsigned restore)
{
    fm1_web_pause();
    if (!restore)
        saved_clock = sequence_clock;
    else {
        sequence_clock = saved_clock;
        memset(sequence_clock.held, 255, sizeof sequence_clock.held);
        memset(sequence_clock.gate, 0, sizeof sequence_clock.gate);
        memset(sequence_clock.tied, 0, sizeof sequence_clock.tied);
        for (unsigned i = 0; i < GROOVE_TRACKS; ++i) {
            if (!sequence_clock.started[i])
                sequence_clock.length[i] = lengths[chain_slots[i][0]][i];
            sequence_clock.next[i] %= sequence_clock.length[i];
            sequence_clock.current[i] %= sequence_clock.length[i];
        }
        clock_publish();
    }
    fm1_web_resume();
}
__attribute__((cold, minsize)) void groove_sequence_edit(unsigned track, unsigned step, unsigned note, unsigned velocity)
{
    if (groove_track_role(track) != GROOVE_TRACK_NORMAL) return;
    if (track >= 8 || step >= 64 || note > 127 || velocity > 127)
        return;
    unsigned section = edit_section[track];
    struct groove_step *v = &pattern[section][track][step];
    int d = groove_pad_count(track) ? groove_pad_index(track, note) : -1;
    if (groove_pad_count(track) && d < 0)
        return;
    unsigned chord = v->drums & 31U;
    if (d < 0 && chord && note + options.chord[chord - 1][options.chord[chord - 1][0] - 1] > 127)
        return;
    uint16_t drums = d < 0      ? v->drums
                     : velocity ? v->drums | (uint16_t)(1U << d)
                                : v->drums & (uint16_t)~(1U << d);
    if (d < 0 ? (v->note == note && v->velocity == velocity)
              : (v->drums == drums && (!velocity || v->velocity == velocity)))
        return;
    groove_edit_checkpoint(0x10000U + track * 64U + step);
    fm1_web_pause();
    if (d >= 0) {
        v->drums = drums;
        if (velocity)
            v->velocity = (uint8_t)velocity;
    } else {
        v->note = (uint8_t)note;
        v->velocity = (uint8_t)velocity;
    }
    fm1_web_resume();
    masks(track);
    groove_project_touch();
}
unsigned groove_sequence_length(unsigned track)
{
    return track < GROOVE_TRACKS ? lengths[edit_section[track]][track] : 0;
}
__attribute__((cold, minsize)) void groove_sequence_length_set(unsigned track, unsigned steps)
{
    if (track < GROOVE_TRACKS)
        groove_sequence_section_length_set(track, edit_section[track], steps);
}
unsigned groove_sequence_section_length(unsigned track, unsigned section)
{
    return track < GROOVE_TRACKS && section < NUM_SECTIONS ? lengths[section][track] : 0;
}
__attribute__((cold, minsize)) void groove_sequence_section_length_set(unsigned track,
                                                                        unsigned section,
                                                                        unsigned steps)
{
    if (groove_track_role(track) != GROOVE_TRACK_NORMAL) return;
    if (track >= GROOVE_TRACKS || section >= NUM_SECTIONS || !steps ||
        steps > GROOVE_STEPS || (steps & 15U) || lengths[section][track] == steps)
        return;
    groove_edit_checkpoint(0x20000U + track * NUM_SECTIONS + section);
    fm1_web_pause();
    lengths[section][track] = (uint8_t)steps;
    unsigned i = track;
    struct clock_state *c = &sequence_clock;
    if (!c->playing && c->section[i] == section) {
        c->length[i] = (uint8_t)steps;
        c->next[i] %= steps;
        c->current[i] %= steps;
        clock_publish();
    }
    fm1_web_resume();
    groove_project_touch();
}
unsigned groove_sequence_edit_section(unsigned track)
{
    return track < GROOVE_TRACKS ? edit_section[track] : 0;
}
int groove_sequence_edit_section_set(unsigned track, unsigned section)
{
    if (track >= GROOVE_TRACKS || section >= NUM_SECTIONS)
        return -1;
    edit_section[track] = (uint8_t)section;
    return 0;
}
unsigned groove_sequence_play_section(unsigned track)
{
    return track < GROOVE_TRACKS ? published.sections[track] : 0;
}
unsigned groove_sequence_next_section(unsigned track)
{
    return track < GROOVE_TRACKS ? published.next_sections[track] : 0;
}
unsigned groove_sequence_chain_count(unsigned track)
{
    return track < GROOVE_TRACKS ? chain_lengths[track] : 0;
}
unsigned groove_sequence_chain_mode(unsigned track)
{
    return track < GROOVE_TRACKS ? chain_modes[track] : 0;
}
unsigned groove_sequence_chain_slot(unsigned track, unsigned slot)
{
    return track < GROOVE_TRACKS && slot < chain_lengths[track]
        ? chain_slots[track][slot] : NUM_SECTIONS;
}
int groove_sequence_chain_set(unsigned track, const uint8_t *slots, unsigned count,
                              unsigned mode)
{
    if (track >= GROOVE_TRACKS || !slots || !count ||
        count > GROOVE_CHAIN_SLOTS || mode > GROOVE_CHAIN_HOLD_LAST)
        return -1;
    for (unsigned i = 0; i < count; ++i)
        if (slots[i] >= NUM_SECTIONS)
            return -1;
    groove_edit_checkpoint(0x21000U + track);
    fm1_web_pause();
    memcpy(chain_slots[track], slots, count);
    chain_lengths[track] = (uint8_t)count;
    chain_modes[track] = (uint8_t)mode;
    if (sequence_clock.chain_index[track] >= count)
        sequence_clock.chain_index[track] = (uint8_t)(count - 1U);
    if (!sequence_clock.started[track]) {
        sequence_clock.section[track] = slots[0];
        sequence_clock.length[track] = lengths[slots[0]][track];
    }
    clock_publish();
    fm1_web_resume();
    groove_project_touch();
    return 0;
}
int groove_sequence_chain_insert(unsigned track, unsigned slot, unsigned section)
{
    if (track >= GROOVE_TRACKS || section >= NUM_SECTIONS ||
        slot > chain_lengths[track] || chain_lengths[track] >= GROOVE_CHAIN_SLOTS)
        return -1;
    uint8_t slots[GROOVE_CHAIN_SLOTS];
    unsigned count = chain_lengths[track];
    memcpy(slots, chain_slots[track], slot);
    slots[slot] = (uint8_t)section;
    memcpy(slots + slot + 1U, chain_slots[track] + slot, count - slot);
    return groove_sequence_chain_set(track, slots, count + 1U, chain_modes[track]);
}
int groove_sequence_chain_remove(unsigned track, unsigned slot)
{
    if (track >= GROOVE_TRACKS || slot >= chain_lengths[track] ||
        chain_lengths[track] <= 1)
        return -1;
    uint8_t slots[GROOVE_CHAIN_SLOTS];
    unsigned count = chain_lengths[track];
    memcpy(slots, chain_slots[track], slot);
    memcpy(slots + slot, chain_slots[track] + slot + 1U, count - slot - 1U);
    return groove_sequence_chain_set(track, slots, count - 1U, chain_modes[track]);
}
int groove_sequence_section_copy(unsigned track, unsigned source, unsigned destination)
{
    if (track >= GROOVE_TRACKS || source >= NUM_SECTIONS ||
        destination >= NUM_SECTIONS || source == destination)
        return -1;
    struct groove_parameter_lock next[GROOVE_LOCKS];
    const struct groove_parameter_lock *from = const_locks_for_section(source);
    struct groove_parameter_lock *to = locks_for_section(destination);
    memcpy(next, to, sizeof next);
    for (unsigned i = 0; i < GROOVE_LOCKS; ++i)
        if (next[i].track == track)
            next[i].track = 255;
    for (unsigned i = 0; i < GROOVE_LOCKS; ++i) {
        if (from[i].track != track)
            continue;
        unsigned slot = 0;
        while (slot < GROOVE_LOCKS && next[slot].track != 255)
            ++slot;
        if (slot == GROOVE_LOCKS)
            return -2;
        next[slot] = from[i];
    }
    groove_edit_checkpoint(0x22000U + track * NUM_SECTIONS + destination);
    fm1_web_pause();
    memcpy(pattern[destination][track], pattern[source][track],
           sizeof pattern[destination][track]);
    lengths[destination][track] = lengths[source][track];
    memcpy(to, next, sizeof next);
    fm1_web_resume();
    masks(track);
    groove_project_touch();
    return 0;
}
void groove_sequence_track_locks_clear(unsigned track)
{
    if (track >= GROOVE_TRACKS)
        return;
    for (unsigned section = 0; section < NUM_SECTIONS; ++section) {
        struct groove_parameter_lock *locks = locks_for_section(section);
        for (unsigned i = 0; i < GROOVE_LOCKS; ++i)
            if (locks[i].track == track)
                locks[i].track = 255;
    }
}
__attribute__((cold, minsize)) void groove_tempo_edit(int delta)
{
    if (clock_mode == GROOVE_CLOCK_MIDI)
        return;
    int next = delta < 30 - (int)tempo ? 30 : delta > 300 - (int)tempo ? 300 : (int)tempo + delta;
    if ((unsigned)next == tempo)
        return;
    groove_edit_checkpoint(0x30000U);
    fm1_web_pause();
    tempo = (unsigned)next;
    fm1_web_resume();
    groove_project_touch();
}
unsigned groove_tempo_saved(void) { return tempo; }
unsigned groove_tempo_current(void)
{
    return clock_mode == GROOVE_CLOCK_MIDI ? (unsigned)(published.word >> 16) : tempo;
}
__attribute__((cold, minsize)) int groove_tempo_tap(uint32_t now)
{
    if (clock_mode == GROOVE_CLOCK_MIDI) { tap_tempo.armed = 0; return -1; }
    unsigned dt = now - tap_tempo.last;
    if (!tap_tempo.armed || dt > 2400U) {
        tap_tempo.last = now; tap_tempo.armed = 1;
        tap_tempo.count = tap_tempo.next = 0;
        return 0;
    }
    if (dt < 160U) return 0; /* Bounce cannot move the accepted timestamp. */
    tap_tempo.last = now;
    /* A deliberate tempo change starts a new average, rather than dragging
     * several old beats into it. Normal human timing uses up to four beats. */
    if (tap_tempo.count) {
        unsigned previous = tap_tempo.interval[(tap_tempo.next + 3U) & 3U];
        if (dt * 4U < previous * 3U || dt * 3U > previous * 4U)
            tap_tempo.count = tap_tempo.next = 0;
    }
    tap_tempo.interval[tap_tempo.next] = (uint16_t)dt;
    tap_tempo.next = (tap_tempo.next + 1U) & 3U;
    if (tap_tempo.count < 4) ++tap_tempo.count;
    unsigned sum = 0;
    for (unsigned i = 0; i < tap_tempo.count; ++i) sum += tap_tempo.interval[i];
    /* Allow human timing variation around 30/300 BPM. The editor clamps
     * the result; a slightly fast tap must not be mistaken for bounce. */
    unsigned bpm = (60000U * tap_tempo.count + sum / 2U) / sum;
    groove_tempo_edit((int)bpm - (int)tempo);
    return (int)tempo;
}
void groove_sequence_view(unsigned track, unsigned step, struct groove_view *v)
{
    uint32_t state = published.word,
             position = published.positions[track];
    unsigned section = edit_section[track];
    v->clock_mode = (uint8_t)clock_mode;
    v->clock_state = (state & 512U)   ? GROOVE_CLOCK_LOST
                     : (state & 256U) ? GROOVE_CLOCK_LOCKED
                                      : GROOVE_CLOCK_WAIT;
    v->tempo = clock_mode == GROOVE_CLOCK_MIDI ? (uint16_t)(state >> 16) : (uint16_t)tempo;
    v->playing = (state >> 7) & 1U;
    v->sequence_length = (uint8_t)((((position >> 6) & 3U) + 1U) * 16U);
    v->next_length = lengths[section][track];
    v->play_step = position & 63U;
    v->edit_section = (uint8_t)section;
    v->active_section = published.sections[track];
    v->next_section = published.next_sections[track];
    v->chain_position = sequence_clock.chain_index[track];
    v->chain_length = chain_lengths[track];
    v->chain_mode = chain_modes[track];
    v->step = pattern[section][track][step];
    v->active_steps = active[section][track];
}
void groove_sequence_section_view(unsigned track, unsigned section, unsigned step,
                                  struct groove_step *cell, uint64_t *active_steps)
{
    if (track >= GROOVE_TRACKS || section >= NUM_SECTIONS || step >= GROOVE_STEPS) {
        if (cell) memset(cell, 0, sizeof *cell);
        if (active_steps) *active_steps = 0;
        return;
    }
    if (cell) *cell = pattern[section][track][step];
    if (active_steps) *active_steps = active[section][track];
}
uint64_t groove_drum_steps(unsigned track, unsigned drum)
{
    if (track >= GROOVE_TRACKS)
        return 0;
    return groove_drum_section_steps(track, edit_section[track], drum);
}
uint64_t groove_drum_section_steps(unsigned track, unsigned section, unsigned drum)
{
    if (track >= GROOVE_TRACKS || section >= NUM_SECTIONS || drum >= GROOVE_PADS)
        return 0;
    uint64_t mask = 0, bit = 1;
    for (unsigned step = 0; step < GROOVE_STEPS; ++step, bit <<= 1)
        if (pattern[section][track][step].drums & (1U << drum))
            mask |= bit;
    return mask;
}
__attribute__((cold, minsize)) void groove_sequence_source_changed(unsigned track)
{
    unsigned i = track;
    memset(sequence_clock.held[i], 255, 8);
    sequence_clock.gate[i] = sequence_clock.tied[i] = 0;
    masks(track);
}
__attribute__((cold, minsize)) void groove_sequence_copy(struct groove_project *p)
{
    memcpy(p->step, pattern[0], sizeof p->step);
    p->sequence = options;
    p->tempo = (uint16_t)tempo;
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        p->preset[t].sequence_pages = (uint8_t)((lengths[0][t] >> 4) & 3U);
        for (unsigned section = 1; section < NUM_SECTIONS; ++section)
            p->sections.sequence_pages[section - 1][t] =
                (uint8_t)((lengths[section][t] >> 4) & 3U);
        for (unsigned section = 0; section < GROOVE_CHAIN_SLOTS; ++section)
            p->sections.chain_slots[t][section] = chain_slots[t][section];
        p->sections.chain_length[t] = chain_lengths[t];
        p->sections.chain_mode[t] = chain_modes[t];
    }
    for (unsigned section = 1; section < NUM_SECTIONS; ++section) {
        memcpy(p->sections.step[section - 1], pattern[section],
               sizeof p->sections.step[section - 1]);
        memcpy(p->sections.lock[section - 1], section_locks[section - 1],
               sizeof p->sections.lock[section - 1]);
    }
    p->sections.version = 1;
}
__attribute__((cold, minsize)) void groove_sequence_restore(const struct groove_project *p)
{
    unsigned session = 0;
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) session |= groove_track_role(t) == GROOVE_TRACK_PLAY;
    struct clock_state saved = sequence_clock;
    groove_sequence_init();
    if (session) {
        sequence_clock = saved;
        for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
            struct clock_state *c = &sequence_clock; unsigned i = t;
            memset(c->held[i], 255, sizeof c->held[i]); c->gate[i] = c->tied[i] = 0;
        }
    }
    memcpy(pattern[0], p->step, sizeof p->step);
    options = p->sequence;
    tempo = p->tempo;
    memset(edit_section, 0, sizeof edit_section);
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        lengths[0][t] = p->preset[t].sequence_pages ? p->preset[t].sequence_pages * 16U : 64;
        memcpy(chain_slots[t], p->sections.chain_slots[t], GROOVE_CHAIN_SLOTS);
        chain_lengths[t] = p->sections.chain_length[t];
        chain_modes[t] = p->sections.chain_mode[t];
        for (unsigned section = 1; section < NUM_SECTIONS; ++section) {
            memcpy(pattern[section][t], p->sections.step[section - 1][t],
                   sizeof pattern[section][t]);
            lengths[section][t] = p->sections.sequence_pages[section - 1][t]
                ? p->sections.sequence_pages[section - 1][t] * 16U : 64;
        }
        sequence_clock.started[t] = 0;
        sequence_clock.chain_index[t] = 0;
        sequence_clock.section[t] = chain_slots[t][0];
        sequence_clock.length[t] = lengths[chain_slots[t][0]][t];
        sequence_clock.next[t] %= sequence_clock.length[t];
        sequence_clock.current[t] %= sequence_clock.length[t];
    }
    for (unsigned section = 1; section < NUM_SECTIONS; ++section)
        memcpy(section_locks[section - 1], p->sections.lock[section - 1],
               sizeof section_locks[section - 1]);
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        groove_sequence_source_changed(t);
    }
    clock_publish();
}
void groove_sequence_read(unsigned track, unsigned first, struct groove_step *cells, unsigned count)
{
    if (track < 8 && first <= 64 && count <= 64 - first)
        memcpy(cells, pattern[edit_section[track]][track] + first,
               count * sizeof *cells);
}
__attribute__((cold, minsize)) void groove_sequence_replace(unsigned track, unsigned first, const struct groove_step *cells,
                             unsigned count)
{
    if (groove_track_role(track) != GROOVE_TRACK_NORMAL) return;
    if (track >= 8 || first > 64 || count > 64 - first)
        return;
    fm1_web_pause();
    memcpy(pattern[edit_section[track]][track] + first, cells, count * sizeof *cells);
    fm1_web_resume();
    masks(track);
    groove_project_touch();
}
void groove_sequence_options_copy(unsigned track, struct groove_sequence_options *o)
{
    *o = options;
    if (track < GROOVE_TRACKS)
        memcpy(o->lock, const_locks_for_section(edit_section[track]),
               sizeof o->lock);
}
void groove_sequence_options_set(unsigned track, const struct groove_sequence_options *o)
{
    fm1_web_pause();
    if (track < GROOVE_TRACKS) {
        unsigned section = edit_section[track];
        if (section)
            memcpy(locks_for_section(section), o->lock, sizeof o->lock);
        else
            memcpy(options.lock, o->lock, sizeof options.lock);
        struct groove_sequence_options next = *o;
        memcpy(next.lock, options.lock, sizeof next.lock);
        options = next;
    } else {
        options = *o;
    }
    fm1_web_resume();
    groove_project_touch();
}
static unsigned adjusted(unsigned value, int delta, unsigned max)
{
    return delta<-(int)value ? 0 : delta>(int) max - (int)value ? max
                                                                : (unsigned)((int)value + delta);
}
unsigned groove_step_setting(unsigned track, unsigned step, unsigned setting)
{
    if (track >= 8 || step >= 64)
        return 0;
    unsigned section = edit_section[track];
    const struct groove_step *v = &pattern[section][track][step];
    const struct groove_parameter_lock *locks = const_locks_for_section(section);
    unsigned pads = groove_pad_count(track);
    if (setting == 0)
        return v->velocity;
    if (setting == 1)
        return pads ? 15 : (v->drums >> 5) & 15U;
    if (setting == 2)
        return pads ? v->note >> 4 : (v->drums >> 9) & 7U;
    if (setting == 3)
        return pads ? 0 : v->drums & 31U;
    if (setting == 4)
        return pads ? 0 : (v->drums >> 12) & 1U;
    for (unsigned i = 0; i < GROOVE_LOCKS; ++i)
        if (locks[i].track == track && locks[i].step == step)
            return setting == 5 ? locks[i].parameter + 1U : locks[i].value;
    return 0;
}
__attribute__((cold, minsize)) int groove_step_setting_edit(unsigned track, unsigned step, unsigned setting, int delta)
{
    if (groove_track_role(track) != GROOVE_TRACK_NORMAL) return -1;
    if (track >= 8 || step >= 64 || setting > 6 || !delta)
        return -1;
    unsigned pads = groove_pad_count(track), old = groove_step_setting(track, step, setting);
    if (pads && (setting == 1 || setting == 3 || setting == 4))
        return -1;
    unsigned section = edit_section[track];
    struct groove_parameter_lock *locks = locks_for_section(section);
    unsigned max = setting == 0 || setting == 6 ? 127
                   : setting == 1               ? 15
                   : setting == 2               ? 7
                   : setting == 3               ? 16
                   : setting == 4               ? 1
                                                : groove_lock_parameter_count(track),
             next = adjusted(old, delta, max);
    if (next == old)
        return 0;
    if (setting == 3 && next &&
        (!options.chord[next - 1][0] ||
         pattern[section][track][step].note +
                 options.chord[next - 1][options.chord[next - 1][0] - 1] > 127))
        return -1;
    unsigned lock = GROOVE_LOCKS;
    if (setting >= 5) {
        for (unsigned i = 0; i < GROOVE_LOCKS; ++i)
            if (locks[i].track == track && locks[i].step == step) {
                lock = i;
                break;
            }
        if (lock == GROOVE_LOCKS && setting == 5 && next)
            for (unsigned i = 0; i < GROOVE_LOCKS; ++i)
                if (locks[i].track == 255) {
                    lock = i;
                    break;
                }
        if (lock == GROOVE_LOCKS)
            return -1;
    }
    groove_edit_checkpoint(0x40000U + track * 512U + step * 8U + setting);
    fm1_web_pause();
    struct groove_step *v = &pattern[section][track][step];
    if (setting == 0)
        v->velocity = (uint8_t)next;
    else if (setting == 1)
        v->drums = (uint16_t)((v->drums & ~0x1e0U) | (next << 5));
    else if (setting == 2) {
        if (pads)
            v->note = (uint8_t)(next << 4);
        else
            v->drums = (uint16_t)((v->drums & ~0xe00U) | (next << 9));
    } else if (setting == 3)
        v->drums = (uint16_t)((v->drums & ~31U) | next);
    else if (setting == 4)
        v->drums = (uint16_t)((v->drums & ~0x1000U) | (next << 12));
    else if (setting == 5) {
        locks[lock].track = next ? (uint8_t)track : 255;
        locks[lock].step = (uint8_t)step;
        locks[lock].parameter = (uint8_t)(next ? next - 1 : 0);
        locks[lock].value = 64;
    } else
        locks[lock].value = (uint8_t)next;
    fm1_web_resume();
    masks(track);
    groove_project_touch();
    return 0;
}
unsigned groove_sequence_setting(unsigned setting)
{
    return setting == 0   ? options.swing
           : setting == 1 ? options.metronome
           : setting == 2 ? options.count_in
                          : 0;
}
__attribute__((cold, minsize)) void groove_sequence_setting_edit(unsigned setting, int delta)
{
    if (setting > 2 || !delta)
        return;
    unsigned old = groove_sequence_setting(setting), next = adjusted(old, delta,
                                                                     setting == 0   ? 50
                                                                     : setting == 1 ? 2
                                                                                    : 1);
    if (next == old)
        return;
    groove_edit_checkpoint(0x50000U + setting);
    fm1_web_pause();
    if (!setting)
        options.swing = (uint8_t)next;
    else if (setting == 1)
        options.metronome = (uint8_t)next;
    else
        options.count_in = (uint8_t)next;
    fm1_web_resume();
    groove_project_touch();
}
/* Live recording: the step's alt flag follows alt hold at note-on. */
__attribute__((cold, minsize)) void groove_sequence_alt(unsigned track, unsigned step, unsigned alt)
{
    if (groove_track_role(track) != GROOVE_TRACK_NORMAL) return;
    if (track >= 8 || step >= 64 || groove_pad_count(track)) return;
    fm1_web_pause();
    unsigned section = edit_section[track];
    pattern[section][track][step].drums =
        (uint16_t)((pattern[section][track][step].drums & ~GROOVE_STEP_ALT) |
                   (alt ? GROOVE_STEP_ALT : 0U));
    fm1_web_resume();
}
__attribute__((cold, minsize)) int groove_sequence_chord(unsigned track, unsigned step, const uint8_t *notes, unsigned count,
                          unsigned velocity)
{
    if (groove_track_role(track) != GROOVE_TRACK_NORMAL) return -1;
    if (track >= 8 || step >= 64 || !count || count > 8 || velocity > 127)
        return -1;
    uint8_t chord[8] = {0};
    chord[0] = (uint8_t)count;
    for (unsigned i = 0; i < count; ++i)
        if (notes[i] > 127 || (i && notes[i] <= notes[i - 1]))
            return -1;
    for (unsigned i = 1; i < count; ++i)
        chord[i] = (uint8_t)(notes[i] - notes[0]);
    unsigned id = 0;
    if (count > 1) {
        for (unsigned i = 0; i < 16; ++i)
            if (!memcmp(options.chord[i], chord, 8)) {
                id = i + 1;
                break;
            }
        if (!id) {
            unsigned used = 0;
            for (unsigned t = 0; t < 8; ++t)
                if (!groove_pad_count(t))
                    for (unsigned section = 0; section < NUM_SECTIONS; ++section)
                        for (unsigned s = 0; s < GROOVE_STEPS; ++s)
                            if (t != track || section != edit_section[track] || s != step) {
                                unsigned c = pattern[section][t][s].drums & 31U;
                                if (c)
                                    used |= 1U << (c - 1);
                            }
            for (unsigned i = 0; i < 16; ++i)
                if (!(used & (1U << i))) {
                    id = i + 1;
                    break;
                }
            if (!id)
                return -2;
        }
    }
    groove_edit_checkpoint(0x60000U + track * 64 + step);
    fm1_web_pause();
    if (id)
        memcpy(options.chord[id - 1], chord, 8);
    unsigned section = edit_section[track];
    pattern[section][track][step].note = notes[0];
    pattern[section][track][step].velocity = (uint8_t)velocity;
    pattern[section][track][step].drums =
        (uint16_t)((pattern[section][track][step].drums & ~31U) | id);
    fm1_web_resume();
    masks(track);
    groove_project_touch();
    return 0;
}
