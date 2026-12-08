/**
 * @file feature_flags.h
 * @brief Compile-time optional features.
 *
 * The switches live in SConstruct (for example `scons video=1`), which passes the corresponding macro
 * to the compiler. Code should prefer the constants below over writing `#ifdef` directly, so that the
 * compiler checks the code of both configurations.
 */
#ifndef DIVINGMAP_FEATURE_FLAGS_H
#define DIVINGMAP_FEATURE_FLAGS_H

namespace divingmap {

/**
 * @brief Whether the video module (src/videos/) is compiled in.
 *
 * The video module handles video uploads and uses ffmpeg to produce the cover image, the preview and
 * the playback version. The value is `true` when DIVINGMAP_ENABLE_VIDEO is defined.
 */
#ifdef DIVINGMAP_ENABLE_VIDEO
inline constexpr bool video_enabled = true;
#else
inline constexpr bool video_enabled = false;
#endif

}  // namespace divingmap

#endif  // DIVINGMAP_FEATURE_FLAGS_H
