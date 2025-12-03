# CTPL Extended Usage Guide

## Table of Contents

1. [Introduction](#introduction)
2. [Installation](#installation)
3. [Basic Usage](#basic-usage)
4. [Task Timeout Control](#task-timeout-control)
5. [Exception Handling](#exception-handling)
6. [Task Management](#task-management)
7. [Logging](#logging)
8. [Thread Pool Statistics](#thread-pool-statistics)
9. [Advanced Features](#advanced-features)
10. [Best Practices](#best-practices)

## Introduction

CTPL Extended is an enhanced version of the CTPL thread pool library with additional features for task timeout control, exception handling, task management, and logging. It maintains backward compatibility with the original CTPL library.

## Installation

1. Download the `ctpl_extended.h` file
2. Include it in your project:
   ```cpp
   #include <ctpl_extended.h>
   ```
3. Ensure your compiler supports C++17 or later

## Basic Usage

### Creating a Thread Pool

```cpp
#include <ctpl_extended.h>

// Create a thread pool with 4 threads
ctpl::thread_pool pool(4);
```

### Submitting Tasks

```cpp
// Submit a simple task
pool.push([](int id) {
    std::cout << "Hello from thread " << id << std::endl;
});

// Submit a task with arguments
int x = 10, y = 20;
pool.push([](int id, int a, int b) {
    std::cout << "Sum: " << a + b << std::endl;
}, x, y);

// Submit a task that returns a value
auto future = pool.push([](int id, int a, int b) -> int {
    return a + b;
}, x, y);

// Get the result
int result = future.get();
std::cout << "Result: " << result << std::endl;
```

## Task Timeout Control

### Submitting Tasks with Timeout

```cpp
// Submit a task with 500ms timeout
auto future = pool.push_with_timeout(500, [](int id) {
    // Simulate a long-running task
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    return 42;
});

// Handle timeout exception
try {
    int result = future.get();
    std::cout << "Task completed: " << result << std::endl;
} catch (const std::exception &e) {
    std::cerr << "Task failed: " << e.what() << std::endl;
}
```

### Timeout Behavior

- If a task hasn't started executing when the timeout expires, it's marked as timeout and skipped
- If a task is already executing when the timeout expires, the thread pool will try to interrupt it
- Timeout tasks throw a `std::runtime_error` with message "Task timed out"

## Exception Handling

### Global Exception Handler

```cpp
// Define a custom exception handler
void my_exception_handler(const ctpl::TaskException &e) {
    std::cerr << "Exception in task " << e.task_id << std::endl;
    std::cerr << "Thread ID: " << e.thread_id << std::endl;
    std::cerr << "Exception type: " << e.exception_type << std::endl;
    std::cerr << "Message: " << e.message << std::endl;
    std::cerr << "Timestamp: " << e.timestamp << std::endl;
    std::cerr << "Status: " << static_cast<int>(e.task_status) << std::endl;
}

// Set the exception handler
pool.set_exception_handler(my_exception_handler);
```

### Task Exception Propagation

```cpp
// Submit a task that throws an exception
auto future = pool.push([](int id) {
    throw std::runtime_error("Test exception");
});

// Catch the exception
try {
    future.get();
} catch (const std::runtime_error &e) {
    std::cerr << "Caught exception: " << e.what() << std::endl;
}
```

## Task Management

### Task Status

```cpp
// Submit a task and get its ID
std::string task_id = pool.push_with_timeout_and_get_id(1000, [](int id) {
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
});

// Query task status
ctpl::TaskStatus status = pool.get_task_status(task_id);

// Check status
if (status == ctpl::TaskStatus::WAITING) {
    std::cout << "Task is waiting" << std::endl;
} else if (status == ctpl::TaskStatus::EXECUTING) {
    std::cout << "Task is executing" << std::endl;
} else if (status == ctpl::TaskStatus::COMPLETED) {
    std::cout << "Task is completed" << std::endl;
}
```

### Task Cancellation

```cpp
// Submit a long-running task
std::string task_id = pool.push_with_timeout_and_get_id(5000, [](int id) {
    std::this_thread::sleep_for(std::chrono::milliseconds(3000));
});

// Cancel the task (only works if it's still waiting)
bool cancelled = pool.cancel_task(task_id);

if (cancelled) {
    std::cout << "Task cancelled successfully" << std::endl;
} else {
    std::cout << "Task could not be cancelled (already executing or completed)" << std::endl;
}
```

## Logging

### Log Levels

```cpp
// Set log level to INFO (default is INFO)
pool.set_log_level(ctpl::LogLevel::INFO);

// Set log level to WARN
pool.set_log_level(ctpl::LogLevel::WARN);

// Set log level to ERROR
pool.set_log_level(ctpl::LogLevel::ERROR);
```

### Custom Log Function

```cpp
// Define a custom log function
void my_log_function(ctpl::LogLevel level, const std::string &message) {
    std::string level_str;
    switch (level) {
        case ctpl::LogLevel::INFO:
            level_str = "INFO";
            break;
        case ctpl::LogLevel::WARN:
            level_str = "WARN";
            break;
        case ctpl::LogLevel::ERROR:
            level_str = "ERROR";
            break;
    }
    
    // Write to file or other logging system
    std::ofstream log_file("ctpl.log", std::ios::app);
    log_file << "[" << level_str << "] " << message << std::endl;
}

// Set the custom log function
pool.set_log_function(my_log_function);
```

## Thread Pool Statistics

```cpp
// Get thread pool statistics
ctpl::ThreadPoolStats stats = pool.get_stats();

// Print statistics
std::cout << "Waiting tasks: " << stats.waiting_tasks << std::endl;
std::cout << "Executing tasks: " << stats.executing_tasks << std::endl;
std::cout << "Completed tasks: " << stats.completed_tasks << std::endl;
std::cout << "Timeout tasks: " << stats.timeout_tasks << std::endl;
std::cout << "Cancelled tasks: " << stats.cancelled_tasks << std::endl;
std::cout << "Exception tasks: " << stats.exception_tasks << std::endl;
```

## Advanced Features

### Dynamic Thread Pool Resizing

```cpp
// Create a thread pool with 2 threads
ctpl::thread_pool pool(2);

// Resize to 4 threads
pool.resize(4);

// Resize to 1 thread
pool.resize(1);
```

### Clearing the Task Queue

```cpp
// Submit multiple tasks
for (int i = 0; i < 10; ++i) {
    pool.push([](int id) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    });
}

// Clear the task queue (removes all waiting tasks)
pool.clear_queue();
```

### Stopping the Thread Pool

```cpp
// Stop the thread pool
pool.stop();

// After stopping, no more tasks can be submitted
try {
    pool.push([](int id) {
        std::cout << "This won't execute" << std::endl;
    });
} catch (const std::exception &e) {
    std::cerr << "Cannot submit task: " << e.what() << std::endl;
}
```

## Best Practices

1. **Use Timeouts Wisely**: Don't set timeouts too short, as this can cause unnecessary task failures
2. **Handle Exceptions**: Always catch exceptions from future.get() to avoid crashes
3. **Monitor Statistics**: Regularly check thread pool statistics to identify bottlenecks
4. **Resize Carefully**: Avoid frequent resizing of the thread pool, as it can cause overhead
5. **Clean Up**: Call stop() when you're done with the thread pool to release resources
6. **Use Custom Logging**: For production environments, use a custom log function to write to a file or logging system
7. **Task Granularity**: Split large tasks into smaller ones to improve parallelism and timeout handling
8. **Thread Safety**: Ensure that tasks don't share data without proper synchronization
