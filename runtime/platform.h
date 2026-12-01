#pragma once
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#ifdef EV3STUDIO_BRICK
#include <pthread.h>
#include <time.h>
#include <errno.h>
#endif
namespace ev3studio {
namespace platform {
#ifdef EV3STUDIO_BRICK
// The stock-compatible c4ev3 GCC toolchain has pthread but no libstdc++
// std::thread implementation. Keep this adaptation entirely inside the runtime.
class Mutex {
  public:
    Mutex() {
        if (pthread_mutex_init(&value_, nullptr) != 0)
            throw std::runtime_error("Cannot initialize task mutex");
    }

    ~Mutex() {
        pthread_mutex_destroy(&value_);
    }

    Mutex(const Mutex &) = delete;
    Mutex &operator=(const Mutex &) = delete;

    void lock() {
        if (pthread_mutex_lock(&value_) != 0)
            throw std::runtime_error("Task mutex lock failed");
    }

    bool try_lock() {
        return pthread_mutex_trylock(&value_) == 0;
    }

    void unlock() {
        pthread_mutex_unlock(&value_);
    }

    pthread_mutex_t *native_handle() {
        return &value_;
    }

  private:
    pthread_mutex_t value_{};
};

class Thread {
  public:
    Thread() = default;

    template <class F> explicit Thread(F function) {
        auto holder = new std::function<void()>(std::move(function));
        int result = pthread_create(
            &thread_, nullptr,
            [](void *pointer) -> void * {
                std::unique_ptr<std::function<void()>> callback(
                    static_cast<std::function<void()> *>(pointer));
                (*callback)();
                return nullptr;
            },
            holder);
        if (result != 0) {
            delete holder;
            throw std::runtime_error("Cannot start EV3 task");
        }
        joined_ = false;
    }

    Thread(const Thread &) = delete;
    Thread &operator=(const Thread &) = delete;

    Thread(Thread &&other) noexcept : thread_(other.thread_), joined_(other.joined_) {
        other.joined_ = true;
    }

    Thread &operator=(Thread &&other) noexcept {
        if (this != &other) {
            if (joinable())
                detach();
            thread_ = other.thread_;
            joined_ = other.joined_;
            other.joined_ = true;
        }
        return *this;
    }

    ~Thread() {
        if (joinable())
            detach();
    }

    bool joinable() const {
        return !joined_;
    }

    void join() {
        if (joinable()) {
            pthread_join(thread_, nullptr);
            joined_ = true;
        }
    }

    void detach() {
        if (joinable()) {
            pthread_detach(thread_);
            joined_ = true;
        }
    }

  private:
    pthread_t thread_{};
    bool joined_ = true;
};

class ConditionVariable {
  public:
    ConditionVariable() {
        if (pthread_cond_init(&value_, nullptr) != 0)
            throw std::runtime_error("Cannot initialize task condition");
    }

    ~ConditionVariable() {
        pthread_cond_destroy(&value_);
    }

    void notify_all() {
        pthread_cond_broadcast(&value_);
    }

    template <class Predicate>
    bool wait_until(std::unique_lock<Mutex> &lock, std::chrono::steady_clock::time_point deadline,
                    Predicate predicate) {
        while (!predicate()) {
            auto remaining = deadline - std::chrono::steady_clock::now();
            if (remaining <= decltype(remaining)::zero())
                return predicate();
            timespec now{};
            clock_gettime(CLOCK_REALTIME, &now);
            auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(remaining).count();
            timespec absolute{now.tv_sec + long(ns / 1000000000), now.tv_nsec + long(ns % 1000000000)};
            if (absolute.tv_nsec >= 1000000000) {
                ++absolute.tv_sec;
                absolute.tv_nsec -= 1000000000;
            }
            if (pthread_cond_timedwait(&value_, lock.mutex()->native_handle(), &absolute) == ETIMEDOUT)
                return predicate();
        }
        return true;
    }

  private:
    pthread_cond_t value_{};
};

inline void SleepMs(int ms) {
    timespec delay{ms / 1000, long(ms % 1000) * 1000000};
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {
    }
}
#else
using Mutex = std::mutex;
using Thread = std::thread;
using ConditionVariable = std::condition_variable;

inline void SleepMs(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}
#endif
} // namespace platform
} // namespace ev3studio
