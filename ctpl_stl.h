/*********************************************************
* 
*  Copyright (C) 2014 by Vitaliy Vitsentiy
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


#ifndef __ctpl_stl_thread_pool_H__
#define __ctpl_stl_thread_pool_H__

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
#include <unordered_map>
#include <sstream>
#include <type_traits>
#include <uuid/uuid.h>


// thread pool to run user's functors with signature
//      ret func(int id, other_params)
// where id is the index of the thread that runs the functor
// ret is some return type


namespace ctpl {

    // Task status enum
    enum class TaskStatus {
        Waiting,
        Executing,
        Completed,
        TimedOut,
        Cancelled,
        Exception
    };

    // Task exception structure
    struct TaskException {
        std::string task_id;
        int thread_id;
        std::string exception_type;
        std::string exception_description;
        std::chrono::system_clock::time_point timestamp;
    };

    // Thread pool statistics structure
    struct ThreadPoolStats {
        int waiting_tasks;
        int executing_tasks;
        int completed_tasks;
        int timed_out_tasks;
        int cancelled_tasks;
        int exception_tasks;
    };

    // Log level enum
    enum class LogLevel {
        INFO,
        WARN,
        ERROR
    };

    namespace detail {
        template <typename T>
        class Queue {
        public:
            bool push(T const & value) {
                std::unique_lock<std::mutex> lock(this->mutex);
                this->q.push(value);
                return true;
            }
            // deletes the retrieved element, do not use for non integral types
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
            while (this->q.pop(_f))
                delete _f; // empty the queue
            
            // Clear all task info
            std::unique_lock<std::mutex> lock(this->task_info_mutex);
            this->task_info.clear();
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

        // Original push methods (maintain compatibility)
        template<typename F, typename... Rest>
        auto push(F && f, Rest&&... rest) ->std::future<decltype(f(0, rest...))> {
            return this->push_with_timeout(-1, std::forward<F>(f), std::forward<Rest>(rest)...);
        }

        // run the user's function that excepts argument int - id of the running thread. returned value is templatized
        // operator returns std::future, where the user can get the result and rethrow the catched exceptins
        // Overload for push_with_handle without rest parameters
        template<typename F>
        auto push_with_handle(int timeout_ms, F && f) -> TaskHandle<decltype(f(0))> {
            return this->push_with_handle(timeout_ms, std::forward<F>(f));
        }

        // Overload for push_with_handle without timeout (default to no timeout)
        template<typename F, typename... Rest>
        auto push_with_handle(F && f, Rest&&... rest) -> TaskHandle<decltype(f(0, rest...))> {
            return this->push_with_handle(-1, std::forward<F>(f), std::forward<Rest>(rest)...);
        }

        template<typename F>
        auto push(F && f) ->std::future<decltype(f(0))> {
            return this->push_with_timeout(-1, std::forward<F>(f));
        }

        // Struct to hold task ID and future
        template<typename ResultType>
        struct TaskHandle {
            std::string task_id;
            std::future<ResultType> future;
        };

        // Push method with timeout that returns task handle
        template<typename F, typename... Rest>
        auto push_with_handle(int timeout_ms, F && f, Rest&&... rest) -> TaskHandle<decltype(f(0, rest...))> {
            using ResultType = decltype(f(0, rest...));
            
            // Generate unique task ID
            std::string task_id = this->generate_task_id();
            
            auto pck = std::make_shared<std::packaged_task<ResultType(int)>>(
                std::bind(std::forward<F>(f), std::placeholders::_1, std::forward<Rest>(rest)...) 
            );

            auto future_result = pck->get_future();
            
            // Create task wrapper with timeout and exception handling
            auto _f = new std::function<void(int id)>([this, task_id, timeout_ms, pck](int thread_id) {
                this->log(LogLevel::INFO, thread_id, task_id, "Task started");
                
                // Update task status to Executing
                { 
                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                    auto it = this->task_info.find(task_id);
                    if (it != this->task_info.end()) {
                        it->second.status = TaskStatus::Executing;
                        --this->stats.waiting_tasks;
                        ++this->stats.executing_tasks;
                    }
                }
                
                try {
                    if (timeout_ms <= 0) {
                        // No timeout, execute normally
                        (*pck)(thread_id);
                    } else {
                        // Execute with timeout
                        auto thread = std::thread([pck, thread_id]() {
                            (*pck)(thread_id);
                        });
                        
                        if (thread.joinable()) {
                            if (thread.wait_for(std::chrono::milliseconds(timeout_ms)) == std::future_status::timeout) {
                                // Task timed out
                                this->log(LogLevel::WARN, thread_id, task_id, "Task timed out");
                                
                                // Update task status and stats
                                { 
                                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                                    auto it = this->task_info.find(task_id);
                                    if (it != this->task_info.end()) {
                                        it->second.status = TaskStatus::TimedOut;
                                    }
                                }
                                --this->stats.executing_tasks;
                                ++this->stats.timed_out_tasks;
                                
                                // Detach the thread (it will continue running, but we don't care about the result)
                                thread.detach();
                                
                                // Set exception in future to indicate timeout
                                pck->set_exception(std::make_exception_ptr(std::runtime_error("Task timed out")));
                            } else {
                                // Task completed before timeout
                                thread.join();
                            }
                        }
                    }
                    
                    // Update task status to Completed if it's still Executing
                    { 
                        std::unique_lock<std::mutex> lock(this->task_info_mutex);
                        auto it = this->task_info.find(task_id);
                        if (it != this->task_info.end() && it->second.status == TaskStatus::Executing) {
                            it->second.status = TaskStatus::Completed;
                            --this->stats.executing_tasks;
                            ++this->stats.completed_tasks;
                        }
                    }
                    this->log(LogLevel::INFO, thread_id, task_id, "Task completed");
                } catch (const std::exception & e) {
                    // Handle standard exceptions
                    this->handle_task_exception(task_id, thread_id, typeid(e).name(), e.what());
                    pck->set_exception(std::current_exception());
                } catch (...) {
                    // Handle unknown exceptions
                    this->handle_task_exception(task_id, thread_id, "unknown", "Unknown exception");
                    pck->set_exception(std::current_exception());
                }
                
                // Remove task info from map
                { 
                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                    this->task_info.erase(task_id);
                }
            });
            
            // Add task info to map
            { 
                std::unique_lock<std::mutex> lock(this->task_info_mutex);
                this->task_info[task_id] = TaskInfo{TaskStatus::Waiting};
            }
            ++this->stats.waiting_tasks;
            
            // Push task to queue
            this->q.push(_f);
            
            // Notify a waiting thread
            { 
                std::unique_lock<std::mutex> lock(this->mutex);
                this->cv.notify_one();
            }
            
            // Return task handle
            return TaskHandle<ResultType>{task_id, std::move(future_result)};
        }

        // Push method with timeout
        template<typename F, typename... Rest>
        auto push_with_timeout(int timeout_ms, F && f, Rest&&... rest) ->std::future<decltype(f(0, rest...))> {
            using ResultType = decltype(f(0, rest...));
            
            // Generate unique task ID
            std::string task_id = this->generate_task_id();
            
            auto pck = std::make_shared<std::packaged_task<ResultType(int)>>(
                std::bind(std::forward<F>(f), std::placeholders::_1, std::forward<Rest>(rest)...) 
            );

            auto future_result = pck->get_future();
            
            // Create task wrapper with timeout and exception handling
            auto _f = new std::function<void(int id)>([this, task_id, timeout_ms, pck](int thread_id) {
                this->log(LogLevel::INFO, thread_id, task_id, "Task started");
                
                // Update task status to Executing
                { 
                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                    auto it = this->task_info.find(task_id);
                    if (it != this->task_info.end()) {
                        it->second.status = TaskStatus::Executing;
                        --this->stats.waiting_tasks;
                        ++this->stats.executing_tasks;
                    }
                }
                
                try {
                    if (timeout_ms <= 0) {
                        // No timeout, execute normally
                        (*pck)(thread_id);
                    } else {
                        // Execute with timeout
                        auto thread = std::thread([pck, thread_id]() {
                            (*pck)(thread_id);
                        });
                        
                        if (thread.joinable()) {
                            if (thread.wait_for(std::chrono::milliseconds(timeout_ms)) == std::future_status::timeout) {
                                // Task timed out
                                this->log(LogLevel::WARN, thread_id, task_id, "Task timed out");
                                
                                // Update task status and stats
                                { 
                                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                                    auto it = this->task_info.find(task_id);
                                    if (it != this->task_info.end()) {
                                        it->second.status = TaskStatus::TimedOut;
                                    }
                                }
                                --this->stats.executing_tasks;
                                ++this->stats.timed_out_tasks;
                                
                                // Detach the thread (it will continue running, but we don't care about the result)
                                thread.detach();
                                
                                // Set exception in future to indicate timeout
                                pck->set_exception(std::make_exception_ptr(std::runtime_error("Task timed out")));
                            } else {
                                // Task completed before timeout
                                thread.join();
                            }
                        }
                    }
                    
                    // Update task status to Completed if it's still Executing
                    { 
                        std::unique_lock<std::mutex> lock(this->task_info_mutex);
                        auto it = this->task_info.find(task_id);
                        if (it != this->task_info.end() && it->second.status == TaskStatus::Executing) {
                            it->second.status = TaskStatus::Completed;
                            --this->stats.executing_tasks;
                            ++this->stats.completed_tasks;
                        }
                    }
                    this->log(LogLevel::INFO, thread_id, task_id, "Task completed");
                } catch (const std::exception & e) {
                    // Handle standard exceptions
                    this->handle_task_exception(task_id, thread_id, typeid(e).name(), e.what());
                    pck->set_exception(std::current_exception());
                } catch (...) {
                    // Handle unknown exceptions
                    this->handle_task_exception(task_id, thread_id, "unknown", "Unknown exception");
                    pck->set_exception(std::current_exception());
                }
                
                // Remove task info from map
                { 
                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                    this->task_info.erase(task_id);
                }
            });
            
            // Add task info to map
            { 
                std::unique_lock<std::mutex> lock(this->task_info_mutex);
                this->task_info[task_id] = TaskInfo{TaskStatus::Waiting};
                ++this->stats.waiting_tasks;
            }
            
            this->q.push(_f);
            
            std::unique_lock<std::mutex> lock(this->mutex);
            this->cv.notify_one();
            
            this->log(LogLevel::INFO, -1, task_id, "Task submitted");
            
            return future_result;
        }

        // Push method with timeout (no additional arguments)
        template<typename F>
        auto push_with_timeout(int timeout_ms, F && f) ->std::future<decltype(f(0))> {
            using ResultType = decltype(f(0));
            
            // Generate unique task ID
            std::string task_id = this->generate_task_id();
            
            auto pck = std::make_shared<std::packaged_task<ResultType(int)>>(std::forward<F>(f));
            
            auto future_result = pck->get_future();
            
            // Create task wrapper with timeout and exception handling
            auto _f = new std::function<void(int id)>([this, task_id, timeout_ms, pck](int thread_id) {
                this->log(LogLevel::INFO, thread_id, task_id, "Task started");
                
                // Update task status to Executing
                { 
                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                    auto it = this->task_info.find(task_id);
                    if (it != this->task_info.end()) {
                        it->second.status = TaskStatus::Executing;
                        --this->stats.waiting_tasks;
                        ++this->stats.executing_tasks;
                    }
                }
                
                try {
                    if (timeout_ms <= 0) {
                        // No timeout, execute normally
                        (*pck)(thread_id);
                    } else {
                        // Execute with timeout
                        auto thread = std::thread([pck, thread_id]() {
                            (*pck)(thread_id);
                        });
                        
                        if (thread.joinable()) {
                            if (thread.wait_for(std::chrono::milliseconds(timeout_ms)) == std::future_status::timeout) {
                                // Task timed out
                                this->log(LogLevel::WARN, thread_id, task_id, "Task timed out");
                                
                                // Update task status and stats
                                { 
                                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                                    auto it = this->task_info.find(task_id);
                                    if (it != this->task_info.end()) {
                                        it->second.status = TaskStatus::TimedOut;
                                    }
                                }
                                --this->stats.executing_tasks;
                                ++this->stats.timed_out_tasks;
                                
                                // Detach the thread (it will continue running, but we don't care about the result)
                                thread.detach();
                                
                                // Set exception in future to indicate timeout
                                pck->set_exception(std::make_exception_ptr(std::runtime_error("Task timed out")));
                            } else {
                                // Task completed before timeout
                                thread.join();
                            }
                        }
                    }
                    
                    // Update task status to Completed if it's still Executing
                    { 
                        std::unique_lock<std::mutex> lock(this->task_info_mutex);
                        auto it = this->task_info.find(task_id);
                        if (it != this->task_info.end() && it->second.status == TaskStatus::Executing) {
                            it->second.status = TaskStatus::Completed;
                            --this->stats.executing_tasks;
                            ++this->stats.completed_tasks;
                        }
                    }
                    this->log(LogLevel::INFO, thread_id, task_id, "Task completed");
                } catch (const std::exception & e) {
                    // Handle standard exceptions
                    this->handle_task_exception(task_id, thread_id, typeid(e).name(), e.what());
                    pck->set_exception(std::current_exception());
                } catch (...) {
                    // Handle unknown exceptions
                    this->handle_task_exception(task_id, thread_id, "unknown", "Unknown exception");
                    pck->set_exception(std::current_exception());
                }
                
                // Remove task info from map
                { 
                    std::unique_lock<std::mutex> lock(this->task_info_mutex);
                    this->task_info.erase(task_id);
                }
            });
            
            // Add task info to map
            { 
                std::unique_lock<std::mutex> lock(this->task_info_mutex);
                this->task_info[task_id] = TaskInfo{TaskStatus::Waiting};
                ++this->stats.waiting_tasks;
            }
            
            this->q.push(_f);
            
            std::unique_lock<std::mutex> lock(this->mutex);
            this->cv.notify_one();
            
            this->log(LogLevel::INFO, -1, task_id, "Task submitted");
            
            return future_result;
        }

        // Task cancellation interface
        bool cancel_task(const std::string &task_id) {
            std::unique_lock<std::mutex> lock(this->task_info_mutex);
            
            auto it = this->task_info.find(task_id);
            if (it != this->task_info.end()) {
                if (it->second.status == TaskStatus::Waiting) {
                    // Task is still waiting, mark as cancelled
                    it->second.status = TaskStatus::Cancelled;
                    --this->stats.waiting_tasks;
                    ++this->stats.cancelled_tasks;
                    
                    // Remove from task info map
                    this->task_info.erase(it);
                    
                    this->log(LogLevel::INFO, -1, task_id, "Task cancelled");
                    return true;
                } else {
                    // Task is already executing or completed, cannot cancel
                    return false;
                }
            } else {
                // Task not found
                return false;
            }
        }

        // Task status query interface
        TaskStatus get_task_status(const std::string &task_id) {
            std::unique_lock<std::mutex> lock(this->task_info_mutex);
            
            auto it = this->task_info.find(task_id);
            if (it != this->task_info.end()) {
                return it->second.status;
            } else {
                // Task not found, assume it's completed or doesn't exist
                return TaskStatus::Completed;
            }
        }

        // Global exception handler registration interface
        void set_exception_handler(std::function<void (const TaskException &)> handler) {
            std::unique_lock<std::mutex> lock(this->exception_handler_mutex);
            this->exception_handler = handler;
        }

        // Statistics information query interface
        ThreadPoolStats get_stats() {
            std::unique_lock<std::mutex> lock(this->stats_mutex);
            return this->stats;
        }

        // Set log level
        void set_log_level(LogLevel level) {
            std::unique_lock<std::mutex> lock(this->log_mutex);
            this->log_level = level;
        }

    private:

        // Task info structure
        struct TaskInfo {
            TaskStatus status;
        };

        // Generate unique task ID using UUID
        std::string generate_task_id() {
            uuid_t uuid;
            uuid_generate(uuid);
            
            char uuid_str[37];
            uuid_unparse(uuid, uuid_str);
            
            return std::string(uuid_str);
        }

        // Handle task exception
        void handle_task_exception(const std::string &task_id, int thread_id, const std::string &exception_type, const std::string &exception_description) {
            this->log(LogLevel::ERROR, thread_id, task_id, "Task exception: " + exception_type + ": " + exception_description);
            
            // Update task status and stats
            { 
                std::unique_lock<std::mutex> lock(this->task_info_mutex);
                auto it = this->task_info.find(task_id);
                if (it != this->task_info.end()) {
                    it->second.status = TaskStatus::Exception;
                }
            }
            
            { 
                std::unique_lock<std::mutex> lock(this->stats_mutex);
                if (this->stats.executing_tasks > 0) {
                    --this->stats.executing_tasks;
                }
                ++this->stats.exception_tasks;
            }
            
            // Call custom exception handler if registered
            { 
                std::unique_lock<std::mutex> lock(this->exception_handler_mutex);
                if (this->exception_handler) {
                    TaskException task_exception;
                    task_exception.task_id = task_id;
                    task_exception.thread_id = thread_id;
                    task_exception.exception_type = exception_type;
                    task_exception.exception_description = exception_description;
                    task_exception.timestamp = std::chrono::system_clock::now();
                    
                    this->exception_handler(task_exception);
                }
            }
        }

        // Log function
        void log(LogLevel level, int thread_id, const std::string &task_id, const std::string &message) {
            std::unique_lock<std::mutex> lock(this->log_mutex);
            
            if (level < this->log_level) {
                // Log level is lower than current setting, skip logging
                return;
            }
            
            // Get current time
            auto now = std::chrono::system_clock::now();
            auto now_c = std::chrono::system_clock::to_time_t(now);
            
            // Format time stamp
            char time_str[20];
            std::strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", std::localtime(&now_c));
            
            // Format log level
            std::string level_str;
            switch (level) {
                case LogLevel::INFO:
                    level_str = "INFO";
                    break;
                case LogLevel::WARN:
                    level_str = "WARN";
                    break;
                case LogLevel::ERROR:
                    level_str = "ERROR";
                    break;
            }
            
            // Format thread ID
            std::string thread_id_str;
            if (thread_id >= 0) {
                thread_id_str = std::to_string(thread_id);
            } else {
                thread_id_str = "-";
            }
            
            // Output log message
            std::cout << "[" << time_str << "] [" << level_str << "] [" << thread_id_str << "] [" << task_id << "] " << message << std::endl;
        }

        // deleted
        thread_pool(const thread_pool &);// = delete;
        thread_pool(thread_pool &&);// = delete;
        thread_pool & operator=(const thread_pool &);// = delete;
        thread_pool & operator=(thread_pool &&);// = delete;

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

        void init() {
            this->nWaiting = 0;
            this->isStop = false;
            this->isDone = false;
            this->log_level = LogLevel::INFO;
            
            // Initialize statistics
            this->stats.waiting_tasks = 0;
            this->stats.executing_tasks = 0;
            this->stats.completed_tasks = 0;
            this->stats.timed_out_tasks = 0;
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
        std::unordered_map<std::string, TaskInfo> task_info;
        std::mutex task_info_mutex;

        // Exception handling
        std::function<void (const TaskException &)> exception_handler;
        std::mutex exception_handler_mutex;

        // Statistics
        ThreadPoolStats stats;
        std::mutex stats_mutex;

        // Logging
        LogLevel log_level;
        std::mutex log_mutex;
    };

}

#endif // __ctpl_stl_thread_pool_H__