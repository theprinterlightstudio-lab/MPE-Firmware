/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork: SEQ > GRID, the selected track's 64 steps as squares (4 rows of 16) over the whole page, the knobs' titles
 * only in a thin row on top, and the note it writes at the bottom:
 *   KNOB 1 CURSOR  the step
 *   KNOB 2 PITCH   the note it writes (heard as it turns: seq.c seq_audition, aud_note)
 *   KNOB 3 VEL     its velocity
 *   KNOB 4 LEN     its length in steps (a TIE after it for each more)
 * REC tapped here writes PITCH at the cursor (VEL, LEN) and moves on by LEN (held: REC clears the track, as anywhere); a
 * key writes its own note the same way (and PITCH becomes it). One undo each (SAVE held). Squares: a note THEME (accented:
 * the accent), its held part (TIE) the same, dimmer; an empty step a RAISE outline; past LEN nothing; the cursor an
 * accent ring; the step playing TEXT. Included by ui_graph.c; drawn by ui_draw.c (grid64_full), the knobs ui_input.c */
static struct { uint8_t pitch, vel, len; } g64 = {60, 100, 1};
static uint32_t steps_hash(const track_t *t);          /* (ui_graph.c) */
static int grid64_page(void) { return !ui.home && cur_page()->graph == GR_GRID64; }
static void g64_note_name(char *b, uint32_t n)
{
    static const char *const NM[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    str_cpy(b, NM[n % 12u], 4);
    fmt_int(b + str_len(b), (int32_t)(n / 12u) - 1);
}
/* the note at the cursor: PITCH (or the key's), VEL, LEN; the cursor on by LEN */
static void grid64_write(uint32_t note)
{
    track_t *t = TSEL;
    step_t *st = &t->step[ui.cursor % NSTEP];
    uint32_t len = (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP);
    if (chain_busy()) {
        ui_message("STOP TO EDIT");
        return;
    }
    step_undo_take(t, 0);
    st->note[0] = (uint8_t)note;
    st->n = 1;
    st->time = ST_NOTE;
    st->vel = g64.vel;
    st->flags &= (uint8_t)~(SF_ACCENT | SF_SLIDE);
    (void)note_set_len(t, ui.cursor, g64.len);
    motion_undo_done(t);
    last_note = (uint8_t)note;
    cursor_set((int32_t)((ui.cursor + g64.len) % len));
    ui.force = 1;
}
static void grid64_knob(uint32_t slot, int32_t steps)
{
    if (!steps)
        return;
    if (slot == 0u) {
        cursor_set((int32_t)ui.cursor + steps);
    } else if (slot == 1u) {
        g64.pitch = (uint8_t)clamp((int32_t)g64.pitch + steps, 0, 127);
        if (!song.playing)
            aud_note = (uint32_t)(song.sel + 1u) | (uint32_t)g64.pitch << 8 | (uint32_t)g64.vel << 16;   /* (heard) */
    } else if (slot == 2u) {
        g64.vel = (uint8_t)clamp((int32_t)g64.vel + accel(EN_K3, steps, 126), 1, 127);
    } else {
        g64.len = (uint8_t)clamp((int32_t)g64.len + steps, 1, 16);
    }
}
/* the keys on GRID: the first one pressed writes its note (and is PITCH from now on) */
static void grid64_keys(uint32_t pressed)
{
    uint32_t k, note;
    for (k = 0; k < 27u; k++)
        if ((pressed >> k) & 1u) {
            note = kb_map(TSEL, k);
            if (note == KB_SILENT)
                continue;
            g64.pitch = (uint8_t)note;
            grid64_write(note);
            return;
        }
}

static void grid64_paint(int32_t oy, int32_t H)
{
    static const char *const TI[4] = {"CURSOR", "PITCH", "VEL", "LEN"};
    const track_t *t = TSEL;
    const step_t *s = seq_steps(t);
    uint32_t len = (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP), i, c, hot = ui.hot_t ? ui.hot_col + 1u : 0u, tie_of = 0;
    int32_t gy0 = 22, pitch = (H - 22 - 26) / 4, sq = pitch - 6 < 12 ? pitch - 6 : 12, x, y;
    char b[40], nb[8];
    cv_oy = oy;
    cv_rrect(3, 0, 234, H, 6, T_SURF, T_BG);
    for (c = 0; c < 4u; c++) {                       /* the knobs' titles */
        GFX_HOOK_ALIGN(3 + 58 * (int32_t)c, 0, 3 + 58 * (int32_t)c + 58, 0, AL_H, "grid knob title centred");
        cv_text_in(3 + 58 * (int32_t)c, 5, 58, &AF_S, TI[c], hot == c + 1u ? T_ACCENT : T_MID, T_SURF);
    }
    if (sq < 6)
        sq = 6;
    for (i = 0; i < 64u; i++) {
        const step_t *st = &s[i];
        uint16_t col;
        x = 10 + (int32_t)(i % 16u) * 14 + (int32_t)(i % 16u / 4u) * 0;
        y = gy0 + (int32_t)(i / 16u) * pitch + (pitch - sq) / 2;
        if (i >= len) {                               /* past LEN: a faint square (the 64 always there) */
            cv_rrect(x, y, 12, sq, 2, T_RAISE, T_SURF);
            cv_rrect(x + 1, y + 1, 10, sq - 2, 2, T_SURF, T_RAISE);
            continue;
        }
        if (step_on(st)) {
            tie_of = 1;
            col = (st->flags & SF_ACCENT) ? T_ACCENT : T_THEME;
            cv_rrect(x, y, 12, sq, 2, col, T_SURF);
        } else if (st->time == ST_TIE && tie_of) {
            cv_rrect(x, y, 12, sq, 2, T_MID, T_SURF);
        } else {
            tie_of = 0;
            cv_rrect(x, y, 12, sq, 2, T_RAISE, T_SURF);
            cv_rrect(x + 2, y + 2, 8, sq - 4, 1, T_SURF, T_RAISE);
        }
        if (song.playing && t->seq_idx == i)
            cv_rect(x, y + sq + 1, 12, 2, T_TEXT);
        if (i == ui.cursor) {                         /* the cursor: a ring round the square */
            cv_rect(x - 1, y - 2, 14, 1, T_ACCENT);
            cv_rect(x - 1, y + sq + 1, 14, 1, T_ACCENT);
            cv_rect(x - 2, y - 1, 1, sq + 2, T_ACCENT);
            cv_rect(x + 12, y - 1, 1, sq + 2, T_ACCENT);
        }
    }
    g64_note_name(nb, g64.pitch);                        /* what it writes */
    str_cpy(b, nb, sizeof b);
    str_cpy(b + str_len(b), "  VEL ", sizeof b - str_len(b));
    fmt_int(b + str_len(b), g64.vel);
    str_cpy(b + str_len(b), "  LEN ", sizeof b - str_len(b));
    fmt_int(b + str_len(b), g64.len);
    str_cpy(b + str_len(b), "  STEP ", sizeof b - str_len(b));
    fmt_int(b + str_len(b), (int32_t)ui.cursor + 1);
    GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H, "grid line centred");
    cv_text_in(0, H - 20, 240, &AF_M, b, T_TEXT, T_SURF);
    cv_oy = 0;
}
static void grid64_full(void)
{
    static uint32_t sig;
    const track_t *t = TSEL;
    int32_t H = foot_y() - Y_LABEL - 2, h1 = H / 2;
    uint32_t h = steps_hash(t) * 31u + ui.cursor * 7919u + (song.playing ? t->seq_idx + 1u : 0u) * 104729u +
                 ((uint32_t)g64.pitch | (uint32_t)g64.vel << 8 | (uint32_t)g64.len << 16) * 2654435761u +
                 (ui.hot_t ? ui.hot_col + 1u : 0u) * 15485863u + (uint32_t)t->p[P_SLEN] * 1299709u + song.sel;
    if (!ui.force && h == sig)
        return;
    sig = h;
    cv_begin(240, (uint32_t)h1, T_BG);
    grid64_paint(0, H);
    cv_blit(0, Y_LABEL);
    cv_begin(240, (uint32_t)(H - h1), T_BG);
    grid64_paint(-h1, H);
    cv_blit(0, Y_LABEL + (uint32_t)h1);
}
