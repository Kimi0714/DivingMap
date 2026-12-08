/**
 * @file PostVideos.tsx
 * @brief The videos of one post: poster with hover preview and playback, processing and failed states,
 * deletion.
 *
 * This module is the default export of a lazily loaded chunk; see the note at the top of ./api.ts.
 */

import { useEffect, useState } from "react";

import { deleteVideo, fetchVideo, isInProgress, type Video } from "./api";

/**
 * @brief Interval in milliseconds at which the backend is asked whether a video in processing is done.
 */
const POLL_INTERVAL_MS = 2000;

/**
 * @brief Props of PostVideos.
 */
type Props = {
  /** The videos of the post. */
  videos: Video[];
  /**
   * Whether the current user is the author of the post: the author can see the failure reason and can delete
   * videos.
   */
  canManage: boolean;
  /** Called when a video's status has changed (processing finished or failed). */
  onChanged: (video: Video) => void;
  /** Called with the video after it has been deleted. */
  onDeleted: (video: Video) => void;
};

/**
 * @brief Formats a duration as minutes and two-digit seconds (m:ss).
 *
 * @param milliseconds Duration in milliseconds; rounded to whole seconds.
 * @returns The formatted duration.
 */
function formatDuration(milliseconds: number): string {
  const seconds = Math.round(milliseconds / 1000);
  return `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, "0")}`;
}

/**
 * @brief A processed video: normally shows the poster, plays a few seconds of preview while the mouse is over
 * it, and starts the real playback on click.
 *
 * @param props.video The video; expected to be in the "ready" state.
 * @returns The cover button, or the video element with controls once playback has started and a playback URL
 * exists.
 */
function Player({ video }: { video: Video }) {
  const [hovering, setHovering] = useState(false);
  const [playing, setPlaying] = useState(false);

  // Reserve the space using the video's aspect ratio (16:9 when the size is unknown), so that the layout does
  // not jump before the poster has loaded.
  const aspectRatio =
    video.width && video.height ? `${video.width} / ${video.height}` : "16 / 9";

  if (playing && video.playback_url) {
    return (
      <video
        className="video-frame"
        style={{ aspectRatio }}
        src={video.playback_url}
        poster={video.poster_url ?? undefined}
        controls
        autoPlay
        playsInline
      />
    );
  }

  return (
    <button
      type="button"
      className="video-frame video-cover"
      style={{ aspectRatio }}
      aria-label="播放视频"
      onClick={() => setPlaying(true)}
      onMouseEnter={() => setHovering(true)}
      onMouseLeave={() => setHovering(false)}
    >
      {video.poster_url && <img src={video.poster_url} alt="" loading="lazy" />}
      {/* The preview loads only on mouse-over, so videos nobody looks at use no data. */}
      {hovering && video.preview_url && (
        <video src={video.preview_url} muted loop autoPlay playsInline />
      )}
      <span className="video-play" aria-hidden="true">
        ▶
      </span>
      {video.duration_ms !== null && (
        <span className="video-duration">{formatDuration(video.duration_ms)}</span>
      )}
    </button>
  );
}

/**
 * @brief One video of a post in whichever state it is: player, "processing" placeholder, or failure notice.
 *
 * @param props.video The video.
 * @param props.canManage Whether the current user is the post's author; enables the delete link and the
 * failure notice.
 * @param props.onChanged Called with the fresh video when polling sees a different status.
 * @param props.onDeleted Called after the video has been deleted on the backend.
 * @returns The element, or null for a failed video when the user cannot manage it.
 * @remarks While the video is pending or processing, the backend is polled every POLL_INTERVAL_MS. Deleting
 * asks for confirmation through window.confirm.
 */
function VideoItem({
  video,
  canManage,
  onChanged,
  onDeleted,
}: {
  video: Video;
  canManage: boolean;
  onChanged: (video: Video) => void;
  onDeleted: () => void;
}) {
  const [deleting, setDeleting] = useState(false);
  const [error, setError] = useState<string | null>(null);

  // A video still in processing: ask every so often and, when the status has changed, tell the parent to swap
  // in the new one.
  const inProgress = isInProgress(video);
  useEffect(() => {
    if (!inProgress) {
      return;
    }
    const controller = new AbortController();
    const timer = window.setInterval(() => {
      fetchVideo(video.id, controller.signal)
        .then((latest) => {
          if (latest.status !== video.status) {
            onChanged(latest);
          }
        })
        .catch(() => {
          // It does not matter if this attempt failed; the next one asks again.
        });
    }, POLL_INTERVAL_MS);
    return () => {
      window.clearInterval(timer);
      controller.abort();
    };
  }, [inProgress, video.id, video.status, onChanged]);

  async function handleDelete() {
    if (!window.confirm("确定删除这个视频吗？此操作无法撤销。")) {
      return;
    }
    setDeleting(true);
    setError(null);
    try {
      await deleteVideo(video.id);
      onDeleted();
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : "删除失败");
      setDeleting(false);
    }
  }

  // A video whose processing failed is shown only to the author: a broken video means nothing to anyone else.
  if (video.status === "failed" && !canManage) {
    return null;
  }

  return (
    <div className="post-video">
      {video.status === "ready" && <Player video={video} />}
      {inProgress && (
        <div className="video-frame video-placeholder">
          <span className="video-spinner" aria-hidden="true" />
          视频处理中…
        </div>
      )}
      {video.status === "failed" && (
        <div className="video-frame video-placeholder video-failed">
          视频处理失败{video.error ? `：${video.error}` : ""}
        </div>
      )}
      {error && <p className="form-error">{error}</p>}
      {canManage && (
        <button
          className="link post-delete"
          onClick={handleDelete}
          disabled={deleting}
        >
          {deleting ? "删除中…" : "删除视频"}
        </button>
      )}
    </div>
  );
}

/**
 * @brief The videos of one post.
 *
 * @param props.videos The videos of the post.
 * @param props.canManage Whether the current user is the author of the post.
 * @param props.onChanged Called with the updated video when its status has changed.
 * @param props.onDeleted Called with the video after it has been deleted.
 * @returns The list of video items.
 */
export default function PostVideos({
  videos,
  canManage,
  onChanged,
  onDeleted,
}: Props) {
  return (
    <div className="post-videos">
      {videos.map((video) => (
        <VideoItem
          key={video.id}
          video={video}
          canManage={canManage}
          onChanged={onChanged}
          onDeleted={() => onDeleted(video)}
        />
      ))}
    </div>
  );
}
