import { useCallback, useEffect, useState } from "react";
import { RefreshCw, Search, X } from "lucide-react";
import {
  api,
  ApiError,
  type LibraryAlbum,
  type LibraryArtist,
  type LibraryTrack,
} from "../api/client";
import { useI18n } from "../i18n";
import { formatDuration } from "../utils/format";

type LibraryTab = "tracks" | "albums" | "artists";
const PAGE_SIZE = 100;

export function LibraryPage() {
  const { t, localizeToken } = useI18n();
  const [tab, setTab] = useState<LibraryTab>("tracks");
  const [query, setQuery] = useState("");
  const [albumFilter, setAlbumFilter] = useState<string | null>(null);
  const [artistFilter, setArtistFilter] = useState<string | null>(null);
  const [offset, setOffset] = useState(0);

  const [tracks, setTracks] = useState<LibraryTrack[]>([]);
  const [albums, setAlbums] = useState<LibraryAlbum[]>([]);
  const [artists, setArtists] = useState<LibraryArtist[]>([]);
  const [total, setTotal] = useState(0);
  const [loading, setLoading] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const [scanStatus, setScanStatus] = useState<{
    running: boolean;
    done: number;
    total: number;
  }>({ running: false, done: 0, total: 0 });

  const loadData = useCallback(async () => {
    setLoading(true);
    setError(null);
    try {
      if (tab === "tracks") {
        const res = await api.listTracks({
          query: query.trim() || undefined,
          album: albumFilter ?? undefined,
          artist: artistFilter ?? undefined,
          offset,
          limit: PAGE_SIZE,
        });
        setTracks(res.tracks);
        setTotal(res.total);
      } else if (tab === "albums") {
        const res = await api.listAlbums(query.trim() || undefined, offset, PAGE_SIZE);
        setAlbums(res.albums);
        setTotal(res.total);
      } else {
        const res = await api.listArtists(query.trim() || undefined, offset, PAGE_SIZE);
        setArtists(res.artists);
        setTotal(res.total);
      }
    } catch (err) {
      setError(
        err instanceof ApiError
          ? localizeToken(err.message)
          : t("common.loadFailed")
      );
    } finally {
      setLoading(false);
    }
  }, [tab, query, albumFilter, artistFilter, offset, localizeToken, t]);

  useEffect(() => {
    void loadData();
  }, [loadData]);

  useEffect(() => {
    if (!scanStatus.running) return;
    let alive = true;
    const timer = window.setInterval(async () => {
      try {
        const job = await api.getJobStatus("library-scan");
        if (!alive) return;
        const running = job.status === "running";
        setScanStatus({ running, done: job.done, total: job.total });
        if (!running) {
          void loadData();
        }
      } catch {
        if (alive) setScanStatus((s) => ({ ...s, running: false }));
      }
    }, 1500);
    return () => {
      alive = false;
      window.clearInterval(timer);
    };
  }, [scanStatus.running, loadData]);

  const handleTriggerScan = async () => {
    setError(null);
    try {
      await api.triggerScan();
      setScanStatus({ running: true, done: 0, total: 0 });
    } catch (err) {
      setError(
        err instanceof ApiError
          ? localizeToken(err.message)
          : t("home.scanStartFailed")
      );
    }
  };

  return (
    <div className="page-stack">
      <div className="toolbar">
        <div className="toolbar-group">
          <div className="tab-bar" role="tablist">
            {(
              [
                ["tracks", t("library.tabTracks")],
                ["albums", t("library.tabAlbums")],
                ["artists", t("library.tabArtists")],
              ] as const
            ).map(([id, label]) => (
              <button
                key={id}
                type="button"
                className={`tab-btn${tab === id ? " active" : ""}`}
                onClick={() => {
                  setTab(id);
                  setOffset(0);
                }}
              >
                {label}
              </button>
            ))}
          </div>

          <div className="search-wrap">
            <Search size={14} />
            <input
              className="input"
              placeholder={t("library.searchPlaceholder")}
              value={query}
              onChange={(e) => {
                setQuery(e.target.value);
                setOffset(0);
              }}
            />
          </div>

          {albumFilter && (
            <span className="pill pill-accent">
              {t("library.filterAlbum", { name: localizeToken(albumFilter) })}
              <button
                type="button"
                style={{ border: 0, background: "transparent", padding: 0, display: "inline-flex" }}
                onClick={() => setAlbumFilter(null)}
                aria-label={t("library.clearAlbumFilter")}
              >
                <X size={12} />
              </button>
            </span>
          )}

          {artistFilter && (
            <span className="pill pill-accent">
              {t("library.filterArtist", { name: localizeToken(artistFilter) })}
              <button
                type="button"
                style={{ border: 0, background: "transparent", padding: 0, display: "inline-flex" }}
                onClick={() => setArtistFilter(null)}
                aria-label={t("library.clearArtistFilter")}
              >
                <X size={12} />
              </button>
            </span>
          )}
        </div>

        <button
          type="button"
          className="btn"
          onClick={() => void handleTriggerScan()}
          disabled={scanStatus.running}
        >
          <RefreshCw size={14} className={scanStatus.running ? "spin" : undefined} />
          {scanStatus.running
            ? scanStatus.total > 0
              ? t("home.scanProgress", {
                  done: scanStatus.done,
                  total: scanStatus.total,
                })
              : t("library.scanningEllipsis")
            : t("home.scanLibrary")}
        </button>
      </div>

      {error && <div className="banner banner-warn">{error}</div>}

      <section className="table-card">
        <div className="table-scroll">
          {tab === "tracks" && (
            <table className="data-table">
              <thead>
                <tr>
                  <th>{t("library.colTitle")}</th>
                  <th>{t("library.colArtist")}</th>
                  <th>{t("library.colAlbum")}</th>
                  <th className="cell-right">{t("library.colDuration")}</th>
                </tr>
              </thead>
              <tbody>
                {tracks.length === 0 ? (
                  <tr>
                    <td colSpan={4} className="empty-state">
                      {loading ? t("common.loading") : t("library.emptyTracks")}
                    </td>
                  </tr>
                ) : (
                  tracks.map((tr, idx) => (
                    <tr key={tr.id ?? tr.path ?? idx}>
                      <td>
                        <div className="cell-main">
                          <span className="cell-ellipsis">
                            {localizeToken(tr.title) || tr.path || "—"}
                          </span>
                        </div>
                      </td>
                      <td className="cell-ellipsis">
                        {localizeToken(tr.artist) || "—"}
                      </td>
                      <td className="cell-ellipsis" style={{ color: "var(--c-dim)" }}>
                        {localizeToken(tr.album) || "—"}
                      </td>
                      <td className="cell-right mono tabular" style={{ color: "var(--c-dim)" }}>
                        {formatDuration(tr.duration)}
                      </td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          )}

          {tab === "albums" && (
            <table className="data-table">
              <thead>
                <tr>
                  <th>{t("library.colAlbum")}</th>
                  <th>{t("library.colArtist")}</th>
                  <th className="cell-right">{t("library.colTracks")}</th>
                  <th className="cell-right">{t("library.colTotalDuration")}</th>
                </tr>
              </thead>
              <tbody>
                {albums.length === 0 ? (
                  <tr>
                    <td colSpan={4} className="empty-state">
                      {loading ? t("common.loading") : t("library.emptyAlbums")}
                    </td>
                  </tr>
                ) : (
                  albums.map((a) => (
                    <tr
                      key={a.album}
                      className="clickable"
                      onClick={() => {
                        setAlbumFilter(a.album);
                        setArtistFilter(null);
                        setTab("tracks");
                        setOffset(0);
                      }}
                    >
                      <td style={{ color: "var(--c-strong)", fontWeight: 500 }}>
                        {localizeToken(a.album)}
                      </td>
                      <td>{localizeToken(a.album_artist)}</td>
                      <td className="cell-right mono tabular">{a.track_count}</td>
                      <td className="cell-right mono tabular" style={{ color: "var(--c-dim)" }}>
                        {formatDuration(a.total_duration_s)}
                      </td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          )}

          {tab === "artists" && (
            <table className="data-table">
              <thead>
                <tr>
                  <th>{t("library.colArtist")}</th>
                  <th className="cell-right">{t("library.colAlbums")}</th>
                  <th className="cell-right">{t("library.colTracks")}</th>
                </tr>
              </thead>
              <tbody>
                {artists.length === 0 ? (
                  <tr>
                    <td colSpan={3} className="empty-state">
                      {loading ? t("common.loading") : t("library.emptyArtists")}
                    </td>
                  </tr>
                ) : (
                  artists.map((a) => (
                    <tr
                      key={a.artist}
                      className="clickable"
                      onClick={() => {
                        setArtistFilter(a.artist);
                        setAlbumFilter(null);
                        setTab("tracks");
                        setOffset(0);
                      }}
                    >
                      <td style={{ color: "var(--c-strong)", fontWeight: 500 }}>
                        {localizeToken(a.artist)}
                      </td>
                      <td className="cell-right mono tabular">{a.album_count}</td>
                      <td className="cell-right mono tabular">{a.track_count}</td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          )}
        </div>

        <div className="pagination tabular">
          <span>{t("library.totalRows", { total })}</span>
          <div className="toolbar-group">
            <button
              type="button"
              className="btn btn-sm"
              disabled={offset === 0}
              onClick={() => setOffset((o) => Math.max(0, o - PAGE_SIZE))}
            >
              {t("library.prevPage")}
            </button>
            <button
              type="button"
              className="btn btn-sm"
              disabled={offset + PAGE_SIZE >= total}
              onClick={() => setOffset((o) => o + PAGE_SIZE)}
            >
              {t("library.nextPage")}
            </button>
          </div>
        </div>
      </section>
    </div>
  );
}
