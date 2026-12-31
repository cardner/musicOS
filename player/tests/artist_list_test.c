/* artist_list_test.c - the artist lists and artist pages in both groupings.
 * Runs the real list builders on a small made-up library. */

#include "frontends/lvgl/browser/internal.h"
#include "musicos_frontend/mf_commands.h"

static MfTrackInfo g_lib[16];
static int g_count;
static BrowserUI g_b;
static int g_failed;

/* ---- what the builders need from the rest of the program ------------- */
struct MfClient { int unused; };
int64_t mf_lib_track_count(const MfClient *mf) { (void)mf; return g_count; }
int mf_lib_page_count(const MfClient *mf) { (void)mf; return g_count; }
/* Every reload sees a new library. */
uint32_t mf_lib_generation(const MfClient *mf) {
    static uint32_t generation;
    (void)mf;
    return ++generation;
}
MfCommitPoint mf_commit_point(const MfClient *mf) {
    (void)mf;
    return (MfCommitPoint){ 0 };
}
const MfTrackInfo *mf_lib_row_at(const MfClient *mf, int i) {
    (void)mf;
    return i >= 0 && i < g_count ? &g_lib[i] : NULL;
}

void set_section(BrowserUI *b, const char *text) {
    snprintf(b->section_text, sizeof(b->section_text), "%s", text);
}
void set_empty(BrowserUI *b, const char *text) {
    snprintf(b->empty_text, sizeof(b->empty_text), "%s", text);
}
void item_add(BrowserUI *b, int type, int index, const char *path,
              const char *arg, const char *icon, const char *title,
              const char *sub, const char *value, int chevron) {
    (void)path; (void)icon; (void)chevron;
    BrowserItem *it = &b->items[b->item_count++];
    memset(it, 0, sizeof(*it));
    it->type = type;
    it->index = index;
    snprintf(it->arg, sizeof(it->arg), "%s", arg ? arg : "");
    snprintf(it->title, sizeof(it->title), "%s", title ? title : "");
    snprintf(it->sub, sizeof(it->sub), "%s", sub ? sub : "");
    snprintf(it->value, sizeof(it->value), "%s", value ? value : "");
}

/* ---- library ---------------------------------------------------------- */
static MfTrackInfo *add(const char *album_artist, const char *album,
                        const char *artist, const char *a0, const char *a1) {
    static const char *names[16][2];
    char path[32];
    const char **n = names[g_count];
    MfTrackInfo *t = &g_lib[g_count++];
    snprintf(path, sizeof(path), "/m/%02d.flac", g_count);
    *t = (MfTrackInfo){ .uid = "", .path = strdup(path), .cover = "",
                        .title = "", .artist = artist, .album = album,
                        .album_artist = album_artist, .codec = "",
                        .format = "", .artists = n };
    if (a0) n[t->artist_count++] = a0;
    if (a1) n[t->artist_count++] = a1;
    return t;
}

/* Page contents as "title=value|title=value|". */
static void expect(const char *what, void (*build)(BrowserUI *), int by_track,
                   const char *page, const char *want) {
    char got[1024] = "";
    g_b.item_count = 0;
    g_b.empty_text[0] = 0;
    g_b.artist_list = by_track ? ARTIST_LIST_TRACK_ARTIST
                               : ARTIST_LIST_ALBUM_ARTIST;
    snprintf(g_b.page.arg, sizeof(g_b.page.arg), "%s", page ? page : "");
    build(&g_b);
    for (int i = 0; i < g_b.item_count; i++) {
        size_t n = strlen(got);
        snprintf(got + n, sizeof(got) - n, "%s=%s|", g_b.items[i].title,
                 g_b.items[i].value);
    }
    if (!strcmp(got, want)) return;
    printf("FAIL %s\n  want %s\n  got  %s\n", what, want, got);
    g_failed = 1;
}

static void artist_page(BrowserUI *b) { build_lib_artist_albums(b, 0); }

int main(void) {
    static struct MfClient mf;
    ui_lib_bind(&mf);
    i18n_set_lang_name("en_US");

    expect("empty library, album artists", build_lib_artists, 0, NULL, "");
    expect("empty library, track artists", build_lib_artists, 1, NULL, "");

    add("Rihanna", "Loud", "Rihanna", "Rihanna", NULL);
    add("Eminem", "Recovery", "Eminem feat. Rihanna", "Eminem", "Rihanna")
        ->bit_depth = 24;
    add("Eminem", "Recovery", "Eminem", "Eminem", NULL)->cover = "/m/cover.jpg";
    add("Various Artists", "Hits", "Rihanna", "Rihanna", NULL);
    add("Various Artists", "Hits", "Drake", "Drake", "Drake");
    add("", "", "", NULL, NULL);
    /* Names that differ only in case are different artists, and their albums
     * must not split either one into two rows. */
    add("ABBA", "A", "ABBA", NULL, NULL);
    add("Abba", "B", "Abba", NULL, NULL);
    add("ABBA", "C", "ABBA", NULL, NULL);
    add("Hidden", "Hidden", "Hidden", "Hidden", NULL)->ignored = true;

    expect("album artists", build_lib_artists, 0, NULL,
           "ABBA=2 albums|Abba=1 albums|Eminem=1 albums|Rihanna=1 albums|"
           "Various Artists=1 albums|Unknown Artist=1 albums|");
    expect("track artists", build_lib_artists, 1, NULL,
           "ABBA=2 albums|Abba=1 albums|Drake=1 albums|Eminem=1 albums|"
           "Rihanna=3 albums|Unknown Artist=1 albums|");
    if (g_b.items[3].index != 2 || strcmp(g_b.section_text, "6 artists")) {
        printf("FAIL cover row %d, heading %s\n", g_b.items[3].index,
               g_b.section_text);
        g_failed = 1;
    }
    expect("Hi-Res album artists", build_lib_hires_artists, 0, NULL,
           "Eminem=1 albums|");
    expect("Hi-Res track artists", build_lib_hires_artists, 1, NULL,
           "Eminem=1 albums|Rihanna=1 albums|");

    expect("own albums only", artist_page, 0, "Rihanna",
           "All Tracks=1 tracks|Loud=1 tracks|");
    expect("albums with a guest track", artist_page, 1, "Rihanna",
           "All Tracks=3 tracks|Recovery=2 tracks|Loud=1 tracks|Hits=2 tracks|");
    expect("guest opened from song info", artist_page, 0, "Drake",
           "All Tracks=1 tracks|Hits=2 tracks|");
    expect("compilation opened from an older queue", artist_page, 1,
           "Various Artists", "All Tracks=2 tracks|Hits=2 tracks|");
    expect("untagged files", artist_page, 1, UI_LIB_UNKNOWN_ARTIST,
           "All Tracks=1 tracks|Unknown Album=1 tracks|");

    puts(g_failed ? "artist-list-test: FAILED" : "artist-list-test: OK");
    return g_failed;
}
