CTPL
====

Modern and efficient C++ Thread Pool Library


A thread pool is a programming pattern for parallel execution of jobs, http://en.wikipedia.org/wiki/Thread_pool_pattern.

More specifically, there are some threads dedicated to the pool and a container of jobs. The jobs come to the pool dynamically. A job is fetched and deleted from the container when there is an idle thread. The job is then run on that thread.

A thread pool is helpful when you want to minimize time of loading and destroying threads and when you want to limit the number of parallel jobs that run simultanuasly. For example, time consuming event handlers may be processed in a thread pool to make UI more responsive.

## Features

### Original Features
- standard c++ language, tested to compile on MS Visual Studio 2013 (2012?), gcc 4.8.2 and mingw 4.8.1(with posix threads)
- simple but effiecient solution, one header only, no need to compile a binary library
- query the number of idle threads and resize the pool dynamically
- one API to push to the thread pool any collable object: lambdas, functors, functions, result of bind expression
- collable objects with variadic number of parameters plus index of the thread running the object
- automatic template argument deduction
- get returned value of any type with standard c++ futures
- get fired exceptions with standard c++ futures
- use for any purpose under Apache license
- two variants, one depends on Boost Lockfree Queue library, http://boost.org, which is a header only library

### Extended Features (v2.0)

#### 1. Task Timeout Control
- Allow users to specify timeout for tasks in milliseconds
- Tasks that exceed timeout before execution are marked as timeout and skipped
- Tasks that exceed timeout during execution are interrupted and marked as timeout
- Timeout tasks return specific timeout exceptions via future

#### 2. Exception Handling Enhancement
- Global exception handler interface for custom exception processing
- Capture all unhandled exceptions (std::exception, unknown exceptions)
- Classify and handle common runtime exceptions (timeout, null pointer, memory access errors)
- Detailed exception information including task ID, thread ID, exception type, message and timestamp

#### 3. Task Management Enhancement
- Unique UUID for each task for easy tracking
- Task status query interface (WAITING, EXECUTING, COMPLETED, TIMEOUT, CANCELLED, EXCEPTION)
- Task cancellation functionality (only for waiting tasks)
- Thread pool status monitoring (waiting, executing, completed, timeout, cancelled, exception tasks)

#### 4. Logging Functionality
- Lightweight logging mechanism
- Log task lifecycle events (submit, start, complete, timeout, cancel, exception)
- Log levels (INFO, WARN, ERROR)
- Customizable log output format
- Support for custom log functions


## Installation

Simply include the header file in your project:

```cpp
#include <ctpl_extended.h>
```

## Usage

### Basic Usage

```cpp
#include <ctpl_extended.h>
#include <iostream>

void my_task(int thread_id) {
    std::cout << "Hello from thread " << thread_id << std::endl;
}

int main() {
    // Create thread pool with 4 threads
    ctpl::thread_pool pool(4);
    
    // Submit task
    auto future = pool.push(my_task);
    
    // Wait for task to complete
    future.get();
    
    return 0;
}
```

### Task with Timeout

```cpp
// Submit task with 2000ms timeout
auto future = pool.push_with_timeout(2000, [] (int id) {
    std::this_thread::sleep_for(std::chrono::milliseconds(3000)); // This will timeout
    return 42;
});

try {
    int result = future.get();
    std::cout << "Result: " << result << std::endl;
} catch (const std::exception &e) {
    std::cout << "Task timed out: " << e.what() << std::endl;
}
```

### Exception Handling

```cpp
// Set custom exception handler
pool.set_exception_handler([](const ctpl::TaskException &e) {
    std::cout << "Task " << e.task_id << " failed with exception: " << e.exception_message << std::endl;
});

// Submit task that throws exception
pool.push([] (int id) {
    throw std::runtime_error("Example exception");
});
```

### Task Cancellation

```cpp
// Note: Currently, you need to modify the push_with_timeout method to return task ID
// For example, change it to return std::pair<std::future<T>, std::string>

// auto [future, task_id] = pool.push_with_timeout(5000, my_task);

// Cancel task
// pool.cancel_task(task_id);
```

### Task Status Query

```cpp
// Get task status
ctpl::TaskStatus status = pool.get_task_status(task_id);

switch (status) {
    case ctpl::TaskStatus::WAITING:
        std::cout << "Task is waiting" << std::endl;
        break;
    case ctpl::TaskStatus::EXECUTING:
        std::cout << "Task is executing" << std::endl;
        break;
    case ctpl::TaskStatus::COMPLETED:
        std::cout << "Task completed successfully" << std::endl;
        break;
    case ctpl::TaskStatus::TIMEOUT:
        std::cout << "Task timed out" << std::endl;
        break;
    case ctpl::TaskStatus::CANCELLED:
        std::cout << "Task was cancelled" << std::endl;
        break;
    case ctpl::TaskStatus::EXCEPTION:
        std::cout << "Task failed with exception" << std::endl;
        break;
}
```

### Thread Pool Statistics

```cpp
// Get statistics
ctpl::ThreadPoolStats stats = pool.get_stats();

std::cout << "Waiting tasks: " << stats.waiting_tasks << std::endl;
std::cout << "Executing tasks: " << stats.executing_tasks << std::endl;
std::cout << "Completed tasks: " << stats.completed_tasks << std::endl;
std::cout << "Timeout tasks: " << stats.timeout_tasks << std::endl;
std::cout << "Cancelled tasks: " << stats.cancelled_tasks << std::endl;
std::cout << "Exception tasks: " << stats.exception_tasks << std::endl;
```

### Logging

```cpp
// Set log level to WARN
pool.set_log_level(ctpl::LogLevel::WARN);

// Set custom log function
pool.set_log_function([](ctpl::LogLevel level, const std::string &message) {
    // Write log to file or other destination
    std::ofstream log_file("ctpl.log", std::ios::app);
    log_file << message << std::endl;
});
```

## Building the Example

### Using CMake

```bash
mkdir build
cd build
cmake ..
make
./example_extended
```

### Using GCC

```bash
g++ -std=c++17 example_extended.cpp -pthread -o example_extended
./example_extended
```

## API Reference

### Thread Pool Class

#### Constructors

```cpp
thread_pool();
thread_pool(int nThreads);
```

#### Methods

```cpp
// Get number of threads
int size();

// Get number of idle threads
int n_idle();

// Resize thread pool
void resize(int nThreads);

// Clear task queue
void clear_queue();

// Stop thread pool
void stop(bool isWait = false);

// Submit task (backward compatibility)
template<typename F, typename... Rest>
auto push(F &&f, Rest&&... rest) -> std::future<decltype(f(0, rest...))>;

template<typename F>
auto push(F &&f) -> std::future<decltype(f(0))>;

// Submit task with timeout
template<typename F, typename... Rest>
auto push_with_timeout(int timeout_ms, F &&f, Rest&&... rest) -> std::future<decltype(f(0, rest...))>;

template<typename F>
auto push_with_timeout(int timeout_ms, F &&f) -> std::future<decltype(f(0))>;

// Cancel task
bool cancel_task(const std::string &task_id);

// Get task status
TaskStatus get_task_status(const std::string &task_id);

// Set exception handler
void set_exception_handler(std::function<void(const TaskException &)> handler);

// Get statistics
ThreadPoolStats get_stats();

// Set log level
void set_log_level(LogLevel level);

// Set custom log function
void set_log_function(std::function<void(LogLevel, const std::string &)> log_func);
```

### Enumerations

#### TaskStatus

```cpp
enum class TaskStatus {
    WAITING,
    EXECUTING,
    COMPLETED,
    TIMEOUT,
    CANCELLED,
    EXCEPTION
};
```

#### LogLevel

```cpp
enum class LogLevel {
    OFF,
    ERROR,
    WARN,
    INFO
};
```

### Structures

#### TaskException

```cpp
struct TaskException {
    std::string task_id;
    int thread_id;
    std::string exception_type;
    std::string exception_message;
    std::chrono::system_clock::time_point timestamp;
    TaskStatus task_status;
};
```

#### ThreadPoolStats

```cpp
struct ThreadPoolStats {
    size_t waiting_tasks;
    size_t executing_tasks;
    size_t completed_tasks;
    size_t timeout_tasks;
    size_t cancelled_tasks;
    size_t exception_tasks;
};
```

## Compatibility

- C++11 or later
- Compatible with all major compilers (GCC, Clang, MSVC)
- Compatible with all operating systems (Linux, macOS, Windows)

## License

Apache License 2.0

## Contributing

Contributions are welcome! Please feel free to submit a Pull Request.
