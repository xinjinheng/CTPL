#include "ctpl_stl.h"
#include <iostream>
#include <chrono>
#include <stdexcept>
#include <future>

using namespace ctpl;
using namespace std;

// 示例任务函数1：长时间运行的任务
int long_running_task(int thread_id) {
    cout << "Thread " << thread_id << ": 开始执行长时间运行的任务..." << endl;
    this_thread::sleep_for(chrono::seconds(5)); // 模拟长时间运行
    cout << "Thread " << thread_id << ": 长时间运行的任务执行完成" << endl;
    return 42;
}

// 示例任务函数2：会抛出异常的任务
void exception_task(int thread_id) {
    cout << "Thread " << thread_id << ": 开始执行会抛出异常的任务..." << endl;
    this_thread::sleep_for(chrono::seconds(1));
    throw runtime_error("这是一个模拟的运行时异常");
}

// 自定义异常处理器
void custom_exception_handler(const TaskException &ex) {
    cout << "\n自定义异常处理器捕获到异常：" << endl;
    cout << "任务ID: " << ex.task_id << endl;
    cout << "线程ID: " << ex.thread_id << endl;
    cout << "异常类型: " << ex.exception_type << endl;
    cout << "异常描述: " << ex.exception_description << endl;
    
    // 可以在这里添加更多处理逻辑，比如记录到日志文件
}

int main() {
    cout << "CTPL线程池增强功能示例\n" << endl;
    
    // 创建线程池，包含2个线程
    thread_pool pool(2);
    
    // 设置自定义异常处理器
    pool.set_exception_handler(custom_exception_handler);
    
    // 示例1：提交带超时的任务并获取任务ID
    cout << "示例1：提交带超时的任务并获取任务ID（超时时间3秒）" << endl;
    auto handle1 = pool.push_with_handle(3000, long_running_task);
    
    cout << "任务1的ID: " << handle1.task_id << endl;
    
    try {
        int result = handle1.future.get();
        cout << "任务1执行结果：" << result << endl;
    } catch (const exception &e) {
        cout << "任务1捕获到异常：" << e.what() << endl;
    }

    // 示例1a：提交任务并取消
    cout << "\n示例1a：提交任务并取消" << endl;
    auto handle1a = pool.push_with_handle([](int thread_id) {
        cout << "Thread " << thread_id << " 执行可取消任务..." << endl;
        for (int i = 0; i < 10; ++i) {
            this_thread::sleep_for(chrono::milliseconds(500));
            cout << "Thread " << thread_id << " 仍在执行..." << endl;
        }
        return "任务完成";
    });

    cout << "任务1a的ID: " << handle1a.task_id << endl;
    this_thread::sleep_for(chrono::seconds(2));  // 等待2秒后取消任务

    bool cancelled = pool.cancel_task(handle1a.task_id);
    cout << "任务1a取消状态: " << (cancelled ? "已取消" : "未取消") << endl;

    try {
        auto result1a = handle1a.future.get();
        cout << "任务1a执行成功，结果: " << result1a << endl;
    } catch (const exception &e) {
        cout << "任务1a执行失败: " << e.what() << endl;
    }
    
    cout << endl;
    
    // 示例2：提交会抛出异常的任务并获取任务ID
    cout << "示例2：提交会抛出异常的任务并获取任务ID" << endl;
    auto handle2 = pool.push_with_handle(exception_task);
    
    cout << "任务2的ID: " << handle2.task_id << endl;
    
    try {
        handle2.future.get();
        cout << "任务2执行完成" << endl;
    } catch (const exception &e) {
        cout << "任务2捕获到异常：" << e.what() << endl;
    }

    // 示例2a：查询任务状态
    cout << "\n示例2a：查询任务状态" << endl;
    auto handle2a = pool.push_with_handle([](int thread_id) {
        cout << "Thread " << thread_id << " 执行长时间任务..." << endl;
        this_thread::sleep_for(chrono::seconds(5));
        return "完成";
    });

    cout << "任务2a的ID: " << handle2a.task_id << endl;
    
    for (int i = 0; i < 3; ++i) {
        auto status = pool.get_task_status(handle2a.task_id);
        cout << "任务2a当前状态: " << pool.status_to_string(status) << endl;
        this_thread::sleep_for(chrono::seconds(1));
    }

    try {
        auto result2a = handle2a.future.get();
        cout << "任务2a执行成功，结果: " << result2a << endl;
    } catch (const exception &e) {
        cout << "任务2a执行失败: " << e.what() << endl;
    }
    
    cout << endl;
    
    // 示例3：提交多个任务并获取结果和任务ID
    cout << "示例3：提交多个任务并获取结果和任务ID" << endl;
    vector<decltype(pool)::TaskHandle<int>> handles;
    
    for (int i = 0; i < 5; ++i) {
        handles.push_back(pool.push_with_handle([i](int thread_id) {
            cout << "Thread " << thread_id << " 执行任务 " << i << "..." << endl;
            this_thread::sleep_for(chrono::milliseconds(500 + i * 100));
            return i * i;
        }));
    }
    
    // 获取所有任务结果
    for (int i = 0; i < handles.size(); ++i) {
        try {
            auto result = handles[i].future.get();
            cout << "任务 " << i << " (ID: " << handles[i].task_id << ") 执行成功，结果: " << result << endl;
        } catch (const exception &e) {
            cout << "任务 " << i << " (ID: " << handles[i].task_id << ") 执行失败: " << e.what() << endl;
        }
    }
    
    cout << endl;
    
    // 示例4：线程池统计信息
    cout << "示例4：线程池统计信息" << endl;
    
    // 提交几个任务来生成统计数据
    for (int i = 0; i < 3; ++i) {
        pool.push([](int thread_id) {
            this_thread::sleep_for(chrono::milliseconds(500));
            return thread_id;
        });
    }
    
    // 等待一段时间让任务执行
    this_thread::sleep_for(chrono::seconds(1));
    
    // 获取统计信息
    ThreadPoolStats stats = pool.get_stats();
    
    cout << "等待中的任务数：" << stats.waiting_tasks << endl;
    cout << "执行中的任务数：" << stats.executing_tasks << endl;
    cout << "已完成的任务数：" << stats.completed_tasks << endl;
    cout << "超时的任务数：" << stats.timed_out_tasks << endl;
    cout << "已取消的任务数：" << stats.cancelled_tasks << endl;
    cout << "异常的任务数：" << stats.exception_tasks << endl;
    
    // 等待所有任务完成
    pool.stop(true);
    
    cout << "\n所有任务执行完成，线程池已停止" << endl;
    
    return 0;
}
