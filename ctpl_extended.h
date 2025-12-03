/*********************************************************
 *
 *  Copyright (C) 2014 by Vitaliy Vitsentiy
 *  Extended by [Your Name] in 2024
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

#ifndef __ctpl_extended_thread_pool_H__
#define __ctpl_extended_thread_pool_H__

#include <functional>
#include <thread>
#include <atomic>
#include <vector>
#include <memory>
#include <exception>
#include <future>
#include <mutex>
#include <queue>
#include <string>
#include <chrono>
#include <map>
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <tuple>

// thread pool to run user's functors with signature
//      ret func(int id, other_params)
// where id is the index of the thread that runs the functor
// ret is some return type

namespace ctpl {

    // Task status enum
    enum class TaskStatus {
        WAITING,
        EXECUTING,
        COMPLETED,
        TIMEOUT,
        CANCELLED,
        EXCEPTION
    };

    // Log level enum
    enum class LogLevel {
        OFF,
        ERROR,
        WARN,
        INFO
    };

    // Task exception structure
    struct TaskException {
        std::string task_id;
        int thread_id;
        std::string exception_type;
        std::string exception_message;
        std::chrono::system_clock::time_point timestamp;
        TaskStatus task_status;
    };

    // Thread pool statistics
    struct ThreadPoolStats {
        size_t waiting_tasks;
        size_t executing_tasks;
        size_t completed_tasks;
        size_t timeout_tasks;
        size_t cancelled_tasks;
        size_t exception_tasks;
    };

    namespace detail {
        
        // Generate UUID for tasks
        std::string generate_uuid() {
            static std::atomic<uint64_t> counter = 0;
            uint64_t id = ++counter;
            std::stringstream ss;
            ss << std::hex << std::setw(16) << std::setfill('0') << id;
            return ss.str();
        }

        // Get current time as string
        std::string get_current_time() {
            auto now = std::chrono::system_clock::now();
            auto time_t_now = std::chrono::system_clock::to_time_t(now);
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
            std::stringstream ss;
            ss << std::put_time(std::localtime(&time_t_now), "%Y-%m-%d %H:%M:%S") << "." << std::setw(3) << std::setfill('0') << ms.count();
            return ss.str();
        }

        // Queue with thread safety
        template <typename T>
        class Queue {
        public:
            bool push(T const & value) {
                std::unique_lock<std::mutex> lock(this->mutex);
                this->q.push(value);
                return true;
            }
            
            bool pop(T & v) {
                std::unique_lock<std::mutex> lock(this->mutex);
                if (this->q.empty())
                    return false;
                v = this->q.front();
                this->q.pop();
                return true;
            }
            
            bool empty() {
                std::unique_lock<std::mutex> lock(this->mutex);
                return this->q.empty();
            }
            
            size_t size() {
                std::unique_lock<std::mutex> lock(this->mutex);
                return this->q.size();
            }
            
private:
            std::queue<T> q;
            std::mutex mutex;
        };
    }

    class thread_pool {

    public:

        thread_pool() { this->init(); }
        thread_pool(int nThreads) { this->init(); this->resize(nThreads); }

        // the destructor waits for all the functions in the queue to be finished
        ~thread_pool() {
            this->stop(true);
        }

        // get the number of running threads in the pool
        int size() { return static_cast<int>(this->threads.size()); }

        // number of idle threads
        int n_idle() { return this->nWaiting; }
        std::thread & get_thread(int i) { return *this->threads[i]; }

        // change the number of threads in the pool
        // should be called from one thread, otherwise be careful to not interleave, also with this->stop()
        // nThreads must be >= 0
        void resize(int nThreads) {
            if (!this->isStop && !this->isDone) {
                int oldNThreads = static_cast<int>(this->threads.size());
                if (oldNThreads <= nThreads) {  // if the number of threads is increased
                    this->threads.resize(nThreads);
                    this->flags.resize(nThreads);

                    for (int i = oldNThreads; i < nThreads; ++i) {
                        this->flags[i] = std::make_shared<std::atomic<bool>>(false);
                        this->set_thread(i);
                    }
                }
                else {  // the number of threads is decreased
                    for (int i = oldNThreads - 1; i >= nThreads; --i) {
                        *this->flags[i] = true;  // this thread will finish
                        this->threads[i]->detach();
                    }
                    {
                        // stop the detached threads that were waiting
                        std::unique_lock<std::mutex> lock(this->mutex);
                        this->cv.notify_all();
                    }
                    this->threads.resize(nThreads);  // safe to delete because the threads are detached
                    this->flags.resize(nThreads);  // safe to delete because the threads have copies of shared_ptr of the flags, not originals
                }
            }
        }

        // empty the queue
        void clear_queue() {
            std::function<void(int id)> * _f;
            while (this->q.pop(_f)) {
                delete _f; // empty the queue
            }
            
            // Clear task map and update stats
            std::unique_lock<std::mutex> lock(this->task_map_mutex);
            for (const auto &entry : this->task_map) {
                auto task_info = entry.second;
                if (task_info->status == TaskStatus::WAITING) {
                    task_info->status = TaskStatus::CANCELLED;
                    task_info->end_time = std::chrono::system_clock::now();
                    ++this->stats.cancelled_tasks;
                    
                    // Log task cancellation
                    this->log(LogLevel::WARN, std::this_thread::get_id(), task_info->id, "Task cancelled due to queue clear");
                }
            }
            this->task_map.clear();
        }

        // pops a functional wrapper to the original function
        std::function<void(int)> pop() {
            std::function<void(int id)> * _f = nullptr;
            this->q.pop(_f);
            std::unique_ptr<std::function<void(int id)>> func(_f); // at return, delete the function even if an exception occurred
            std::function<void(int)> f;
            if (_f)
                f = *_f;
            return f;
        }

        // wait for all computing threads to finish and stop all threads
        // may be called asynchronously to not pause the calling thread while waiting
        // if isWait == true, all the functions in the queue are run, otherwise the queue is cleared without running the functions
        void stop(bool isWait = false) {
            if (!isWait) {
                if (this->isStop)
                    return;
                this->isStop = true;
                for (int i = 0, n = this->size(); i < n; ++i) {
                    *this->flags[i] = true;  // command the threads to stop
                }
                this->clear_queue();  // empty the queue
            }
            else {
                if (this->isDone || this->isStop)
                    return;
                this->isDone = true;  // give the waiting threads a command to finish
            }
            {
                std::unique_lock<std::mutex> lock(this->mutex);
                this->cv.notify_all();  // stop all waiting threads
            }
            for (int i = 0; i < static_cast<int>(this->threads.size()); ++i) {  // wait for the computing threads to finish
                    if (this->threads[i]->joinable())
                        this->threads[i]->join();
            }
            // if there were no threads in the pool but some functors in the queue, the functors are not deleted by the threads
            // therefore delete them here
            this->clear_queue();
            this->threads.clear();
            this->flags.clear();
        }

        // Original push method (backward compatibility)
        template<typename F, typename... Rest>
        auto push(F && f, Rest&&... rest) ->std::future<decltype(f(0, rest...))> {
            return this->push_with_timeout(-1, std::forward<F>(f), std::forward<Rest>(rest)...);
        }

        // Original push method (backward compatibility)
        template<typename F>
        auto push(F && f) ->std::future<decltype(f(0))> {
            return this->push_with_timeout(-1, std::forward<F>(f));
        }

        // Push method with timeout
        template<typename F, typename... Rest>
        auto push_with_timeout(int timeout_ms, F && f, Rest&&... rest) ->std::future<decltype(f(0, rest...))> {
            using ReturnType = decltype(f(0, rest...));
            
            // Create task info
            std::string task_id = detail::generate_uuid();
            auto task_info = std::make_shared<TaskInfo<ReturnType>>();
            task_info->id = task_id;
            task_info->status = TaskStatus::WAITING;
            task_info->timeout_ms = timeout_ms;
            task_info->submit_time = std::chrono::system_clock::now();
            
            // Create packaged task
            auto pck = std::make_shared<std::packaged_task<ReturnType(int)>>( 
                std::bind(std::forward<F>(f), std::placeholders::_1, std::forward<Rest>(rest)...) 
            );
            
            task_info->future = pck->get_future();
            
            // Add task to task map
            {
                std::unique_lock<std::mutex> lock(this->task_map_mutex);
                this->task_map[task_id] = task_info;
            }
            
            // Log task submission
            this->log(LogLevel::INFO, std::this_thread::get_id(), task_id, "Task submitted");
            
            // Create task wrapper
            auto _f = new std::function<void(int id)>([this, task_info, pck](int thread_id) {
                this->execute_task<ReturnType>(thread_id, task_info, pck);
            });
            
            this->q.push(_f);
            std::unique_lock<std::mutex> lock(this->mutex);
            this->cv.notify_one();
            
            return task_info->future;
        }

        // Push method with timeout (no additional parameters)
        template<typename F>
        auto push_with_timeout(int timeout_ms, F && f) ->std::future<decltype(f(0))> {
            using ReturnType = decltype(f(0));
            
            // Create task info
            std::string task_id = detail::generate_uuid();
            auto task_info = std::make_shared<TaskInfo<ReturnType>>();
            task_info->id = task_id;
            task_info->status = TaskStatus::WAITING;
            task_info->timeout_ms = timeout_ms;
            task_info->submit_time = std::chrono::system_clock::now();
            
            // Create packaged task
            auto pck = std::make_shared<std::packaged_task<ReturnType(int)>>(std::forward<F>(f));
            
            task_info->future = pck->get_future();
            
            // Add task to task map
            {
                std::unique_lock<std::mutex> lock(this->task_map_mutex);
                this->task_map[task_id] = task_info;
            }
            
            // Log task submission
            this->log(LogLevel::INFO, std::this_thread::get_id(), task_id, "Task submitted");
            
            // Create task wrapper
            auto _f = new std::function<void(int id)>([this, task_info, pck](int thread_id) {
                this->execute_task<ReturnType>(thread_id, task_info, pck);
            });
            
            this->q.push(_f);
            std::unique_lock<std::mutex> lock(this->mutex);
            this->cv.notify_one();
            
            return task_info->future;
        }

        // Cancel task by ID
        bool cancel_task(const std::string &task_id) {
            std::unique_lock<std::mutex> lock(this->task_map_mutex);
            
            auto it = this->task_map.find(task_id);
            if (it == this->task_map.end()) {
                return false;
            }
            
            auto task_info = it->second;
            
            // Check if task is already executing or completed
            if (task_info->status != TaskStatus::WAITING) {
                return false;
            }
            
            // Mark task as cancelled
            task_info->status = TaskStatus::CANCELLED;
            task_info->cancel_requested = true;
            
            // Log task cancellation
            this->log(LogLevel::WARN, std::this_thread::get_id(), task_id, "Task cancelled");
            
            // Increment cancelled tasks count
            ++this->stats.cancelled_tasks;
            
            return true;
        }

        // Get task status by ID
        TaskStatus get_task_status(const std::string &task_id) {
            std::unique_lock<std::mutex> lock(this->task_map_mutex);
            
            auto it = this->task_map.find(task_id);
            if (it == this->task_map.end()) {
                throw std::invalid_argument("Task ID not found");
            }
            
            return it->second->status;
        }

        // Set global exception handler
        void set_exception_handler(std::function<void(const TaskException &)> handler) {
            std::unique_lock<std::mutex> lock(this->exception_handler_mutex);
            this->exception_handler = handler;
        }

        // Get thread pool statistics
        ThreadPoolStats get_stats() {
            std::unique_lock<std::mutex> lock(this->stats_mutex);
            return this->stats;
        }

        // Set log level
        void set_log_level(LogLevel level) {
            this->log_level = level;
        }

        // Set custom log function
        void set_log_function(std::function<void(LogLevel, const std::string &)> log_func) {
            std::unique_lock<std::mutex> lock(this->log_mutex);
            this->custom_log_func = log_func;
        }

    private:

        // Task information structure
        template<typename T>
        struct TaskInfo {
            std::string id;
            TaskStatus status;
            int timeout_ms;
            bool cancel_requested;
            std::chrono::system_clock::time_point submit_time;
            std::chrono::system_clock::time_point start_time;
            std::chrono::system_clock::time_point end_time;
            std::future<T> future;
            std::shared_ptr<std::atomic<bool>> stop_flag;
        };

        // Base task info for task map
        struct BaseTaskInfo {
            virtual ~BaseTaskInfo() = default;
            std::string id;
            TaskStatus status;
            bool cancel_requested;
        };

        // Deleted copy and move constructors
        thread_pool(const thread_pool &) = delete;
        thread_pool(thread_pool &&) = delete;
        thread_pool & operator=(const thread_pool &) = delete;
        thread_pool & operator=(thread_pool &&) = delete;

        // Execute task with timeout and exception handling
        template<typename ReturnType>
        void execute_task(int thread_id, std::shared_ptr<TaskInfo<ReturnType>> task_info, std::shared_ptr<std::packaged_task<ReturnType(int)>> pck) {
            // Check if task was cancelled before execution
                {
                    std::unique_lock<std::mutex> lock(this->task_map_mutex);
                    if (task_info->cancel_requested) {
                        task_info->status = TaskStatus::CANCELLED;
                        task_info->end_time = std::chrono::system_clock::now();
                        
                        // Set exception in future
                        try {
                            throw std::runtime_error("Task cancelled");
                        } catch (...) {
                            pck->set_exception(std::current_exception());
                        }
                        
                        // Remove task from task map to free memory
                        this->task_map.erase(task_info->id);
                        
                        return;
                    }
                    
                    // Mark task as executing
                    task_info->status = TaskStatus::EXECUTING;
                    task_info->start_time = std::chrono::system_clock::now();
                    ++this->stats.executing_tasks;
                }
            
            // Log task start
            this->log(LogLevel::INFO, std::this_thread::get_id(), task_info->id, "Task started execution");
            
            bool timed_out = false;
            
            try {
                if (task_info->timeout_ms > 0) {
                    // Execute task with timeout
                    auto future = std::async(std::launch::async, [pck, thread_id]() {
                        return (*pck)(thread_id);
                    });
                    
                    auto timeout = std::chrono::milliseconds(task_info->timeout_ms);
                    auto result = future.wait_for(timeout);
                    
                    if (result == std::future_status::timeout) {
                        timed_out = true;
                        this->log(LogLevel::WARN, std::this_thread::get_id(), task_info->id, "Task execution timed out");
                        
                        // Mark task as timeout
                        {
                            std::unique_lock<std::mutex> lock(this->task_map_mutex);
                            task_info->status = TaskStatus::TIMEOUT;
                            task_info->end_time = std::chrono::system_clock::now();
                            --this->stats.executing_tasks;
                            ++this->stats.timeout_tasks;
                            // Remove task from task map to free memory
                            this->task_map.erase(task_info->id);
                        }
                        
                        // Set timeout exception
                        try {
                            throw std::runtime_error("Task execution timed out");
                        } catch (...) {
                            pck->set_exception(std::current_exception());
                        }
                        
                        // Notify exception handler
                        this->notify_exception_handler(thread_id, task_info->id, TaskStatus::TIMEOUT, "Timeout", "Task execution timed out");
                    } else {
                        // Task completed successfully
                        future.get(); // Propagate any exceptions from task
                        
                        // Mark task as completed
                        {
                            std::unique_lock<std::mutex> lock(this->task_map_mutex);
                            task_info->status = TaskStatus::COMPLETED;
                            task_info->end_time = std::chrono::system_clock::now();
                            --this->stats.executing_tasks;
                            ++this->stats.completed_tasks;
                            // Remove task from task map to free memory
                            this->task_map.erase(task_info->id);
                        }
                        
                        // Log task completion
                        this->log(LogLevel::INFO, std::this_thread::get_id(), task_info->id, "Task completed successfully");
                    }
                } else {
                    // Execute task without timeout
                    (*pck)(thread_id);
                    
                    // Mark task as completed
                    {
                        std::unique_lock<std::mutex> lock(this->task_map_mutex);
                        task_info->status = TaskStatus::COMPLETED;
                        task_info->end_time = std::chrono::system_clock::now();
                        --this->stats.executing_tasks;
                        ++this->stats.completed_tasks;
                    }
                    
                    // Log task completion
                    this->log(LogLevel::INFO, std::this_thread::get_id(), task_info->id, "Task completed successfully");
                }
            } catch (const std::exception &e) {
                // Handle std::exception
                std::string exception_type = typeid(e).name();
                std::string exception_message = e.what();
                
                // Mark task as exception
                {
                    std::unique_lock<std::mutex> lock(this->task_map_mutex);
                    task_info->status = TaskStatus::EXCEPTION;
                    task_info->end_time = std::chrono::system_clock::now();
                    --this->stats.executing_tasks;
                    ++this->stats.exception_tasks;
                    // Remove task from task map to free memory
                    this->task_map.erase(task_info->id);
                }
                
                // Log exception
                this->log(LogLevel::ERROR, std::this_thread::get_id(), task_info->id, "Task exception: " + exception_type + ": " + exception_message);
                
                // Notify exception handler
                this->notify_exception_handler(thread_id, task_info->id, TaskStatus::EXCEPTION, exception_type, exception_message);
                
                // Rethrow exception to future
                if (!timed_out) {
                    try {
                        throw;
                    } catch (...) {
                        pck->set_exception(std::current_exception());
                    }
                }
            } catch (...) {
                // Handle unknown exceptions
                std::string exception_type = "Unknown exception";
                std::string exception_message = "An unknown exception occurred";
                
                // Mark task as exception
                {
                    std::unique_lock<std::mutex> lock(this->task_map_mutex);
                    task_info->status = TaskStatus::EXCEPTION;
                    task_info->end_time = std::chrono::system_clock::now();
                    --this->stats.executing_tasks;
                    ++this->stats.exception_tasks;
                    // Remove task from task map to free memory
                    this->task_map.erase(task_info->id);
                }
                
                // Log exception
                this->log(LogLevel::ERROR, std::this_thread::get_id(), task_info->id, "Task exception: " + exception_type + ": " + exception_message);
                
                // Notify exception handler
                this->notify_exception_handler(thread_id, task_info->id, TaskStatus::EXCEPTION, exception_type, exception_message);
                
                // Rethrow exception to future
                if (!timed_out) {
                    try {
                        throw;
                    } catch (...) {
                        pck->set_exception(std::current_exception());
                    }
                }
            }
        }

        // Notify exception handler
        void notify_exception_handler(int thread_id, const std::string &task_id, TaskStatus status, const std::string &exception_type, const std::string &exception_message) {
            std::unique_lock<std::mutex> lock(this->exception_handler_mutex);
            
            if (this->exception_handler) {
                TaskException task_exception;
                task_exception.task_id = task_id;
                task_exception.thread_id = thread_id;
                task_exception.exception_type = exception_type;
                task_exception.exception_message = exception_message;
                task_exception.timestamp = std::chrono::system_clock::now();
                task_exception.task_status = status;
                
                this->exception_handler(task_exception);
            }
        }

        // Log message
        void log(LogLevel level, std::thread::id thread_id, const std::string &task_id, const std::string &message) {
            if (level > this->log_level) {
                return;
            }
            
            std::string level_str;
            switch (level) {
                case LogLevel::ERROR: level_str = "ERROR"; break;
                case LogLevel::WARN: level_str = "WARN"; break;
                case LogLevel::INFO: level_str = "INFO"; break;
                default: level_str = "";
            }
            
            std::stringstream ss;
            ss << "[" << detail::get_current_time() << "] [" << level_str << "] [" << thread_id << "] [" << task_id << "] " << message;
            
            std::unique_lock<std::mutex> lock(this->log_mutex);
            if (this->custom_log_func) {
                this->custom_log_func(level, ss.str());
            } else {
                // Default log to std::cout
                std::cout << ss.str() << std::endl;
            }
        }

        // Set up thread
        void set_thread(int i) {
            std::shared_ptr<std::atomic<bool>> flag(this->flags[i]); // a copy of the shared ptr to the flag
            auto f = [this, i, flag/* a copy of the shared ptr to the flag */]() {
                std::atomic<bool> & _flag = *flag;
                std::function<void(int id)> * _f;
                bool isPop = this->q.pop(_f);
                while (true) {
                    while (isPop) {  // if there is anything in the queue
                        std::unique_ptr<std::function<void(int id)>> func(_f); // at return, delete the function even if an exception occurred
                        (*_f)(i);
                        if (_flag)
                            return;  // the thread is wanted to stop, return even if the queue is not empty yet
                        else
                            isPop = this->q.pop(_f);
                    }
                    // the queue is empty here, wait for the next command
                    std::unique_lock<std::mutex> lock(this->mutex);
                    ++this->nWaiting;
                    this->cv.wait(lock, [this, &_f, &isPop, &_flag](){ isPop = this->q.pop(_f); return isPop || this->isDone || _flag; });
                    --this->nWaiting;
                    if (!isPop)
                        return;  // if the queue is empty and this->isDone == true or *flag then return
                }
            };
            this->threads[i].reset(new std::thread(f)); // compiler may not support std::make_unique()
        }

        // Initialize thread pool
        void init() {
            this->nWaiting = 0;
            this->isStop = false;
            this->isDone = false;
            this->log_level = LogLevel::INFO;
            
            // Initialize statistics
            this->stats.waiting_tasks = 0;
            this->stats.executing_tasks = 0;
            this->stats.completed_tasks = 0;
            this->stats.timeout_tasks = 0;
            this->stats.cancelled_tasks = 0;
            this->stats.exception_tasks = 0;
        }

        std::vector<std::unique_ptr<std::thread>> threads;
        std::vector<std::shared_ptr<std::atomic<bool>>> flags;
        detail::Queue<std::function<void(int id)> *> q;
        std::atomic<bool> isDone;
        std::atomic<bool> isStop;
        std::atomic<int> nWaiting;  // how many threads are waiting

        std::mutex mutex;
        std::condition_variable cv;

        // Task management
        std::map<std::string, std::shared_ptr<BaseTaskInfo>> task_map;
        std::mutex task_map_mutex;

        // Exception handling
        std::function<void(const TaskException &)> exception_handler;
        std::mutex exception_handler_mutex;

        // Statistics
        ThreadPoolStats stats;
        std::mutex stats_mutex;

        // Logging
        LogLevel log_level;
        std::function<void(LogLevel, const std::string &)> custom_log_func;
        std::mutex log_mutex;
    };

} // namespace ctpl

#endif // __ctpl_extended_thread_pool_H__
