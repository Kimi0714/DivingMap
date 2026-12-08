/**
 * @file SiteCard.tsx
 * @brief Card for one dive site: its posts and videos, the visited toggle, the post form, and site deletion.
 *
 * On wide screens the card floats next to the mouse position that opened it; on narrow screens, or without an
 * anchor, the stylesheet's default position applies.
 */

import {
  type CSSProperties,
  useCallback,
  useEffect,
  useLayoutEffect,
  useRef,
  useState,
} from "react";

import {
  deleteSite,
  fetchSitePosts,
  type Post,
  setVisited,
  type SiteProperties,
} from "./api";
import { useAuth } from "./auth";
import { useFeatures } from "./features";
import { PostForm } from "./PostForm";
import { PostList } from "./PostList";
import type { Video } from "./video/api";

/**
 * @brief Mouse position at which the card was opened, relative to the top-left corner of the map area, in
 * pixels.
 */
export type CardAnchor = { x: number; y: number };

/**
 * @brief Gap in pixels left between the card and the mouse position.
 */
const ANCHOR_GAP = 16;
/**
 * @brief Gap in pixels left between the card and the edges of the map area.
 */
const EDGE_MARGIN = 12;
/**
 * @brief Media query for narrow screens: at or below this width the card is fixed at the bottom (the same
 * breakpoint as in the stylesheet) and does not follow the mouse.
 */
const NARROW_SCREEN = "(max-width: 600px)";

/**
 * @brief Works out where the card should go.
 *
 * By default it sits to the right of the mouse with its top aligned to the mouse (offset by ANCHOR_GAP); when
 * there is no room on the right it goes to the left, and when there is no room below it is moved up, so that
 * it always stays completely inside the map area.
 *
 * @param card The card element; it must already be laid out, because its size and offsetParent are read.
 * @param anchor Mouse position that opened the card.
 * @returns `left` and `top` in pixels relative to the card's offsetParent, or an empty object when the card
 * has no offsetParent.
 */
function placeCard(card: HTMLElement, anchor: CardAnchor): CSSProperties {
  const area = card.offsetParent;
  if (!area) {
    return {};
  }
  const { offsetWidth: width, offsetHeight: height } = card;
  const maxLeft = area.clientWidth - width - EDGE_MARGIN;
  const maxTop = area.clientHeight - height - EDGE_MARGIN;

  let left = anchor.x + ANCHOR_GAP;
  if (left > maxLeft) {
    left = anchor.x - ANCHOR_GAP - width;
  }
  return {
    left: Math.max(EDGE_MARGIN, Math.min(left, maxLeft)),
    top: Math.max(EDGE_MARGIN, Math.min(anchor.y - ANCHOR_GAP, maxTop)),
  };
}

/**
 * @brief Props of SiteCard.
 */
type Props = {
  /** The site to show. */
  site: SiteProperties;
  /** Where the card appears; null means the default position (bottom centre). */
  anchor: CardAnchor | null;
  /** Called after the site's visited state or post count has changed; the argument is the updated site. */
  onChanged: (site: SiteProperties) => void;
  /** Called after the site has been deleted. */
  onDeleted: () => void;
  /** Called when the user clicks the close button. */
  onClose: () => void;
};

/**
 * @brief Card showing one dive site and the actions available on it.
 *
 * @param props.site The site to show.
 * @param props.anchor Where the card appears; null means the default position (bottom centre).
 * @param props.onChanged Called with the updated site after its visited state or post count has changed.
 * @param props.onDeleted Called after the site has been deleted.
 * @param props.onClose Called when the user clicks the close button.
 * @returns The card: name, post count and visited badge, then either the post form or the action buttons and
 * the post list.
 * @remarks Posts are loaded when the card opens and again when the logged-in user changes. Logged-in users
 * can write a post, toggle the visited mark and, when `site.deletable` is set, delete the site; logged-out
 * users get a button that opens the login dialog.
 */
export function SiteCard({ site, anchor, onChanged, onDeleted, onClose }: Props) {
  const { user, promptLogin } = useAuth();
  const userId = user?.id ?? null;

  const [posts, setPosts] = useState<Post[] | null>(null);
  const features = useFeatures();
  const [videos, setVideos] = useState<Video[]>([]);
  const [composing, setComposing] = useState(false);
  const [saving, setSaving] = useState(false);
  const [error, setError] = useState<string | null>(null);

  const cardRef = useRef<HTMLDivElement>(null);
  const [placement, setPlacement] = useState<CSSProperties | null>(null);

  // The card's height changes (posts finish loading, the post form opens) and so does the size of the map
  // area; the position is recomputed on every such change. useLayoutEffect is used so that the card is placed
  // before it is painted and does not visibly jump.
  useLayoutEffect(() => {
    const card = cardRef.current;
    if (!card || !anchor) {
      setPlacement(null);
      return;
    }
    const narrow = window.matchMedia(NARROW_SCREEN);
    const update = () =>
      setPlacement(narrow.matches ? null : placeCard(card, anchor));
    update();

    const observer = new ResizeObserver(update);
    observer.observe(card);
    if (card.offsetParent) {
      observer.observe(card.offsetParent);
    }
    return () => observer.disconnect();
  }, [anchor]);

  // Load the posts when the card opens; reload them when the login state changes (private posts are visible
  // only to their author).
  useEffect(() => {
    const controller = new AbortController();
    setPosts(null);
    fetchSitePosts(site.id, controller.signal)
      .then(setPosts)
      .catch((cause: unknown) => {
        if (!controller.signal.aborted) {
          setError(cause instanceof Error ? cause.message : "加载游记失败");
        }
      });
    return () => controller.abort();
  }, [site.id, userId]);

  // When the backend supports video, fetch the videos of all posts of this site in one go; PostList assigns
  // them to the individual posts. The video module's code is loaded dynamically only at this point; when the
  // backend does not support video, this effect only resets the list.
  useEffect(() => {
    setVideos([]);
    if (!features.video) {
      return;
    }
    const controller = new AbortController();
    import("./video/api")
      .then(({ fetchSiteVideos }) => fetchSiteVideos(site.id, controller.signal))
      .then(setVideos)
      .catch(() => {
        // Videos are an extra: failing to fetch them does not get in the way of reading the posts, so the
        // user is not bothered with it.
      });
    return () => controller.abort();
  }, [site.id, userId, features.video]);

  const handleVideoChanged = useCallback((video: Video) => {
    setVideos((current) =>
      current.map((other) => (other.id === video.id ? video : other)),
    );
  }, []);

  const handleVideoDeleted = useCallback((video: Video) => {
    setVideos((current) => current.filter((other) => other.id !== video.id));
  }, []);

  async function toggleVisited() {
    setSaving(true);
    setError(null);
    try {
      const result = await setVisited(site.id, !site.visited);
      onChanged({ ...site, visited: result.visited });
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : "操作失败");
    } finally {
      setSaving(false);
    }
  }

  async function handleDeleteSite() {
    const ownPosts = posts?.length ?? 0;
    const warning =
      ownPosts > 0 ? `你在这里的 ${ownPosts} 篇游记会一起删除。` : "";
    if (!window.confirm(`确定删除潜点「${site.name}」吗？${warning}此操作无法撤销。`)) {
      return;
    }
    setSaving(true);
    setError(null);
    try {
      await deleteSite(site.id);
      onDeleted();
    } catch (cause) {
      // The most common cause of failure: after the card was opened someone else marked the site as visited,
      // so it can no longer be deleted.
      setError(cause instanceof Error ? cause.message : "删除失败");
      setSaving(false);
    }
  }

  function handleCreated(post: Post, video: Video | null) {
    setComposing(false);
    setPosts([post, ...(posts ?? [])]);
    if (video) {
      setVideos((current) => [...current, video]);
    }
    // Publishing a post also marks the site as visited; a public post counts towards the site's post count.
    onChanged({
      ...site,
      visited: true,
      post_count: site.post_count + (post.visibility === "public" ? 1 : 0),
    });
  }

  function handleDeleted(post: Post) {
    setPosts((posts ?? []).filter((other) => other.id !== post.id));
    setVideos((current) => current.filter((video) => video.post_id !== post.id));
    onChanged({
      ...site,
      post_count: site.post_count - (post.visibility === "public" ? 1 : 0),
    });
  }

  return (
    <div
      ref={cardRef}
      className={placement ? "sheet sheet-tall sheet-floating" : "sheet sheet-tall"}
      style={placement ?? undefined}
    >
      <button className="sheet-close" onClick={onClose} aria-label="关闭">
        ×
      </button>
      <h2>{site.name}</h2>
      <p className="sheet-meta">
        {site.post_count > 0 ? `${site.post_count} 篇游记` : "还没有游记"}
        {site.visited && <span className="badge">去过</span>}
      </p>

      {composing ? (
        <PostForm
          siteId={site.id}
          onCreated={handleCreated}
          onCancel={() => setComposing(false)}
        />
      ) : (
        <>
          {error && <p className="form-error">{error}</p>}
          <div className="form-actions form-actions-start">
            {user ? (
              <>
                <button className="primary" onClick={() => setComposing(true)}>
                  写游记
                </button>
                <button onClick={toggleVisited} disabled={saving}>
                  {site.visited ? "取消去过" : "标记去过"}
                </button>
                {site.deletable && (
                  <button
                    className="danger"
                    onClick={handleDeleteSite}
                    disabled={saving}
                  >
                    删除潜点
                  </button>
                )}
              </>
            ) : (
              <button onClick={promptLogin}>登录后可标记去过、写游记</button>
            )}
          </div>
          {posts === null && !error && <p className="sheet-meta">加载中…</p>}
          {posts && (
            <PostList
              posts={posts}
              onDeleted={handleDeleted}
              videos={videos}
              onVideoChanged={handleVideoChanged}
              onVideoDeleted={handleVideoDeleted}
            />
          )}
        </>
      )}
    </div>
  );
}
