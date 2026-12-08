/**
 * @file video_worker.h
 * @brief Background thread that processes uploaded videos with ffmpeg.
 */
#ifndef DIVINGMAP_VIDEOS_VIDEO_WORKER_H
#define DIVINGMAP_VIDEOS_VIDEO_WORKER_H

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include <trantor/net/EventLoopThread.h>

#include "videos/video_repository.h"

namespace divingmap {

/**
 * @brief Where to find ffmpeg and ffprobe.
 *
 * By default both are looked up in `PATH`; the environment variables `FFMPEG_PATH` and `FFPROBE_PATH` can
 * name them explicitly.
 */
struct video_tools {
    std::string ffmpeg = "ffmpeg";    ///< Name or path of the ffmpeg program.
    std::string ffprobe = "ffprobe";  ///< Name or path of the ffprobe program.
};

/**
 * @brief The thread that processes videos in the background.
 *
 * It claims "pending" videos from the database one at a time, hands each to ffmpeg and writes the result
 * back. The queue is the `videos` table itself, so work that was not finished continues after the service is
 * restarted.
 */
class video_worker {
  public:
    /**
     * @brief Creates a worker; the thread is not started yet.
     *
     * @param tools Programs to use for probing and transcoding.
     */
    explicit video_worker(video_tools tools);

    /** @brief Stops the worker as stop() does. */
    ~video_worker();

    video_worker(const video_worker&) = delete;
    video_worker& operator=(const video_worker&) = delete;

    /**
     * @brief Starts the thread; does nothing if it is already running.
     *
     * @note Call it once the database connections are available, that is, after Drogon has started running.
     */
    void start();

    /**
     * @brief Makes a running ffmpeg stop and waits for the thread to exit.
     *
     * A video that is in the middle of processing stays in the "processing" state; it is put back in the
     * queue at the next start.
     */
    void stop();

    /**
     * @brief Tells the worker that a new video has been registered, so it need not wait for the next poll.
     */
    void wake();

  private:
    /** @brief Thread body: claims and processes jobs until stop() is called. */
    void _run();

    /**
     * @brief Processes one claimed job and writes the outcome back to the database.
     *
     * @param job The job to process.
     */
    void _process(const video_job& job);

    video_tools tools_;  ///< Programs used for probing and transcoding.
    /// Event loop used for uploading the processing results. Drogon's main loop is deliberately not
    /// borrowed: when the service shuts down the main loop stops first, and an upload request still in
    /// flight would then never get its result.
    trantor::EventLoopThread upload_loop_{"video-upload"};
    std::thread thread_;                 ///< The worker thread; joinable while the worker is running.
    std::mutex mutex_;                   ///< Protects `pending_wake_` and the wait on `wakeup_`.
    std::condition_variable wakeup_;     ///< Signalled by wake() and stop().
    bool pending_wake_ = false;          ///< Set by wake(); cleared after each wait of the worker thread.
    std::atomic<bool> stopping_{false};  ///< Set by stop(); also the cancel flag of running child processes.
};

}  // namespace divingmap

#endif  // DIVINGMAP_VIDEOS_VIDEO_WORKER_H
