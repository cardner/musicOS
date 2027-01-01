/* eq_pro.c - 专业 view: draggable curve and five PEQ slots.
 *
 * The five slots are compact rows (number, enabled dot, type, chevron) with no
 * parameter read-out: the details live in one shared modal so the list keeps
 * natural spacing.  The modal edits the band selected by ui->open_band and
 * shares the same EqState/curve as the 通用 view.
 */
#include "frontends/lvgl/eq/eq_internal.h"
#include "shared/i18n.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIST_Y 214
#define FOOT_Y (UI_BODY_H - UI_GAP - UI_ROW_S)
#define STATE_Y (FOOT_Y - 30)
#define LIST_H (STATE_Y - UI_GAP / 2 - LIST_Y)

#define ROW_DOT 8

/* Field name, slider, value: one line each in both dialogs. */
#define FIELD_H 56
#define FIELD_X (UI_MODAL_PAD + 84)
#define VALUE_W 92
#define VALUE_X (UI_MODAL_W - UI_MODAL_PAD - VALUE_W)
#define SLIDER_X (FIELD_X + UI_SLIDER_H / 2)
#define SLIDER_W (VALUE_X - UI_GAP - UI_SLIDER_H / 2 - SLIDER_X)

static void preamp_row_cb(lv_event_t *e);

static int band_index(lv_event_t *e) {
    lv_obj_t *target = lv_event_get_current_target_obj(e);
    return (int)(intptr_t)lv_obj_get_user_data(target);
}

static void pro_apply_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (ui) eq_ui_apply(ui);
}

static void pro_reset_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui) return;
    eq_reset_flat(&ui->st);
    eq_ui_mark_dirty(ui);
}

static void preamp_sw_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui || ui->updating || !ui->pro) return;
    ui->st.preamp_auto =
        lv_obj_has_state(ui->pro->pdlg.sw, LV_STATE_CHECKED) ? 1 : 0;
    eq_ui_mark_dirty(ui);
}

static void preamp_slider_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui || ui->updating || !ui->pro) return;
    int v = lv_slider_get_value(ui->pro->pdlg.slider);
    ui->st.preamp_manual = (double)v / 10.0;
    ui->st.preamp_auto = 0;
    eq_ui_mark_dirty(ui);
}

void eq_pro_show(EqProView *v, int on) {
    if (!v) return;
    if (!on) {
        if (v->ui) v->ui->open_band = -1;
        if (v->dlg.shade) ui_set_hidden(v->dlg.shade, 1);
        if (v->pdlg.shade) ui_set_hidden(v->pdlg.shade, 1);
    }
    if (v->root) ui_set_hidden(v->root, on ? 0 : 1);
}

/* ------------------------------------------------------------------ */
/* rows                                                                */
/* ------------------------------------------------------------------ */

static void band_head_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui || !ui->pro) return;
    eq_pro_open_dialog(ui, band_index(e));
}

/* A list row with a dot in front: lit while the band takes part. */
static UiRow make_row(EqUI *ui, EqProView *v, int y, const char *title,
                      const char *value, lv_event_cb_t cb, lv_obj_t **dot) {
    UiRowParams p = {
        .title = title, .value = value, .indent = UI_MARGIN, .chevron = 1,
        .cb = cb, .user = ui,
    };
    UiRow r = ui_row(v->list, y, ui->fonts, &p);
    *dot = ui_obj_new(r.row, UI_MARGIN, (r.h - ROW_DOT) / 2, ROW_DOT, ROW_DOT);
    lv_obj_remove_flag(*dot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(*dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(*dot, C_ACCENT, 0);
    lv_obj_set_style_bg_opa(*dot, LV_OPA_COVER, 0);
    return r;
}

void eq_pro_rebuild_rows(EqUI *ui) {
    if (!ui || !ui->pro) return;
    EqProView *v = ui->pro;
    lv_obj_clean(v->list);
    memset(v->row, 0, sizeof(v->row));
    int y = 0;
    for (int i = 0; i < EQ_BANDS; i++) {
        EqBandRow *b = &v->row[i];
        UiRow r = make_row(ui, v, y, "", NULL, band_head_cb, &b->dot);
        b->card = r.row;
        b->type = r.title;
        lv_obj_set_user_data(r.row, (void *)(intptr_t)i);
        y += r.h;
    }
    UiRow r = make_row(ui, v, y, "Preamp", "", preamp_row_cb, &v->preamp.dot);
    v->preamp.state = r.value;
}

/* ------------------------------------------------------------------ */
/* band dialog                                                         */
/* ------------------------------------------------------------------ */

static void dialog_field_label(EqUI *ui, lv_obj_t *parent, const char *text,
                               int y) {
    lv_obj_t *l = ui_label_new(parent, text, ui->fonts->text_sm, C_MUTED,
                               UI_MODAL_PAD, y + (FIELD_H - 28) / 2);
    ui_label_dot(l, FIELD_X - UI_MODAL_PAD, 28, LV_TEXT_ALIGN_LEFT);
}

static lv_obj_t *dialog_slider(lv_obj_t *card, int y, int min, int max,
                               int value, lv_event_cb_t cb, EqUI *ui) {
    lv_obj_t *s = ui_slider(card, SLIDER_X, y + (FIELD_H - UI_SLIDER_H) / 2,
                            SLIDER_W, min, max, value);
    lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, ui);
    return s;
}

/* Value read-out doubles as the exact-entry button; the slider stays for
 * coarse changes. */
static lv_obj_t *dialog_value_btn(EqUI *ui, lv_obj_t *parent, int y,
                                  EqNumField field, lv_event_cb_t cb) {
    lv_obj_t *o = ui_segment(parent, VALUE_X, y + 4, VALUE_W, FIELD_H - 8, "",
                             ui->fonts->text_xs, cb, ui);
    ui_segment_set(o, 1);
    lv_obj_set_user_data(o, (void *)(intptr_t)field);
    return o;
}

/* Both dialogs sit at the bottom edge, so the curve stays in view. */
static lv_obj_t *dialog_card(EqUI *ui, int h, lv_event_cb_t close_cb,
                             const char *title, lv_obj_t **card,
                             lv_obj_t **title_out) {
    lv_obj_t *shade = ui_modal(ui->overlay, h, close_cb, ui, card);
    lv_obj_set_y(*card, UI_CONTENT_H - UI_GAP - h);
    *title_out = ui_label_new(*card, title, ui->fonts->text_lg, C_STRONG,
                              UI_MODAL_PAD, UI_MODAL_PAD);
    ui_label_dot(*title_out, UI_MODAL_INNER_W - UI_SWITCH_W - UI_GAP, 38,
                 LV_TEXT_ALIGN_LEFT);
    ui_button(*card, UI_MODAL_PAD, h - UI_MODAL_PAD - UI_TOUCH, UI_MODAL_INNER_W,
              UI_TOUCH, TR(STR_EQ_DONE), ui->fonts->text_md, UI_BTN_OUTLINE,
              close_cb, ui);
    ui_set_hidden(shade, 1);
    return shade;
}

static void dialog_value_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui) return;
    EqNumField f =
        (EqNumField)(intptr_t)lv_obj_get_user_data(lv_event_get_target(e));
    eq_edit_open_num(ui, f, ui->open_band);
}

static void dialog_close_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (ui) eq_pro_close_dialog(ui);
}

static void dlg_type_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui || !ui->pro || ui->open_band < 0) return;
    EqBand *b = &ui->st.band[ui->open_band];
    b->type = (EqType)(((int)b->type + 1) % EQ_TYPE_COUNT);
    eq_ui_mark_dirty(ui);
}

static void dlg_fc_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui || ui->updating || !ui->pro || ui->open_band < 0) return;
    double t = (double)lv_slider_get_value(ui->pro->dlg.fc_slider) / 1000.0;
    ui->st.band[ui->open_band].fc = 20.0 * pow(1000.0, t);
    eq_ui_mark_dirty(ui);
}

static void dlg_q_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui || ui->updating || !ui->pro || ui->open_band < 0) return;
    double t = (double)lv_slider_get_value(ui->pro->dlg.q_slider) / 1000.0;
    ui->st.band[ui->open_band].q = 0.1 * pow(100.0, t);
    eq_ui_mark_dirty(ui);
}

static void dlg_gain_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui || ui->updating || !ui->pro || ui->open_band < 0) return;
    ui->st.band[ui->open_band].gain =
        (double)lv_slider_get_value(ui->pro->dlg.g_slider) / 10.0;
    eq_ui_mark_dirty(ui);
}

static void dlg_enable_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (!ui || ui->updating || !ui->pro || ui->open_band < 0) return;
    ui->st.band[ui->open_band].on =
        lv_obj_has_state(ui->pro->dlg.sw, LV_STATE_CHECKED) ? 1 : 0;
    eq_ui_mark_dirty(ui);
}

static void make_dialog(EqUI *ui, EqProView *v) {
    EqBandDialog *d = &v->dlg;
    int y = 76;
    d->shade = dialog_card(ui, y + 4 * FIELD_H + UI_GAP + UI_TOUCH + UI_MODAL_PAD,
                           dialog_close_cb, TR(STR_EQ_BAND_1), &d->card, &d->title);
    d->sw = ui_switch(d->card, UI_MODAL_W - UI_MODAL_PAD - UI_SWITCH_W, 22, 1,
                      dlg_enable_cb, ui);

    dialog_field_label(ui, d->card, TR(STR_EQ_FIELD_TYPE), y);
    d->type_btn = ui_segment(d->card, FIELD_X, y + 4,
                             UI_MODAL_W - UI_MODAL_PAD - FIELD_X, FIELD_H - 8, "",
                             ui->fonts->text_sm, dlg_type_cb, ui);
    ui_segment_set(d->type_btn, 1);
    y += FIELD_H;

    dialog_field_label(ui, d->card, TR(STR_EQ_FIELD_FREQ), y);
    d->fc_slider = dialog_slider(d->card, y, 0, 1000, 0, dlg_fc_cb, ui);
    d->fc_val = dialog_value_btn(ui, d->card, y, EQ_NUM_FC, dialog_value_cb);
    y += FIELD_H;

    dialog_field_label(ui, d->card, "Q", y);
    d->q_slider = dialog_slider(d->card, y, 0, 1000, 0, dlg_q_cb, ui);
    d->q_val = dialog_value_btn(ui, d->card, y, EQ_NUM_Q, dialog_value_cb);
    y += FIELD_H;

    dialog_field_label(ui, d->card, TR(STR_EQ_FIELD_GAIN), y);
    d->g_slider = dialog_slider(d->card, y, -120, 120, 0, dlg_gain_cb, ui);
    d->g_val = dialog_value_btn(ui, d->card, y, EQ_NUM_GAIN, dialog_value_cb);
}

static void preamp_close_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (ui) eq_pro_close_preamp_dialog(ui);
}

static void preamp_row_cb(lv_event_t *e) {
    EqUI *ui = (EqUI *)lv_event_get_user_data(e);
    if (ui) eq_pro_open_preamp_dialog(ui);
}

static void make_preamp_dialog(EqUI *ui, EqProView *v) {
    EqPreampDialog *d = &v->pdlg;
    int y = 76;
    d->shade = dialog_card(ui, y + 2 * FIELD_H + UI_GAP + UI_TOUCH + UI_MODAL_PAD,
                           preamp_close_cb, "Preamp", &d->card, &d->title);

    dialog_field_label(ui, d->card, TR(STR_AUTO), y);
    lv_obj_t *hint = ui_label_new(d->card, TR(STR_EQ_AUTO_HINT), ui->fonts->text_xs,
                                  C_DIM, FIELD_X, y + 16);
    ui_label_dot(hint, UI_MODAL_W - UI_MODAL_PAD - UI_SWITCH_W - UI_GAP - FIELD_X,
                 24, LV_TEXT_ALIGN_LEFT);
    d->sw = ui_switch(d->card, UI_MODAL_W - UI_MODAL_PAD - UI_SWITCH_W,
                      y + (FIELD_H - UI_SWITCH_H) / 2, 1, preamp_sw_cb, ui);
    y += FIELD_H;

    dialog_field_label(ui, d->card, TR(STR_EQ_MANUAL), y);
    d->slider = dialog_slider(d->card, y, -240, 0, -30, preamp_slider_cb, ui);
    d->value = dialog_value_btn(ui, d->card, y, EQ_NUM_PREAMP, dialog_value_cb);
}

void eq_pro_open_dialog(EqUI *ui, int index) {
    if (!ui || !ui->pro || index < 0 || index >= EQ_BANDS) return;
    EqProView *v = ui->pro;
    ui->open_band = index;
    ui->selected = index;
    if (v->pdlg.shade) ui_set_hidden(v->pdlg.shade, 1);
    ui_set_hidden(v->dlg.shade, 0);
    lv_obj_move_foreground(v->dlg.shade);
    eq_ui_refresh(ui);
}

void eq_pro_close_dialog(EqUI *ui) {
    if (!ui || !ui->pro) return;
    ui->open_band = -1;
    if (ui->pro->dlg.shade) ui_set_hidden(ui->pro->dlg.shade, 1);
    eq_ui_refresh(ui);
}

int eq_pro_dialog_open(const EqUI *ui) {
    if (!ui || !ui->pro || !ui->pro->dlg.shade || ui->open_band < 0) return 0;
    return !lv_obj_is_hidden(ui->pro->dlg.shade);
}

void eq_pro_open_preamp_dialog(EqUI *ui) {
    if (!ui || !ui->pro) return;
    EqProView *v = ui->pro;
    ui->open_band = -1;
    if (v->dlg.shade) ui_set_hidden(v->dlg.shade, 1);
    ui_set_hidden(v->pdlg.shade, 0);
    lv_obj_move_foreground(v->pdlg.shade);
    eq_ui_refresh(ui);
}

void eq_pro_close_preamp_dialog(EqUI *ui) {
    if (!ui || !ui->pro) return;
    if (ui->pro->pdlg.shade) ui_set_hidden(ui->pro->pdlg.shade, 1);
    eq_ui_refresh(ui);
}

int eq_pro_preamp_dialog_open(const EqUI *ui) {
    if (!ui || !ui->pro || !ui->pro->pdlg.shade) return 0;
    return !lv_obj_is_hidden(ui->pro->pdlg.shade);
}

/* ------------------------------------------------------------------ */
/* create / update                                                     */
/* ------------------------------------------------------------------ */

EqProView *eq_pro_create(EqUI *ui, lv_obj_t *parent) {
    if (!ui || !parent) return NULL;
    EqProView *v = calloc(1, sizeof(*v));
    if (!v) return NULL;
    ui->pro = v;
    v->ui = ui;
    v->root = ui_obj_new(parent, 0, 0, EQ_UI_W, UI_BODY_H);
    lv_obj_set_style_bg_opa(v->root, LV_OPA_TRANSP, 0);

    /* curve: same geometry and transparent chrome as the 通用 view */
    lv_obj_t *card = ui_obj_new(v->root, 14, 8, 452, 198);
    lv_obj_t *head = ui_label_new(card, TR(STR_EQ_RESPONSE), ui->fonts->text_xs, C_CHEVRON,
                                  12, 6);
    (void)head;
    v->curve = eq_curve_create(ui, card, 10, 28, 432, 156);
    if (v->curve) v->curve->pro = 1;

    /* five compact slots */
    v->list = ui_obj_new(v->root, 0, LIST_Y, UI_SCREEN_W, LIST_H);
    lv_obj_add_flag(v->list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(v->list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(v->list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_bg_opa(v->list, LV_OPA_TRANSP, 0);

    /* footer */
    v->apply_state = ui_label_new(v->root, TR(STR_EQ_APPLIED_PREVIEW),
                                  ui->fonts->text_xs, C_DIM, UI_MARGIN, STATE_Y);
    lv_obj_set_size(v->apply_state, 180, 26);
    v->peak_label = ui_label_new(v->root, "", ui->fonts->text_xs, C_CHEVRON,
                                 204, STATE_Y);
    lv_obj_set_size(v->peak_label, 152, 26);
    lv_obj_set_style_text_align(v->peak_label, LV_TEXT_ALIGN_RIGHT, 0);
    v->seg_count = ui_label_new(v->root, "", ui->fonts->text_xs, C_CHEVRON,
                                360, STATE_Y);
    lv_obj_set_size(v->seg_count, 96, 26);
    lv_obj_set_style_text_align(v->seg_count, LV_TEXT_ALIGN_RIGHT, 0);

    v->reset_btn = ui_button(v->root, UI_MARGIN, FOOT_Y, 132, UI_ROW_S,
                             TR(STR_EQ_RESET_FLAT), ui->fonts->text_sm,
                             UI_BTN_OUTLINE, pro_reset_cb, ui);
    v->apply_btn = ui_button(v->root, UI_MARGIN + 132 + UI_GAP, FOOT_Y,
                             UI_SCREEN_W - 2 * UI_MARGIN - 132 - UI_GAP, UI_ROW_S,
                             TR(STR_APPLY), ui->fonts->text_base, UI_BTN_ACCENT,
                             pro_apply_cb, ui);

    make_dialog(ui, v);
    make_preamp_dialog(ui, v);
    eq_pro_rebuild_rows(ui);
    return v;
}

static void update_row(EqUI *ui, EqProView *v, int i) {
    EqBandRow *r = &v->row[i];
    const EqBand *b = &ui->st.band[i];
    if (!r->card) return;
    lv_obj_set_style_bg_color(r->dot, b->on ? C_ACCENT : C_TRACK, 0);
    lv_obj_set_style_text_color(r->type, i == ui->selected ? C_ACCENT
                                         : b->on ? C_TEXT : C_DIM, 0);
    char tloc[48];
    lv_label_set_text_fmt(r->type, "%d   %s", i + 1,
                          i18n_localize(eq_type_name(b->type), tloc, sizeof(tloc)));
}

static void update_dialog(EqUI *ui, EqProView *v) {
    EqBandDialog *d = &v->dlg;
    int i = ui->open_band;
    if (i < 0 || i >= EQ_BANDS || !d->card) return;
    const EqBand *b = &ui->st.band[i];

    char title[64], tloc[48];
    const char *tname = i18n_localize(eq_type_name(b->type), tloc, sizeof(tloc));
    snprintf(title, sizeof(title), TR(STR_EQ_BAND_TITLE_FMT), i + 1, tname);
    lv_label_set_text(d->title, title);

    lv_obj_t *tl = lv_obj_get_child(d->type_btn, 0);
    if (tl) lv_label_set_text(tl, tname);

    int fc_v = (int)lround(log(b->fc / 20.0) / log(1000.0) * 1000.0);
    int q_v = (int)lround(log(b->q / 0.1) / log(100.0) * 1000.0);
    int g_v = (int)lround(b->gain * 10.0);
    if (fc_v < 0) fc_v = 0;
    if (fc_v > 1000) fc_v = 1000;
    if (q_v < 0) q_v = 0;
    if (q_v > 1000) q_v = 1000;
    if (g_v < -120) g_v = -120;
    if (g_v > 120) g_v = 120;
    if (lv_slider_get_value(d->fc_slider) != fc_v)
        lv_slider_set_value(d->fc_slider, fc_v, LV_ANIM_OFF);
    if (lv_slider_get_value(d->q_slider) != q_v)
        lv_slider_set_value(d->q_slider, q_v, LV_ANIM_OFF);
    if (lv_slider_get_value(d->g_slider) != g_v)
        lv_slider_set_value(d->g_slider, g_v, LV_ANIM_OFF);

    char hz[24], db[24], qbuf[16], gbuf[40];
    eq_fmt_hz(b->fc, hz, sizeof(hz));
    eq_fmt_db(b->gain, db, sizeof(db));
    snprintf(qbuf, sizeof(qbuf), "%.2f", b->q);
    snprintf(gbuf, sizeof(gbuf), "%s dB", db);
    lv_obj_t *l;
    if ((l = lv_obj_get_child(d->fc_val, 0)) != NULL) lv_label_set_text(l, hz);
    if ((l = lv_obj_get_child(d->q_val, 0)) != NULL) lv_label_set_text(l, qbuf);
    if ((l = lv_obj_get_child(d->g_val, 0)) != NULL) lv_label_set_text(l, gbuf);

    lv_obj_set_state(d->sw, LV_STATE_CHECKED, b->on ? 1 : 0);
    int gain_off = !b->on || b->type == EQ_TYPE_NOTCH || b->type == EQ_TYPE_AP;
    ui_slider_set_disabled(d->g_slider, gain_off);
}

void eq_pro_update(EqUI *ui) {
    if (!ui || !ui->pro) return;
    EqProView *v = ui->pro;
    EqChain chain;
    eq_compute_chain(&ui->st, &chain);

    double pv = ui->st.preamp_auto ? chain.preamp : ui->st.preamp_manual;
    int pv_i = (int)lround(pv * 10.0);
    if (pv_i < -240) pv_i = -240;
    if (pv_i > 0) pv_i = 0;
    char pbuf[24], prow[48];
    snprintf(pbuf, sizeof(pbuf), "%.1f dB", pv);
    snprintf(prow, sizeof(prow), "%s · %s",
             ui->st.preamp_auto ? TR(STR_AUTO) : TR(STR_EQ_MANUAL), pbuf);
    if (v->preamp.state) lv_label_set_text(v->preamp.state, prow);

    lv_obj_set_state(v->pdlg.sw, LV_STATE_CHECKED,
                     ui->st.preamp_auto ? 1 : 0);
    if (lv_slider_get_value(v->pdlg.slider) != pv_i)
        lv_slider_set_value(v->pdlg.slider, pv_i, LV_ANIM_OFF);
    ui_slider_set_disabled(v->pdlg.slider, ui->st.preamp_auto);
    if (v->pdlg.value) {
        lv_obj_set_state(v->pdlg.value, LV_STATE_DISABLED,
                         ui->st.preamp_auto ? 1 : 0);
        lv_obj_set_style_opa(v->pdlg.value,
                             ui->st.preamp_auto ? LV_OPA_50 : LV_OPA_COVER, 0);
    }
    lv_obj_t *pvl = lv_obj_get_child(v->pdlg.value, 0);
    if (pvl) lv_label_set_text(pvl, pbuf);

    const char *state;
    lv_color_t color;
    if (ui->applying) {
        state = TR(STR_EQ_APPLYING);
        color = C_ACCENT;
    } else if (ui->error[0]) {
        state = TR(STR_EQ_UNAPPLIED);
        color = C_WARN;
    } else if (ui->st.dirty) {
        state = TR(STR_EQ_UNAPPLIED);
        color = C_ACCENT;
    } else {
        state = eq_apply_label(ui);
        color = C_DIM;
    }
    lv_label_set_text(v->apply_state, state);
    lv_obj_set_style_text_color(v->apply_state, color, 0);

    char peak[64];
    snprintf(peak, sizeof(peak), TR(STR_EQ_PEAK_FMT), chain.peak);
    lv_label_set_text(v->peak_label, peak);
    lv_obj_set_style_text_color(v->peak_label,
                                chain.peak > 0.5 ? C_WARN : C_CHEVRON, 0);
    char cnt[24];
    snprintf(cnt, sizeof(cnt), TR(STR_EQ_BANDS_COUNT_FMT), chain.enabled_count);
    lv_label_set_text(v->seg_count, cnt);

    int disabled = ui->applying || !ui->st.dirty;
    ui_button_set(v->apply_btn, ui->applying ? TR(STR_EQ_APPLYING) : TR(STR_APPLY),
                  UI_BTN_ACCENT, disabled);
    ui_button_set(v->reset_btn, NULL, UI_BTN_OUTLINE, ui->applying);

    for (int i = 0; i < EQ_BANDS; i++) update_row(ui, v, i);
    if (ui->view == EQ_VIEW_PRO && ui->open_band >= 0)
        update_dialog(ui, v);

    if (v->curve) eq_curve_draw(v->curve, &chain);
}

void eq_pro_destroy(EqProView *v) {
    if (!v) return;
    if (v->curve) {
        eq_curve_destroy(v->curve);
        v->curve = NULL;
    }
    if (v->pdlg.shade) {
        lv_obj_delete(v->pdlg.shade);
        v->pdlg.shade = NULL;
    }
    if (v->dlg.shade) {
        lv_obj_delete(v->dlg.shade);
        v->dlg.shade = NULL;
    }
    if (v->root) {
        lv_obj_delete(v->root);
        v->root = NULL;
    }
    free(v);
}
