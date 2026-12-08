/**
 * @file video.h
 * @brief Pure, side-effect-free part of the video module: types, object-key formats, ffprobe parsing and
 *        ffmpeg command lines.
 *
 * Everything in this header stays away from the database and never starts a process: it holds the types, the
 * format of the object keys, the parsing of ffprobe output and the assembly of ffmpeg command lines. All of
 * it is pure functions, so the unit tests exercise them directly.
 */
#ifndef DIVINGMAP_VIDEOS_VIDEO_H
#define DIVINGMAP_VIDEOS_VIDEO_H

#include <chrono>
#include <concepts>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <json/json.h>
#include <tl/expected.hpp>

namespace divingmap {

/// @name Limits
/// @{

/** @brief Longest video accepted for processing (5 minutes). */
inline constexpr std::chrono::seconds max_video_duration = std::chrono::minutes{5};

/** @brief Largest source file accepted for processing, in bytes (500 MiB). */
inline constexpr std::int64_t max_video_bytes = 500LL * 1024 * 1024;

/** @brief Maximum number of videos that can be attached to one post. */
inline constexpr std::int64_t max_videos_per_post = 1;

/** @brief How many times processing of one video is attempted before it is marked as failed. */
inline constexpr int max_video_attempts = 3;

/// @}

/// @name Upload
/// @{

/**
 * @brief Video types accepted for upload.
 *
 * iPhones record `.mov` files (`video/quicktime`).
 *
 * - `mp4`: `video/mp4`, stored with the extension `mp4`.
 * - `quicktime`: `video/quicktime`, stored with the extension `mov`.
 * - `webm`: `video/webm`, stored with the extension `webm`.
 */
enum class video_type { mp4, quicktime, webm };

/**
 * @brief Maps a MIME type such as `"video/mp4"` to a video_type.
 *
 * @param mime MIME type sent by the client; compared exactly (case-sensitive, no parameters).
 * @return The matching video_type, or `std::nullopt` when the type is not supported.
 */
std::optional<video_type> video_type_from_mime(std::string_view mime);

/**
 * @brief Generates the object key for one upload of a user.
 *
 * The key has the form `videos/<user id>/<32 random hex digits>.<extension>`.
 *
 * @param user_id Id of the uploading user.
 * @param type    Video type; selects the file extension.
 * @return A new, random object key.
 */
std::string new_video_key(std::int64_t user_id, video_type type);

/**
 * @brief Checks whether an object key has the format new_video_key() produces for the given user.
 *
 * Used when a video is registered, so that a user can only refer to files they uploaded themselves.
 *
 * @param key     Object key supplied by the client.
 * @param user_id Id of the user the key must belong to.
 * @return `true` when the key is `videos/<user_id>/` followed by 32 lower-case hex digits, a dot and one of
 *         the known extensions; `false` otherwise.
 */
bool is_video_key_of(std::string_view key, std::int64_t user_id);

/**
 * @brief Where the three files produced by processing are stored.
 *
 * For the source file `videos/7/<name>.mov` these are `videos/7/<name>/poster.jpg`, `preview.mp4` and
 * `playback.mp4` in the same directory.
 */
struct derived_keys {
    std::string poster;    ///< Object key of the poster image (JPEG).
    std::string preview;   ///< Object key of the short silent preview (MP4).
    std::string playback;  ///< Object key of the playback version (MP4).

    /** @brief Member-wise equality. */
    friend bool operator==(const derived_keys&, const derived_keys&) = default;
};

/**
 * @brief Computes the keys of the derived files from the key of the source file.
 *
 * @param source_key Object key of the uploaded source file.
 * @return The keys of the poster, preview and playback files; they live in a "directory" named after the
 *         source key without its extension.
 */
derived_keys derived_keys_of(std::string_view source_key);

/// @}

/// @name Status
/// @{

/**
 * @brief Processing state of a video, as stored in the `status` column.
 *
 * - `pending`: registered and waiting to be processed.
 * - `processing`: claimed by the worker; processing is under way.
 * - `ready`: processed successfully; the derived files exist.
 * - `failed`: processing failed and will not be retried.
 */
enum class video_status { pending, processing, ready, failed };

/**
 * @brief Returns the textual form of a status, as stored in the database and sent to clients.
 *
 * @param status Status to convert.
 * @return `"pending"`, `"processing"`, `"ready"` or `"failed"`; an empty string for a value outside the
 *         enumeration.
 */
std::string_view to_string(video_status status) noexcept;

/**
 * @brief Parses the textual form of a status.
 *
 * @param text Text as produced by to_string(video_status).
 * @return The matching status, or `std::nullopt` when the text is not one of the four known names.
 */
std::optional<video_status> video_status_from_string(std::string_view text) noexcept;

/**
 * @brief One row of the `videos` table.
 *
 * The members from `duration_ms` onwards only have a value once processing has finished (or failed).
 *
 * @note The optional members carry an explicit `{}` initializer so that, when a designated initializer fills
 *       in only the first few members, GCC's `-Wmissing-field-initializers` does not treat the omitted
 *       members as an oversight.
 */
struct post_video {
    std::int64_t id{};                            ///< Primary key of the video.
    std::int64_t post_id{};                       ///< Post the video belongs to.
    video_status status = video_status::pending;  ///< Current processing state.
    std::optional<int> duration_ms{};           ///< Duration in milliseconds.
    std::optional<int> width{};                 ///< Display width in pixels.
    std::optional<int> height{};                ///< Display height in pixels.
    std::optional<std::string> poster_key{};    ///< Object key of the poster image.
    std::optional<std::string> preview_key{};   ///< Object key of the preview clip.
    std::optional<std::string> playback_key{};  ///< Object key of the playback version.
    std::optional<std::string> error{};         ///< Reason of the most recent failure.
};

/**
 * @brief A callable that turns an object key into an accessible URL, the same approach as for photos.
 *
 * @tparam F Callable type; it must be invocable with a `std::string_view` (the object key) and return
 *           something convertible to `std::string` (the URL).
 */
template <typename F>
concept video_url_signer = std::invocable<F, std::string_view> &&
                           std::convertible_to<std::invoke_result_t<F, std::string_view>, std::string>;

namespace detail {
/**
 * @brief Serializes the part of a video that does not include the three URLs.
 *
 * @param video Video to serialize.
 * @return A JSON object with `id`, `post_id`, `status`, `duration_ms`, `width`, `height` and `error`. Values
 *         that are not set are `null`; `error` is only given when the status is `failed`.
 */
Json::Value video_to_json_without_urls(const post_video& video);
}  // namespace detail

/**
 * @brief Serializes a video for the client.
 *
 * The three URLs (`poster_url`, `preview_url`, `playback_url`) only appear once processing has completed; in
 * every other state they are `null`. The client never receives the object keys and does not need to know
 * them.
 *
 * @tparam F       Type of the URL signer; see video_url_signer.
 * @param video    Video to serialize.
 * @param sign_url Callable that turns an object key into a URL; only called when the status is `ready`.
 * @return The JSON object of detail::video_to_json_without_urls() with the three URL members added.
 */
template <video_url_signer F>
Json::Value to_json(const post_video& video, const F& sign_url) {
    Json::Value json = detail::video_to_json_without_urls(video);

    const bool ready = video.status == video_status::ready;
    const auto url = [&](const std::optional<std::string>& key) {
        return ready && key ? Json::Value{std::string{sign_url(std::string_view{*key})}} : Json::Value{};
    };
    json["poster_url"] = url(video.poster_key);
    json["preview_url"] = url(video.preview_key);
    json["playback_url"] = url(video.playback_key);
    return json;
}

/// @}

/// @name ffprobe
/// @{

/**
 * @brief Information read from the output of ffprobe.
 *
 * `width` and `height` are the display size of the picture: a video shot with a phone held upright is stored
 * as a landscape picture plus a rotation angle, and that rotation has already been applied here.
 */
struct video_info {
    std::chrono::milliseconds duration{};  ///< Duration of the video.
    int width{};                           ///< Display width in pixels, after rotation.
    int height{};                          ///< Display height in pixels, after rotation.

    /** @brief Member-wise equality. */
    friend bool operator==(const video_info&, const video_info&) = default;
};

/**
 * @brief Parses the output of `ffprobe -print_format json -show_format -show_streams` and checks it against
 *        the limits.
 *
 * @param probe Parsed JSON output of ffprobe.
 * @return The video's duration and display size on success. On failure, the reason as a message meant to be
 *         shown to the user: unsupported container format, no video stream, unreadable size or duration, or
 *         a video that exceeds max_video_duration or max_video_bytes.
 * @note Failures of this kind are permanent: retrying gives the same result.
 */
tl::expected<video_info, std::string> parse_probe_output(const Json::Value& probe);

/// @}

/// @name Command lines
/// All of these return an argument array whose first element is the program name. The array is handed
/// directly to posix_spawn without going through a shell, so no character in a URL or path can be
/// interpreted as a command.
/// @{

/**
 * @brief Builds the ffprobe command that describes a source file as JSON.
 *
 * @param ffprobe    Name or path of the ffprobe program.
 * @param source_url HTTP(S) URL of the source file.
 * @return The argument array; its output is the input of parse_probe_output().
 */
std::vector<std::string> probe_command(std::string_view ffprobe, std::string_view source_url);

/**
 * @brief Builds the ffmpeg command for the poster image: it picks one representative frame.
 *
 * @param ffmpeg      Name or path of the ffmpeg program.
 * @param source_url  HTTP(S) URL of the source file.
 * @param output_path Local path of the JPEG file to write.
 * @return The argument array.
 */
std::vector<std::string> poster_command(std::string_view ffmpeg, std::string_view source_url,
                                        std::string_view output_path);

/**
 * @brief Builds the ffmpeg command for the playback version.
 *
 * The result is H.264 + AAC, at most 1280 pixels on the long side, with the index at the start of the file
 * so that it can be played while downloading and supports seeking.
 *
 * @param ffmpeg      Name or path of the ffmpeg program.
 * @param source_url  HTTP(S) URL of the source file.
 * @param output_path Local path of the MP4 file to write.
 * @return The argument array.
 */
std::vector<std::string> playback_command(std::string_view ffmpeg, std::string_view source_url,
                                          std::string_view output_path);

/**
 * @brief Builds the ffmpeg command for the preview clip.
 *
 * The preview takes several evenly spaced segments of one second each from the playback version and joins
 * them; it has no sound.
 *
 * @param ffmpeg        Name or path of the ffmpeg program.
 * @param playback_path Local path of the playback version produced by playback_command().
 * @param output_path   Local path of the MP4 file to write.
 * @param duration      Duration of the video; decides where the segments are taken from.
 * @return The argument array.
 */
std::vector<std::string> preview_command(std::string_view ffmpeg, std::string_view playback_path,
                                         std::string_view output_path, std::chrono::milliseconds duration);

/// @}

}  // namespace divingmap

#endif  // DIVINGMAP_VIDEOS_VIDEO_H
