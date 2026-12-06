/* Keep stock event IDs and row construction, including the existing USB hide. */
static LvObj *work_modes_page, *work_modes_rows[5], *work_modes_footer;
static LvObj *direct_mode_row, *sync_mode_row;
static int work_modes_layout_applied, work_modes_direct_mark;
enum {WORK_MODE_IGNORE_LAYOUT = 0x20000};

static void work_modes_deleted(void *e)
{
    if (lv_event_target(e) == work_modes_page) {
        if (sync_origin == work_modes_page) sync_origin = 0;
        work_modes_page = work_modes_footer = direct_mode_row = sync_mode_row = 0;
        work_modes_layout_applied = work_modes_direct_mark = 0;
        for (unsigned i = 0; i < 5; i++) work_modes_rows[i] = 0;
    }
    validation_count = 0;
}

static int work_modes_row_id(LvObj *row)
{
    unsigned *spec = *(unsigned **)((char *)row + 8);
    if (!spec) return -1;
    unsigned count = spec[8] >> 16, *events = (unsigned *)spec[3];
    if (count > 32) return -1;
    for (unsigned i = 0; events && i < count; i++)
        if (events[i * 3] == 0x46b9cc && (events[i * 3 + 2] & 255) == 7 && events[i * 3 + 1] < 5)
            return (int)events[i * 3 + 1];
    return -1;
}

static void work_modes_position(LvObj *row, int y)
{
    if (!row) return;
    lv_add_flag(row, WORK_MODE_IGNORE_LAYOUT);
    lv_align(row, 1, 0, y);
}

static void work_modes_selection(int direct)
{
    /* 46d848 changes the stock indicator's checked state, leaving the
     * outlined circle visible. Its state setters skip unchanged states. */
    void (*select_row)(LvObj *, int) = FN(0x46d848, void (*)(LvObj *, int));
    if (direct_mode_row) select_row(direct_mode_row, direct);
    if (direct || work_modes_direct_mark) {
        const unsigned mode = *(unsigned *)0x8e16d4;
        for (unsigned i = 0; i < 5; i++)
            if (work_modes_rows[i]) select_row(work_modes_rows[i], !direct && i == mode);
    }
    work_modes_direct_mark = direct;
}

static void work_modes_prepare(void)
{
    if (!active) {
        if (!work_modes_layout_applied) return;
        work_modes_layout_applied = 0;
        if (work_modes_page && lv_valid(work_modes_page)) work_modes_selection(0);
        show(direct_mode_row, 0);
        show(sync_mode_row, 0);
        if (work_modes_page && lv_valid(work_modes_page)) {
            for (unsigned i = 0; i < 5; i++) {
                lv_clear_flag(work_modes_rows[i], WORK_MODE_IGNORE_LAYOUT);
                show(work_modes_rows[i], 1);
            }
            if (work_modes_footer) lv_clear_flag(work_modes_footer, WORK_MODE_IGNORE_LAYOUT);
        }
        return;
    }
    LvObj *screen = lv_active_screen(lv_disp_default());
    if (!screen || !lv_valid(screen)) return;
    if (screen != work_modes_page) {
        unsigned count = FN(0x4f889c, unsigned (*)(LvObj *))(screen);
        if (count != 7) return;
        LvObj *rows[5] = {0};
        unsigned found = 0;
        for (unsigned i = 1; i < count; i++) {
            LvObj *row = FN(0x4f8850, LvObj *(*)(LvObj *, int))(screen, (int)i);
            int id = row ? work_modes_row_id(row) : -1;
            if (id >= 0 && !rows[id]) {
                rows[id] = row;
                found++;
            }
        }
        if (found != 5) return;
        work_modes_page = screen;
        work_modes_layout_applied = work_modes_direct_mark = 0;
        work_modes_footer = FN(0x4f8850, LvObj *(*)(LvObj *, int))(screen, 6);
        for (unsigned i = 0; i < 5; i++) work_modes_rows[i] = rows[i];
        lv_add_cb(screen, work_modes_deleted, DISC_LV_DELETE, 0);
        LvObj *(*native_row)(LvObj *, const char *, unsigned, void (*)(void *)) =
            FN(0x46d5c0, LvObj *(*)(LvObj *, const char *, unsigned, void (*)(void *)));
        direct_mode_row = native_row(screen, "2.4g Direct", 6, direct_enter_click);
        sync_mode_row = native_row(screen, "同步模式", 7, sync_mode_enter);
    }

    /* Changing LVGL style coordinates during refresh invalidates the very
     * rows being painted. Lay out once, then let native scrolling move them. */
    if (!work_modes_layout_applied) {
        work_modes_layout_applied = 1;
        const int positions[] = {57, 116, 0, 175, 293};
        for (unsigned i = 0; i < 5; i++) {
            show(work_modes_rows[i], i != 2);
            if (i != 2) work_modes_position(work_modes_rows[i], positions[i]);
        }
        show(direct_mode_row, 1);
        show(sync_mode_row, 1);
        work_modes_position(direct_mode_row, 234);
        work_modes_position(sync_mode_row, 352);
        work_modes_position(work_modes_footer, 411);
    }
    work_modes_selection(direct_mode());
}
