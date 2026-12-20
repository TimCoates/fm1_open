/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "instrument.h"
#include <string.h>

static struct groove_step engine_pattern[GROOVE_TRACKS][GROOVE_STEPS];
static struct groove_sequence_options engine_options;
static uint8_t engine_playing[GROOVE_TRACKS], engine_position[GROOVE_TRACKS];
static uint8_t engine_length[GROOVE_TRACKS];
static unsigned dirty;

void groove_sequence_options_copy(struct groove_sequence_options *options)
{
    *options = engine_options;
}

void groove_sequence_options_set(const struct groove_sequence_options *options)
{
    engine_options = *options;
}

void groove_sequence_read(unsigned track, unsigned first, struct groove_step *cells, unsigned count)
{
    memcpy(cells, engine_pattern[track] + first, count * sizeof *cells);
}

void groove_sequence_replace(unsigned track, unsigned first, const struct groove_step *cells, unsigned count)
{
    memcpy(engine_pattern[track] + first, cells, count * sizeof *cells);
}

void groove_get_view(unsigned track, unsigned step, struct groove_view *view)
{
    memset(view, 0, sizeof *view);
    view->playing = engine_playing[track];
    view->play_step = engine_position[track];
    view->sequence_length = engine_length[track];
    view->next_length = engine_length[track];
    view->step = engine_pattern[track][step];
}

unsigned groove_project_dirty(void)
{
    return dirty;
}

void groove_project_clean(void)
{
    dirty = 0;
}

void groove_project_touch(void)
{
    dirty = 1;
}

unsigned groove_step_setting(unsigned track, unsigned step, unsigned setting)
{
    (void)track;
    (void)step;
    (void)setting;
    return 0;
}

int groove_step_setting_edit(unsigned track, unsigned step, unsigned setting, int delta)
{
    (void)track;
    (void)step;
    (void)setting;
    (void)delta;
    return 0;
}

void groove_sequence_edit(unsigned track, unsigned step, unsigned note, unsigned velocity)
{
    engine_pattern[track][step].note = (uint8_t)note;
    engine_pattern[track][step].velocity = (uint8_t)velocity;
}

static int expect_section(unsigned track, unsigned expected)
{
    struct groove_view view;
    groove_sections_get_view(track, 0, 1, &view);
    return view.active_section == expected;
}

static void reset(unsigned second_length)
{
    memset(engine_pattern, 0, sizeof engine_pattern);
    memset(&engine_options, 0, sizeof engine_options);
    memset(engine_playing, 0, sizeof engine_playing);
    memset(engine_position, 0, sizeof engine_position);
    engine_length[0] = 16;
    engine_length[1] = (uint8_t)second_length;
    engine_length[2] = 48;
    engine_length[3] = 64;
    engine_pattern[0][0].note = 60;
    engine_pattern[0][0].velocity = 100;
    engine_pattern[1][0].note = 48;
    engine_pattern[1][0].velocity = 90;
    dirty = 0;
    groove_sections_init();
}

static int start_track(unsigned track)
{
    engine_playing[track] = 1;
    engine_position[track] = 0;
    groove_sections_poll();
    return expect_section(track, 0);
}

static void page_boundary(unsigned track, unsigned length)
{
    engine_position[track] = (uint8_t)(length - 1);
    groove_sections_poll();
    engine_position[track] = 0;
    groove_sections_poll();
}

int main(void)
{
    reset(32);
    if (groove_sections_add(0) || groove_sections_count(0) != 2)
        return 1;
    struct groove_step cell;
    if (groove_sections_edit_step(0, 0, &cell) || cell.note != 60 || cell.velocity != 100)
        return 2;
    if (groove_sections_chain_edit(0, 1, 1, 0, 0) ||
        groove_sections_chain_edit(0, 0, 0, 0, 1) ||
        groove_sections_chain_count(0) != 2)
        return 3;
    if (!start_track(0))
        return 4;
    engine_position[0] = 15;
    groove_sections_poll();
    if (!expect_section(0, 0))
        return 5;
    engine_position[0] = 0;
    groove_sections_poll();
    if (!expect_section(0, 1))
        return 6;
    page_boundary(0, 16);
    if (!expect_section(0, 0))
        return 7;
    page_boundary(0, 16);
    if (!expect_section(0, 1))
        return 27;
    page_boundary(0, 16);
    if (!expect_section(0, 0))
        return 35;

    reset(16);
    if (!start_track(0))
        return 36;
    page_boundary(0, 16);
    page_boundary(0, 16);
    page_boundary(0, 16);
    if (!expect_section(0, 0))
        return 37;

    reset(16);
    if (groove_sections_add(0) || groove_sections_chain_edit(0, 0, 0, 1, 0) ||
        groove_sections_chain_edit(0, 1, 1, 0, 0) ||
        groove_sections_chain_edit(0, 1, 0, 1, 0) ||
        groove_sections_chain_edit(0, 0, 0, 0, 1))
        return 8;
    if (!start_track(0))
        return 9;
    page_boundary(0, 16);
    if (!expect_section(0, 0))
        return 10;
    page_boundary(0, 16);
    if (!expect_section(0, 1))
        return 11;
    page_boundary(0, 16);
    if (!expect_section(0, 1))
        return 12;
    page_boundary(0, 16);
    if (!expect_section(0, 0))
        return 28;
    page_boundary(0, 16);
    if (!expect_section(0, 0))
        return 29;
    page_boundary(0, 16);
    if (!expect_section(0, 1))
        return 30;
    page_boundary(0, 16);
    if (!expect_section(0, 1))
        return 31;

    reset(32);
    if (groove_sections_add(0) || groove_sections_chain_edit(0, 1, 1, 0, 0) ||
        groove_sections_chain_edit(0, 0, 0, 0, 1) ||
        groove_sections_chain_edit(0, 0, 0, 0, 1))
        return 13;
    if (!start_track(0))
        return 14;
    page_boundary(0, 16);
    if (!expect_section(0, 1))
        return 15;
    page_boundary(0, 16);
    if (!expect_section(0, 1))
        return 16;
    page_boundary(0, 16);
    if (!expect_section(0, 1))
        return 32;

    reset(32);
    if (groove_sections_add(0) || groove_sections_edit_set(0, 1))
        return 17;
    if (!start_track(0))
        return 18;
    groove_sections_sequence_edit(0, 0, 62, 110);
    if (engine_pattern[0][0].note != 60 ||
        groove_sections_edit_step(0, 0, &cell) || cell.note != 62 ||
        !expect_section(0, 0))
        return 19;

    reset(32);
    if (groove_sections_chain_remove(0, 0) ||
        groove_sections_chain_count(0) != 0 ||
        !start_track(0))
        return 20;
    page_boundary(0, 16);
    if (!expect_section(0, 0))
        return 21;

    reset(32);
    if (groove_sections_add(0) || groove_sections_chain_insert(0, 0) ||
        groove_sections_chain_count(0) != 2 ||
        groove_sections_chain_section(0, 0) != 1)
        return 33;

    reset(16);
    if (groove_sections_add(0) || groove_sections_edit_set(0, 1))
        return 38;
    groove_sections_sequence_edit(0, 0, 62, 100);
    if (groove_sections_add(0) || groove_sections_edit_set(0, 2))
        return 39;
    groove_sections_sequence_edit(0, 0, 64, 100);
    if (groove_sections_edit_set(0, 1) ||
        groove_sections_chain_edit(0, 1, 1, 0, 0) ||
        !start_track(0))
        return 40;
    engine_position[0] = 15;
    groove_sections_poll();
    if (groove_sections_remove(0) || groove_sections_count(0) != 2 ||
        groove_sections_edit_set(0, 1) ||
        groove_sections_edit_step(0, 0, &cell) || cell.note != 64)
        return 41;

    reset(32);
    if (groove_sections_add(0) || groove_sections_chain_edit(0, 1, 1, 0, 0) ||
        groove_sections_chain_edit(0, 0, 0, 0, 1) ||
        groove_sections_add(1) || groove_sections_chain_edit(1, 1, 1, 0, 0) ||
        groove_sections_chain_edit(1, 0, 0, 0, 1) ||
        groove_sections_add(2) || groove_sections_chain_edit(2, 1, 1, 0, 0) ||
        groove_sections_chain_edit(2, 0, 0, 0, 1) ||
        groove_sections_add(3) || groove_sections_chain_edit(3, 1, 1, 0, 0) ||
        groove_sections_chain_edit(3, 0, 0, 0, 1) ||
        !start_track(0))
        return 22;
    engine_position[0] = 15;
    engine_position[1] = 15;
    engine_position[2] = 47;
    engine_position[3] = 47;
    engine_playing[1] = 1;
    engine_playing[2] = 1;
    engine_playing[3] = 1;
    groove_sections_poll();
    if (!expect_section(0, 0) || !expect_section(1, 0) ||
        !expect_section(2, 0) || !expect_section(3, 0))
        return 23;
    engine_position[0] = 0;
    engine_position[1] = 0;
    engine_position[2] = 0;
    engine_position[3] = 48;
    groove_sections_poll();
    if (!expect_section(0, 1) || !expect_section(1, 0) ||
        !expect_section(2, 1) || !expect_section(3, 0))
        return 24;
    page_boundary(1, 32);
    if (!expect_section(1, 1) || !expect_section(2, 1))
        return 25;
    page_boundary(3, 64);
    if (!expect_section(3, 1))
        return 34;

    struct groove_project project;
    memset(&project, 0, sizeof project);
    project.step[0][0].note = 60;
    groove_sections_project_defaults(&project);
    if (!groove_sections_project_valid(&project) ||
        project.sections.step[0][0][0].note != 60 ||
        project.sections.step[1][0][0].note != 60)
        return 26;
    project.sections.section_count[0] = 2;
    project.sections.chain_count[0] = 2;
    project.sections.chain_mode[0] = GROOVE_CHAIN_LOOP;
    project.sections.chain_section[0][1] = 1;
    project.sections.step[0][0][0].note = 62;
    if (!groove_sections_project_valid(&project))
        return 42;
    groove_sections_project_restore(&project);
    if (groove_sections_edit_set(0, 1) ||
        groove_sections_edit_step(0, 0, &cell) || cell.note != 62)
        return 43;
    struct groove_project captured;
    memset(&captured, 0, sizeof captured);
    groove_sections_project_capture(&captured);
    if (captured.sections.section_count[0] != 2 ||
        captured.sections.chain_mode[0] != GROOVE_CHAIN_LOOP ||
        captured.sections.chain_section[0][1] != 1 ||
        captured.sections.step[0][0][0].note != 62)
        return 44;
    return 0;
}
