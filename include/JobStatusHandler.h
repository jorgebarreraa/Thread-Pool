#pragma once

#include <mutex>
#include <memory>
#include <vector>
#include <functional>

namespace WolverinDEV {
    struct JobStatusInfo {
        public:
            std::mutex lock;
            bool updateLocked = false;

            bool lockInfo(bool ignoreUpate = false){
                if(lock.try_lock()) return true;
                if(updateLocked && !ignoreUpate) return false;
                lock.lock();
                return true;
            }

            int jobCount = 0;
            int finished = 0;

            std::vector<std::function<void(int, int)>> updateHandlers;
    };

    class JobStatus {
        public:
            explicit JobStatus(int maxJobs = 0);
            JobStatus(const JobStatus& ref);
            JobStatus(const JobStatus&& ref);

            void finishJob(){ finishJobs(1); }
            void finishJobs(int);
            void addJob(){ addJobs(1); }
            void addJobs(int);

            float getProgress();

            int getJobCount();
            int getRunningJobCount();
            int getFinishedJobCount();

            bool isFinished();

            void addUpdateListener(std::function<void(int, int)> listener);

            void reset();
        protected:
            void fireUpdate();
        private:
            std::shared_ptr<JobStatusInfo> data;
    };
}