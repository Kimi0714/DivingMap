/**
 * @file video_worker.cpp
 * @brief Implementation of the background video worker: the processing pipeline and the worker thread.
 */
#include "videos/video_worker.h"

#include <cctype>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#include <drogon/HttpClient.h>
#include <drogon/drogon.h>
#include <fmt/format.h>
#include <tl/expected.hpp>

#include "auth/password.h"
#include "storage/object_storage.h"
#include "videos/process.h"
#include "videos/video.h"

namespace divingmap {

namespace {

/**
 * @brief How long to wait before looking again when the queue is empty.
 *
 * The thread is woken directly when a new video is registered, so this interval is only a fallback (for
 * example, for waiting to reclaim a stuck job).
 */
constexpr std::chrono::seconds idle_poll_interval{10};

/** @brief How long to wait before retrying when the database is temporarily unreachable. */
constexpr std::chrono::seconds error_backoff{5};

/// @name Step timeouts
/// Upper time limits of the individual steps. On a timeout ffmpeg is killed, so that one bad file cannot
/// block the queue.
/// @{

/** @brief Time limit of the ffprobe run. */
constexpr std::chrono::seconds probe_timeout{60};
/** @brief Time limit of generating the poster image. */
constexpr std::chrono::seconds poster_timeout = std::chrono::minutes{2};
/** @brief Time limit of transcoding the playback version. */
constexpr std::chrono::seconds playback_timeout = std::chrono::minutes{30};
/** @brief Time limit of generating the preview clip. */
constexpr std::chrono::seconds preview_timeout = std::chrono::minutes{5};
/** @brief Time limit, in seconds, of uploading one derived file. */
constexpr double upload_timeout_seconds = 600.0;

/// @}

/**
 * @brief How long a video may stay in "processing" without a result before the process handling it is
 *        assumed to be gone.
 *
 * @note This has to be longer than the sum of the step timeouts above.
 */
constexpr std::chrono::seconds stale_after = std::chrono::minutes{45};

/** @brief Number of random bytes in the suffix of a work directory's name. */
constexpr std::size_t work_directory_suffix_bytes = 8;

/** @brief Reason why one processing run failed. */
struct job_error {
    std::string message;     ///< Message shown to the user.
    bool permanent = false;  ///< `true` when retrying is pointless.
};

/** @brief Result of a processing step that produces no value: nothing on success, a job_error on failure. */
using job_result = tl::expected<void, job_error>;

/**
 * @brief Creates a job_error that allows a retry.
 *
 * @param message Message shown to the user.
 * @return A job_error with `permanent` set to `false`.
 */
job_error retryable(std::string message) {
    return job_error{.message = std::move(message), .permanent = false};
}

/**
 * @brief Directory for the temporary files of one processing run.
 *
 * The directory is removed, together with the files in it, when the object goes out of scope.
 */
class work_directory {
  public:
    /**
     * @brief Creates a new directory with a random name under the system's temporary directory.
     *
     * @param video_id Id of the video being processed; part of the directory name.
     * @throws std::filesystem::filesystem_error when the directory cannot be created.
     */
    explicit work_directory(std::int64_t video_id)
        : path_{std::filesystem::temp_directory_path() /
                fmt::format("divingmap-video-{}-{}", video_id, random_hex(work_directory_suffix_bytes))} {
        std::filesystem::create_directories(path_);
    }

    /** @brief Removes the directory and everything in it; errors are ignored. */
    ~work_directory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    work_directory(const work_directory&) = delete;
    work_directory& operator=(const work_directory&) = delete;

    /**
     * @brief Returns the path of a file inside the directory.
     *
     * @param name File name.
     * @return The full path of that file; the file itself is not created.
     */
    [[nodiscard]] std::string file(std::string_view name) const { return (path_ / name).string(); }

  private:
    std::filesystem::path path_;  ///< Path of the directory.
};

/**
 * @brief Removes signature parameters from text before it is written to the log.
 *
 * When ffmpeg reports an error it prints its input URL verbatim, and that is a signed download URL: anyone
 * who obtains it can download the source file for as long as it is valid. The signature parameters (the run
 * of query characters starting at `?X-Amz-`) are therefore replaced with a placeholder.
 *
 * @param text Text that may contain signed URLs.
 * @return The text with every such query string replaced.
 */
std::string without_signatures(std::string text) {
    constexpr std::string_view marker = "?X-Amz-";
    const auto is_query_character = [](unsigned char c) {
        return std::isalnum(c) != 0 || std::string_view{"%&=._-"}.find(static_cast<char>(c)) != std::string_view::npos;
    };

    for (auto start = text.find(marker); start != std::string::npos; start = text.find(marker, start)) {
        auto end = start + 1;
        while (end < text.size() && is_query_character(static_cast<unsigned char>(text[end]))) {
            ++end;
        }
        text.replace(start, end - start, "?<签名已隐藏>");
    }
    return text;
}

/**
 * @brief Runs one ffmpeg or ffprobe command.
 *
 * On failure the program's error output is written to the log (with signatures removed), while the message
 * returned for the user is built from `what`.
 *
 * @param command Argument array to run.
 * @param timeout Time limit of the command.
 * @param cancel  Flag that kills the command when it becomes `true`.
 * @param what    Name of the step in the user's language, used as the beginning of the user message.
 * @param label   Name of the step in English, used in the log line.
 * @return The process result when the command exited with code 0. Otherwise a retryable job_error: a
 *         "service is shutting down" message when the command was cancelled, or a message saying that the
 *         step failed (mentioning the timeout if there was one).
 */
tl::expected<process_result, job_error> run_step(const std::vector<std::string>& command,
                                                 std::chrono::seconds timeout, const std::atomic<bool>& cancel,
                                                 std::string_view what, std::string_view label) {
    process_result result = run_process(command, timeout, cancel);
    if (result.succeeded()) {
        return result;
    }
    if (result.cancelled) {
        return tl::unexpected(retryable("服务正在关闭"));
    }
    LOG_WARN << label << " failed (" << (result.timed_out ? "timed out" : fmt::format("exit code {}", result.exit_code))
             << "): " << without_signatures(result.error_output);
    return tl::unexpected(retryable(fmt::format("{}失败{}", what, result.timed_out ? "：处理超时" : "")));
}

/**
 * @brief Uploads a local file to object storage.
 *
 * It uses a presigned upload URL, the same kind the browser uses. The call blocks until the request has
 * completed or timed out.
 *
 * @param loop         Event loop the HTTP client runs on; must not be the loop of the calling thread.
 * @param path         Local path of the file to upload.
 * @param key          Object key to store the file under.
 * @param content_type Value of the `Content-Type` header.
 * @return Nothing on success. A retryable job_error when the file cannot be read, object storage cannot be
 *         reached, or it answers with a status other than 200.
 */
job_result upload_file(trantor::EventLoop* loop, const std::string& path, std::string_view key,
                       std::string_view content_type) {
    std::ifstream file{path, std::ios::binary};
    if (!file) {
        LOG_WARN << "cannot read the processing result " << path;
        return tl::unexpected(retryable("读不到处理结果"));
    }
    // The whole file is read into memory and then sent. The playback version is at most five minutes long
    // and a few dozen megabytes, which is acceptable; if the duration limit is relaxed in the future, this
    // has to become a multipart upload.
    std::string body{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};

    // A presigned URL looks like http://host:port/bucket/key?signature-parameters; split it into the
    // "server" part and the "path plus parameters" part.
    const std::string url = get_object_storage().upload_url(key);
    const auto path_start = url.find('/', url.find("://") + 3);

    const auto client = drogon::HttpClient::newHttpClient(url.substr(0, path_start), loop);
    const auto request = drogon::HttpRequest::newHttpRequest();
    request->setMethod(drogon::Put);
    // The signature was computed over the URL exactly as it is written, so Drogon must not escape it
    // again.
    request->setPathEncode(false);
    request->setPath(url.substr(path_start));
    request->setContentTypeString(content_type);
    request->setBody(std::move(body));

    const auto [status, response] = client->sendRequest(request, upload_timeout_seconds);
    if (status != drogon::ReqResult::Ok || !response || response->getStatusCode() != drogon::k200OK) {
        LOG_WARN << "upload of " << key << " failed: "
                 << (response ? fmt::format("HTTP {}", static_cast<int>(response->getStatusCode()))
                              : std::string{"cannot reach object storage"});
        return tl::unexpected(retryable("保存处理结果失败"));
    }
    return {};
}

/**
 * @brief Parses a JSON document.
 *
 * @param text JSON text.
 * @return The parsed value, or a null value when the text is not valid JSON.
 */
Json::Value parse_json(const std::string& text) {
    Json::Value value;
    Json::CharReaderBuilder builder;
    std::istringstream stream{text};
    std::string errors;
    if (!Json::parseFromStream(builder, stream, &value, &errors)) {
        return Json::Value{};
    }
    return value;
}

/**
 * @brief Runs the whole processing of one video: probe, poster, playback version, preview, upload.
 *
 * @param job         The job being processed.
 * @param tools       Programs to use for probing and transcoding.
 * @param keys        Object keys the three derived files are uploaded to.
 * @param upload_loop Event loop used for the uploads.
 * @param cancel      Flag that aborts the processing when it becomes `true`.
 * @return The video's duration and display size on success. Otherwise a job_error: permanent when the
 *         source file does not meet the requirements, retryable when a step fails or times out, an upload
 *         fails or the processing is cancelled.
 * @throws std::filesystem::filesystem_error when the work directory cannot be created.
 */
tl::expected<video_info, job_error> transcode(const video_job& job, const video_tools& tools,
                                              const derived_keys& keys, trantor::EventLoop* upload_loop,
                                              const std::atomic<bool>& cancel) {
    // ffmpeg reads the source file directly from object storage; it does not have to be downloaded in full
    // to local disk first.
    const std::string source_url = get_object_storage().download_url(job.source_key);

    const auto probed = run_step(probe_command(tools.ffprobe, source_url), probe_timeout, cancel, "读取视频", "probe");
    if (!probed) {
        return tl::unexpected(probed.error());
    }
    const auto info = parse_probe_output(parse_json(probed->output));
    if (!info) {
        // The file itself does not meet the requirements; a retry would give the same result.
        LOG_WARN << "video " << job.id << " rejected: the source file does not meet the upload requirements";
        return tl::unexpected(job_error{.message = info.error(), .permanent = true});
    }

    const work_directory directory{job.id};
    const std::string poster = directory.file("poster.jpg");
    const std::string playback = directory.file("playback.mp4");
    const std::string preview = directory.file("preview.mp4");

    struct step {
        std::vector<std::string> command;
        std::chrono::seconds timeout;
        std::string_view what;   ///< Step name shown to the user.
        std::string_view label;  ///< Step name used in the log.
    };
    const step steps[] = {
        {poster_command(tools.ffmpeg, source_url, poster), poster_timeout, "生成封面", "poster"},
        {playback_command(tools.ffmpeg, source_url, playback), playback_timeout, "转码", "transcode"},
        // The preview is taken from the playback version that was just produced: it is local and uniformly
        // encoded, which is faster than reading the source file once more.
        {preview_command(tools.ffmpeg, playback, preview, info->duration), preview_timeout, "生成预览", "preview"},
    };
    for (const step& current : steps) {
        if (const auto done = run_step(current.command, current.timeout, cancel, current.what, current.label); !done) {
            return tl::unexpected(done.error());
        }
    }

    struct upload {
        const std::string& path;
        const std::string& key;
        std::string_view content_type;
    };
    for (const upload& current : {upload{poster, keys.poster, "image/jpeg"},
                                  upload{playback, keys.playback, "video/mp4"},
                                  upload{preview, keys.preview, "video/mp4"}}) {
        if (cancel.load()) {
            return tl::unexpected(retryable("服务正在关闭"));
        }
        if (const auto done = upload_file(upload_loop, current.path, current.key, current.content_type); !done) {
            return tl::unexpected(done.error());
        }
    }
    return *info;
}

}  // namespace

/**
 * @brief Stores the tool locations; the thread is started by start().
 *
 * @param tools Programs to use for probing and transcoding.
 */
video_worker::video_worker(video_tools tools) : tools_{std::move(tools)} {}

/** @brief Stops the worker thread if it is running. */
video_worker::~video_worker() {
    stop();
}

/**
 * @brief Starts the upload event loop and the worker thread, unless the thread is already running.
 */
void video_worker::start() {
    if (!thread_.joinable()) {
        stopping_ = false;
        upload_loop_.run();
        thread_ = std::thread{[this] { _run(); }};
    }
}

/**
 * @brief Sets the stop flag, wakes the worker thread and waits for it to exit.
 *
 * The stop flag is also the cancel flag of the child process that is currently running, so a running ffmpeg
 * is killed.
 */
void video_worker::stop() {
    {
        const std::lock_guard lock{mutex_};
        stopping_ = true;
    }
    wakeup_.notify_all();
    if (thread_.joinable()) {
        thread_.join();
    }
}

/**
 * @brief Records a wake-up request and notifies the worker thread.
 */
void video_worker::wake() {
    {
        const std::lock_guard lock{mutex_};
        pending_wake_ = true;
    }
    wakeup_.notify_all();
}

/**
 * @brief Body of the worker thread.
 *
 * It first puts videos interrupted by the previous run back in the queue, then claims and processes jobs
 * one after another. When the queue is empty it waits for idle_poll_interval, and after an exception for
 * error_backoff; wake() and stop() end the wait early.
 */
void video_worker::_run() {
    LOG_INFO << "video worker thread started";

    try {
        requeue_interrupted_videos(drogon::app().getDbClient());
    } catch (const std::exception& error) {
        // It does not matter if this step fails: those videos are claimed again anyway once the stale
        // timeout has passed.
        LOG_WARN << "could not requeue videos interrupted by the last shutdown: " << error.what();
    }

    while (!stopping_) {
        std::chrono::seconds wait = idle_poll_interval;
        try {
            const auto db = drogon::app().getDbClient();
            if (const auto job = claim_video_job(db, stale_after)) {
                _process(*job);
                // After finishing one, look for the next one right away.
                continue;
            }
        } catch (const std::exception& error) {
            // Most likely the database is temporarily unreachable. The thread must not exit because of
            // that; try again after a while.
            LOG_ERROR << "video worker error: " << error.what();
            wait = error_backoff;
        }

        std::unique_lock lock{mutex_};
        wakeup_.wait_for(lock, wait, [this] { return stopping_.load() || pending_wake_; });
        pending_wake_ = false;
    }
}

/**
 * @brief Processes one claimed job and records the outcome.
 *
 * On success the video is marked as ready; on failure it is marked as failed or put back in the queue,
 * depending on the error. When the worker is stopping, nothing is written.
 *
 * @param job The job to process.
 * @throws drogon::orm::DrogonDbException when writing the outcome fails.
 * @throws std::filesystem::filesystem_error when the work directory cannot be created.
 */
void video_worker::_process(const video_job& job) {
    LOG_INFO << "processing video " << job.id << " (attempt " << job.attempts << ")";
    const auto db = drogon::app().getDbClient();
    const derived_keys keys = derived_keys_of(job.source_key);

    const auto info = transcode(job, tools_, keys, upload_loop_.getLoop(), stopping_);

    if (stopping_) {
        // The service is about to shut down, and the database connections may already be unusable. The row
        // stays in "processing"; at the next start it is put back in the queue and processed again.
        return;
    }
    if (info) {
        mark_video_ready(db, job.id, *info, keys);
        LOG_INFO << "video " << job.id << " is ready";
    } else {
        mark_video_failed(db, job.id, info.error().message, info.error().permanent);
        // The message itself is written for the user (in Chinese) and goes to videos.error; the technical
        // cause was logged where the failure happened.
        LOG_WARN << "video " << job.id << " failed (" << (info.error().permanent ? "permanent" : "will be retried")
                 << "), user message stored in videos.error";
    }
}

}  // namespace divingmap
