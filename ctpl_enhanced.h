/*********************************************************
 *
 *  Copyright (C) 2024 by AI Assistant
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 *********************************************************/

#ifndef __ctpl_enhanced_thread_pool_H__
#define __ctpl_enhanced_thread_pool_H__

#include <functional>
#include <thread>
#include <atomic>
#include <vector>
#include <memory>
#include <exception>
#include <future>
#include <mutex>
#include <boost/lockfree/queue.hpp>
#include <string>
#include <unordered_map>
#include <chrono>
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <type_traits>

#ifndef _ctplThreadPoolLength_
#define _ctplThreadPoolLength_  100
#endif

namespace ctpl {

// 任务状态枚举
enum class TaskStatus {
    PENDING,    // 等待中
    RUNNING,    // 执行中
    COMPLETED,  // 已完成
    TIMED_OUT,  // 已超时
    CANCELLED,  // 已取消
    EXCEPTION   // 异常终止
};

// 任务异常信息结构
struct TaskException {
    std::string task_id;
    std::thread::id thread_id;
    std::string exception_type;
    std::string message;
    std::chrono::system_clock::time_point timestamp;
};

// 线程池统计信息结构
struct ThreadPoolStats {
    size_t pending_tasks;
    size_t running_tasks;
    size_t completed_tasks;
    size_t timed_out_tasks;
    size_t exception_tasks;
    size_t cancelled_tasks;
};

// 日志级别枚举
enum class LogLevel {
    INFO,
    WARN,
    ERROR
};

// 任务超时异常类
class TaskTimeoutException : public std::runtime_error {
public:
    TaskTimeoutException(const std::string& task_id)
        : std::runtime_error("Task timed out: " + task_id) {
    }
};

// 任务取消异常类
class TaskCancelledException : public std::runtime_error {
public:
    TaskCancelledException(const std::string& task_id)
        : std::runtime_error("Task cancelled: " + task_id) {
    }
};

// 生成UUID函数
inline std::string generate_uuid() {
    static std::atomic<uint64_t> counter = 0;
    uint64_t id = counter++;
    std::stringstream ss;
    ss << std::hex << std::setw(16) << std::setfill('0') << id;
    return ss.str();
}

// 获取当前时间戳字符串
inline std::string get_timestamp() {
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    
    std::stringstream ss;
    ss << std::put_time(std::localtime(&time), "%Y-%m-%d %H:%M:%S");
    ss << "." << std::setw(3) << std::setfill('0') << ms.count();
    return ss.str();
}

class thread_pool {

public:
    thread_pool() : q(_ctplThreadPoolLength_) { this->init(); }
    thread_pool(int nThreads, int queueSize = _ctplThreadPoolLength_) : q(queueSize) { this->init(); this->resize(nThreads); }

    ~thread_pool() {
        this->stop(true);
    }

    int size() { return static_cast<int>(this->threads.size()); }

    int n_idle() { return this->nWaiting; }
    std::thread & get_thread(int i) { return *this->threads[i]; }

    void resize(int nThreads) {
        std::lock_guard<std::mutex> lock(this->stats_mutex);
        if (!this->isStop && !this->isDone) {
            int oldNThreads = static_cast<int>(this->threads.size());
            if (oldNThreads <= nThreads) {
                this->threads.resize(nThreads);
                this->flags.resize(nThreads);

                for (int i = oldNThreads; i < nThreads; ++i) {
                    this->flags[i] = std::make_shared<std::atomic<bool>>(false);
                    this->set_thread(i);
                }
            } else {
                for (int i = oldNThreads - 1; i >= nThreads; --i) {
                    *this->flags[i] = true;
                    this->threads[i]->detach();
                }
                {
                    std::unique_lock<std::mutex> lock(this->mutex);
                    this->cv.notify_all();
                }
                this->threads.resize(nThreads);
                this->flags.resize(nThreads);
            }
        }
    }

    void clear_queue() {
        std::function<void(int id)> * _f;
        while (this->q.pop(_f))
            delete _f;
    }

    std::function<void(int)> pop() {
        std::function<void(int id)> * _f = nullptr;
        this->q.pop(_f);
        std::unique_ptr<std::function<void(int id)>> func(_f);
        
        std::function<void(int)> f;
        if (_f)
            f = *_f;
        return f;
    }

    void stop(bool isWait = false) {
        if (!isWait) {
            if (this->isStop)
                return;
            this->isStop = true;
            for (int i = 0, n = this->size(); i < n; ++i) {
                *this->flags[i] = true;
            }
            this->clear_queue();
        } else {
            if (this->isDone || this->isStop)
                return;
            this->isDone = true;
        }
        {
            std::unique_lock<std::mutex> lock(this->mutex);
            this->cv.notify_all();
        }
        for (int i = 0; i < static_cast<int>(this->threads.size()); ++i) {
            if (this->threads[i]->joinable())
                this->threads[i]->join();
        }
        this->clear_queue();
        this->threads.clear();
        this->flags.clear();
        this->tasks.clear();
    }

    template<typename F, typename... Rest>
    auto push(F && f, Rest&&... rest) ->std::future<decltype(f(0, rest...))> {
        return this->push_with_timeout(-1, std::forward<F>(f), std::forward<Rest>(rest)...);
    }

    template<typename F>
    auto push(F && f) ->std::future<decltype(f(0))> {
        return this->push_with_timeout(-1, std::forward<F>(f));
    }

    template<typename F, typename... Rest>
    std::pair<std::string, std::future<decltype(f(0, rest...))>> push_with_id(F && f, Rest&&... rest) {
        using ReturnType = decltype(f(0, rest...));
        
        std::string task_id = generate_uuid();
        auto task_info = std::make_shared<TaskInfo<ReturnType>>();
        task_info->task_id = task_id;
        task_info->status = TaskStatus::PENDING;
        task_info->timeout_ms = -1;
        
        auto pck = std::make_shared<std::packaged_task<ReturnType(int)>>(
            std::bind(std::forward<F>(f), std::placeholders::_1, std::forward<Rest>(rest)...)
        );
        
        auto future = pck->get_future();
        task_info->future = std::move(future);
        
        auto _f = new std::function<void(int id)>([this, task_id, pck, task_info](int id) {
            this->execute_task(id, task_id, pck, task_info);
        });
        
        { 
            std::lock_guard<std::mutex> lock(this->tasks_mutex);
            this->tasks[task_id] = task_info;
        }
        
        this->q.push(_f);
        
        this->log(LogLevel::INFO, std::this_thread::get_id(), task_id, "Task submitted");
        
        // 更新统计信息
        std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
        this->stats.pending_tasks++;
        
        std::unique_lock<std::mutex> lock(this->mutex);
        this->cv.notify_one();
        
        return {task_id, task_info->future};
    }

    template<typename F>
    std::pair<std::string, std::future<decltype(f(0))>> push_with_id(F && f) {
        using ReturnType = decltype(f(0));
        
        std::string task_id = generate_uuid();
        auto task_info = std::make_shared<TaskInfo<ReturnType>>();
        task_info->task_id = task_id;
        task_info->status = TaskStatus::PENDING;
        task_info->timeout_ms = -1;
        
        auto pck = std::make_shared<std::packaged_task<ReturnType(int)>>(std::forward<F>(f));
        
        auto future = pck->get_future();
        task_info->future = std::move(future);
        
        auto _f = new std::function<void(int id)>([this, task_id, pck, task_info](int id) {
            this->execute_task(id, task_id, pck, task_info);
        });
        
        { 
            std::lock_guard<std::mutex> lock(this->tasks_mutex);
            this->tasks[task_id] = task_info;
        }
        
        this->q.push(_f);
        
        this->log(LogLevel::INFO, std::this_thread::get_id(), task_id, "Task submitted");
        
        // 更新统计信息
        std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
        this->stats.pending_tasks++;
        
        std::unique_lock<std::mutex> lock(this->mutex);
        this->cv.notify_one();
        
        return {task_id, task_info->future};
    }

    template<typename F, typename... Rest>
    auto push_with_timeout(int timeout_ms, F && f, Rest&&... rest) ->std::future<decltype(f(0, rest...))> {
        using ReturnType = decltype(f(0, rest...));
        
        std::string task_id = generate_uuid();
        auto task_info = std::make_shared<TaskInfo<ReturnType>>();
        task_info->task_id = task_id;
        task_info->status = TaskStatus::PENDING;
        task_info->timeout_ms = timeout_ms;
        
        auto pck = std::make_shared<std::packaged_task<ReturnType(int)>>(
            std::bind(std::forward<F>(f), std::placeholders::_1, std::forward<Rest>(rest)...)
        );
        
        auto future = pck->get_future();
        task_info->future = std::move(future);
        
        auto _f = new std::function<void(int id)>([this, task_id, pck, task_info](int id) {
            this->execute_task(id, task_id, pck, task_info);
        });
        
        { 
            std::lock_guard<std::mutex> lock(this->tasks_mutex);
            this->tasks[task_id] = task_info;
        }
        
        this->q.push(_f);
        
        this->log(LogLevel::INFO, std::this_thread::get_id(), task_id, "Task submitted");
        
        // 更新统计信息
        std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
        this->stats.pending_tasks++;
        
        std::unique_lock<std::mutex> lock(this->mutex);
        this->cv.notify_one();
        
        return task_info->future;
    }

    template<typename F>
    auto push_with_timeout(int timeout_ms, F && f) ->std::future<decltype(f(0))> {
        using ReturnType = decltype(f(0));
        
        std::string task_id = generate_uuid();
        auto task_info = std::make_shared<TaskInfo<ReturnType>>();
        task_info->task_id = task_id;
        task_info->status = TaskStatus::PENDING;
        task_info->timeout_ms = timeout_ms;
        
        auto pck = std::make_shared<std::packaged_task<ReturnType(int)>>(std::forward<F>(f));
        
        auto future = pck->get_future();
        task_info->future = std::move(future);
        
        auto _f = new std::function<void(int id)>([this, task_id, pck, task_info](int id) {
            this->execute_task(id, task_id, pck, task_info);
        });
        
        { 
            std::lock_guard<std::mutex> lock(this->tasks_mutex);
            this->tasks[task_id] = task_info;
        }
        
        this->q.push(_f);
        
        this->log(LogLevel::INFO, std::this_thread::get_id(), task_id, "Task submitted");
        
        // 更新统计信息
        std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
        this->stats.pending_tasks++;
        
        std::unique_lock<std::mutex> lock(this->mutex);
        this->cv.notify_one();
        
        return task_info->future;
    }

    template<typename F, typename... Rest>
    std::pair<std::string, std::future<decltype(f(0, rest...))>> push_with_timeout_and_id(int timeout_ms, F && f, Rest&&... rest) {
        using ReturnType = decltype(f(0, rest...));
        
        std::string task_id = generate_uuid();
        auto task_info = std::make_shared<TaskInfo<ReturnType>>();
        task_info->task_id = task_id;
        task_info->status = TaskStatus::PENDING;
        task_info->timeout_ms = timeout_ms;
        
        auto pck = std::make_shared<std::packaged_task<ReturnType(int)>>(
            std::bind(std::forward<F>(f), std::placeholders::_1, std::forward<Rest>(rest)...)
        );
        
        auto future = pck->get_future();
        task_info->future = std::move(future);
        
        auto _f = new std::function<void(int id)>([this, task_id, pck, task_info](int id) {
            this->execute_task(id, task_id, pck, task_info);
        });
        
        { 
            std::lock_guard<std::mutex> lock(this->tasks_mutex);
            this->tasks[task_id] = task_info;
        }
        
        this->q.push(_f);
        
        this->log(LogLevel::INFO, std::this_thread::get_id(), task_id, "Task submitted");
        
        // 更新统计信息
        std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
        this->stats.pending_tasks++;
        
        std::unique_lock<std::mutex> lock(this->mutex);
        this->cv.notify_one();
        
        return {task_id, task_info->future};
    }

    template<typename F>
    std::pair<std::string, std::future<decltype(f(0))>> push_with_timeout_and_id(int timeout_ms, F && f) {
        using ReturnType = decltype(f(0));
        
        std::string task_id = generate_uuid();
        auto task_info = std::make_shared<TaskInfo<ReturnType>>();
        task_info->task_id = task_id;
        task_info->status = TaskStatus::PENDING;
        task_info->timeout_ms = timeout_ms;
        
        auto pck = std::make_shared<std::packaged_task<ReturnType(int)>>(std::forward<F>(f));
        
        auto future = pck->get_future();
        task_info->future = std::move(future);
        
        auto _f = new std::function<void(int id)>([this, task_id, pck, task_info](int id) {
            this->execute_task(id, task_id, pck, task_info);
        });
        
        { 
            std::lock_guard<std::mutex> lock(this->tasks_mutex);
            this->tasks[task_id] = task_info;
        }
        
        this->q.push(_f);
        
        this->log(LogLevel::INFO, std::this_thread::get_id(), task_id, "Task submitted");
        
        std::unique_lock<std::mutex> lock(this->mutex);
        this->cv.notify_one();
        
        return {task_id, task_info->future};
    }

    bool cancel_task(const std::string &task_id) {
        std::lock_guard<std::mutex> lock(this->tasks_mutex);
        auto it = this->tasks.find(task_id);
        if (it != this->tasks.end()) {
            auto task_info = std::static_pointer_cast<BaseTaskInfo>(it->second);
            if (task_info->status == TaskStatus::PENDING) {
                task_info->status = TaskStatus::CANCELLED;
                this->log(LogLevel::WARN, std::this_thread::get_id(), task_id, "Task cancelled");
                
                std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
                this->stats.cancelled_tasks++;
                this->stats.pending_tasks--;
                
                return true;
            }
        }
        return false;
    }

    TaskStatus get_task_status(const std::string &task_id) {
        std::lock_guard<std::mutex> lock(this->tasks_mutex);
        auto it = this->tasks.find(task_id);
        if (it != this->tasks.end()) {
            auto task_info = std::static_pointer_cast<BaseTaskInfo>(it->second);
            return task_info->status;
        }
        return TaskStatus::CANCELLED;
    }

    void set_exception_handler(std::function<void (const TaskException &)> handler) {
        std::lock_guard<std::mutex> lock(this->exception_handler_mutex);
        this->exception_handler = handler;
    }

    ThreadPoolStats get_stats() {
        std::lock_guard<std::mutex> lock(this->stats_mutex);
        return this->stats;
    }

    void set_log_level(LogLevel level) {
        std::lock_guard<std::mutex> lock(this->log_mutex);
        this->log_level = level;
    }

private:
    struct BaseTaskInfo {
        std::string task_id;
        TaskStatus status;
        int timeout_ms;
        std::chrono::system_clock::time_point start_time;
        std::chrono::system_clock::time_point end_time;
    };

    template<typename ReturnType>
    struct TaskInfo : BaseTaskInfo {
        std::future<ReturnType> future;
    };

    thread_pool(const thread_pool &);
    thread_pool(thread_pool &&);
    thread_pool & operator=(const thread_pool &);
    thread_pool & operator=(thread_pool &&);

    void log(LogLevel level, std::thread::id thread_id, const std::string& task_id, const std::string& message) {
        std::lock_guard<std::mutex> lock(this->log_mutex);
        if (level < this->log_level) {
            return;
        }
        
        std::string level_str;
        switch(level) {
            case LogLevel::INFO: level_str = "INFO"; break;
            case LogLevel::WARN: level_str = "WARN"; break;
            case LogLevel::ERROR: level_str = "ERROR"; break;
        }
        
        std::cout << "[" << get_timestamp() << "] "
                  << "[" << level_str << "] "
                  << "[" << thread_id << "] "
                  << "[" << task_id << "] "
                  << message << std::endl;
    }

    void handle_exception(const std::string& task_id, std::thread::id thread_id, const std::exception_ptr& eptr) {
        TaskException ex;
        ex.task_id = task_id;
        ex.thread_id = thread_id;
        ex.timestamp = std::chrono::system_clock::now();
        
        try {
            if (eptr) {
                std::rethrow_exception(eptr);
            }
        } catch (const TaskTimeoutException& e) {
            ex.exception_type = "TaskTimeoutException";
            ex.message = e.what();
        } catch (const TaskCancelledException& e) {
            ex.exception_type = "TaskCancelledException";
            ex.message = e.what();
        } catch (const std::bad_alloc& e) {
            ex.exception_type = "bad_alloc";
            ex.message = e.what();
        } catch (const std::bad_cast& e) {
            ex.exception_type = "bad_cast";
            ex.message = e.what();
        } catch (const std::bad_typeid& e) {
            ex.exception_type = "bad_typeid";
            ex.message = e.what();
        } catch (const std::bad_exception& e) {
            ex.exception_type = "bad_exception";
            ex.message = e.what();
        } catch (const std::runtime_error& e) {
            ex.exception_type = "runtime_error";
            ex.message = e.what();
        } catch (const std::exception& e) {
            ex.exception_type = "std::exception";
            ex.message = e.what();
        } catch (...) {
            ex.exception_type = "unknown_exception";
            ex.message = "Unknown exception occurred";
        }
        
        this->log(LogLevel::ERROR, thread_id, task_id, ex.message);
        
        std::lock_guard<std::mutex> lock(this->exception_handler_mutex);
        if (this->exception_handler) {
            this->exception_handler(ex);
        }
    }

    template<typename ReturnType>
    void execute_task(int thread_id, const std::string& task_id, 
                      const std::shared_ptr<std::packaged_task<ReturnType(int)>>& pck,
                      const std::shared_ptr<TaskInfo<ReturnType>>& task_info) {
        std::thread::id current_thread_id = std::this_thread::get_id();
        
        { 
            std::lock_guard<std::mutex> lock(this->tasks_mutex);
            auto it = this->tasks.find(task_id);
            if (it == this->tasks.end()) {
                return;
            }
            auto base_task_info = std::static_pointer_cast<BaseTaskInfo>(it->second);
            if (base_task_info->status == TaskStatus::CANCELLED) {
                // 任务已被取消，更新统计信息
                std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
                this->stats.pending_tasks--;
                return;
            }
            base_task_info->status = TaskStatus::RUNNING;
            base_task_info->start_time = std::chrono::system_clock::now();
        }
        
        this->log(LogLevel::INFO, current_thread_id, task_id, "Task started execution");
        
        std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
        this->stats.running_tasks++;
        this->stats.pending_tasks--;
        stats_lock.unlock();
        
        bool timed_out = false;
        bool cancelled = false;
        std::exception_ptr eptr;
        
        try {
            if (task_info->timeout_ms > 0) {
                auto task_func = [pck, thread_id, task_id]() {
                    try {
                        (*pck)(thread_id);
                    } catch (...) {
                        // 捕获任务内部异常并设置到packaged_task中
                        std::exception_ptr e = std::current_exception();
                        *pck = std::packaged_task<ReturnType(int)>([e](int) {
                            std::rethrow_exception(e);
                        });
                    }
                };
                
                std::thread task_thread(task_func);
                if (task_thread.joinable()) {
                    if (task_thread.wait_for(std::chrono::milliseconds(task_info->timeout_ms)) == std::future_status::timeout) {
                        timed_out = true;
                        task_thread.detach();
                        // 设置超时异常到packaged_task中
                        *pck = std::packaged_task<ReturnType(int)>([task_id](int) {
                            throw TaskTimeoutException(task_id);
                        });
                        (*pck)(thread_id); // 触发异常设置
                    } else {
                        task_thread.join();
                    }
                }
            } else {
                (*pck)(thread_id);
            }
        } catch (...) {
            eptr = std::current_exception();
            try {
                std::rethrow_exception(eptr);
            } catch (const TaskTimeoutException&) {
                timed_out = true;
            } catch (const TaskCancelledException&) {
                cancelled = true;
            }
        }
        
        { 
            std::lock_guard<std::mutex> lock(this->tasks_mutex);
            auto it = this->tasks.find(task_id);
            if (it != this->tasks.end()) {
                auto base_task_info = std::static_pointer_cast<BaseTaskInfo>(it->second);
                base_task_info->end_time = std::chrono::system_clock::now();
                
                if (timed_out) {
                    base_task_info->status = TaskStatus::TIMED_OUT;
                    this->log(LogLevel::WARN, current_thread_id, task_id, "Task timed out");
                    
                    std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
                    this->stats.timed_out_tasks++;
                } else if (cancelled) {
                    base_task_info->status = TaskStatus::CANCELLED;
                    this->log(LogLevel::WARN, current_thread_id, task_id, "Task cancelled");
                    
                    // 设置取消异常到packaged_task中
                    *pck = std::packaged_task<ReturnType(int)>([task_id](int) {
                        throw TaskCancelledException(task_id);
                    });
                    (*pck)(thread_id); // 触发异常设置
                    
                    std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
                    this->stats.cancelled_tasks++;
                } else if (eptr) {
                    base_task_info->status = TaskStatus::EXCEPTION;
                    this->handle_exception(task_id, current_thread_id, eptr);
                    
                    std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
                    this->stats.exception_tasks++;
                } else {
                    base_task_info->status = TaskStatus::COMPLETED;
                    this->log(LogLevel::INFO, current_thread_id, task_id, "Task completed successfully");
                    
                    std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
                    this->stats.completed_tasks++;
                }
                
                // 任务完成后从映射中移除，避免内存泄漏
                this->tasks.erase(it);
            }
        }
        
        std::lock_guard<std::mutex> stats_lock(this->stats_mutex);
        this->stats.running_tasks--;
    }

    void set_thread(int i) {
        std::shared_ptr<std::atomic<bool>> flag(this->flags[i]);
        auto f = [this, i, flag]() {
            std::atomic<bool> & _flag = *flag;
            std::function<void(int id)> * _f;
            bool isPop = this->q.pop(_f);
            while (true) {
                while (isPop) {
                    std::unique_ptr<std::function<void(int id)>> func(_f);
                    (*_f)(i);

                    if (_flag)
                        return;
                    else
                        isPop = this->q.pop(_f);
                }

                std::unique_lock<std::mutex> lock(this->mutex);
                ++this->nWaiting;
                this->cv.wait(lock, [this, &_f, &isPop, &_flag](){ 
                    isPop = this->q.pop(_f); 
                    return isPop || this->isDone || _flag; 
                });
                --this->nWaiting;

                if (!isPop)
                    return;
            }
        };
        this->threads[i].reset(new std::thread(f));
    }

    void init() { 
        this->nWaiting = 0; 
        this->isStop = false; 
        this->isDone = false;
        this->log_level = LogLevel::INFO;
        this->stats = {0, 0, 0, 0, 0, 0};
    }

    std::vector<std::unique_ptr<std::thread>> threads;
    std::vector<std::shared_ptr<std::atomic<bool>>> flags;
    mutable boost::lockfree::queue<std::function<void(int id)> *> q;
    std::atomic<bool> isDone;
    std::atomic<bool> isStop;
    std::atomic<int> nWaiting;

    std::mutex mutex;
    std::condition_variable cv;
    
    std::unordered_map<std::string, std::shared_ptr<BaseTaskInfo>> tasks;
    std::mutex tasks_mutex;
    
    std::function<void(const TaskException&)> exception_handler;
    std::mutex exception_handler_mutex;
    
    ThreadPoolStats stats;
    std::mutex stats_mutex;
    
    LogLevel log_level;
    std::mutex log_mutex;
};

}

#endif // __ctpl_enhanced_thread_pool_H__