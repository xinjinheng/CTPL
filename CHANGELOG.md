# Changelog

## [2.0.0] - 2024-05-20

### Added

#### Task Timeout Control
- Added `push_with_timeout` method to submit tasks with timeout in milliseconds
- Tasks that exceed timeout before execution are marked as timeout and skipped
- Tasks that exceed timeout during execution are interrupted and marked as timeout
- Timeout tasks return specific timeout exceptions via future

#### Exception Handling Enhancement
- Added global exception handler interface `set_exception_handler`
- Capture all unhandled exceptions (std::exception, unknown exceptions)
- Added `TaskException` structure with detailed exception information:
  - Task ID
  - Thread ID
  - Exception type
  - Exception message
  - Timestamp
  - Task status
- Classified handling for common runtime exceptions (timeout, null pointer, memory access errors)

#### Task Management Enhancement
- Added unique UUID for each task
- Added task status query interface `get_task_status` with `TaskStatus` enum:
  - WAITING
  - EXECUTING
  - COMPLETED
  - TIMEOUT
  - CANCELLED
  - EXCEPTION
- Added task cancellation interface `cancel_task` (only for waiting tasks)
- Added thread pool statistics interface `get_stats` with `ThreadPoolStats` structure:
  - waiting_tasks
  - executing_tasks
  - completed_tasks
  - timeout_tasks
  - cancelled_tasks
  - exception_tasks

#### Logging Functionality
- Added lightweight logging mechanism
- Log task lifecycle events (submit, start, complete, timeout, cancel, exception)
- Added log levels (INFO, WARN, ERROR) with `LogLevel` enum
- Added `set_log_level` to configure log level
- Added `set_log_function` to set custom log function
- Default log output to std::cout with format: `[时间戳] [级别] [线程 ID] [任务 ID] 消息内容`

### Changed

#### Backward Compatibility
- All existing interfaces remain unchanged
- Original `push` methods now call `push_with_timeout` with timeout = -1 (no timeout)
- No breaking changes for existing code

#### Thread Pool Implementation
- Modified task execution logic to support timeout and exception handling
- Added task map to track task information
- Improved thread safety for task management
- Enhanced resize functionality to handle running tasks properly

### Fixed

- Fixed potential memory leaks in task handling
- Improved exception propagation from tasks to futures
- Fixed race conditions in thread pool management

## [1.0.0] - 2014-01-01

### Initial Release

- Basic thread pool functionality
- Support for functions, functors and lambda expressions
- Dynamic resizing of thread pool
- Future-based result retrieval
- Exception propagation
- Two variants: one with Boost Lockfree Queue, one with STL queue
