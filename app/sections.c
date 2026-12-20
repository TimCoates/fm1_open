/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "instrument.h"
#include <string.h>

static struct groove_step patterns[NUM_SECTIONS][GROOVE_TRACKS][GROOVE_STEPS];
static struct groove_parameter_lock section_locks[NUM_SECTIONS][GROOVE_TRACKS][GROOVE_LOCKS];
static uint8_t section_count[GROOVE_TRACKS], edit_section[GROOVE_TRACKS];
static uint8_t chain_count[GROOVE_TRACKS], chain_mode[GROOVE_TRACKS];
static uint8_t chain_section[GROOVE_TRACKS][GROOVE_CHAIN_SLOTS];
static uint8_t chain_repeats[GROOVE_TRACKS][GROOVE_CHAIN_SLOTS];
static uint8_t active_section[GROOVE_TRACKS], loaded_section[GROOVE_TRACKS];
static uint8_t chain_position[GROOVE_TRACKS], plays_done[GROOVE_TRACKS];
static uint8_t pending_section[GROOVE_TRACKS], pending_position[GROOVE_TRACKS];
static uint8_t pending_plays[GROOVE_TRACKS], pending_advance[GROOVE_TRACKS];
static uint8_t last_step[GROOVE_TRACKS], was_playing[GROOVE_TRACKS];
static uint8_t section_error[GROOVE_TRACKS];
static unsigned edit_track = GROOVE_TRACKS;
static unsigned edit_saved_section;

static int clamp_value(int value, int low, int high)
{
    return value < low ? low : value > high ? high : value;
}

static void locks_clear(struct groove_parameter_lock *locks)
{
    memset(locks, 0, sizeof(struct groove_parameter_lock) * GROOVE_LOCKS);
    for (unsigned i = 0; i < GROOVE_LOCKS; ++i)
        locks[i].track = 255;
}

static void locks_save_track(unsigned track, unsigned section)
{
    struct groove_sequence_options options;
    groove_sequence_options_copy(&options);
    locks_clear(section_locks[section][track]);
    unsigned at = 0;
    for (unsigned i = 0; i < GROOVE_LOCKS && at < GROOVE_LOCKS; ++i)
        if (options.lock[i].track == track)
            section_locks[section][track][at++] = options.lock[i];
}

static int locks_load_track(unsigned track, unsigned section)
{
    struct groove_sequence_options options, next;
    groove_sequence_options_copy(&options);
    next = options;
    locks_clear(next.lock);
    unsigned at = 0;
    for (unsigned i = 0; i < GROOVE_LOCKS; ++i)
        if (options.lock[i].track != track && options.lock[i].track != 255)
            next.lock[at++] = options.lock[i];
    for (unsigned i = 0; i < GROOVE_LOCKS; ++i) {
        const struct groove_parameter_lock *lock = &section_locks[section][track][i];
        if (lock->track == 255)
            continue;
        if (at == GROOVE_LOCKS)
            return -1;
        next.lock[at++] = *lock;
    }
    if (memcmp(&options, &next, sizeof next))
        groove_sequence_options_set(&next);
    return 0;
}

static void save_loaded_pattern(unsigned track)
{
    groove_sequence_read(track, 0, patterns[loaded_section[track]][track], GROOVE_STEPS);
    locks_save_track(track, loaded_section[track]);
}

static int load_pattern(unsigned track, unsigned section, unsigned save_current)
{
    if (loaded_section[track] == section)
        return 0;
    int was_dirty = (int)groove_project_dirty();
    if (save_current && loaded_section[track] < NUM_SECTIONS)
        save_loaded_pattern(track);
    if (locks_load_track(track, section)) {
        section_error[track] = 1;
        return -1;
    }
    groove_sequence_replace(track, 0, patterns[section][track], GROOVE_STEPS);
    loaded_section[track] = (uint8_t)section;
    if (!was_dirty)
        groove_project_clean();
    return 0;
}

static unsigned first_chain_section(unsigned track)
{
    return chain_count[track] ? chain_section[track][0] : 0;
}

static void chain_start(unsigned track)
{
    chain_position[track] = 0;
    plays_done[track] = 1;
    active_section[track] = (uint8_t)first_chain_section(track);
    pending_advance[track] = 0;
    if (loaded_section[track] != active_section[track] &&
        load_pattern(track, active_section[track], 1))
        active_section[track] = loaded_section[track];
}

void groove_sections_init(void)
{
    struct groove_sequence_options options;
    groove_sequence_options_copy(&options);
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        groove_sequence_read(t, 0, patterns[0][t], GROOVE_STEPS);
        for (unsigned s = 1; s < NUM_SECTIONS; ++s)
            memcpy(patterns[s][t], patterns[0][t], sizeof patterns[s][t]);
        for (unsigned s = 0; s < NUM_SECTIONS; ++s)
            locks_clear(section_locks[s][t]);
        unsigned at = 0;
        for (unsigned i = 0; i < GROOVE_LOCKS && at < GROOVE_LOCKS; ++i)
            if (options.lock[i].track == t)
                section_locks[0][t][at++] = options.lock[i];
        section_count[t] = 1;
        edit_section[t] = active_section[t] = loaded_section[t] = 0;
        chain_count[t] = 1;
        chain_mode[t] = GROOVE_CHAIN_SINGLE_LOOP;
        memset(chain_section[t], 0, sizeof chain_section[t]);
        memset(chain_repeats[t], 1, sizeof chain_repeats[t]);
        chain_position[t] = 0;
        plays_done[t] = 1;
        pending_advance[t] = was_playing[t] = 0;
        section_error[t] = 0;
        last_step[t] = 0;
    }
    edit_track = GROOVE_TRACKS;
}

unsigned groove_sections_edit(unsigned track)
{
    return track < GROOVE_TRACKS ? edit_section[track] : 0;
}

int groove_sections_edit_step(unsigned track, unsigned step, struct groove_step *value)
{
    if (track >= GROOVE_TRACKS || step >= GROOVE_STEPS || !value)
        return GROOVE_PROJECT_INVALID;
    *value = patterns[edit_section[track]][track][step];
    return 0;
}

int groove_sections_edit_set(unsigned track, unsigned section)
{
    if (track >= GROOVE_TRACKS || section >= section_count[track])
        return GROOVE_PROJECT_INVALID;
    edit_section[track] = (uint8_t)section;
    return 0;
}

unsigned groove_sections_count(unsigned track)
{
    return track < GROOVE_TRACKS ? section_count[track] : 0;
}

int groove_sections_edit_begin(unsigned track)
{
    if (track >= GROOVE_TRACKS || edit_track != GROOVE_TRACKS)
        return GROOVE_PROJECT_INVALID;
    edit_track = track;
    edit_saved_section = loaded_section[track];
    if (edit_section[track] != loaded_section[track] &&
        load_pattern(track, edit_section[track], 1)) {
        edit_track = GROOVE_TRACKS;
        return GROOVE_PROJECT_INVALID;
    }
    return 0;
}

void groove_sections_edit_end(unsigned track)
{
    if (track >= GROOVE_TRACKS || edit_track != track)
        return;
    groove_sequence_read(track, 0, patterns[edit_section[track]][track], GROOVE_STEPS);
    locks_save_track(track, edit_section[track]);
    if (edit_saved_section != edit_section[track])
        (void)load_pattern(track, edit_saved_section, 1);
    edit_track = GROOVE_TRACKS;
}

int groove_sections_add(unsigned track)
{
    if (track >= GROOVE_TRACKS || section_count[track] >= NUM_SECTIONS)
        return GROOVE_PROJECT_INVALID;
    unsigned section = section_count[track]++;
    memcpy(patterns[section][track], patterns[edit_section[track]][track],
           sizeof patterns[section][track]);
    memcpy(section_locks[section][track], section_locks[edit_section[track]][track],
           sizeof section_locks[section][track]);
    edit_section[track] = (uint8_t)section;
    return 0;
}

int groove_sections_remove(unsigned track)
{
    if (track >= GROOVE_TRACKS || section_count[track] <= 1 || !edit_section[track])
        return GROOVE_PROJECT_INVALID;
    unsigned removed = edit_section[track];
    if (loaded_section[track] != removed && loaded_section[track] < NUM_SECTIONS)
        save_loaded_pattern(track);
    for (unsigned s = removed; s + 1U < section_count[track]; ++s) {
        memcpy(patterns[s][track], patterns[s + 1U][track], sizeof patterns[s][track]);
        memcpy(section_locks[s][track], section_locks[s + 1U][track],
               sizeof section_locks[s][track]);
    }
    --section_count[track];
    if (edit_section[track] >= section_count[track])
        edit_section[track] = (uint8_t)(section_count[track] - 1U);
    for (unsigned i = 0; i < chain_count[track]; ++i) {
        if (chain_section[track][i] == removed)
            chain_section[track][i] = 0;
        else if (chain_section[track][i] > removed)
            --chain_section[track][i];
    }
    if (active_section[track] == removed)
        active_section[track] = 0;
    else if (active_section[track] > removed)
        --active_section[track];
    pending_advance[track] = 0;
    if (loaded_section[track] == removed)
        loaded_section[track] = NUM_SECTIONS;
    else if (loaded_section[track] > removed)
        --loaded_section[track];
    if (loaded_section[track] != active_section[track])
        (void)load_pattern(track, active_section[track], 0);
    return 0;
}

int groove_sections_copy(unsigned track)
{
    if (track >= GROOVE_TRACKS)
        return GROOVE_PROJECT_INVALID;
    unsigned source = edit_section[track];
    if (section_count[track] == NUM_SECTIONS)
        return GROOVE_PROJECT_INVALID;
    unsigned target = section_count[track]++;
    memcpy(patterns[target][track], patterns[source][track], sizeof patterns[target][track]);
    memcpy(section_locks[target][track], section_locks[source][track],
           sizeof section_locks[target][track]);
    edit_section[track] = (uint8_t)target;
    return 0;
}

unsigned groove_sections_chain_count(unsigned track)
{
    return track < GROOVE_TRACKS ? chain_count[track] : 0;
}

unsigned groove_sections_chain_section(unsigned track, unsigned slot)
{
    return track < GROOVE_TRACKS && slot < chain_count[track] ? chain_section[track][slot] : 0;
}

unsigned groove_sections_chain_repeats(unsigned track, unsigned slot)
{
    return track < GROOVE_TRACKS && slot < chain_count[track] ? chain_repeats[track][slot] : 0;
}

unsigned groove_sections_chain_mode(unsigned track)
{
    return track < GROOVE_TRACKS ? chain_mode[track] : GROOVE_CHAIN_SINGLE_LOOP;
}

int groove_sections_chain_edit(unsigned track, unsigned slot, int section_delta,
                               int repeat_delta, int mode_delta)
{
    if (track >= GROOVE_TRACKS || slot >= GROOVE_CHAIN_SLOTS)
        return GROOVE_PROJECT_INVALID;
    if (mode_delta) {
        chain_mode[track] = (uint8_t)((chain_mode[track] + 1U) % 3U);
        return 0;
    }
    if (slot > chain_count[track] || (!section_delta && !repeat_delta))
        return GROOVE_PROJECT_INVALID;
    if (slot == chain_count[track]) {
        if (!section_delta || chain_count[track] == GROOVE_CHAIN_SLOTS)
            return GROOVE_PROJECT_INVALID;
        chain_section[track][slot] = 0;
        chain_repeats[track][slot] = 1;
        ++chain_count[track];
    }
    if (section_delta) {
        unsigned old = chain_section[track][slot];
        chain_section[track][slot] = (uint8_t)clamp_value((int)old + section_delta, 0,
                                                         (int)section_count[track] - 1);
    }
    if (repeat_delta) {
        unsigned old = chain_repeats[track][slot];
        chain_repeats[track][slot] = (uint8_t)clamp_value((int)old + repeat_delta, 1, 16);
    }
    return 0;
}

int groove_sections_chain_remove(unsigned track, unsigned slot)
{
    if (track >= GROOVE_TRACKS || slot >= chain_count[track])
        return GROOVE_PROJECT_INVALID;
    for (unsigned i = slot; i + 1U < chain_count[track]; ++i) {
        chain_section[track][i] = chain_section[track][i + 1U];
        chain_repeats[track][i] = chain_repeats[track][i + 1U];
    }
    --chain_count[track];
    if (chain_position[track] >= chain_count[track])
        chain_position[track] = chain_count[track] ? (uint8_t)(chain_count[track] - 1U) : 0;
    return 0;
}

int groove_sections_chain_insert(unsigned track, unsigned slot)
{
    if (track >= GROOVE_TRACKS || slot > chain_count[track] ||
        chain_count[track] >= GROOVE_CHAIN_SLOTS)
        return GROOVE_PROJECT_INVALID;
    for (unsigned i = chain_count[track]; i > slot; --i) {
        chain_section[track][i] = chain_section[track][i - 1U];
        chain_repeats[track][i] = chain_repeats[track][i - 1U];
    }
    chain_section[track][slot] = edit_section[track];
    chain_repeats[track][slot] = 1;
    ++chain_count[track];
    if (chain_position[track] >= slot)
        ++chain_position[track];
    return 0;
}

unsigned groove_sections_take_error(unsigned track)
{
    if (track >= GROOVE_TRACKS)
        return 0;
    unsigned error = section_error[track];
    section_error[track] = 0;
    return error;
}

static void next_chain(unsigned track, unsigned *section, unsigned *position, unsigned *plays)
{
    unsigned pos = chain_position[track], done = plays_done[track];
    if (chain_mode[track] == GROOVE_CHAIN_SINGLE_LOOP || !chain_count[track]) {
        *section = active_section[track];
        *position = pos;
        *plays = done;
        return;
    }
    if (done < chain_repeats[track][pos]) {
        *section = chain_section[track][pos];
        *position = pos;
        *plays = done + 1U;
        return;
    }
    if (pos + 1U < chain_count[track]) {
        ++pos;
        *section = chain_section[track][pos];
        *position = pos;
        *plays = 1;
        return;
    }
    if (chain_mode[track] == GROOVE_CHAIN_LOOP) {
        *section = chain_section[track][0];
        *position = 0;
        *plays = 1;
        return;
    }
    *section = chain_section[track][pos];
    *position = pos;
    *plays = chain_repeats[track][pos];
}

void groove_sections_poll(void)
{
    if (edit_track != GROOVE_TRACKS)
        return;
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        struct groove_view view = {0};
        groove_get_view(t, 0, &view);
        if (!view.playing) {
            was_playing[t] = 0;
            pending_advance[t] = 0;
            last_step[t] = view.play_step;
            continue;
        }
        if (!was_playing[t]) {
            was_playing[t] = 1;
            last_step[t] = view.play_step;
            chain_start(t);
            groove_get_view(t, 0, &view);
        }
        if (pending_advance[t] && view.play_step < last_step[t]) {
            active_section[t] = pending_section[t];
            chain_position[t] = pending_position[t];
            plays_done[t] = pending_plays[t];
            pending_advance[t] = 0;
        }
        if (!pending_advance[t] && view.play_step + 1U >= view.sequence_length) {
            unsigned section, position, plays;
            next_chain(t, &section, &position, &plays);
            pending_section[t] = (uint8_t)section;
            pending_position[t] = (uint8_t)position;
            pending_plays[t] = (uint8_t)plays;
            pending_advance[t] = 1;
            if (section != loaded_section[t] && load_pattern(t, section, 1)) {
                pending_advance[t] = 0;
                last_step[t] = view.play_step;
                continue;
            }
        }
        last_step[t] = view.play_step;
    }
}

void groove_sections_get_view(unsigned track, unsigned step, unsigned follow_playback,
                              struct groove_view *view)
{
    if (!view || track >= GROOVE_TRACKS)
        return;
    (void)follow_playback;
    groove_get_view(track, step, view);
    unsigned section = view->playing ? active_section[track] : edit_section[track];
    if (step < GROOVE_STEPS)
        view->step = patterns[section][track][step];
    view->active_steps = 0;
    for (unsigned i = 0; i < GROOVE_STEPS; ++i)
        if (patterns[section][track][i].velocity || patterns[section][track][i].drums)
            view->active_steps |= (uint64_t)1 << i;
    view->edit_section = edit_section[track];
    view->active_section = active_section[track];
    view->chain_position = chain_position[track];
    view->chain_length = chain_count[track];
    view->chain_mode = chain_mode[track];
    if (!view->playing)
        view->next_section = (uint8_t)first_chain_section(track);
    else if (pending_advance[track])
        view->next_section = pending_section[track];
    else {
        unsigned next, pos, plays;
        next_chain(track, &next, &pos, &plays);
        (void)pos; (void)plays;
        view->next_section = (uint8_t)next;
    }
}

uint64_t groove_sections_drum_steps(unsigned track, unsigned drum, unsigned follow_playback)
{
    if (track >= GROOVE_TRACKS || drum >= GROOVE_PADS)
        return 0;
    (void)follow_playback;
    unsigned section = was_playing[track] ? active_section[track] : edit_section[track];
    uint64_t active = 0;
    for (unsigned i = 0; i < GROOVE_STEPS; ++i)
        if (patterns[section][track][i].drums & (1U << drum))
            active |= (uint64_t)1 << i;
    return active;
}

unsigned groove_sections_step_setting(unsigned track, unsigned step, unsigned setting)
{
    if (groove_sections_edit_begin(track))
        return 0;
    unsigned value = groove_step_setting(track, step, setting);
    groove_sections_edit_end(track);
    return value;
}

int groove_sections_step_setting_edit(unsigned track, unsigned step, unsigned setting, int delta)
{
    int r = groove_sections_edit_begin(track);
    if (r)
        return r;
    r = groove_step_setting_edit(track, step, setting, delta);
    groove_sections_edit_end(track);
    return r;
}

void groove_sections_sequence_edit(unsigned track, unsigned step, unsigned note, unsigned velocity)
{
    if (groove_sections_edit_begin(track))
        return;
    groove_sequence_edit(track, step, note, velocity);
    groove_sections_edit_end(track);
}

void groove_sections_project_defaults(struct groove_project *project)
{
    if (!project)
        return;
    memset(&project->sections, 0, sizeof project->sections);
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        project->sections.section_count[t] = 1;
        project->sections.chain_count[t] = 1;
        project->sections.chain_mode[t] = GROOVE_CHAIN_SINGLE_LOOP;
        for (unsigned i = 0; i < GROOVE_CHAIN_SLOTS; ++i)
            project->sections.chain_repeats[t][i] = 1;
        for (unsigned s = 0; s < NUM_SECTIONS - 1; ++s) {
            memcpy(project->sections.step[s][t], project->step[t],
                   sizeof project->sections.step[s][t]);
            locks_clear(project->sections.lock[s][t]);
            unsigned at = 0;
            for (unsigned i = 0; i < GROOVE_LOCKS && at < GROOVE_LOCKS; ++i)
                if (project->sequence.lock[i].track == t)
                    project->sections.lock[s][t][at++] = project->sequence.lock[i];
        }
    }
}

int groove_sections_project_valid(const struct groove_project *project)
{
    if (!project)
        return 0;
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        unsigned count = project->sections.section_count[t];
        unsigned chain = project->sections.chain_count[t];
        if (!count || count > NUM_SECTIONS || chain > GROOVE_CHAIN_SLOTS ||
            project->sections.chain_mode[t] > GROOVE_CHAIN_HOLD_LAST)
            return 0;
        for (unsigned i = 0; i < chain; ++i)
            if (project->sections.chain_section[t][i] >= count ||
                !project->sections.chain_repeats[t][i] ||
                project->sections.chain_repeats[t][i] > 16)
                return 0;
        for (unsigned s = 0; s < NUM_SECTIONS - 1; ++s)
            for (unsigned i = 0; i < GROOVE_LOCKS; ++i) {
                const struct groove_parameter_lock *lock = &project->sections.lock[s][t][i];
                if (lock->track != 255 && (lock->track != t || lock->step >= GROOVE_STEPS))
                    return 0;
            }
    }
    return 1;
}

void groove_sections_project_capture(struct groove_project *project)
{
    if (!project)
        return;
    if (edit_track < GROOVE_TRACKS)
        groove_sections_edit_end(edit_track);
    struct groove_sequence_options options;
    groove_sequence_options_copy(&options);
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t)
        if (loaded_section[t] < NUM_SECTIONS) {
            groove_sequence_read(t, 0, patterns[loaded_section[t]][t], GROOVE_STEPS);
            locks_save_track(t, loaded_section[t]);
        }
    memcpy(project->step, patterns[0], sizeof project->step);
    for (unsigned s = 1; s < NUM_SECTIONS; ++s) {
        memcpy(project->sections.step[s - 1], patterns[s], sizeof patterns[s]);
        memcpy(project->sections.lock[s - 1], section_locks[s], sizeof section_locks[s]);
    }
    memset(options.lock, 255, sizeof options.lock);
    unsigned at = 0;
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t)
        for (unsigned i = 0; i < GROOVE_LOCKS; ++i) {
            const struct groove_parameter_lock *lock = &section_locks[0][t][i];
            if (lock->track != 255 && at < GROOVE_LOCKS)
                options.lock[at++] = *lock;
        }
    project->sequence = options;
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        project->sections.section_count[t] = section_count[t];
        project->sections.chain_count[t] = chain_count[t];
        project->sections.chain_mode[t] = chain_mode[t];
        memcpy(project->sections.chain_section[t], chain_section[t], GROOVE_CHAIN_SLOTS);
        memcpy(project->sections.chain_repeats[t], chain_repeats[t], GROOVE_CHAIN_SLOTS);
    }
}

void groove_sections_project_restore(const struct groove_project *project)
{
    if (!project || !groove_sections_project_valid(project))
        return;
    struct groove_sequence_options options = project->sequence;
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        memcpy(patterns[0][t], project->step[t], sizeof patterns[0][t]);
        for (unsigned s = 1; s < NUM_SECTIONS; ++s)
            memcpy(patterns[s][t], project->sections.step[s - 1][t], sizeof patterns[s][t]);
        for (unsigned s = 0; s < NUM_SECTIONS; ++s)
            locks_clear(section_locks[s][t]);
        unsigned at = 0;
        for (unsigned i = 0; i < GROOVE_LOCKS && at < GROOVE_LOCKS; ++i)
            if (options.lock[i].track == t)
                section_locks[0][t][at++] = options.lock[i];
        for (unsigned s = 1; s < NUM_SECTIONS; ++s)
            memcpy(section_locks[s][t], project->sections.lock[s - 1][t],
                   sizeof section_locks[s][t]);
        section_count[t] = project->sections.section_count[t];
        chain_count[t] = project->sections.chain_count[t];
        chain_mode[t] = project->sections.chain_mode[t];
        memcpy(chain_section[t], project->sections.chain_section[t], GROOVE_CHAIN_SLOTS);
        memcpy(chain_repeats[t], project->sections.chain_repeats[t], GROOVE_CHAIN_SLOTS);
        edit_section[t] = 0;
        chain_position[t] = 0;
        plays_done[t] = 1;
        pending_advance[t] = was_playing[t] = 0;
        active_section[t] = (uint8_t)first_chain_section(t);
        loaded_section[t] = 0;
        if (active_section[t] != 0)
            load_pattern(t, active_section[t], 1);
    }
}
