/**
 * @file DiscoverPanel.tsx
 * @brief The Discover panel: a few random dive sites with their posts, photos and videos.
 */

import { lazy, Suspense, useCallback, useEffect, useRef, useState } from "react";

import { type Discovery, fetchDiscoveries, type Post, type SiteFeature } from "./api";
import { useFeatures } from "./features";
import type { Video } from "./video/api";

/**
 * @brief Lazily loaded PostVideos component.
 *
 * The video code is bundled as a separate chunk and is downloaded only when there really is a video to show.
 */
const PostVideos = lazy(() => import("./video/PostVideos"));

/**
 * @brief No-op callback: videos in Discover are only for viewing, they are neither changed nor deleted there.
 */
const ignore = () => {
  // Intentionally empty.
};

/**
 * @brief Props of DiscoverPanel.
 */
type Props = {
  /**
   * Whether the user is logged in. Without a login it is unknown where the user has been, so the sites shown
   * are simply a few arbitrary ones.
   */
  loggedIn: boolean;
  /** Called when the user clicks the "go and see" button of a site. */
  onPick: (site: SiteFeature) => void;
  /** Called when the user clicks the close button. */
  onClose: () => void;
};

/**
 * @brief Maximum number of already seen sites remembered across refreshes; the same as the limit the backend
 * accepts.
 */
const MAX_REMEMBERED = 60;

/**
 * @brief Maximum number of photos shown per post.
 */
const MAX_PHOTOS = 3;

/**
 * @brief One post inside Discover.
 *
 * @param props.post The post.
 * @param props.videos Videos attached to the post; shown read-only.
 * @returns The article: title, meta line (author, dive date, maximum depth), content, up to MAX_PHOTOS photos
 * with a "+N" marker for the rest, and the videos.
 */
function DiscoveredPost({ post, videos }: { post: Post; videos: Video[] }) {
  const meta = [
    post.author.nickname,
    post.dive_date,
    post.max_depth_m !== null ? `最深 ${post.max_depth_m} 米` : null,
  ].filter(Boolean);
  const hiddenPhotos = post.photos.length - MAX_PHOTOS;

  return (
    <article className="discover-post">
      <h4>{post.title}</h4>
      <p className="post-byline">{meta.join(" · ")}</p>
      {post.content && <p className="discover-post-content">{post.content}</p>}
      {post.photos.length > 0 && (
        <div className="discover-photos">
          {post.photos.slice(0, MAX_PHOTOS).map((photo) => (
            <img key={photo.url} src={photo.url} alt="" loading="lazy" />
          ))}
          {hiddenPhotos > 0 && (
            <span className="discover-photos-more">+{hiddenPhotos}</span>
          )}
        </div>
      )}
      {videos.length > 0 && (
        <Suspense fallback={null}>
          <PostVideos
            videos={videos}
            canManage={false}
            onChanged={ignore}
            onDeleted={ignore}
          />
        </Suspense>
      )}
    </article>
  );
}

/**
 * @brief Discover: shows a few random dive sites (only unvisited ones once logged in) together with their
 * posts and photos.
 *
 * @param props.loggedIn Whether the user is logged in; only changes the explanatory texts.
 * @param props.onPick Called with the site when the user clicks its "go and see" button.
 * @param props.onClose Called when the user clicks the close button.
 * @returns The panel: heading with a refresh button, a status line, and one section per discovered site.
 * @remarks The panel loads on mount and on every refresh. When the backend supports video, the ready videos
 * of the shown sites are loaded afterwards.
 */
export function DiscoverPanel({ loggedIn, onPick, onClose }: Props) {
  const [discoveries, setDiscoveries] = useState<Discovery[] | null>(null);
  const [error, setError] = useState<string | null>(null);
  // Incremented on every refresh; it re-triggers the load effect below.
  const [round, setRound] = useState(0);
  // Sites already shown while the panel has been open; on refresh the backend is asked to avoid them, so that
  // what comes back is new. A ref rather than state: it is only read when a request is sent, and changing it
  // does not need to cause a re-render.
  const seenRef = useRef<number[]>([]);
  const features = useFeatures();
  const [videos, setVideos] = useState<Video[]>([]);

  useEffect(() => {
    const controller = new AbortController();
    setDiscoveries(null);
    setError(null);
    fetchDiscoveries(seenRef.current, controller.signal)
      .then((found) => {
        const ids = found.map(({ site }) => site.properties.id);
        // Sites that appear again move to the end; beyond the limit, the ones seen earliest are dropped.
        seenRef.current = [
          ...seenRef.current.filter((id) => !ids.includes(id)),
          ...ids,
        ].slice(-MAX_REMEMBERED);
        setDiscoveries(found);
      })
      .catch((cause: unknown) => {
        if (!controller.signal.aborted) {
          setError(cause instanceof Error ? cause.message : "加载失败");
        }
      });
    return () => controller.abort();
  }, [round]);

  // When the backend supports video, fetch the videos of these sites as well. It does not matter if videos
  // appear a little later, so they do not hold up showing the posts.
  useEffect(() => {
    setVideos([]);
    if (!features.video || !discoveries || discoveries.length === 0) {
      return;
    }
    const controller = new AbortController();
    import("./video/api")
      .then(({ fetchSiteVideos }) =>
        Promise.all(
          discoveries.map(({ site }) =>
            // Failing to fetch the videos of one site does not affect those of the other sites.
            fetchSiteVideos(site.properties.id, controller.signal).catch(
              () => [] as Video[],
            ),
          ),
        ),
      )
      .then((perSite) =>
        // Videos still being processed or whose processing failed are not shown here: this content is for
        // people who have not been to the site.
        setVideos(perSite.flat().filter((video) => video.status === "ready")),
      )
      .catch(() => {
        // The video module itself failed to load: treat it as having no videos.
      });
    return () => controller.abort();
  }, [discoveries, features.video]);

  const refresh = useCallback(() => setRound((value) => value + 1), []);
  const loading = discoveries === null && !error;

  return (
    <div className="sheet discover-panel">
      <button className="sheet-close" onClick={onClose} aria-label="关闭">
        ×
      </button>
      <div className="discover-heading">
        <h2>发现</h2>
        <button
          className="small icon"
          onClick={refresh}
          disabled={loading}
          aria-label="刷新"
          title="刷新"
        >
          ↻
        </button>
      </div>
      <p className="sheet-meta">
        {loggedIn ? "随机挑几个你还没去过的潜点" : "随机挑几个潜点"}
      </p>

      {error && <p className="form-error">{error}</p>}
      {loading && <p className="sheet-meta">加载中…</p>}
      {discoveries?.length === 0 && (
        <p className="sheet-meta">
          {loggedIn ? "有游记的潜点你都去过了" : "还没有带游记的潜点"}
        </p>
      )}

      {discoveries?.map(({ site, posts }) => (
        <section key={site.properties.id} className="discover-site">
          <header>
            <div>
              <h3>{site.properties.name}</h3>
              <p className="sheet-meta">
                {[site.properties.country, `${site.properties.post_count} 篇游记`]
                  .filter(Boolean)
                  .join(" · ")}
              </p>
            </div>
            <button className="small" onClick={() => onPick(site)}>
              去看看
            </button>
          </header>
          {posts.map((post) => (
            <DiscoveredPost
              key={post.id}
              post={post}
              videos={videos.filter((video) => video.post_id === post.id)}
            />
          ))}
        </section>
      ))}
    </div>
  );
}
