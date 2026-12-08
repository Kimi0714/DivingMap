/**
 * @file video_test.cpp
 * @brief Unit tests for the optional video module: source video keys, ffprobe output, ffmpeg command lines and
 *        JSON serialization of videos.
 */
#include <algorithm>
#include <chrono>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "videos/video.h"

using namespace divingmap;
using namespace std::chrono_literals;

namespace {

/** @brief A well-formed object key of an uploaded source video that belongs to user 42. */
const std::string own_key = "videos/42/0123456789abcdef0123456789abcdef.mov";

/**
 * @brief Builds a normal piece of ffprobe output: a 10-second (10.5 s), 1920x1080 MP4.
 * @return JSON object with one audio and one video stream under "streams" and a "format" object carrying
 *         format_name, duration and size.
 */
Json::Value probe_output() {
    Json::Value video;
    video["codec_type"] = "video";
    video["width"] = 1920;
    video["height"] = 1080;

    Json::Value audio;
    audio["codec_type"] = "audio";

    Json::Value probe;
    probe["streams"].append(audio);
    probe["streams"].append(video);
    probe["format"]["format_name"] = "mov,mp4,m4a,3gp,3g2,mj2";
    probe["format"]["duration"] = "10.500000";
    probe["format"]["size"] = "1048576";
    return probe;
}

/**
 * @brief Tells whether a command line contains an argument as one complete element.
 * @param command Command line, one element per argument.
 * @param argument Argument to look for.
 * @return true if some element of @p command equals @p argument.
 */
bool contains(const std::vector<std::string>& command, std::string_view argument) {
    return std::ranges::find(command, argument) != command.end();
}

/**
 * @brief Returns the argument that follows a given option on a command line.
 * @param command Command line, one element per argument.
 * @param option Option to look for, e.g. "-vf".
 * @return The element right after the first occurrence of @p option, or an empty string if the option is absent
 *         or is the last element.
 */
std::string value_after(const std::vector<std::string>& command, std::string_view option) {
    const auto it = std::ranges::find(command, option);
    return it != command.end() && it + 1 != command.end() ? *(it + 1) : std::string{};
}

}  // namespace

TEST_CASE("只接受三种视频类型") {
    CHECK(video_type_from_mime("video/mp4") == video_type::mp4);
    CHECK(video_type_from_mime("video/quicktime") == video_type::quicktime);
    CHECK(video_type_from_mime("video/webm") == video_type::webm);
    CHECK(video_type_from_mime("video/x-msvideo") == std::nullopt);
    CHECK(video_type_from_mime("image/jpeg") == std::nullopt);
}

TEST_CASE("视频的对象键带着上传者的 id") {
    const std::string key = new_video_key(42, video_type::quicktime);

    CHECK(key.starts_with("videos/42/"));
    CHECK(key.ends_with(".mov"));
    CHECK(is_video_key_of(key, 42));
    CHECK(new_video_key(42, video_type::quicktime) != key);
}

TEST_CASE("只能引用自己上传的视频") {
    CHECK(is_video_key_of(own_key, 42));
    CHECK_FALSE(is_video_key_of(own_key, 43));
    // Photo keys, processed outputs and keys with path traversal are all rejected.
    CHECK_FALSE(is_video_key_of("photos/42/0123456789abcdef0123456789abcdef.jpg", 42));
    CHECK_FALSE(is_video_key_of("videos/42/0123456789abcdef0123456789abcdef/playback.mp4", 42));
    CHECK_FALSE(is_video_key_of("videos/42/../43/0123456789abcdef0123456789abcdef.mp4", 42));
    CHECK_FALSE(is_video_key_of("videos/42/0123456789ABCDEF0123456789abcdef.mp4", 42));
    CHECK_FALSE(is_video_key_of("videos/42/0123456789abcdef0123456789abcdef.exe", 42));
}

TEST_CASE("处理后的文件放在以原始文件名命名的目录里") {
    const derived_keys keys = derived_keys_of(own_key);

    CHECK(keys.poster == "videos/42/0123456789abcdef0123456789abcdef/poster.jpg");
    CHECK(keys.preview == "videos/42/0123456789abcdef0123456789abcdef/preview.mp4");
    CHECK(keys.playback == "videos/42/0123456789abcdef0123456789abcdef/playback.mp4");
}

TEST_CASE("状态和字符串互相转换") {
    for (const video_status status :
         {video_status::pending, video_status::processing, video_status::ready, video_status::failed}) {
        CHECK(video_status_from_string(to_string(status)) == status);
    }
    CHECK(video_status_from_string("done") == std::nullopt);
}

TEST_CASE("从 ffprobe 的输出里读出时长和尺寸") {
    const auto info = parse_probe_output(probe_output());

    REQUIRE(info.has_value());
    CHECK(info->duration == 10500ms);
    CHECK(info->width == 1920);
    CHECK(info->height == 1080);
}

TEST_CASE("竖着拍的视频宽高要对调") {
    Json::Value probe = probe_output();

    SECTION("新版 ffprobe 把旋转角度写在 side_data_list 里") {
        Json::Value side_data;
        side_data["rotation"] = -90;
        probe["streams"][1]["side_data_list"].append(side_data);
    }
    SECTION("旧版写在 tags.rotate 里") {
        probe["streams"][1]["tags"]["rotate"] = "90";
    }

    const auto info = parse_probe_output(probe);
    REQUIRE(info.has_value());
    CHECK(info->width == 1080);
    CHECK(info->height == 1920);
}

TEST_CASE("转 180 度的视频宽高不变") {
    Json::Value probe = probe_output();
    probe["streams"][1]["tags"]["rotate"] = "180";

    const auto info = parse_probe_output(probe);
    REQUIRE(info.has_value());
    CHECK(info->width == 1920);
    CHECK(info->height == 1080);
}

TEST_CASE("不符合要求的文件被拒绝") {
    Json::Value probe = probe_output();

    SECTION("不是视频容器") {
        probe["format"]["format_name"] = "hls";
    }
    SECTION("没有视频画面") {
        probe["streams"][1]["codec_type"] = "audio";
    }
    SECTION("唯一的画面是封面图") {
        probe["streams"][1]["disposition"]["attached_pic"] = 1;
    }
    SECTION("太长") {
        probe["format"]["duration"] = "301.0";
    }
    SECTION("太大") {
        probe["format"]["size"] = std::to_string(max_video_bytes + 1);
    }
    SECTION("读不出时长") {
        probe["format"].removeMember("duration");
    }
    SECTION("ffprobe 什么也没输出") {
        probe = Json::Value{};
    }

    const auto info = parse_probe_output(probe);
    REQUIRE_FALSE(info.has_value());
    CHECK_FALSE(info.error().empty());
}

TEST_CASE("刚好五分钟的视频可以通过") {
    Json::Value probe = probe_output();
    probe["format"]["duration"] = "300.0";
    probe["format"]["format_name"] = "matroska,webm";

    CHECK(parse_probe_output(probe).has_value());
}

TEST_CASE("读用户文件的命令只允许走 HTTP") {
    const std::string url = "http://localhost:9000/divingmap/videos/42/a.mov?X-Amz-Signature=abc";

    for (const auto& command : {probe_command("ffprobe", url), poster_command("ffmpeg", url, "/tmp/poster.jpg"),
                                playback_command("ffmpeg", url, "/tmp/playback.mp4")}) {
        CHECK(value_after(command, "-protocol_whitelist") == "http,https,tcp,tls");
        // The URL appears as one complete argument; it has not been split or rewritten.
        CHECK(contains(command, url));
    }
}

TEST_CASE("播放版本去掉元数据并把索引放在开头") {
    const auto command = playback_command("/opt/bin/ffmpeg", "http://storage/a.mov", "/tmp/out.mp4");

    CHECK(command.front() == "/opt/bin/ffmpeg");
    CHECK(command.back() == "/tmp/out.mp4");
    CHECK(contains(command, "-nostdin"));
    CHECK(value_after(command, "-map_metadata") == "-1");
    CHECK(value_after(command, "-movflags") == "+faststart");
    CHECK(value_after(command, "-c:v") == "libx264");
}

TEST_CASE("长视频的预览从全片均匀取样") {
    const auto command = preview_command("ffmpeg", "/tmp/playback.mp4", "/tmp/preview.mp4", 60s);
    const std::string filter = value_after(command, "-vf");

    // 60 seconds are divided into 5 parts: of every 12 seconds, 1 second is kept.
    CHECK(filter.find("select='lt(mod(t,12.000),1)'") != std::string::npos);
    CHECK(contains(command, "-an"));
    CHECK(value_after(command, "-t") == "5");
}

TEST_CASE("很短的视频整段当预览") {
    const auto command = preview_command("ffmpeg", "/tmp/playback.mp4", "/tmp/preview.mp4", 3s);

    CHECK(value_after(command, "-vf").find("select=") == std::string::npos);
}

TEST_CASE("处理完成前不给出地址") {
    post_video video{
        .id = 5,
        .post_id = 9,
        .status = video_status::processing,
        .poster_key = "videos/42/x/poster.jpg",
        .error = "上一次失败的原因",
    };
    const auto sign = [](std::string_view key) { return "https://cdn.test/" + std::string{key}; };

    SECTION("处理中") {
        const Json::Value json = to_json(video, sign);

        CHECK(json["id"].asInt64() == 5);
        CHECK(json["post_id"].asInt64() == 9);
        CHECK(json["status"] == "processing");
        CHECK(json["poster_url"].isNull());
        CHECK(json["playback_url"].isNull());
        // An error left over between retries is not shown.
        CHECK(json["error"].isNull());
    }
    SECTION("完成") {
        video.status = video_status::ready;
        video.duration_ms = 10500;
        video.width = 1280;
        video.height = 720;
        video.preview_key = "videos/42/x/preview.mp4";
        video.playback_key = "videos/42/x/playback.mp4";
        video.error.reset();

        const Json::Value json = to_json(video, sign);

        CHECK(json["status"] == "ready");
        CHECK(json["duration_ms"].asInt() == 10500);
        CHECK(json["poster_url"] == "https://cdn.test/videos/42/x/poster.jpg");
        CHECK(json["preview_url"] == "https://cdn.test/videos/42/x/preview.mp4");
        CHECK(json["playback_url"] == "https://cdn.test/videos/42/x/playback.mp4");
    }
    SECTION("失败") {
        video.status = video_status::failed;

        const Json::Value json = to_json(video, sign);

        CHECK(json["error"] == "上一次失败的原因");
        CHECK(json["poster_url"].isNull());
    }
}
