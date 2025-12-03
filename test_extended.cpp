#include <ctpl_extended.h>
#include <iostream>
#include <string>
#include <chrono>
#include <stdexcept>
#include <cassert>

// Test task that takes some time to execute
void test_task(int id, int sleep_ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(sleep_ms));
}

// Test task that throws an exception
void exception_task(int id) {
    throw std::runtime_error("Test exception");
}

// Test task that returns a value
int return_value_task(int id, int x, int y) {
    return x + y;
}

// Global variables for test
std::atomic<int> exception_count = 0;
std::atomic<int> timeout_count = 0;
std::atomic<int> completed_count = 0;

// Test exception handler
void test_exception_handler(const ctpl::TaskException &e) {
    std::cout << "Test exception handler called for task " << e.task_id << std::endl;
    exception_count++;
    
    if (e.task_status == ctpl::TaskStatus::TIMEOUT) {
        timeout_count++;
    }
}

int main() {
    std::cout << "=== CTPL Extended Test ===\n\n";
    
    // Create thread pool with 2 threads
    ctpl::thread_pool pool(2);
    
    // Set test exception handler
    pool.set_exception_handler(test_exception_handler);
    
    // Set log level to ERROR to reduce output
    pool.set_log_level(ctpl::LogLevel::ERROR);
    
    // Test 1: Basic task execution
    std::cout << "Test 1: Basic task execution\n";
    
    auto future1 = pool.push(test_task, 100);
    future1.get(); // Should complete successfully
    
    std::cout << "Test 1 passed\n\n";
    
    // Test 2: Task with timeout (should complete)
    std::cout << "Test 2: Task with timeout (should complete)\n";
    
    auto future2 = pool.push_with_timeout(200, test_task, 100);
    future2.get(); // Should complete successfully
    
    std::cout << "Test 2 passed\n\n";
    
    // Test 3: Task with timeout (should timeout)
    std::cout << "Test 3: Task with timeout (should timeout)\n";
    
    auto future3 = pool.push_with_timeout(100, test_task, 200);
    
    try {
        future3.get();
        assert(false && "Task should have timed out");
    } catch (const std::exception &e) {
        std::cout << "Task timed out as expected: " << e.what() << std::endl;
    }
    
    std::cout << "Test 3 passed\n\n";
    
    // Test 4: Exception handling
    std::cout << "Test 4: Exception handling\n";
    
    auto future4 = pool.push(exception_task);
    
    try {
        future4.get();
        assert(false && "Task should have thrown an exception");
    } catch (const std::exception &e) {
        std::cout << "Task threw exception as expected: " << e.what() << std::endl;
    }
    
    std::cout << "Test 4 passed\n\n";
    
    // Test 5: Return value
    std::cout << "Test 5: Return value\n";
    
    auto future5 = pool.push(return_value_task, 10, 20);
    int result = future5.get();
    
    assert(result == 30 && "Return value should be 30");
    std::cout << "Return value: " << result << std::endl;
    
    std::cout << "Test 5 passed\n\n";
    
    // Test 6: Thread pool statistics
    std::cout << "Test 6: Thread pool statistics\n";
    
    // Wait for all tasks to complete
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    
    ctpl::ThreadPoolStats stats = pool.get_stats();
    
    std::cout << "Waiting tasks: " << stats.waiting_tasks << std::endl;
    std::cout << "Executing tasks: " << stats.executing_tasks << std::endl;
    std::cout << "Completed tasks: " << stats.completed_tasks << std::endl;
    std::cout << "Timeout tasks: " << stats.timeout_tasks << std::endl;
    std::cout << "Cancelled tasks: " << stats.cancelled_tasks << std::endl;
    std::cout << "Exception tasks: " << stats.exception_tasks << std::endl;
    
    // Verify statistics
    assert(stats.completed_tasks >= 3 && "Should have at least 3 completed tasks");
    assert(stats.timeout_tasks >= 1 && "Should have at least 1 timeout task");
    assert(stats.exception_tasks >= 1 && "Should have at least 1 exception task");
    
    std::cout << "Test 6 passed\n\n";
    
    // Test 7: Resize thread pool
    std::cout << "Test 7: Resize thread pool\n";
    
    int initial_size = pool.size();
    std::cout << "Initial pool size: " << initial_size << std::endl;
    
    pool.resize(4);
    int new_size = pool.size();
    std::cout << "Pool size after resize: " << new_size << std::endl;
    
    assert(new_size == 4 && "Pool size should be 4 after resize");
    
    std::cout << "Test 7 passed\n\n";
    
    // Test 8: Multiple tasks
    std::cout << "Test 8: Multiple tasks\n";
    
    const int num_tasks = 10;
    std::vector<std::future<void>> futures;
    
    for (int i = 0; i < num_tasks; ++i) {
        futures.push_back(pool.push_with_timeout(500, test_task, 100));
    }
    
    // Wait for all tasks to complete
    for (auto &future : futures) {
        try {
            future.get();
            completed_count++;
        } catch (const std::exception &e) {
            // Should not timeout
            assert(false && "Task should have completed");
        }
    }
    
    assert(completed_count == num_tasks && "All tasks should have completed");
    std::cout << "All " << num_tasks << " tasks completed successfully\n";
    
    std::cout << "Test 8 passed\n\n";
    
    // Test 9: Exception count
    std::cout << "Test 9: Exception count\n";
    
    std::cout << "Exception count: " << exception_count << std::endl;
    std::cout << "Timeout count: " << timeout_count << std::endl;
    
    assert(exception_count >= 2 && "Should have at least 2 exceptions");
    assert(timeout_count >= 1 && "Should have at least 1 timeout");
    
    std::cout << "Test 9 passed\n\n";
    
    // Test 10: Clear queue
    std::cout << "Test 10: Clear queue\n";
    
    // Push some tasks
    for (int i = 0; i < 5; ++i) {
        pool.push(test_task, 1000);
    }
    
    // Clear queue
    pool.clear_queue();
    
    // Get statistics
    stats = pool.get_stats();
    
    // Note: Cleared tasks are not counted in any statistics
    std::cout << "Queue cleared\n";
    
    std::cout << "Test 10 passed\n\n";
    
    // Test 11: Stop thread pool
    std::cout << "Test 11: Stop thread pool\n";
    
    pool.stop();
    
    // Try to push a task after stopping
    try {
        auto future = pool.push(test_task, 100);
        // Should not be able to push task after stopping
        assert(false && "Should not be able to push task after stopping");
    } catch (const std::exception &e) {
        std::cout << "Cannot push task after stopping: " << e.what() << std::endl;
    }
    
    std::cout << "Test 11 passed\n\n";
    
    std::cout << "=== All Tests Passed ===\n";
    
    return 0;
}
