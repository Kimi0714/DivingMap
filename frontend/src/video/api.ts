/**
 * @file api.ts
 * @brief API wrapper for the video feature.
 *
 * The whole video/ directory is loaded only when the backend supports video (see ../features.tsx). Other
 * files may therefore refer to the types here only through `import type`, and must use a dynamic import()
 * when they need a function or a component.
 */

import { ApiError, request } from "../api";

/**
 * @brief Processing state of a video: queued, being processed, ready to play, or failed.
 */
export type VideoStatus = "pending" | "processing" | "ready" | "failed";

/**
 * @brief A video attached to a post.
 */
export type Video = {
  /** Video id. */
  id: number;
  /** Id of the post the video belongs to. */
  post_id: number;
  /** Processing state. */
  status: VideoStatus;
  /** Duration in milliseconds, or null when not known. */
  duration_ms: number | null;
  /** Width in pixels, or null when not known. */
  width: number | null;
  /** Height in pixels, or null when not known. */
  height: number | null;
  /**
   * Poster image URL. This and the next two URLs have a value only when `status` is "ready", and expire after
   * about one hour.
   */
  poster_url: string | null;
  /** URL of the short preview clip; see `poster_url`. */
  preview_url: string | null;
  /** URL of the playback version; see `poster_url`. */
  playback_url: string | null;
  /** Failure reason; has a value only when `status` is "failed". */
  error: string | null;
};

/**
 * @brief Maximum video size in bytes (500 MB).
 *
 * Matches the limits in the backend's src/videos/video.h. It is used here only to warn early; the real check
 * is done by the backend.
 */
export const MAX_VIDEO_BYTES = 500 * 1024 * 1024;
/**
 * @brief Maximum video duration in seconds (5 minutes); see MAX_VIDEO_BYTES for where it is enforced.
 */
export const MAX_VIDEO_SECONDS = 5 * 60;

/**
 * @brief MIME type for each supported video file extension (lower case, without the dot).
 */
const TYPE_BY_EXTENSION: Record<string, string> = {
  mp4: "video/mp4",
  m4v: "video/mp4",
  mov: "video/quicktime",
  webm: "video/webm",
};

/**
 * @brief The distinct MIME types accepted for videos.
 */
export const ACCEPTED_VIDEO_TYPES = [...new Set(Object.values(TYPE_BY_EXTENSION))];

/**
 * @brief Determines the video MIME type of a file.
 *
 * @param file The file.
 * @returns The MIME type, or null when the file is not a supported video.
 * @remarks Some systems leave the type of .mov files empty; in that case the file extension decides.
 */
export function videoTypeOf(file: File): string | null {
  if (ACCEPTED_VIDEO_TYPES.includes(file.type)) {
    return file.type;
  }
  const extension = file.name.split(".").pop()?.toLowerCase() ?? "";
  return TYPE_BY_EXTENSION[extension] ?? null;
}

/**
 * @brief Tells whether a video is still queued or being processed, that is, has no result yet.
 *
 * @param video The video.
 * @returns True when its status is "pending" or "processing".
 */
export function isInProgress(video: Video): boolean {
  return video.status === "pending" || video.status === "processing";
}

/**
 * @brief Fetches the videos of all posts of a dive site (GET /api/sites/{id}/videos).
 *
 * @param siteId Id of the site.
 * @param signal Aborts the request.
 * @returns The videos.
 * @throws ApiError When the backend rejects the request.
 */
export async function fetchSiteVideos(
  siteId: number,
  signal?: AbortSignal,
): Promise<Video[]> {
  const body = await request<{ videos: Video[] }>(
    `/api/sites/${siteId}/videos`,
    { signal },
  );
  return body.videos;
}

/**
 * @brief Fetches one video (GET /api/videos/{id}); used to poll its processing state.
 *
 * @param videoId Id of the video.
 * @param signal Aborts the request.
 * @returns The video in its current state.
 * @throws ApiError When the backend rejects the request.
 */
export function fetchVideo(videoId: number, signal?: AbortSignal): Promise<Video> {
  return request(`/api/videos/${videoId}`, { signal });
}

/**
 * @brief Deletes a video (DELETE /api/videos/{id}).
 *
 * @param videoId Id of the video.
 * @returns The backend's `{ deleted }` answer.
 * @throws ApiError When the backend rejects the request.
 */
export function deleteVideo(videoId: number): Promise<{ deleted: boolean }> {
  return request(`/api/videos/${videoId}`, { method: "DELETE" });
}

/**
 * @brief PUTs a file to a URL and reports the upload progress.
 *
 * @param url Upload URL.
 * @param file The file to send.
 * @param contentType Value of the Content-Type header.
 * @param onProgress Called with the uploaded fraction (0 to 1) whenever the browser reports progress.
 * @returns A promise resolved when the server answers with a 2xx status.
 * @throws ApiError On a non-2xx answer (with that status) or a network error (status 0).
 * @remarks Uses XMLHttpRequest rather than fetch: fetch cannot report upload progress.
 */
function putWithProgress(
  url: string,
  file: File,
  contentType: string,
  onProgress: (fraction: number) => void,
): Promise<void> {
  return new Promise((resolve, reject) => {
    const xhr = new XMLHttpRequest();
    xhr.open("PUT", url);
    xhr.setRequestHeader("Content-Type", contentType);
    xhr.upload.onprogress = (event) => {
      if (event.lengthComputable) {
        onProgress(event.loaded / event.total);
      }
    };
    xhr.onload = () => {
      if (xhr.status >= 200 && xhr.status < 300) {
        resolve();
      } else {
        reject(new ApiError(`视频上传失败（HTTP ${xhr.status}）`, xhr.status));
      }
    };
    xhr.onerror = () => reject(new ApiError("视频上传失败，请检查网络", 0));
    xhr.send(file);
  });
}

/**
 * @brief Adds a video to an already published post.
 *
 * Steps: ask the backend for an upload URL, let the browser send the file straight to object storage, then
 * tell the backend the upload is complete. The returned video is in the "waiting for processing" state; the
 * backend produces the poster, the preview and the playback version in the background.
 *
 * @param file The video file.
 * @param postId Id of the post the video is attached to.
 * @param onProgress Called with the uploaded fraction (0 to 1) during the upload to object storage.
 * @returns The newly registered video.
 * @throws ApiError With status 400 when the file is not a supported video type, or when any of the three
 * requests fails.
 */
export async function uploadVideo(
  file: File,
  postId: number,
  onProgress: (fraction: number) => void,
): Promise<Video> {
  const contentType = videoTypeOf(file);
  if (!contentType) {
    throw new ApiError("只支持 MP4、MOV 和 WebM 视频", 400);
  }

  const { key, upload_url } = await request<{ key: string; upload_url: string }>(
    "/api/videos/presign",
    { method: "POST", body: { content_type: contentType } },
  );
  await putWithProgress(upload_url, file, contentType, onProgress);
  return request("/api/videos", {
    method: "POST",
    body: { post_id: postId, key },
  });
}
