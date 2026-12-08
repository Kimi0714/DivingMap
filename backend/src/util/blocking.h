/**
 * @file blocking.h
 * @brief Runs blocking functions on a thread pool from inside a coroutine.
 *
 * Provides an awaiter that moves a slow synchronous call (such as password hashing) off the network
 * event loop and resumes the coroutine on its original event loop thread afterwards.
 */
#ifndef DIVINGMAP_UTIL_BLOCKING_H
#define DIVINGMAP_UTIL_BLOCKING_H

#include <concepts>
#include <coroutine>
#include <exception>
#include <optional>
#include <type_traits>
#include <utility>

#include <trantor/net/EventLoop.h>
#include <trantor/utils/ConcurrentTaskQueue.h>

namespace divingmap {

namespace detail {

/**
 * @brief Returns the small thread pool dedicated to blocking tasks.
 *
 * The pool has two threads and is separate from the event loop threads that handle network IO. It is
 * created on first use.
 *
 * @return Reference to the process-wide pool.
 */
inline trantor::ConcurrentTaskQueue& blocking_pool() {
    static trantor::ConcurrentTaskQueue pool{2, "blocking"};
    return pool;
}

}  // namespace detail

/**
 * @brief Awaiter that runs a callable on the blocking thread pool.
 *
 * When it is awaited, `fn` is handed to the thread pool and the current coroutine is suspended. After
 * `fn` finishes, the coroutine is resumed on the event loop thread it was suspended on, and the return
 * value of `fn` becomes the result of the `co_await` expression. An exception thrown by `fn` is
 * rethrown from the `co_await` expression.
 *
 * The awaiter object lives in the coroutine frame, and the frame is not destroyed while the coroutine
 * is suspended, so using `this` on the pool thread is safe.
 *
 * @tparam F Callable taking no arguments and returning a non-void value.
 */
template <std::invocable F>
    requires(!std::is_void_v<std::invoke_result_t<F>>)
class blocking_awaiter {
  public:
    /// Type returned by the callable and by the `co_await` expression.
    using result_type = std::invoke_result_t<F>;

    /**
     * @brief Stores the callable; nothing runs until the awaiter is awaited.
     * @param fn Callable to run on the thread pool.
     */
    explicit blocking_awaiter(F fn) : fn_{std::move(fn)} {}

    /**
     * @brief Tells the coroutine machinery that the result is never available immediately.
     * @return Always `false`, so the coroutine always suspends.
     */
    [[nodiscard]] bool await_ready() const noexcept { return false; }

    /**
     * @brief Queues the callable on the thread pool and arranges for the coroutine to be resumed.
     *
     * The result or the exception of the callable is stored in the awaiter, then the resumption is
     * queued on the event loop of the thread that called this function.
     *
     * @param handle Handle of the suspended coroutine.
     * @note Must be called on an event loop thread; the current thread's event loop is used without a
     *       null check.
     */
    void await_suspend(std::coroutine_handle<> handle) {
        auto* loop = trantor::EventLoop::getEventLoopOfCurrentThread();
        detail::blocking_pool().runTaskInQueue([this, handle, loop] {
            try {
                result_.emplace(fn_());
            } catch (...) {
                error_ = std::current_exception();
            }
            loop->queueInLoop([handle] { handle.resume(); });
        });
    }

    /**
     * @brief Produces the result of the `co_await` expression.
     * @return The value returned by the callable.
     * @throws Whatever the callable threw on the pool thread.
     */
    result_type await_resume() {
        if (error_) {
            std::rethrow_exception(error_);
        }
        // await_suspend's task sets exactly one of error_ and result_ before resuming the coroutine, so
        // result_ holds a value here. The analysis cannot see across the suspension.
        return std::move(*result_);  // NOLINT(bugprone-unchecked-optional-access)
    }

  private:
    F fn_;                               ///< The callable to run.
    std::optional<result_type> result_;  ///< Return value of the callable, once it has finished.
    std::exception_ptr error_;           ///< Exception thrown by the callable, if any.
};

/**
 * @brief Runs a slow synchronous function (for example password hashing) on the thread pool without
 *        blocking the event loop.
 *
 * Example:
 * @code
 *     const auto hash = co_await run_blocking([&] { return hash_password(password); });
 * @endcode
 *
 * @tparam F Callable taking no arguments and returning a non-void value.
 * @param fn Function to run.
 * @return An awaiter; `co_await` it to obtain the return value of `fn`.
 * @note Can only be used inside a Drogon request handler coroutine.
 */
template <std::invocable F>
blocking_awaiter<F> run_blocking(F fn) {
    return blocking_awaiter<F>{std::move(fn)};
}

}  // namespace divingmap

#endif  // DIVINGMAP_UTIL_BLOCKING_H
