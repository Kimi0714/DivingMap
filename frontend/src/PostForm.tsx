/**
 * @file PostForm.tsx
 * @brief Form for writing a post about a dive site: text fields, photos, an optional video, and visibility.
 */

import {
  type ChangeEvent,
  type FormEvent,
  lazy,
  Suspense,
  useEffect,
  useMemo,
  useState,
} from "react";

import { createPost, type Post, uploadPhoto } from "./api";
import { useFeatures } from "./features";
import type { Video } from "./video/api";

/**
 * @brief Lazily loaded VideoPicker component.
 *
 * The video code is bundled as a separate chunk and is downloaded only when the backend supports video.
 */
const VideoPicker = lazy(() => import("./video/VideoPicker"));

/**
 * @brief Maximum number of photos per post.
 */
const MAX_PHOTOS = 9;
/**
 * @brief Maximum size of one photo in bytes (15 MB).
 */
const MAX_PHOTO_BYTES = 15 * 1024 * 1024;
/**
 * @brief MIME types accepted for photos.
 */
const ACCEPTED_TYPES = ["image/jpeg", "image/png", "image/webp"];

/**
 * @brief Props of PostForm.
 */
type Props = {
  /** Id of the site the post is written about. */
  siteId: number;
  /**
   * Called after the post has been created. `video` is the video uploaded together with the post (if any); at
   * that point it is still waiting to be processed by the backend.
   */
  onCreated: (post: Post, video: Video | null) => void;
  /** Called when the user clicks the cancel button. */
  onCancel: () => void;
};

/**
 * @brief Form that publishes a post for a site.
 *
 * @param props.siteId Id of the site the post is written about.
 * @param props.onCreated Called with the created post and the video uploaded with it; the video is null when
 * none was picked or its upload failed.
 * @param props.onCancel Called when the user clicks the cancel button.
 * @returns The form: title, content, dive date, maximum depth, photo picker, the video picker when the
 * backend supports video, a private checkbox, and the cancel / publish buttons.
 * @remarks On submit the photos are uploaded one by one, then the post is created, then the video (if any) is
 * uploaded. The progress text is shown next to the buttons, and the controls are disabled while it is set.
 */
export function PostForm({ siteId, onCreated, onCancel }: Props) {
  const [title, setTitle] = useState("");
  const [content, setContent] = useState("");
  const [diveDate, setDiveDate] = useState("");
  const [maxDepth, setMaxDepth] = useState("");
  const [isPrivate, setIsPrivate] = useState(false);
  const [files, setFiles] = useState<File[]>([]);
  const features = useFeatures();
  const [videoFile, setVideoFile] = useState<File | null>(null);
  const [progress, setProgress] = useState<string | null>(null);
  const [error, setError] = useState<string | null>(null);

  // Create local preview URLs for the selected files; they are released when the file list changes or the
  // component unmounts.
  const previews = useMemo(
    () => files.map((file) => URL.createObjectURL(file)),
    [files],
  );
  useEffect(
    () => () => previews.forEach((url) => URL.revokeObjectURL(url)),
    [previews],
  );

  function handleFiles(event: ChangeEvent<HTMLInputElement>) {
    const picked = Array.from(event.target.files ?? []);
    // Clear the input so that picking the same file again still fires a change event.
    event.target.value = "";

    const rejected = picked.find(
      (file) =>
        !ACCEPTED_TYPES.includes(file.type) || file.size > MAX_PHOTO_BYTES,
    );
    if (rejected) {
      setError(`「${rejected.name}」不是 15 MB 以内的 JPEG、PNG 或 WebP 图片`);
      return;
    }
    if (files.length + picked.length > MAX_PHOTOS) {
      setError(`一篇游记最多 ${MAX_PHOTOS} 张照片`);
      return;
    }
    setError(null);
    setFiles([...files, ...picked]);
  }

  async function handleSubmit(event: FormEvent) {
    event.preventDefault();
    setError(null);
    try {
      // First upload the photos one at a time to object storage, then create the post with their keys.
      const photos = [];
      for (const [index, file] of files.entries()) {
        setProgress(`正在上传照片 ${index + 1}/${files.length}…`);
        photos.push(await uploadPhoto(file));
      }
      setProgress("正在发布…");
      const post = await createPost({
        site_id: siteId,
        title,
        content,
        dive_date: diveDate || undefined,
        max_depth_m: maxDepth === "" ? undefined : Number(maxDepth),
        visibility: isPrivate ? "private" : "public",
        photos,
      });

      // A video is attached to a post that already exists, so it is uploaded after publishing.
      let video: Video | null = null;
      if (videoFile) {
        try {
          const { uploadVideo } = await import("./video/api");
          video = await uploadVideo(videoFile, post.id, (fraction) =>
            setProgress(`正在上传视频 ${Math.round(fraction * 100)}%…`),
          );
        } catch (cause) {
          // The post is already published, so this must not be treated as "publishing failed": say clearly
          // that only the video did not upload.
          const reason = cause instanceof Error ? cause.message : "未知错误";
          window.alert(`游记已发布，但视频没有上传成功：${reason}`);
        }
      }
      onCreated(post, video);
    } catch (cause) {
      setError(cause instanceof Error ? cause.message : "发布失败");
      setProgress(null);
    }
  }

  const busy = progress !== null;

  return (
    <form className="post-form" onSubmit={handleSubmit}>
      <label>
        标题
        <input
          value={title}
          onChange={(event) => setTitle(event.target.value)}
          maxLength={100}
          autoFocus
          required
        />
      </label>
      <label>
        正文
        <textarea
          value={content}
          onChange={(event) => setContent(event.target.value)}
          rows={5}
          placeholder="能见度、水温、看到了什么…"
        />
      </label>
      <div className="form-row">
        <label>
          潜水日期
          <input
            type="date"
            value={diveDate}
            onChange={(event) => setDiveDate(event.target.value)}
          />
        </label>
        <label>
          最大深度（米）
          <input
            type="number"
            value={maxDepth}
            onChange={(event) => setMaxDepth(event.target.value)}
            min={0}
            max={350}
            step={0.1}
            inputMode="decimal"
          />
        </label>
      </div>

      <div className="photo-picker">
        {previews.map((url, index) => (
          <div key={url} className="photo-thumb">
            <img src={url} alt="" />
            <button
              type="button"
              aria-label="移除这张照片"
              disabled={busy}
              onClick={() => setFiles(files.filter((_, i) => i !== index))}
            >
              ×
            </button>
          </div>
        ))}
        {files.length < MAX_PHOTOS && (
          <label className="photo-add">
            ＋ 照片
            <input
              type="file"
              accept={ACCEPTED_TYPES.join(",")}
              multiple
              hidden
              disabled={busy}
              onChange={handleFiles}
            />
          </label>
        )}
      </div>

      {features.video && (
        <Suspense fallback={null}>
          <VideoPicker file={videoFile} onChange={setVideoFile} disabled={busy} />
        </Suspense>
      )}

      <label className="checkbox">
        <input
          type="checkbox"
          checked={isPrivate}
          onChange={(event) => setIsPrivate(event.target.checked)}
        />
        仅自己可见
      </label>

      {error && <p className="form-error">{error}</p>}
      <div className="form-actions">
        {progress && <span className="form-progress">{progress}</span>}
        <button type="button" onClick={onCancel} disabled={busy}>
          取消
        </button>
        <button type="submit" className="primary" disabled={busy || !title.trim()}>
          发布
        </button>
      </div>
    </form>
  );
}
