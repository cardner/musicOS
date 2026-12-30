/* browser_library.c - the media-library pages: tracks, albums, artists, and the per-album
 * or per-artist filtered list.
 *
 * Every track list is sorted by album identity (album artist + album), then
 * disc and track number (ui_lib_index_cmp).  The same order is what the
 * queue builder copies, so the temporary playlist matches the rows on screen.
 *
 * See browser_internal.h for the state shared with browser.c.
 */
#include "frontends/lvgl/browser/internal.h"

const char *album_name(const MfTrackInfo *t) {
    return t && t->album[0] ? t->album : UI_LIB_UNKNOWN_ALBUM;
}

const char *artist_name(const MfTrackInfo *t) {
    return t && t->artist[0] ? t->artist : UI_LIB_UNKNOWN_ARTIST;
}

/* Hi-Res definition used by the library category: above CD (16 bit / 44.1 kHz)
 * or DSD, whose sample_rate/bit_depth fields are not PCM-style.  48 kHz/16 bit
 * is deliberately not promoted: it is a CD-rate family, not hi-res. */
static int track_is_hires(const MfTrackInfo *t) {
    if (!t) return 0;
    if (t->codec[0] && strstr(t->codec, "DSD")) return 1;
    if (t->bit_depth > 16) return 1;
    if (t->sample_rate > 48000) return 1;
    return 0;
}

/* Album grouping uses the album artist, not each track's credit.  Compilations
 * therefore collapse under Various Artists instead of being attached to the
 * first featured artist (ADR-0019). */
const char *album_artist_name(const MfTrackInfo *t) {
    /* Same fallback as the store helper: an untagged album artist groups under
     * the track artist, not under "unknown". */
    if (!t) return UI_LIB_UNKNOWN_ARTIST;
    if (t->album_artist[0]) return t->album_artist;
    if (t->artist[0]) return t->artist;
    return UI_LIB_UNKNOWN_ARTIST;
}

const char *album_artist_display(const char *name) {
    if (!name) return "";
    if (!strcasecmp(name, "Various Artists")) return TR(STR_VARIOUS_ARTISTS);
    if (!strcmp(name, UI_LIB_UNKNOWN_ARTIST)) return TR(STR_UNKNOWN_ARTIST);
    if (!strcmp(name, UI_LIB_UNKNOWN_ALBUM)) return TR(STR_UNKNOWN_ALBUM);
    return i18n_localize(name, NULL, 0);
}

int track_has_artist(const MfTrackInfo *t, const char *name) {
    if (!t || !name) return 0;
    int n = t->artist_count;
    if (n > MF_MAX_TRACK_ARTISTS) n = MF_MAX_TRACK_ARTISTS;
    for (int i = 0; i < n; i++)
        if (!strcmp(t->artists[i], name)) return 1;
    /* Files without an ARTISTS tag fall back to the display credit, exactly
     * like the store's library_track_artists(). */
    return n == 0 && !strcmp(t->artist, name);
}

int album_matches(const MfTrackInfo *t, const char *album,
                         const char *album_artist) {
    return t && !strcmp(album_name(t), album) &&
           !strcmp(album_artist_name(t), album_artist);
}

enum {
    LIST_ALL = 0,
    LIST_ALBUM,
    LIST_ARTIST,
    LIST_ALBUM_ARTIST,
};

static int track_by_artist(const MfTrackInfo *t, const char *name, int mode) {
    if (mode == LIST_ALBUM_ARTIST)
        return t && !strcmp(album_artist_name(t), name);
    return track_has_artist(t, name);
}

/* Artist pages show the albums credited to the artist.  Song info can also
 * open an artist who only appears on other people's albums; those pages fall
 * back to the track credits instead of being empty. */
static int artist_mode(const char *name) {
    int total = ui_lib_count();
    for (int i = 0; i < total; i++) {
        const MfTrackInfo *t = ui_lib_borrow(i);
        if (t && !t->ignored && track_by_artist(t, name, LIST_ALBUM_ARTIST))
            return LIST_ALBUM_ARTIST;
    }
    return LIST_ARTIST;
}

/* Collect matching library indices in display order.  `cap` bounds the
 * destination; callers pass UI_LIB_MAX_TRACKS so they see the whole match
 * set before they decide how many rows to render. */
static int collect_order(int *out, int cap, int mode,
                         const char *name, const char *album_artist,
                         int hires_only) {
    int n = 0;
    int total = 0;
    const int *order = ui_lib_order(&total);
    for (int i = 0; i < total && n < cap; i++) {
        const MfTrackInfo *t = ui_lib_borrow(order[i]);
        if (!t || t->ignored) continue;
        int match = 1;
        if (mode == LIST_ALBUM)
            match = album_matches(t, name, album_artist);
        else if (mode == LIST_ARTIST || mode == LIST_ALBUM_ARTIST)
            match = track_by_artist(t, name, mode);
        if (hires_only && !track_is_hires(t)) match = 0;
        if (match) out[n++] = order[i];
    }
    return n;
}

/* End of the album run starting at `i` in a sorted index array. */
static int album_run_end(const int *idx, int n, int i) {
    const MfTrackInfo *t = ui_lib_borrow(idx[i]);
    if (!t) return i + 1;
    const char *album = album_name(t);
    const char *album_artist = album_artist_name(t);
    int j = i + 1;
    while (j < n) {
        const MfTrackInfo *u = ui_lib_borrow(idx[j]);
        if (!u || !album_matches(u, album, album_artist)) break;
        j++;
    }
    return j;
}

static int count_albums_in_order(const int *idx, int n) {
    int albums = 0;
    for (int i = 0; i < n; ) {
        i = album_run_end(idx, n, i);
        albums++;
    }
    return albums;
}

/* End of the album-artist run starting at `i`; the display order sorts by
 * album artist first, so each name forms exactly one run. */
static int artist_run_end(const int *idx, int n, int i) {
    const MfTrackInfo *t = ui_lib_borrow(idx[i]);
    int j = i + 1;
    while (t && j < n && track_by_artist(ui_lib_borrow(idx[j]),
                                         album_artist_name(t),
                                         LIST_ALBUM_ARTIST)) j++;
    return j;
}

static int count_artists_in_order(const int *idx, int n) {
    int artists = 0;
    for (int i = 0; i < n; artists++) i = artist_run_end(idx, n, i);
    return artists;
}

int browser_item_track(BrowserItem *it) {
    if (!it) return -1;
    switch (it->type) {
    case IT_PLAY_INDEX:
    case IT_ALBUM:
    case IT_ARTIST:
        return it->index;
    case IT_PLAY_PATH:
        return ui_lib_find_path(it->path);
    default:
        return -1;
    }
}

void add_track_item(BrowserUI *b, int idx, const char *sub_override) {
    const MfTrackInfo *t = ui_lib_borrow(idx);
    if (!t) return;
    int duration = (int)(t->duration_ms / 1000);
    char dur[32], sub_buf[160];
    snprintf(dur, sizeof(dur), "%d:%02d", duration / 60, duration % 60);
    const char *raw_sub = sub_override ? sub_override : artist_name(t);
    item_add(b, IT_PLAY_INDEX, idx, t->path, NULL, LV_SYMBOL_AUDIO, t->title,
             i18n_localize(raw_sub, sub_buf, sizeof(sub_buf)), dur, 0);
}

void set_last_arg2(BrowserUI *b, const char *arg2) {
    if (b->item_count > 0)
        snprintf(b->items[b->item_count - 1].arg2,
                 sizeof(b->items[b->item_count - 1].arg2), "%s",
                 arg2 ? arg2 : "");
}

/* Leaf pages list tracks (or files) and are the only pages where "play all
 * of this scope randomly" is meaningful.  The root/index pages (资料库,
 * 专辑/艺术家列表, m3u 列表, 文件根) stay unchanged. */
static int page_is_leaf(int type) {
    switch (type) {
    case BP_M3U_TRACKS:
    case BP_LIB_TRACKS:
    case BP_LIB_ALBUM:
    case BP_LIB_ARTIST_TRACKS:
    case BP_LIB_HIRES_TRACKS:
    case BP_LIB_HIRES_ALBUM:
    case BP_LIB_HIRES_ARTIST_TRACKS:
    case BP_FILES_DIR:
        return 1;
    default:
        return 0;
    }
}

/* The All Tracks pages show at most B_MAX_ITEMS rows, but what they play is
 * every track: fill queue_buf in display order and locate the clicked row
 * (`clicked` < 0 for shuffle).  0 on any other page. */
int browser_full_track_queue(BrowserUI *b, int clicked, int *start) {
    int hires = b->page.type == BP_LIB_HIRES_TRACKS;
    if (!hires && b->page.type != BP_LIB_TRACKS) return 0;
    int n = collect_order(b->queue_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL,
                          hires);
    if (clicked < 0) return n;
    for (int i = 0; i < n; i++)
        if (b->queue_buf[i] == b->items[clicked].index) {
            *start = i;
            return n;
        }
    return 0;
}

int browser_page_add_shuffle(BrowserUI *b) {
    if (!b || !page_is_leaf(b->page.type) || b->item_count <= 0) return 0;
    if (b->item_count >= (int)(sizeof(b->items) / sizeof(b->items[0])))
        return 0;

    int tracks = 0;
    for (int i = 0; i < b->item_count; i++) {
        int t = b->items[i].type;
        if (t == IT_PLAY_INDEX || t == IT_PLAY_PATH) tracks++;
    }
    if (tracks <= 0) return 0;
    int full = browser_full_track_queue(b, -1, NULL);
    if (full > tracks) tracks = full;

    memmove(&b->items[1], &b->items[0],
            (size_t)b->item_count * sizeof(b->items[0]));
    BrowserItem *it = &b->items[0];
    memset(it, 0, sizeof(*it));
    it->type = IT_SHUFFLE;
    it->index = -1;
    snprintf(it->icon, sizeof(it->icon), "%s", LV_SYMBOL_SHUFFLE);
    snprintf(it->title, sizeof(it->title), "%s", TR(STR_BR_SHUFFLE));
    it->sub[0] = 0;
    snprintf(it->value, sizeof(it->value), TR(STR_BR_COUNT_TRACKS), tracks);
    b->item_count++;
    return tracks;
}

void build_lib_root(BrowserUI *b) {
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL, 0);
    int albums = count_albums_in_order(b->sort_buf, n);
    int artists = count_artists_in_order(b->sort_buf, n);
    int hires = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL, 1);
    char val[32];
    set_section(b, TR(STR_BR_BROWSE));

    snprintf(val, sizeof(val), TR(STR_BR_COUNT_TRACKS_SHORT), n);
    item_add(b, IT_DIR, 0, NULL, NULL, LV_SYMBOL_AUDIO, TR(STR_BR_ALL_TRACKS),
             NULL, val, 1);

    snprintf(val, sizeof(val), TR(STR_BR_COUNT_ALBUMS_SHORT), albums);
    item_add(b, IT_DIR, 1, NULL, NULL, LV_SYMBOL_DIRECTORY, TR(STR_BR_ALBUMS),
             NULL, val, 1);

    snprintf(val, sizeof(val), TR(STR_BR_COUNT_ARTISTS_SHORT), artists);
    item_add(b, IT_DIR, 2, NULL, NULL, LV_SYMBOL_DIRECTORY, TR(STR_BR_ARTISTS),
             NULL, val, 1);

    snprintf(val, sizeof(val), TR(STR_BR_COUNT_TRACKS_SHORT), hires);
    item_add(b, IT_DIR, 3, NULL, NULL, LV_SYMBOL_AUDIO, "Hi-Res",
             NULL, val, 1);

    if (n == 0) set_empty(b, TR(STR_BR_EMPTY_NOT_SCANNED));
}

void build_lib_tracks(BrowserUI *b) {
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL, 0);
    char sub[64];
    snprintf(sub, sizeof(sub), TR(STR_BR_COUNT_TRACKS), n);
    set_section(b, sub);
    if (n == 0) {
        set_empty(b, TR(STR_BR_EMPTY_NOT_SCANNED));
        return;
    }
    int limit = n < B_MAX_ITEMS ? n : B_MAX_ITEMS;
    for (int i = 0; i < limit; i++) add_track_item(b, b->sort_buf[i], NULL);
    if (limit < n) set_empty(b, TR(STR_BR_EMPTY_CAP_8000));
}

void build_lib_albums(BrowserUI *b) {
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL, 0);
    char sub[64], val[32];
    snprintf(sub, sizeof(sub), TR(STR_BR_COUNT_ALBUMS),
             count_albums_in_order(b->sort_buf, n));
    set_section(b, sub);
    for (int i = 0; i < n && b->item_count < B_MAX_ITEMS; ) {
        const MfTrackInfo *t = ui_lib_borrow(b->sort_buf[i]);
        if (!t) {
            i++;
            continue;
        }
        const char *album = album_name(t);
        const char *album_artist = album_artist_name(t);
        int end = album_run_end(b->sort_buf, n, i);
        char album_disp[128];
        snprintf(val, sizeof(val), TR(STR_BR_COUNT_TRACKS), end - i);
        item_add(b, IT_ALBUM, b->sort_buf[i], NULL, album, LV_SYMBOL_DIRECTORY,
                 i18n_localize(album, album_disp, sizeof(album_disp)),
                 album_artist_display(album_artist), val, 1);
        set_last_arg2(b, album_artist);
        i = end;
    }
    if (b->item_count == 0) set_empty(b, TR(STR_BR_EMPTY_NOT_SCANNED));
}

static void build_artist_index(BrowserUI *b, int hires_only) {
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL,
                          hires_only);
    char sub[64], val[32];
    snprintf(sub, sizeof(sub), TR(hires_only ? STR_BR_COUNT_HIRES_ARTISTS
                                             : STR_BR_COUNT_ARTISTS),
             count_artists_in_order(b->sort_buf, n));
    set_section(b, sub);
    for (int i = 0; i < n && b->item_count < B_MAX_ITEMS; ) {
        const MfTrackInfo *t = ui_lib_borrow(b->sort_buf[i]);
        if (!t) { i++; continue; }
        int end = artist_run_end(b->sort_buf, n, i);
        /* The row's art when there is no artist image: prefer an album with a
         * cover file over one that may only have embedded art. */
        int art = b->sort_buf[i];
        for (int j = i; j < end; j++) {
            const MfTrackInfo *u = ui_lib_borrow(b->sort_buf[j]);
            if (u && u->cover[0]) { art = b->sort_buf[j]; break; }
        }
        const char *name = album_artist_name(t);
        snprintf(val, sizeof(val), TR(STR_BR_COUNT_ALBUMS),
                 count_albums_in_order(b->sort_buf + i, end - i));
        item_add(b, IT_ARTIST, art, NULL, name, LV_SYMBOL_DIRECTORY,
                 album_artist_display(name), NULL, val, 1);
        i = end;
    }
    if (b->item_count == 0)
        set_empty(b, TR(hires_only ? STR_BR_EMPTY_NO_HIRES_ARTISTS
                                   : STR_BR_EMPTY_NOT_SCANNED));
}

void build_lib_artists(BrowserUI *b) { build_artist_index(b, 0); }
void build_lib_hires_artists(BrowserUI *b) { build_artist_index(b, 1); }

void build_lib_hires_root(BrowserUI *b) {
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL, 1);
    int albums = count_albums_in_order(b->sort_buf, n);
    int artists = count_artists_in_order(b->sort_buf, n);
    char val[32];
    set_section(b, TR(STR_BR_BROWSE));

    snprintf(val, sizeof(val), TR(STR_BR_COUNT_TRACKS_SHORT), n);
    item_add(b, IT_DIR, 0, NULL, NULL, LV_SYMBOL_AUDIO, TR(STR_BR_ALL_TRACKS),
             NULL, val, 1);
    snprintf(val, sizeof(val), TR(STR_BR_COUNT_ALBUMS_SHORT), albums);
    item_add(b, IT_DIR, 1, NULL, NULL, LV_SYMBOL_DIRECTORY, TR(STR_BR_ALBUMS),
             NULL, val, 1);
    snprintf(val, sizeof(val), TR(STR_BR_COUNT_ARTISTS_SHORT), artists);
    item_add(b, IT_DIR, 2, NULL, NULL, LV_SYMBOL_DIRECTORY, TR(STR_BR_ARTISTS),
             NULL, val, 1);
    if (n == 0) set_empty(b, TR(STR_BR_EMPTY_NO_HIRES_TRACKS));
}

void build_lib_hires_tracks(BrowserUI *b) {
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL, 1);
    char sub[64];
    snprintf(sub, sizeof(sub), TR(STR_BR_COUNT_HIRES_TRACKS), n);
    set_section(b, sub);
    if (n == 0) {
        set_empty(b, TR(STR_BR_EMPTY_NO_HIRES_TRACKS));
        return;
    }
    int limit = n < B_MAX_ITEMS ? n : B_MAX_ITEMS;
    for (int i = 0; i < limit; i++) add_track_item(b, b->sort_buf[i], NULL);
    if (limit < n) set_empty(b, TR(STR_BR_EMPTY_CAP_8000));
}

void build_lib_hires_albums(BrowserUI *b) {
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL, 1);
    char sub[64], val[32];
    snprintf(sub, sizeof(sub), TR(STR_BR_COUNT_HIRES_ALBUMS),
             count_albums_in_order(b->sort_buf, n));
    set_section(b, sub);
    for (int i = 0; i < n && b->item_count < B_MAX_ITEMS; ) {
        const MfTrackInfo *t = ui_lib_borrow(b->sort_buf[i]);
        if (!t) { i++; continue; }
        const char *album = album_name(t);
        const char *album_artist = album_artist_name(t);
        int end = album_run_end(b->sort_buf, n, i);
        char album_disp[128];
        snprintf(val, sizeof(val), TR(STR_BR_COUNT_TRACKS), end - i);
        item_add(b, IT_ALBUM, b->sort_buf[i], NULL, album, LV_SYMBOL_DIRECTORY,
                 i18n_localize(album, album_disp, sizeof(album_disp)),
                 album_artist_display(album_artist), val, 1);
        set_last_arg2(b, album_artist);
        i = end;
    }
    if (b->item_count == 0) set_empty(b, TR(STR_BR_EMPTY_NO_HIRES_ALBUMS));
}

void build_lib_filter(BrowserUI *b, int by_album, int hires_only) {
    const char *name = b->page.arg;
    const char *album_artist = b->page.arg2;
    int mode = by_album ? LIST_ALBUM : artist_mode(name);
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, mode,
                          name, album_artist, hires_only);
    char sub[64];
    snprintf(sub, sizeof(sub), TR(STR_BR_COUNT_TRACKS), n);
    set_section(b, sub);
    if (n == 0) {
        set_empty(b, TR(STR_BR_EMPTY_NO_TRACKS));
        return;
    }
    int limit = n < B_MAX_ITEMS ? n : B_MAX_ITEMS;
    for (int i = 0; i < limit; i++) {
        int idx = b->sort_buf[i];
        const MfTrackInfo *t = ui_lib_borrow(idx);
        /* Artist and album pages both show the credit string; entering
         * "Rihanna" must not hide that the row is "Eminem feat. Rihanna". */
        add_track_item(b, idx, t ? artist_name(t) : NULL);
    }
    if (limit < n) set_empty(b, TR(STR_BR_EMPTY_CAP_8000));
}

/* An artist's albums, plus a first row that opens the flat track list.
 * Every album row opens the whole album, so its count covers the album even
 * when the artist only appears on some of its tracks. */
void build_lib_artist_albums(BrowserUI *b, int hires_only) {
    int n = collect_order(b->sort_buf, UI_LIB_MAX_TRACKS, LIST_ALL, NULL, NULL,
                          hires_only);
    char val[32], sub[64];
    int albums = 0, tracks = 0, mode = artist_mode(b->page.arg);
    item_add(b, IT_ARTIST_TRACKS, -1, NULL, b->page.arg, LV_SYMBOL_AUDIO,
             TR(STR_BR_ALL_TRACKS), NULL, "", 1);
    for (int i = 0; i < n && b->item_count < B_MAX_ITEMS; ) {
        const MfTrackInfo *t = ui_lib_borrow(b->sort_buf[i]);
        if (!t) { i++; continue; }
        int end = album_run_end(b->sort_buf, n, i), hits = 0;
        for (int j = i; j < end; j++)
            hits += track_by_artist(ui_lib_borrow(b->sort_buf[j]),
                                    b->page.arg, mode);
        if (hits) {
            const char *album = album_name(t);
            const char *album_artist = album_artist_name(t);
            char album_disp[128];
            snprintf(val, sizeof(val), TR(STR_BR_COUNT_TRACKS), end - i);
            item_add(b, IT_ALBUM, b->sort_buf[i], NULL, album,
                     LV_SYMBOL_DIRECTORY,
                     i18n_localize(album, album_disp, sizeof(album_disp)),
                     album_artist_display(album_artist), val, 1);
            set_last_arg2(b, album_artist);
            albums++;
            tracks += hits;
        }
        i = end;
    }
    if (!albums) {
        b->item_count = 0;
        set_empty(b, TR(STR_BR_EMPTY_NO_TRACKS));
        return;
    }
    snprintf(b->items[0].value, sizeof(b->items[0].value),
             TR(STR_BR_COUNT_TRACKS), tracks);
    snprintf(sub, sizeof(sub), TR(STR_BR_COUNT_ALBUMS), albums);
    set_section(b, sub);
}
