#ifndef SPIDER2_LOCKWAIT_H
#define SPIDER2_LOCKWAIT_H

/* === Include(s) === */

#include <mutex>
#include <common/Time.h>
#include <common/Types.h>

namespace spider {

    /**
     * @brief Per-thread accounting of time spent blocked on spider's internal mutexes.
     *
     * Trace spans are plain wall-clock brackets, so time a thread spends waiting on a contended
     * mutex inside a span is indistinguishable from the work the span is meant to measure.
     * Timing the acquisition separately lets a span be split into serialisation (the accumulated
     * wait) and actual work (span duration minus that wait).
     *
     * Usage is reset-then-read around a span: spans never overlap on a given thread, so a single
     * accumulator per thread is unambiguous.
     */
    namespace lockwait {

        /**
         * @brief Global toggle, mirrors @refitem api::exportTraceEnabled.
         * @remark Written only before the runtime threads are spawned.
         */
        inline bool &enabled() {
            static bool enabled = false;
            return enabled;
        }

        /**
         * @brief Accumulated nanoseconds spent blocked, for the calling thread.
         */
        inline u64 &accumulator() {
            static thread_local u64 accumulator = 0;
            return accumulator;
        }

        /**
         * @brief Reset the calling thread's accumulator, to be called when opening a trace span.
         */
        inline void reset() {
            accumulator() = 0;
        }

        /**
         * @brief Acquire a mutex, accumulating the blocked duration when profiling is enabled.
         * @remark An uncontended acquisition takes the try_lock fast path and reads no clock: the
         *         clock reads would otherwise be charged as wait and, being inside the enclosing
         *         trace span, would inflate the very duration the span is measuring.
         * @param mutex Mutex to lock.
         * @return Owning lock on the mutex.
         */
        inline std::unique_lock<std::mutex> acquire(std::mutex &mutex) {
            std::unique_lock<std::mutex> lock{ mutex, std::try_to_lock };
            if (lock.owns_lock()) {
                return lock;
            }
            if (!enabled()) {
                lock.lock();
                return lock;
            }
            const auto start = time::now();
            lock.lock();
            accumulator() += static_cast<u64>(time::duration::nanoseconds(start, time::now()));
            return lock;
        }
    }
}

#endif //SPIDER2_LOCKWAIT_H
