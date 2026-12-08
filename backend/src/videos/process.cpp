/**
 * @file process.cpp
 * @brief Implementation of run_process() on top of posix_spawn, pipes and poll.
 */
#include "videos/process.h"

#include <array>
#include <cerrno>
#include <csignal>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

/**
 * @brief Environment of the current process; the child process inherits the parent's environment variables.
 */
extern char** environ;  // NOLINT(readability-redundant-declaration)

namespace divingmap {

namespace {

/**
 * @brief Maximum amount of standard output that is kept, in bytes.
 *
 * The JSON printed by ffprobe is far smaller than this; anything beyond it is read and discarded.
 */
constexpr std::size_t max_output_bytes = std::size_t{1024} * 1024;

/**
 * @brief Amount of standard error that is kept, in bytes.
 *
 * Only the last part is kept, which is enough to see why ffmpeg failed.
 */
constexpr std::size_t max_error_bytes = std::size_t{4} * 1024;

/** @brief Interval, in milliseconds, at which the timeout and the cancel flag are checked. */
constexpr int poll_interval_ms = 200;

/**
 * @brief The two ends of a pipe; the destructor closes whichever ends are still open.
 */
struct pipe_ends {
    int read_end = -1;   ///< File descriptor of the read end; -1 when closed.
    int write_end = -1;  ///< File descriptor of the write end; -1 when closed.

    /** @brief Creates an object without an open pipe. */
    pipe_ends() = default;
    pipe_ends(const pipe_ends&) = delete;
    pipe_ends& operator=(const pipe_ends&) = delete;

    /** @brief Closes the ends that are still open. */
    ~pipe_ends() {
        close_end(read_end);
        close_end(write_end);
    }

    /**
     * @brief Creates the pipe.
     *
     * @return `true` on success; `false` when `pipe()` failed, in which case `errno` holds the reason.
     */
    bool open() {
        std::array<int, 2> fds{};
        if (::pipe(fds.data()) != 0) {
            return false;
        }
        read_end = fds[0];
        write_end = fds[1];
        return true;
    }

    /**
     * @brief Closes one end if it is open and marks it as closed.
     *
     * @param fd File descriptor to close; set to -1 afterwards. A negative value is left untouched.
     */
    static void close_end(int& fd) {
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
    }
};

/**
 * @brief Reads from a file descriptor once and appends the data to a buffer of limited size.
 *
 * @param fd        File descriptor to read from.
 * @param target    Buffer the data is appended to.
 * @param limit     Maximum size of `target` in bytes.
 * @param keep_tail When the limit is exceeded: `true` keeps the last `limit` bytes, `false` keeps the first
 *                  `limit` bytes.
 * @return `true` when more data may follow (including an interrupted or would-block read); `false` when the
 *         other end has been closed or an error occurred, so there is no point in reading again.
 */
bool read_some(int fd, std::string& target, std::size_t limit, bool keep_tail) {
    std::array<char, 4096> buffer{};
    const ssize_t count = ::read(fd, buffer.data(), buffer.size());
    if (count < 0) {
        return errno == EINTR || errno == EAGAIN;
    }
    if (count == 0) {
        return false;
    }
    target.append(buffer.data(), static_cast<std::size_t>(count));
    if (target.size() > limit) {
        if (keep_tail) {
            target.erase(0, target.size() - limit);
        } else {
            target.resize(limit);
        }
    }
    return true;
}

}  // namespace

/**
 * @brief Starts an external program, captures its output and waits for it to finish.
 *
 * The child gets `/dev/null` as standard input and pipes as standard output and standard error. Both pipes
 * are drained until the child closes them; every poll_interval_ms the timeout and the cancel flag are
 * checked, and the child is killed with `SIGKILL` when either applies. At most max_output_bytes of standard
 * output (the beginning) and max_error_bytes of standard error (the end) are kept.
 *
 * @param command Argument array; `command[0]` is the program name, looked up in `PATH`.
 * @param timeout Longest time the program may run.
 * @param cancel  Flag that kills the program when it becomes `true`.
 * @return A process_result. `started` is `false`, with the reason in `error_output`, when the command is
 *         empty, the pipes cannot be created or the program cannot be spawned. Otherwise `exit_code` is the
 *         exit code of a normal exit, or -1 when the child was killed by a signal, timed out or was
 *         cancelled.
 * @warning Blocks the calling thread until the child has exited.
 */
process_result run_process(const std::vector<std::string>& command, std::chrono::seconds timeout,
                           const std::atomic<bool>& cancel) {
    process_result result;
    if (command.empty()) {
        result.error_output = "没有指定要运行的程序";
        return result;
    }

    pipe_ends out;
    pipe_ends err;
    if (!out.open() || !err.open()) {
        result.error_output = std::string{"创建管道失败: "} + std::strerror(errno);
        return result;
    }

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    // Connect the child's standard input to /dev/null, and its standard output and standard error to the
    // pipes.
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, out.write_end, STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, err.write_end, STDERR_FILENO);
    for (const int fd : {out.read_end, out.write_end, err.read_end, err.write_end}) {
        posix_spawn_file_actions_addclose(&actions, fd);
    }

    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
    // macOS: apart from the three descriptors arranged explicitly above, no other file descriptor
    // (listening ports, database connections) is left to the child.
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
#endif

    std::vector<char*> argv;
    argv.reserve(command.size() + 1);
    for (const std::string& argument : command) {
        // The posix_spawn interface requires char*, but it does not modify these strings.
        argv.push_back(const_cast<char*>(argument.c_str()));  // NOLINT(cppcoreguidelines-pro-type-const-cast)
    }
    argv.push_back(nullptr);

    pid_t pid = 0;
    const int spawn_error = ::posix_spawnp(&pid, argv[0], &actions, &attributes, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    if (spawn_error != 0) {
        result.error_output = "无法启动 " + command[0] + ": " + std::strerror(spawn_error);
        return result;
    }
    result.started = true;

    // Leave the write ends to the child only; otherwise we would never read "end of file" on our side after
    // the child has exited.
    pipe_ends::close_end(out.write_end);
    pipe_ends::close_end(err.write_end);

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    bool killed = false;

    // Both pipes have to be read at the same time: if only one were read, the child would block once the
    // other one is full.
    while (out.read_end >= 0 || err.read_end >= 0) {
        if (!killed) {
            result.timed_out = std::chrono::steady_clock::now() >= deadline;
            result.cancelled = cancel.load();
            if (result.timed_out || result.cancelled) {
                ::kill(pid, SIGKILL);
                killed = true;
            }
        }

        std::array<pollfd, 2> fds{pollfd{out.read_end, POLLIN, 0}, pollfd{err.read_end, POLLIN, 0}};
        if (::poll(fds.data(), fds.size(), poll_interval_ms) < 0 && errno != EINTR) {
            break;
        }
        // poll skips an fd with a negative value, so the pipe that is already closed needs no special
        // handling.
        if ((fds[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0 &&
            !read_some(out.read_end, result.output, max_output_bytes, false)) {
            pipe_ends::close_end(out.read_end);
        }
        if ((fds[1].revents & (POLLIN | POLLHUP | POLLERR)) != 0 &&
            !read_some(err.read_end, result.error_output, max_error_bytes, true)) {
            pipe_ends::close_end(err.read_end);
        }
    }

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (!killed && WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    }
    return result;
}

}  // namespace divingmap
