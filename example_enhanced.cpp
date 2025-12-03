#include "ctpl_enhanced.h"
#include <iostream>
#include <chrono>
#include <vector>
#include <string>

// 示例任务函数
int long_running_task(int thread_id, int duration_ms) {
    std::cout << "Thread " << thread_id << " executing long_running_task for " << duration_ms << "ms" << std::endl;
    std::this_thread::sleep_for(std::chrono::milliseconds(duration_ms));
    return duration_ms;
}

// 会抛出异常的任务
void exception_task(int thread_id) {
    std::cout << "Thread " << thread_id << " executing exception_task" << std::endl;
    throw std::runtime_error("This is a test exception");
}

// 空指针异常任务
void null_ptr_task(int thread_id) {
    std::cout << "Thread " << thread_id << " executing null_ptr_task" << std::endl;
    int* ptr = nullptr;
    *ptr = 42; // 会导致空指针异常
}

// 自定义异常处理器
void custom_exception_handler(const ctpl::TaskException& ex) {
    std::cout << "\n=== Custom Exception Handler ===" << std::endl;
    std::cout << "Task ID: " << ex.task_id << std::endl;
    std::cout << "Thread ID: " << ex.thread_id << std::endl;
    std::cout << "Exception Type: " << ex.exception_type << std::endl;
    std::cout << "Message: " << ex.message << std::endl;
    std::cout << "Timestamp: " << ctpl::get_timestamp() << std::endl;
    std::cout << "===============================" << std::endl;
}

int main() {
    std::cout << "=== Enhanced CTPL Thread Pool Example ===" << std::endl;
    
    // 创建线程池，包含4个线程
    ctpl::thread_pool pool(4);
    
    // 设置自定义异常处理器
    pool.set_exception_handler(custom_exception_handler);
    
    // 设置日志级别为INFO
    pool.set_log_level(ctpl::LogLevel::INFO);
    
    std::vector<std::pair<std::string, std::future<int>>> futures;
    
    // 提交多个任务，包括超时任务、正常任务和异常任务
    std::cout << "\n--- Submitting tasks ---" << std::endl;
    
    // 提交一个100ms的任务，超时时间200ms（应该正常完成）
    auto future1 = pool.push_with_timeout(200, long_running_task, 100);
    futures.emplace_back("task1", std::move(future1));
    
    // 提交一个300ms的任务，超时时间200ms（应该超时）
    auto future2 = pool.push_with_timeout(200, long_running_task, 300);
    futures.emplace_back("task2", std::move(future2));
    
    // 提交一个异常任务
    auto future3 = pool.push(exception_task);
    futures.emplace_back("task3", std::move(future3));
    
    // 提交一个空指针异常任务
    auto future4 = pool.push(null_ptr_task);
    futures.emplace_back("task4", std::move(future4));
    
    // 提交一个可以被取消的任务
    auto future5 = pool.push_with_timeout(500, long_running_task, 400);
    futures.emplace_back("task5", std::move(future5));
    
    // 等待一下然后取消任务5
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    bool cancelled = pool.cancel_task(futures[4].first);
    std::cout << "\nTask5 cancelled: " << (cancelled ? "Yes" : "No") << std::endl;
    
    // 查询任务状态
    std::cout << "\n--- Task statuses ---" << std::endl;
    for (const auto& pair : futures) {
        ctpl::TaskStatus status = pool.get_task_status(pair.first);
        std::string status_str;
        switch(status) {
            case ctpl::TaskStatus::PENDING: status_str = "PENDING"; break;
            case ctpl::TaskStatus::RUNNING: status_str = "RUNNING"; break;
            case ctpl::TaskStatus::COMPLETED: status_str = "COMPLETED"; break;
            case ctpl::TaskStatus::TIMED_OUT: status_str = "TIMED_OUT"; break;
            case ctpl::TaskStatus::CANCELLED: status_str = "CANCELLED"; break;
            case ctpl::TaskStatus::EXCEPTION: status_str = "EXCEPTION"; break;
        }
        std::cout << "Task " << pair.first << ": " << status_str << std::endl;
    }
    
    // 获取线程池统计信息
    ctpl::ThreadPoolStats stats = pool.get_stats();
    std::cout << "\n--- Thread Pool Stats ---" << std::endl;
    std::cout << "Pending tasks: " << stats.pending_tasks << std::endl;
    std::cout << "Running tasks: " << stats.running_tasks << std::endl;
    std::cout << "Completed tasks: " << stats.completed_tasks << std::endl;
    std::cout << "Timed out tasks: " << stats.timed_out_tasks << std::endl;
    std::cout << "Exception tasks: " << stats.exception_tasks << std::endl;
    std::cout << "Cancelled tasks: " << stats.cancelled_tasks << std::endl;
    
    // 等待所有任务完成
    std::cout << "\n--- Waiting for tasks to complete ---" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(1));
    
    // 再次查询任务状态
    std::cout << "\n--- Final task statuses ---" << std::endl;
    for (const auto& pair : futures) {
        ctpl::TaskStatus status = pool.get_task_status(pair.first);
        std::string status_str;
        switch(status) {
            case ctpl::TaskStatus::PENDING: status_str = "PENDING"; break;
            case ctpl::TaskStatus::RUNNING: status_str = "RUNNING"; break;
            case ctpl::TaskStatus::COMPLETED: status_str = "COMPLETED"; break;
            case ctpl::TaskStatus::TIMED_OUT: status_str = "TIMED_OUT"; break;
            case ctpl::TaskStatus::CANCELLED: status_str = "CANCELLED"; break;
            case ctpl::TaskStatus::EXCEPTION: status_str = "EXCEPTION"; break;
        }
        std::cout << "Task " << pair.first << ": " << status_str << std::endl;
    }
    
    // 获取最终统计信息
    stats = pool.get_stats();
    std::cout << "\n--- Final Thread Pool Stats ---" << std::endl;
    std::cout << "Pending tasks: " << stats.pending_tasks << std::endl;
    std::cout << "Running tasks: " << stats.running_tasks << std::endl;
    std::cout << "Completed tasks: " << stats.completed_tasks << std::endl;
    std::cout << "Timed out tasks: " << stats.timed_out_tasks << std::endl;
    std::cout << "Exception tasks: " << stats.exception_tasks << std::endl;
    std::cout << "Cancelled tasks: " << stats.cancelled_tasks << std::endl;
    
    // 尝试获取任务结果
    std::cout << "\n--- Task Results ---" << std::endl;
    for (size_t i = 0; i < futures.size(); ++i) {
        const auto& pair = futures[i];
        std::cout << "Task " << pair.first << ": ";
        try {
            if (pair.second.valid()) {
                auto status = pair.second.wait_for(std::chrono::seconds(0));
                if (status == std::future_status::ready) {
                    int result = pair.second.get();
                    std::cout << "Result: " << result << std::endl;
                } else if (status == std::future_status::timeout) {
                    std::cout << "Still running" << std::endl;
                } else {
                    std::cout << "Deferred" << std::endl;
                }
            } else {
                std::cout << "Invalid future" << std::endl;
            }
        } catch (const ctpl::TaskTimeoutException& e) {
            std::cout << "Timeout: " << e.what() << std::endl;
        } catch (const ctpl::TaskCancelledException& e) {
            std::cout << "Cancelled: " << e.what() << std::endl;
        } catch (const std::exception& e) {
            std::cout << "Exception: " << e.what() << std::endl;
        } catch (...) {
            std::cout << "Unknown exception" << std::endl;
        }
    }
    
    // 动态调整线程池大小
    std::cout << "\n--- Resizing thread pool ---" << std::endl;
    std::cout << "Current pool size: " << pool.size() << std::endl;
    pool.resize(2);
    std::cout << "New pool size: " << pool.size() << std::endl;
    
    // 停止线程池
    std::cout << "\n--- Stopping thread pool ---" << std::endl;
    pool.stop();
    
    std::cout << "\n=== Example completed ===" << std::endl;
    
    return 0;
}