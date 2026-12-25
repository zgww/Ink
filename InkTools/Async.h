#pragma once
#include "Workspace.h"
#include <future>
namespace studio {
// Workers own their inputs; only the Ink thread touches views and D2D resources.
template <class Result> struct Async : Workspace {
    using Workspace::Workspace;
    std::future<Result> task;
    Ref<Timer> timer{this};
    virtual void onWaiting() {}
    template <class Work, class Finish> void submit(Work work, Finish finish) {
        require(!task.valid(), "请等待当前操作完成");
        task = std::async(std::launch::async, std::move(work));
        timer = mkTimerInterval(CLOSURE([this, finish] {
                                    if (task.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                                        return onWaiting();
                                    timer->cancel();
                                    run([&] { finish(task.get()); });
                                }),
                                25);
    }
    void cleanup() override {
        if (timer) timer->cancel();
    }
};
} // namespace studio
