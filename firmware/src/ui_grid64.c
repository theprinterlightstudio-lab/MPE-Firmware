/* SPDX-License-Identifier: GPL-3.0-only */
/* MPE fork: SEQ > GRID, the selected track's 64 steps as a line grid (4 rows of 16, the downbeats shaded) over the whole
 * page, a thin tab on top with the knobs (the footer the small one, ui.c foot_y):
 *   KNOB 1 CURSOR  the step
 *   KNOB 2 PITCH   the note it writes (heard as it turns: seq.c seq_audition, aud_note)
 *   KNOB 3 VEL     its velocity
 *   KNOB 4 LEN     its length in steps (a TIE after it for each more)
 * OCT+ writes PITCH at the cursor (VEL, LEN) and moves on by LEN, OCT- erases the cursor's note (and its TIEs); REC
 * arms as anywhere (held: clears the track); a key writes its own note as OCT+ (and PITCH becomes it). KNOB 3 on a note
 * sets its velocity too; KNOB 1 landing on a note takes its velocity. One undo each (SAVE held). A note's bar rises
 * from the cell's foot as high as its velocity. Included by ui_graph.c; drawn by ui_draw.c (grid64_full), the knobs ui_input.c */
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
/* OCT- on GRID: the cursor's note and its TIEs gone */
static void grid64_erase(void)
{
    track_t *t = TSEL;
    uint32_t i = ui.cursor % NSTEP, n;
    if (chain_busy()) {
        ui_message("STOP TO EDIT");
        return;
    }
    if (!step_on(&t->step[i]))
        return;
    step_undo_take(t, 0);
    n = note_len(t, i);
    while (n--)
        step_clear(&t->step[i + n]);
    motion_undo_done(t);
    ui.force = 1;
}
static void grid64_knob(uint32_t slot, int32_t steps)
{
    if (!steps)
        return;
    if (slot == 0u) {
        const step_t *st;
        cursor_set((int32_t)ui.cursor + steps);
        st = &TSEL->step[ui.cursor % NSTEP];
        if (step_on(st) && st->vel)                  /* (a note: its velocity on KNOB 3) */
            g64.vel = st->vel;
    } else if (slot == 1u) {
        g64.pitch = (uint8_t)clamp((int32_t)g64.pitch + steps, 0, 127);
        if (!song.playing)
            aud_note = (uint32_t)(song.sel + 1u) | (uint32_t)g64.pitch << 8 | (uint32_t)g64.vel << 16;   /* (heard) */
    } else if (slot == 2u) {
        step_t *st = &TSEL->step[ui.cursor % NSTEP];
        g64.vel = (uint8_t)clamp((int32_t)g64.vel + accel(EN_K3, steps, 126), 1, 127);
        if (step_on(st))                             /* the note under the cursor: its velocity */
            st->vel = g64.vel;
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

/* the page: a thin tab on top (each knob's title and value, S), then the 64 steps as a line grid filling the rest: 4 rows
 * of 16 cells, a 1 px line between cells, 3 px between beats; each beat's first cell (the downbeat) a lighter shade of
 * the same background; a note THEME (accented: the accent), its held part (TIE) THEME half-way to the background; past LEN
 * near the background; the cursor a 2 px accent frame inside its cell; the step playing a TEXT bar along its foot */
static void grid64_paint(int32_t oy, int32_t H)
{
    const track_t *t = TSEL;
    const step_t *s = seq_steps(t);
    uint32_t len = (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP), i, c, hot = ui.hot_t ? ui.hot_col + 1u : 0u, tie_of = 0;
    int32_t bh = 0;                                  /* (the bar's height: the note's, for its TIEs too) */
    int32_t gy0 = 16, rh = (H - gy0 - 2) / 4, x, y, w;
    char b[4][16], nb[8];
    uint16_t off = T_RAISE, down = ux_mix(T_RAISE, T_MID, 30), past = ux_mix(T_SURF, T_RAISE, 35);
    uint16_t tie = ux_mix(T_THEME, T_SURF, 45);
    cv_oy = oy;
    cv_rect(0, 0, 240, H, T_BG);
    g64_note_name(nb, g64.pitch);                    /* the tab: each knob, title and value */
    str_cpy(b[0], "STEP ", 16);
    fmt_int(b[0] + 5, (int32_t)ui.cursor + 1);
    str_cpy(b[1], "PITCH ", 16);
    str_cpy(b[1] + 6, nb, 10);
    str_cpy(b[2], "VEL ", 16);
    fmt_int(b[2] + 4, g64.vel);
    str_cpy(b[3], "LEN ", 16);
    fmt_int(b[3] + 4, g64.len);
    for (c = 0; c < 4u; c++) {
        GFX_HOOK_ALIGN(60 * (int32_t)c, 0, 60 * (int32_t)c + 60, 0, AL_H, "grid tab centred");
        cv_text_in(60 * (int32_t)c, 2, 60, &AF_S, b[c], hot == c + 1u ? T_ACCENT : T_MID, T_BG);
    }
    for (i = 0; i < 64u; i++) {
        const step_t *st = &s[i];
        uint32_t col16 = i % 16u;
        uint16_t f = 0, bg = col16 % 4u == 0u ? down : off;
        x = 4 + (int32_t)col16 * 14 + (int32_t)(col16 / 4u) * 2;
        y = gy0 + (int32_t)(i / 16u) * rh;
        w = 13;
        if (i >= len)
            bg = past;
        else if (step_on(st)) {
            tie_of = 1;
            f = (st->flags & SF_ACCENT) ? T_ACCENT : T_THEME;
            bh = clamp((rh - 1) * (int32_t)(st->vel ? st->vel : 100u) / 127, 3, rh - 1);
        } else if (st->time == ST_TIE && tie_of)
            f = tie;
        else
            tie_of = 0;
        cv_rect(x, y, w, rh - 1, bg);
        if (f)                                       /* the note: a bar from the foot, as high as its velocity */
            cv_rect(x, y + rh - 1 - bh, w, bh, f);
        if (i < len && song.playing && t->seq_idx == i)
            cv_rect(x, y + rh - 5, w, 3, T_TEXT);
        if (i == ui.cursor) {                         /* the cursor: a 2 px frame inside the cell */
            cv_rect(x, y, w, 2, T_ACCENT);
            cv_rect(x, y + rh - 3, w, 2, T_ACCENT);
            cv_rect(x, y, 2, rh - 1, T_ACCENT);
            cv_rect(x + w - 2, y, 2, rh - 1, T_ACCENT);
        }
    }
    cv_oy = 0;
}
static void grid64_full(void)
{
    static uint32_t sig;
    const track_t *t = TSEL;
    int32_t H = foot_y() - Y_LABEL - 2, h1 = H / 2;
    uint32_t h = steps_hash(t) * 31u + (uint32_t)t->step[ui.cursor % NSTEP].vel * 7u + ui.cursor * 7919u + (song.playing ? t->seq_idx + 1u : 0u) * 104729u +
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
