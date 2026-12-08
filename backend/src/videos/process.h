/**
 * @file process.h
 * @brief Running an external program and collecting its output, with a timeout and cancellation.
 */
#ifndef DIVINGMAP_VIDEOS_PROCESS_H
#define DIVINGMAP_VIDEOS_PROCESS_H

#include <atomic>
#include <chrono>
#include <string>
#include <vector>

namespace divingmap {

/**
 * @brief Outcome of one run_process() call.
 */
struct process_result {
    /// Whether the process was started. If not, `error_output` holds the reason (for example, the program
    /// was not found).
    bool started = false;
    /// Exit code on a normal exit; -1 when the process was killed by a signal, timed out or was cancelled.
    int exit_code = -1;
    bool timed_out = false;    ///< The process was killed because it ran longer than the timeout.
    bool cancelled = false;    ///< The process was killed because the cancel flag became true.
    std::string output;        ///< Standard output.
    std::string error_output;  ///< The last part of standard error.

    /**
     * @brief Tells whether the program ran to completion successfully.
     *
     * @return `true` when the process was started and exited normally with exit code 0.
     */
    [[nodiscard]] bool succeeded() const noexcept { return started && exit_code == 0; }
};

/**
 * @brief Starts an external program and waits for it to finish.
 *
 * `command[0]` is the program name and is looked up in `PATH`; the arguments are passed to the program
 * unchanged, without going through a shell. If the program has not finished after `timeout`, or if `cancel`
 * becomes `true`, it is killed.
 *
 * @param command Argument array; the first element is the program name.
 * @param timeout Longest time the program may run.
 * @param cancel  Flag checked periodically while waiting; setting it to `true` kills the program.
 * @return A process_result. When the process could not be started (empty command, pipe creation failed,
 *         program not found) `started` is `false` and `error_output` holds the reason; otherwise it holds
 *         the exit code, the captured output and whether the process timed out or was cancelled.
 * @warning Blocks the calling thread; do not call it from an event loop thread.
 */
process_result run_process(const std::vector<std::string>& command, std::chrono::seconds timeout,
                           const std::atomic<bool>& cancel);

}  // namespace divingmap

#endif  // DIVINGMAP_VIDEOS_PROCESS_H
