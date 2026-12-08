/**
 * @file VideoPicker.tsx
 * @brief Control in the post form for picking one video file, with early checks of type, size and duration.
 *
 * This module is the default export of a lazily loaded chunk; see the note at the top of ./api.ts.
 */

import { type ChangeEvent, useState } from "react";

import {
  ACCEPTED_VIDEO_TYPES,
  MAX_VIDEO_BYTES,
  MAX_VIDEO_SECONDS,
  videoTypeOf,
} from "./api";

/**
 * @brief Props of VideoPicker.
 */
type Props = {
  /** The currently picked video, or null. */
  file: File | null;
  /** Called with a newly picked file that passed the checks, or with null when the file is removed. */
  onChange: (file: File | null) => void;
  /** Disables the remove link and the file input. */
  disabled: boolean;
};

/**
 * @brief Formats a file size.
 *
 * @param bytes Size in bytes.
 * @returns Megabytes with one decimal from 1 MB upwards, otherwise whole kilobytes (at least 1).
 */
function formatSize(bytes: number): string {
  return bytes >= 1024 * 1024
    ? `${(bytes / 1024 / 1024).toFixed(1)} MB`
    : `${Math.max(1, Math.round(bytes / 1024))} KB`;
}

/**
 * @brief Reads the duration of a video in seconds.
 *
 * @param file The video file.
 * @returns The duration, or null when the browser cannot decode this encoding (some .mov files, for example);
 * the decision is then left to the backend.
 */
function readDuration(file: File): Promise<number | null> {
  return new Promise((resolve) => {
    const url = URL.createObjectURL(file);
    const probe = document.createElement("video");
    const finish = (seconds: number | null) => {
      URL.revokeObjectURL(url);
      resolve(seconds);
    };
    probe.preload = "metadata";
    probe.onloadedmetadata = () =>
      finish(Number.isFinite(probe.duration) ? probe.duration : null);
    probe.onerror = () => finish(null);
    probe.src = url;
  });
}

/**
 * @brief Picks one video while writing a post. It only handles picking and checking; the upload happens after
 * the post has been published.
 *
 * @param props.file The currently picked video, or null.
 * @param props.onChange Called with a newly picked file that passed the checks, or with null when the file is
 * removed.
 * @param props.disabled Disables the remove link and the file input.
 * @returns The picked file's name and size with a remove link, or an add button; below it the error message
 * of a rejected pick.
 */
export default function VideoPicker({ file, onChange, disabled }: Props) {
  const [error, setError] = useState<string | null>(null);

  async function handlePick(event: ChangeEvent<HTMLInputElement>) {
    const picked = event.target.files?.[0];
    // Clear the input so that picking the same file again still fires a change event.
    event.target.value = "";
    if (!picked) {
      return;
    }

    if (!videoTypeOf(picked)) {
      setError("只支持 MP4、MOV 和 WebM 视频");
      return;
    }
    if (picked.size > MAX_VIDEO_BYTES) {
      setError(`视频不能超过 ${MAX_VIDEO_BYTES / 1024 / 1024} MB`);
      return;
    }
    const seconds = await readDuration(picked);
    if (seconds !== null && seconds > MAX_VIDEO_SECONDS) {
      setError(`视频不能超过 ${MAX_VIDEO_SECONDS / 60} 分钟`);
      return;
    }
    setError(null);
    onChange(picked);
  }

  return (
    <div className="video-picker">
      {file ? (
        <div className="video-picked">
          <span className="video-picked-name">🎬 {file.name}</span>
          <span className="video-picked-size">{formatSize(file.size)}</span>
          <button
            type="button"
            className="link"
            disabled={disabled}
            onClick={() => onChange(null)}
          >
            移除
          </button>
        </div>
      ) : (
        <label className="video-add">
          ＋ 视频
          <input
            type="file"
            // Some systems do not recognise the type of .mov files, so the extensions are listed too.
            accept={[...ACCEPTED_VIDEO_TYPES, ".mp4", ".mov", ".webm"].join(",")}
            hidden
            disabled={disabled}
            onChange={handlePick}
          />
        </label>
      )}
      {error && <p className="form-error">{error}</p>}
    </div>
  );
}
