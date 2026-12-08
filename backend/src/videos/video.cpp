/**
 * @file video.cpp
 * @brief Implementation of the pure helpers of the video module: object keys, status names, JSON
 *        serialization, ffprobe parsing and ffmpeg command lines.
 */
#include "videos/video.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <ranges>

#include <fmt/format.h>

#include "auth/password.h"

namespace divingmap {

namespace {

/** @brief Number of hex digits in the random file name of an object key. */
constexpr std::size_t random_name_length = 32;

/** @brief Every video_type, used to enumerate the known file extensions. */
constexpr std::array all_video_types{video_type::mp4, video_type::quicktime, video_type::webm};

/**
 * @brief Returns the file extension used in object keys for a video type.
 *
 * @param type Video type.
 * @return The extension without the dot (`"mp4"`, `"mov"` or `"webm"`); an empty string for a value outside
 *         the enumeration.
 */
constexpr std::string_view extension_of(video_type type) {
    switch (type) {
        case video_type::mp4:
            return "mp4";
        case video_type::quicktime:
            return "mov";
        case video_type::webm:
            return "webm";
    }
    return "";
}

/**
 * @brief Container format names that are accepted.
 *
 * ffprobe writes the several names of one container family together, for example `"mov,mp4,m4a,3gp,3g2,mj2"`
 * and `"matroska,webm"`. Only these few are accepted: other formats (playlists, image sequences and so on)
 * could make ffmpeg read things we never intended it to read.
 */
constexpr std::array<std::string_view, 4> accepted_formats{"mov", "mp4", "webm", "matroska"};

/// @name Output sizes and preview sampling
/// The upper bound of the long side of the playback version, and the size and sampling of the preview.
/// @{

/** @brief Maximum width and height of the playback version, in pixels. */
constexpr int playback_max_side = 1280;
/** @brief Width of the preview of a landscape video, in pixels. */
constexpr int preview_long_side = 480;
/** @brief Width of the preview of a portrait or square video, in pixels. */
constexpr int preview_short_side = 270;
/** @brief Frame rate of the preview. */
constexpr int preview_fps = 24;
/** @brief Number of segments the preview is assembled from. */
constexpr int preview_segments = 5;
/** @brief Length of each preview segment, in seconds. */
constexpr int preview_segment_seconds = 1;

/// @}

/**
 * @brief Reads a number from a JSON value.
 *
 * ffprobe writes many numbers as strings (`"12.345"`) and some directly as numbers; both forms are accepted.
 *
 * @param value JSON value to read.
 * @return The number, or `std::nullopt` when the value is neither a number nor a string that consists
 *         entirely of one finite number.
 */
std::optional<double> number_of(const Json::Value& value) {
    if (value.isNumeric()) {
        return value.asDouble();
    }
    if (!value.isString()) {
        return std::nullopt;
    }
    const std::string text = value.asString();
    char* end = nullptr;
    const double number = std::strtod(text.c_str(), &end);
    if (text.empty() || end != text.c_str() + text.size() || !std::isfinite(number)) {
        return std::nullopt;
    }
    return number;
}

/**
 * @brief Checks whether ffprobe's `format_name` names an accepted container.
 *
 * @param format_names Comma-separated list of format names as reported by ffprobe.
 * @return `true` when at least one of the names is in accepted_formats.
 */
bool is_accepted_format(std::string_view format_names) {
    for (const auto part : format_names | std::views::split(',')) {
        const std::string_view name{part.begin(), part.end()};
        if (std::ranges::find(accepted_formats, name) != accepted_formats.end()) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Returns by how many degrees the picture must be rotated clockwise to be upright.
 *
 * Newer versions of ffprobe report this in `side_data_list`, older ones in `tags.rotate`.
 *
 * @param stream One element of the `streams` array of the ffprobe output.
 * @return The rotation in degrees, rounded to an integer; 0 when the stream carries no rotation.
 */
int rotation_of(const Json::Value& stream) {
    for (const Json::Value& side_data : stream["side_data_list"]) {
        if (const auto rotation = number_of(side_data["rotation"])) {
            return static_cast<int>(std::lround(*rotation));
        }
    }
    if (const auto rotation = number_of(stream["tags"]["rotate"])) {
        return static_cast<int>(std::lround(*rotation));
    }
    return 0;
}

/**
 * @brief Returns the part that is the same at the start of every ffmpeg command.
 *
 * ffmpeg is told not to read standard input (otherwise it would compete with the server for the terminal),
 * to overwrite existing files and to print errors only.
 *
 * @param ffmpeg Name or path of the ffmpeg program.
 * @return The beginning of an argument array, starting with the program name.
 */
std::vector<std::string> ffmpeg_prefix(std::string_view ffmpeg) {
    return {std::string{ffmpeg}, "-nostdin", "-hide_banner", "-y", "-v", "error"};
}

/**
 * @brief Appends the input arguments for a file uploaded by a user.
 *
 * Only HTTP(S) is allowed when reading a user's file. Without this restriction a carefully crafted file
 * could make ffmpeg read local files of the server.
 *
 * @param command    Argument array to append to.
 * @param source_url HTTP(S) URL of the source file.
 */
void append_remote_input(std::vector<std::string>& command, std::string_view source_url) {
    command.insert(command.end(), {"-protocol_whitelist", "http,https,tcp,tls", "-i", std::string{source_url}});
}

}  // namespace

/**
 * @brief Maps a MIME type to a video_type.
 *
 * @param mime MIME type sent by the client; compared exactly.
 * @return The matching video_type, or `std::nullopt` when the type is not supported.
 */
std::optional<video_type> video_type_from_mime(std::string_view mime) {
    if (mime == "video/mp4") {
        return video_type::mp4;
    }
    if (mime == "video/quicktime") {
        return video_type::quicktime;
    }
    if (mime == "video/webm") {
        return video_type::webm;
    }
    return std::nullopt;
}

/**
 * @brief Generates the object key `videos/<user id>/<32 random hex digits>.<extension>` for one upload.
 *
 * @param user_id Id of the uploading user.
 * @param type    Video type; selects the file extension.
 * @return A new, random object key.
 */
std::string new_video_key(std::int64_t user_id, video_type type) {
    return fmt::format("videos/{}/{}.{}", user_id, random_hex(random_name_length / 2), extension_of(type));
}

/**
 * @brief Checks whether an object key has the format new_video_key() produces for the given user.
 *
 * @param key     Object key supplied by the client.
 * @param user_id Id of the user the key must belong to.
 * @return `true` when the key starts with `videos/<user_id>/`, the first dot after that prefix follows
 *         exactly 32 characters that are all lower-case hex digits, and the rest is a known extension.
 */
bool is_video_key_of(std::string_view key, std::int64_t user_id) {
    const std::string prefix = fmt::format("videos/{}/", user_id);
    if (!key.starts_with(prefix)) {
        return false;
    }
    key.remove_prefix(prefix.size());

    const auto dot = key.find('.');
    if (dot != random_name_length) {
        return false;
    }
    const std::string_view name = key.substr(0, dot);
    const std::string_view extension = key.substr(dot + 1);

    const bool name_is_hex = std::ranges::all_of(
        name, [](unsigned char c) { return std::isdigit(c) != 0 || (c >= 'a' && c <= 'f'); });
    const bool known_extension =
        std::ranges::any_of(all_video_types, [&](video_type type) { return extension == extension_of(type); });
    return name_is_hex && known_extension;
}

/**
 * @brief Computes the keys of the derived files from the key of the source file.
 *
 * @param source_key Object key of the uploaded source file.
 * @return The keys `<directory>/poster.jpg`, `<directory>/preview.mp4` and `<directory>/playback.mp4`, where
 *         the directory is the source key up to its last dot (the whole key if it has no dot).
 */
derived_keys derived_keys_of(std::string_view source_key) {
    // Drop the extension and use what remains as the directory.
    const std::string_view directory = source_key.substr(0, source_key.rfind('.'));
    return derived_keys{
        .poster = fmt::format("{}/poster.jpg", directory),
        .preview = fmt::format("{}/preview.mp4", directory),
        .playback = fmt::format("{}/playback.mp4", directory),
    };
}

/**
 * @brief Returns the textual form of a status.
 *
 * @param status Status to convert.
 * @return `"pending"`, `"processing"`, `"ready"` or `"failed"`; an empty string for a value outside the
 *         enumeration.
 */
std::string_view to_string(video_status status) noexcept {
    switch (status) {
        case video_status::pending:
            return "pending";
        case video_status::processing:
            return "processing";
        case video_status::ready:
            return "ready";
        case video_status::failed:
            return "failed";
    }
    return "";
}

/**
 * @brief Parses the textual form of a status.
 *
 * @param text Text as produced by to_string(video_status).
 * @return The matching status, or `std::nullopt` when the text is not one of the four known names.
 */
std::optional<video_status> video_status_from_string(std::string_view text) noexcept {
    for (const video_status status :
         {video_status::pending, video_status::processing, video_status::ready, video_status::failed}) {
        if (text == to_string(status)) {
            return status;
        }
    }
    return std::nullopt;
}

namespace detail {

/**
 * @brief Serializes the part of a video that does not include the three URLs.
 *
 * @param video Video to serialize.
 * @return A JSON object with `id`, `post_id`, `status`, `duration_ms`, `width`, `height` and `error`; values
 *         that are not set are `null`.
 */
Json::Value video_to_json_without_urls(const post_video& video) {
    const auto optional_int = [](const std::optional<int>& value) {
        return value ? Json::Value{*value} : Json::Value{};
    };

    Json::Value json;
    json["id"] = static_cast<Json::Int64>(video.id);
    json["post_id"] = static_cast<Json::Int64>(video.post_id);
    json["status"] = std::string{to_string(video.status)};
    json["duration_ms"] = optional_int(video.duration_ms);
    json["width"] = optional_int(video.width);
    json["height"] = optional_int(video.height);
    // The failure reason is only given when the video has failed; the error left over from an earlier
    // attempt, between retries, need not be shown to the user.
    json["error"] = video.status == video_status::failed && video.error ? Json::Value{*video.error} : Json::Value{};
    return json;
}

}  // namespace detail

/**
 * @brief Parses the JSON output of ffprobe and checks it against the limits.
 *
 * @param probe Parsed output of `ffprobe -print_format json -show_format -show_streams`.
 * @return The duration and the display size (rotation applied) on success. On failure, a message for the
 *         user: the container format is not accepted, there is no video stream, the size or duration cannot
 *         be read, or the video exceeds max_video_duration or max_video_bytes.
 * @note The file size is only checked when ffprobe reports one.
 */
tl::expected<video_info, std::string> parse_probe_output(const Json::Value& probe) {
    const Json::Value& format = probe["format"];
    if (!format["format_name"].isString() || !is_accepted_format(format["format_name"].asString())) {
        return tl::unexpected("不支持这种视频格式，请上传 MP4、MOV 或 WebM");
    }

    // A cover image (for example the album art in a music file) also counts as a video stream in ffprobe
    // and has to be skipped.
    const Json::Value* video_stream = nullptr;
    for (const Json::Value& stream : probe["streams"]) {
        if (stream["codec_type"] == "video" && stream["disposition"]["attached_pic"].asInt() == 0) {
            video_stream = &stream;
            break;
        }
    }
    if (video_stream == nullptr) {
        return tl::unexpected("文件里没有视频画面");
    }

    const int width = (*video_stream)["width"].asInt();
    const int height = (*video_stream)["height"].asInt();
    if (width <= 0 || height <= 0) {
        return tl::unexpected("读不出视频的画面尺寸");
    }

    const auto seconds = number_of(format["duration"]);
    if (!seconds || *seconds <= 0) {
        return tl::unexpected("读不出视频的时长");
    }
    if (*seconds > static_cast<double>(max_video_duration.count())) {
        return tl::unexpected(fmt::format("视频太长了，最长 {} 分钟",
                                          std::chrono::duration_cast<std::chrono::minutes>(max_video_duration).count()));
    }

    if (const auto bytes = number_of(format["size"]); bytes && *bytes > static_cast<double>(max_video_bytes)) {
        return tl::unexpected(fmt::format("视频文件太大了，最大 {} MB", max_video_bytes / (std::int64_t{1024} * 1024)));
    }

    const bool sideways = std::abs(rotation_of(*video_stream)) % 180 == 90;
    return video_info{
        .duration = std::chrono::milliseconds{std::llround(*seconds * 1000.0)},
        .width = sideways ? height : width,
        .height = sideways ? width : height,
    };
}

/**
 * @brief Builds the ffprobe command that prints the format and streams of a source file as JSON.
 *
 * The input is restricted to HTTP(S), as in append_remote_input().
 *
 * @param ffprobe    Name or path of the ffprobe program.
 * @param source_url HTTP(S) URL of the source file.
 * @return The argument array.
 */
std::vector<std::string> probe_command(std::string_view ffprobe, std::string_view source_url) {
    return {
        std::string{ffprobe}, "-v", "error", "-protocol_whitelist", "http,https,tcp,tls",
        "-print_format", "json", "-show_format", "-show_streams", std::string{source_url},
    };
}

/**
 * @brief Builds the ffmpeg command that writes one representative frame as a JPEG, at most 640 pixels wide.
 *
 * @param ffmpeg      Name or path of the ffmpeg program.
 * @param source_url  HTTP(S) URL of the source file.
 * @param output_path Local path of the JPEG file to write.
 * @return The argument array.
 */
std::vector<std::string> poster_command(std::string_view ffmpeg, std::string_view source_url,
                                        std::string_view output_path) {
    std::vector<std::string> command = ffmpeg_prefix(ffmpeg);
    append_remote_input(command, source_url);
    command.insert(command.end(), {
        // The thumbnail filter picks the most representative frame among the first batch of frames. That is
        // better than always taking the first frame, which is often black.
        "-vf", "thumbnail,scale=w='min(640,iw)':h=-2",
        "-frames:v", "1",
        "-update", "1",
        "-q:v", "3",
        std::string{output_path},
    });
    return command;
}

/**
 * @brief Builds the ffmpeg command that transcodes the source file into the playback version.
 *
 * The output is H.264 (8-bit 4:2:0) with stereo AAC audio, scaled down to at most playback_max_side pixels
 * per side, without metadata and with the index at the start of the file.
 *
 * @param ffmpeg      Name or path of the ffmpeg program.
 * @param source_url  HTTP(S) URL of the source file.
 * @param output_path Local path of the MP4 file to write.
 * @return The argument array.
 */
std::vector<std::string> playback_command(std::string_view ffmpeg, std::string_view source_url,
                                          std::string_view output_path) {
    std::vector<std::string> command = ffmpeg_prefix(ffmpeg);
    append_remote_input(command, source_url);
    command.insert(command.end(), {
        // Take only the first video stream and the first audio stream (having no audio is fine); subtitle
        // and data tracks are dropped.
        "-map", "0:v:0", "-map", "0:a:0?", "-sn", "-dn",
        // Strip the metadata: videos shot with a phone carry the latitude and longitude of the location.
        "-map_metadata", "-1",
        // Scale down only when a side exceeds the limit, keeping the aspect ratio; H.264 requires both the
        // width and the height to be even.
        "-vf", fmt::format("scale=w='min({0},iw)':h='min({0},ih)':force_original_aspect_ratio=decrease:"
                           "force_divisible_by=2", playback_max_side),
        "-c:v", "libx264", "-preset", "veryfast", "-crf", "26",
        // Browsers can generally hardware-decode only 8-bit 4:2:0.
        "-pix_fmt", "yuv420p",
        "-c:a", "aac", "-b:a", "96k", "-ac", "2",
        // Move the index to the start of the file so that a browser can start playing before the download
        // has finished.
        "-movflags", "+faststart",
        // The duration was already checked when probing; this is one more safety net.
        "-t", std::to_string(max_video_duration.count() + 1),
        std::string{output_path},
    });
    return command;
}

/**
 * @brief Builds the ffmpeg command that cuts the silent preview clip out of the playback version.
 *
 * For a video longer than the preview, the video is divided into preview_segments equal parts and the first
 * preview_segment_seconds of each part are kept; a shorter video is used whole. The output is H.264 at
 * preview_fps frames per second, without audio.
 *
 * @param ffmpeg        Name or path of the ffmpeg program.
 * @param playback_path Local path of the playback version.
 * @param output_path   Local path of the MP4 file to write.
 * @param duration      Duration of the video.
 * @return The argument array.
 */
std::vector<std::string> preview_command(std::string_view ffmpeg, std::string_view playback_path,
                                         std::string_view output_path, std::chrono::milliseconds duration) {
    constexpr int preview_seconds = preview_segments * preview_segment_seconds;
    const double seconds = static_cast<double>(duration.count()) / 1000.0;

    std::string filter = fmt::format("fps={}", preview_fps);
    if (seconds > preview_seconds) {
        // Divide the whole video into equal parts and keep only the first second of each part; setpts then
        // joins the kept frames end to end.
        filter += fmt::format(",select='lt(mod(t,{:.3f}),{})',setpts=N/{}/TB", seconds / preview_segments,
                              preview_segment_seconds, preview_fps);
    }
    // A landscape video becomes 480 wide and a portrait video 270 wide, which gives about the same size.
    filter += fmt::format(",scale=w='if(gt(iw,ih),{},{})':h=-2", preview_long_side, preview_short_side);

    std::vector<std::string> command = ffmpeg_prefix(ffmpeg);
    command.insert(command.end(), {
        "-i", std::string{playback_path},
        "-vf", filter,
        "-an",
        "-c:v", "libx264", "-preset", "veryfast", "-crf", "30", "-pix_fmt", "yuv420p",
        "-movflags", "+faststart",
        "-t", std::to_string(preview_seconds),
        std::string{output_path},
    });
    return command;
}

}  // namespace divingmap
