#include <ctpl_extended.h>
#include <iostream>
#include <string>
#include <chrono>
#include <stdexcept>

// Example task that takes some time to execute
void long_running_task(int id) {
    std::cout << "Thread " << id << " started long running task\n";
    std::this_thread::sleep_for(std::chrono::milliseconds(3000));
    std::cout << "Thread " << id << " finished long running task\n";
}

// Example task that throws an exception
void exception_task(int id) {
    std::cout << "Thread " << id << " started exception task\n";
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    throw std::runtime_error("Example exception from task");
}

// Example task that returns a value
int return_value_task(int id, int x, int y) {
    std::cout << "Thread " << id << " started return value task with parameters " << x << " and " << y << "\n";
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    return x + y;
}

// Custom exception handler
void custom_exception_handler(const ctpl::TaskException &e) {
    std::cout << "\n=== Custom Exception Handler ===\n";
    std::cout << "Task ID: " << e.task_id << "\n";
    std::cout << "Thread ID: " << e.thread_id << "\n";
    std::cout << "Exception Type: " << e.exception_type << "\n";
    std::cout << "Exception Message: " << e.exception_message << "\n";
    std::cout << "Task Status: ";
    switch (e.task_status) {
        case ctpl::TaskStatus::TIMEOUT: std::cout << "TIMEOUT\n";
        case ctpl::TaskStatus::EXCEPTION: std::cout << "EXCEPTION\n";
        default: std::cout << "UNKNOWN\n";
    }
    std::cout << "================================\n\n";
}

// Custom log function
void custom_log_func(ctpl::LogLevel level, const std::string &message) {
    // You can customize log output here, e.g., write to file
    std::cout << message << std::endl;
}

int main() {
    // Create thread pool with 2 threads
    ctpl::thread_pool pool(2);
    
    // Set custom exception handler
    pool.set_exception_handler(custom_exception_handler);
    
    // Set custom log function
    pool.set_log_function(custom_log_func);
    
    // Set log level to INFO
    pool.set_log_level(ctpl::LogLevel::INFO);
    
    std::cout << "=== CTPL Extended Example ===\n\n";
    
    // Example 1: Push task with timeout (should timeout)
    std::cout << "Example 1: Task with 2000ms timeout (should timeout)\n";
    auto future1 = pool.push_with_timeout(2000, long_running_task);
    
    try {
        future1.get();
    } catch (const std::exception &e) {
        std::cout << "Future 1 exception: " << e.what() << "\n\n";
    }
    
    // Example 2: Push task without timeout (should complete)
    std::cout << "Example 2: Task without timeout (should complete)\n";
    auto future2 = pool.push(long_running_task);
    
    try {
        future2.get();
        std::cout << "Future 2 completed successfully\n\n";
    } catch (const std::exception &e) {
        std::cout << "Future 2 exception: " << e.what() << "\n\n";
    }
    
    // Example 3: Push task that throws exception
    std::cout << "Example 3: Task that throws exception\n";
    auto future3 = pool.push(exception_task);
    
    try {
        future3.get();
    } catch (const std::exception &e) {
        std::cout << "Future 3 exception: " << e.what() << "\n\n";
    }
    
    // Example 4: Push task with parameters and return value
    std::cout << "Example 4: Task with parameters and return value\n";
    auto future4 = pool.push(return_value_task, 10, 20);
    
    try {
        int result = future4.get();
        std::cout << "Future 4 result: " << result << "\n\n";
    } catch (const std::exception &e) {
        std::cout << "Future 4 exception: " << e.what() << "\n\n";
    }
    
    // Example 5: Push task and cancel it
    std::cout << "Example 5: Task cancellation\n";
    
    // Create a task that takes 5 seconds
    auto future5 = pool.push_with_timeout(5000, [](int id) {
        std::cout << "Thread " << id << " started cancellable task\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(5000));
        std::cout << "Thread " << id << " finished cancellable task\n";
    });
    
    // Get task ID from future (Note: This is a workaround since we can't get task ID directly from future)
    // In a real application, you would need to modify the push_with_timeout method to return both future and task ID
    // For this example, we'll just wait a bit and then cancel all waiting tasks
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    
    // Note: Currently, we can't cancel a task that's already executing
    // To demonstrate cancellation, let's push a task that will wait in the queue
    std::cout << "Pushing task to queue...\n";
    
    // Create a task that takes 1 second
    auto future6 = pool.push_with_timeout(1000, [](int id) {
        std::cout << "Thread " << id << " started queued task\n";
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        std::cout << "Thread " << id << " finished queued task\n";
    });
    
    // Wait a bit for the task to be in the queue
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    // Note: In the current implementation, we can't get the task ID from the future
    // So we can't cancel a specific task
    // This is a limitation that could be addressed by modifying the push_with_timeout method
    // to return a pair containing the future and task ID
    
    std::cout << "Note: Task cancellation by ID is not demonstrated here because\n";
    std::cout << "the current implementation doesn't provide a way to get the task ID\n";
    std::cout << "from the future. This could be added by modifying the push_with_timeout\n";
    std::cout << "method to return a pair<future<T>, string> instead of just future<T>.\n\n";
    
    // Example 6: Get thread pool statistics
    std::cout << "Example 6: Thread pool statistics\n";
    
    // Wait for all tasks to complete
    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    
    ctpl::ThreadPoolStats stats = pool.get_stats();
    std::cout << "Waiting tasks: " << stats.waiting_tasks << "\n";
    std::cout << "Executing tasks: " << stats.executing_tasks << "\n";
    std::cout << "Completed tasks: " << stats.completed_tasks << "\n";
    std::cout << "Timeout tasks: " << stats.timeout_tasks << "\n";
    std::cout << "Cancelled tasks: " << stats.cancelled_tasks << "\n";
    std::cout << "Exception tasks: " << stats.exception_tasks << "\n\n";
    
    // Example 7: Resize thread pool
    std::cout << "Example 7: Resize thread pool\n";
    std::cout << "Current pool size: " << pool.size() << "\n";
    
    pool.resize(4);
    std::cout << "Pool size after resize: " << pool.size() << "\n\n";
    
    // Example 8: Multiple tasks with different timeouts
    std::cout << "Example 8: Multiple tasks with different timeouts\n";
    
    for (int i = 0; i < 5; ++i) {
        int timeout = 1000 + i * 500;
        pool.push_with_timeout(timeout, [i, timeout](int id) {
            std::cout << "Thread " << id << " started task " << i << " with timeout " << timeout << "ms\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            std::cout << "Thread " << id << " finished task " << i << "\n";
        });
    }
    
    // Wait for all tasks to complete
    std::this_thread::sleep_for(std::chrono::milliseconds(4000));
    
    // Get final statistics
    stats = pool.get_stats();
    std::cout << "\nFinal statistics:\n";
    std::cout << "Waiting tasks: " << stats.waiting_tasks << "\n";
    std::cout << "Executing tasks: " << stats.executing_tasks << "\n";
    std::cout << "Completed tasks: " << stats.completed_tasks << "\n";
    std::cout << "Timeout tasks: " << stats.timeout_tasks << "\n";
    std::cout << "Cancelled tasks: " << stats.cancelled_tasks << "\n";
    std::cout << "Exception tasks: " << stats.exception_tasks << "\n\n";
    
    std::cout << "=== Example Complete ===\n";
    
    return 0;
}
