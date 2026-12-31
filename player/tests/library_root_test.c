/* library_root_test.c - the SD card leaves (USB storage, unmount) and returns.
 *
 * Its rows must be hidden while it is away and still be there when it comes
 * back, so that the next scan reads only the files that changed.  A row that
 * was read again is recognised by its title: the test plants one in SQLite
 * that is not in the file.
 *
 *   ./library_root_test          the checks
 *   ./library_root_test 24000    time the cycle with that many files
 */
#define _GNU_SOURCE
#include "daemon/library/library.h"
#include "shared/pathcfg.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int g_failures;
#define CHECK(c) do { \
    if (!(c)) { \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
        g_failures++; \
    } \
} while (0)

static char g_dir[256], g_sd[300], g_away[300];

static void write_file(const char *path, const void *data, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(data, 1, n, f) != n) { perror(path); exit(2); }
    fclose(f);
}

/* A short silent WAV; `samples` makes the size differ. */
static void write_wav(const char *path, unsigned samples) {
    static unsigned char b[44 + 8192];
    unsigned data = samples * 2, riff = 36 + data, rate = 8000, bps = 16000;
    memset(b, 0, sizeof(b));
    memcpy(b, "RIFF", 4); memcpy(b + 4, &riff, 4); memcpy(b + 8, "WAVEfmt ", 8);
    b[16] = 16; b[20] = 1; b[22] = 1;
    memcpy(b + 24, &rate, 4); memcpy(b + 28, &bps, 4);
    b[32] = 2; b[34] = 16;
    memcpy(b + 36, "data", 4); memcpy(b + 40, &data, 4);
    write_file(path, b, 44 + data);
}

static const char *at(const char *root, const char *name) {
    static char p[4][640];
    static int i;
    i = (i + 1) % 4;
    snprintf(p[i], sizeof(p[i]), "%s/%s", root, name);
    return p[i];
}

static double scan(void) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    CHECK(library_rescan() == 0);
    while (library_scanning()) usleep(2000);
    clock_gettime(CLOCK_MONOTONIC, &b);
    CHECK(library_take_scan_finished() == 1);
    CHECK(library_reload() >= 0);
    return (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9;
}

static void sql(const char *q) {
    sqlite3 *db = NULL;
    char *err = NULL;
    if (sqlite3_open(music_db_path(), &db) != SQLITE_OK ||
        sqlite3_exec(db, q, NULL, NULL, &err) != SQLITE_OK) {
        printf("FAIL sql: %s (%s)\n", err ? err : "open", q);
        g_failures++;
    }
    sqlite3_free(err);
    sqlite3_close(db);
}

static const LibraryTrack *track(const char *path) {
    int i = library_find_path(path);
    return i < 0 ? NULL : library_get(i);
}

static int planted(const char *path) {
    const LibraryTrack *t = track(path);
    return t && !strcmp(t->title, "planted");
}

static void card_leaves(void) {
    CHECK(rename(g_sd, g_away) == 0);
    CHECK(library_drop_root(g_sd) >= 0);
}

static void card_returns(void) { CHECK(rename(g_away, g_sd) == 0); }

static void checks(void) {
    int ids[8];
    char m3u[700];
    char mixed[700];
    mkdir(at(g_sd, "A"), 0755);
    mkdir(at(g_sd, "B"), 0755);
    write_wav(at(music_root(), "home.wav"), 100);
    write_wav(at(g_sd, "A/keep.wav"), 100);
    write_wav(at(g_sd, "A/edit.wav"), 100);
    write_wav(at(g_sd, "B/gone.wav"), 100);
    write_file(at(g_sd, "B/cover.jpg"), "x", 1);
    snprintf(m3u, sizeof(m3u), "home.wav\n%s/A/keep.wav\n", g_sd);
    write_file(at(music_root(), "mixed.m3u"), m3u, strlen(m3u));
    write_file(at(g_sd, "card.m3u"), "A/keep.wav\n", 11);
    snprintf(mixed, sizeof(mixed), "%s", at(music_root(), "mixed.m3u"));

    CHECK(library_init(music_db_path()) == 0);
    CHECK(library_take_root_returned() == 0);        /* an empty library */
    scan();
    CHECK(library_count() == 4);
    CHECK(library_playlist_count() == 2);
    CHECK(library_playlist_track_ids(mixed, ids, 8) == 2);
    sql("UPDATE tracks SET title='planted'");

    /* Away: only the internal storage is visible. */
    card_leaves();
    CHECK(library_count() == 1);
    CHECK(track(at(music_root(), "home.wav")) != NULL);
    CHECK(library_playlist_count() == 1);
    CHECK(library_playlist_track_ids(mixed, ids, 8) == 1);
    LibraryPlaylist pl;
    CHECK(library_playlist_get(0, &pl) == 0 && pl.track_count == 1);
    scan();                                    /* asked for while it is away */
    CHECK(library_count() == 1);

    /* Changed on the computer, then back. */
    write_wav(at(g_away, "A/edit.wav"), 200);
    write_wav(at(g_away, "A/new.wav"), 100);
    write_file(at(g_away, "A/cover.jpg"), "x", 1);
    unlink(at(g_away, "B/gone.wav"));
    write_wav(at(g_away, "B/new.wav"), 100);
    card_returns();
    scan();
    CHECK(library_count() == 5);
    CHECK(planted(at(g_sd, "A/keep.wav")));          /* not read again */
    CHECK(track(at(g_sd, "A/edit.wav")) && !planted(at(g_sd, "A/edit.wav")));
    CHECK(track(at(g_sd, "A/new.wav")) != NULL);
    CHECK(track(at(g_sd, "B/gone.wav")) == NULL);
    CHECK(library_playlist_count() == 2);
    CHECK(library_playlist_track_ids(mixed, ids, 8) == 2);
    const LibraryTrack *t = track(at(g_sd, "A/keep.wav"));
    CHECK(t && t->cover && !strcmp(t->cover, at(g_sd, "A/cover.jpg")));

    /* A cover that is removed must not leave its path behind. */
    unlink(at(g_sd, "A/cover.jpg"));
    scan();
    t = track(at(g_sd, "A/keep.wav"));
    CHECK(t && (!t->cover || !t->cover[0]));

    /* Restarted while away; the card is back at the next start. */
    card_leaves();
    library_shutdown();
    CHECK(library_init(music_db_path()) == 1);
    CHECK(library_take_root_returned() == 0);
    library_shutdown();
    card_returns();
    CHECK(library_init(music_db_path()) == 5);
    CHECK(library_take_root_returned() == 1);
    CHECK(library_take_root_returned() == 0);

    /* Another card: nothing of the first one survives the scan. */
    card_leaves();
    mkdir(g_sd, 0755);
    write_wav(at(g_sd, "other.wav"), 100);
    scan();
    CHECK(library_count() == 2);
    CHECK(track(at(g_sd, "other.wav")) != NULL);
    library_shutdown();
}

static void timing(int files) {
    char name[64];
    for (int i = 0; i < files; i++) {
        snprintf(name, sizeof(name), "album%04d", i / 12);
        if (i % 12 == 0) mkdir(at(g_sd, name), 0755);
        snprintf(name, sizeof(name), "album%04d/%02d.wav", i / 12, i % 12);
        write_wav(at(g_sd, name), 100);
    }
    library_init(music_db_path());
    printf("first scan of %d files: %.1f s\n", files, scan());
    card_leaves();
    CHECK(library_count() == 0);
    card_returns();
    printf("after USB storage: %.1f s\n", scan());
    CHECK(library_count() == files);
    library_shutdown();
}

int main(int argc, char **argv) {
    snprintf(g_dir, sizeof(g_dir), "/tmp/library-root-test-XXXXXX");
    if (!mkdtemp(g_dir)) { perror("mkdtemp"); return 2; }
    snprintf(g_sd, sizeof(g_sd), "%s/card", g_dir);
    snprintf(g_away, sizeof(g_away), "%s/card-away", g_dir);
    setenv("MUSICOS_MUSIC_ROOT", at(g_dir, "internal"), 1);
    setenv("MUSICOS_MUSIC_SD_ROOT", g_sd, 1);
    setenv("MUSICOS_DB_PATH", at(g_dir, "data/library.db"), 1);
    mkdir(at(g_dir, "internal"), 0755);
    mkdir(g_sd, 0755);

    if (argc > 1) timing(atoi(argv[1]));
    else checks();

    char cmd[320];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", g_dir);
    if (system(cmd) != 0) printf("left %s behind\n", g_dir);
    printf("library-root: %s\n", g_failures ? "FAILED" : "ok");
    return g_failures != 0;
}
