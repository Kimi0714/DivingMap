/**
 * @file PostList.tsx
 * @brief List of the posts (dive logs) of one dive site, each with its photos, videos and delete action.
 */

import { lazy, Suspense, useState } from "react";

import { deletePost, type Post } from "./api";
import { useAuth } from "./auth";
import type { Video } from "./video/api";

/**
 * @brief Lazily loaded PostVideos component.
 *
 * The video code is bundled as a separate chunk and is downloaded only when there really is a video to show.
 */
const PostVideos = lazy(() => import("./video/PostVideos"));

/**
 * @brief The videos of posts and the callbacks for when they change.
 *
 * When the backend does not support video, `videos` is always empty.
 */
export type PostVideoProps = {
  /** Videos to show: all videos of the site for PostList, those of one post for PostItem. */
  videos: Video[];
  /** Called with the updated video when a video's status has changed. */
  onVideoChanged: (video: Video) => void;
  /** Called with the video after it has been deleted. */
  onVideoDeleted: (video: Video) => void;
};

/**
 * @brief Props of PostList.
 */
type Props = PostVideoProps & {
  /** Posts to render, in the given order. */
  posts: Post[];
  /** Called with the post after it has been deleted on the backend. */
  onDeleted: (post: Post) => void;
};

/**
 * @brief Formats an ISO timestamp as a long date in the zh-CN locale (year, month, day).
 *
 * @param iso Timestamp string accepted by the Date constructor.
 * @returns The formatted date.
 */
function formatDate(iso: string): string {
  return new Date(iso).toLocaleDateString("zh-CN", {
    year: "numeric",
    month: "long",
    day: "numeric",
  });
}

/**
 * @brief One post: title, author and creation date, dive date, content, photos, videos, and a delete link for
 * the author.
 *
 * @param props.post The post to show.
 * @param props.onDeleted Called after the post has been deleted on the backend.
 * @param props.videos Videos attached to this post.
 * @param props.onVideoChanged Forwarded to PostVideos as `onChanged`.
 * @param props.onVideoDeleted Forwarded to PostVideos as `onDeleted`.
 * @returns The article element.
 * @remarks Private posts carry a badge. The delete link is shown only when the current user is the author;
 * deleting asks for confirmation through window.confirm.
 */
function PostItem({
  post,
  onDeleted,
  videos,
  onVideoChanged,
  onVideoDeleted,
}: PostVideoProps & { post: Post; onDeleted: () => void }) {
  const { user } = useAuth();
  const isAuthor = user?.id === post.author.id;
  const [deleting, setDeleting] = useState(false);
  const [error, setError] = useState<string | null>(null);

  async function handleDelete() {
    if (!window.confirm(`确定删除「${post.title}」吗？此操作无法撤销。`)) {
      return;
    }
    setDeleting(true);
    setError(null);
    try {
      await deletePost(post.id);
      onDeleted();
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : "删除失败");
      setDeleting(false);
    }
  }

  return (
    <article className="post">
      <header className="post-header">
        <h3>
          {post.title}
          {post.visibility === "private" && (
            <span className="badge badge-muted">仅自己可见</span>
          )}
        </h3>
        <p className="post-byline">
          {post.author.nickname} · {formatDate(post.created_at)}
        </p>
      </header>
      {post.dive_date && (
        <p className="post-facts">潜水日期 {post.dive_date}</p>
      )}
      {post.content && <p className="post-content">{post.content}</p>}
      {post.photos.length > 0 && (
        <div className="post-photos">
          {post.photos.map((photo) => (
            <a key={photo.url} href={photo.url} target="_blank" rel="noreferrer">
              <img
                src={photo.url}
                alt=""
                loading="lazy"
                width={photo.width ?? undefined}
                height={photo.height ?? undefined}
              />
            </a>
          ))}
        </div>
      )}
      {videos.length > 0 && (
        <Suspense fallback={null}>
          <PostVideos
            videos={videos}
            canManage={isAuthor}
            onChanged={onVideoChanged}
            onDeleted={onVideoDeleted}
          />
        </Suspense>
      )}
      {error && <p className="form-error">{error}</p>}
      {isAuthor && (
        <div className="post-actions">
          <button
            className="link post-delete"
            onClick={handleDelete}
            disabled={deleting}
          >
            {deleting ? "删除中…" : "删除"}
          </button>
        </div>
      )}
    </article>
  );
}

/**
 * @brief Renders the posts of a site and hands each post the videos that belong to it.
 *
 * @param props.posts Posts to render, in the given order.
 * @param props.onDeleted Called with the post after it has been deleted on the backend.
 * @param props.videos All videos of the site; matched to posts by `post_id`.
 * @param props.onVideoChanged Called with the updated video when a video's status has changed.
 * @param props.onVideoDeleted Called with the video after it has been deleted.
 * @returns The list element.
 */
export function PostList({
  posts,
  onDeleted,
  videos,
  onVideoChanged,
  onVideoDeleted,
}: Props) {
  return (
    <div className="post-list">
      {posts.map((post) => (
        <PostItem
          key={post.id}
          post={post}
          onDeleted={() => onDeleted(post)}
          videos={videos.filter((video) => video.post_id === post.id)}
          onVideoChanged={onVideoChanged}
          onVideoDeleted={onVideoDeleted}
        />
      ))}
    </div>
  );
}
