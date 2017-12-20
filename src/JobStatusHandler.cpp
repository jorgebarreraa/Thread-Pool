//
// Created by wolverindev on 29.06.17.
//

#include "../include/future/JobStatusHandler.h"
#include <cassert>

using namespace WolverinDEV;

JobStatus::JobStatus(int jobs) : data(new JobStatusInfo){
    data->jobCount = jobs;
}

JobStatus::JobStatus(const JobStatus &ref) : data(ref.data) { }

void JobStatus::addJobs(int n) {
    data->lock.lock();
    data->jobCount += n;
    fireUpdate();
    data->lock.unlock();
}

void JobStatus::finishJobs(int n) {
    data->lock.lock();
    data->finished += n;
    assert(data->finished <= data->jobCount);
    fireUpdate();
    data->lock.unlock();
}

int JobStatus::getFinishedJobCount() {
    return data->finished;
}

int JobStatus::getRunningJobCount() {
    bool lockState = data->lockInfo();
    auto res = data->jobCount - data->finished;
    if(lockState) data->lock.unlock();
    return res;
}

int JobStatus::getJobCount() {
    return data->jobCount;
}

float JobStatus::getProgress() {
    bool lockState = data->lockInfo();
    float res = 0.f;
    if(data->jobCount > 0 && data->finished > 0)
        res = float(data->finished) / float(data->jobCount);
    else
        res = 0;
    if(lockState) data->lock.unlock();
    return res;
}

bool JobStatus::isFinished() {
    return getRunningJobCount() == 0;
}

void JobStatus::addUpdateListener(std::function<void(int, int)> listener) {
    data->lock.lock();
    data->updateHandlers.push_back(listener);
    data->lock.unlock();
}

void JobStatus::fireUpdate() {
    //bool lockState = data->lock.try_lock();

    std::vector<std::function<void(int, int)>> handlers(data->updateHandlers);

    data->updateLocked = true; //Allow data gettion while updating
    for(auto& elm : handlers)
        elm(data->jobCount, data->finished);
    data->updateLocked = false;

    //if(lockState) data->lock.unlock();
}

void JobStatus::reset() {
    this->data->lockInfo();
    data->finished = 0;
    data->jobCount = 0;
    data->lock.unlock();
}