#pragma once

#include <string>
#include <chrono>
#include <functional>

#define TIMER_WARN              0b0000000000000001
#define TIMER_START_MANUAL      0b0000000000000010
#define TIMER_STOP_MANUAL       0b0000000000000100

#define ALARM_TIMER(varname, name, timeout) auto varname = threads::timer(name, timeout, TIMER_WARN)
#define ALARM_TIMER_L(name, timeout) while()

namespace threads {
	class timer {
			typedef std::function<void(const timer& timer, const std::chrono::high_resolution_clock::duration& time)> FunctionWarn;
			typedef std::function<void(const std::string& message, bool debug)> FunctionLog;
		public:
			static FunctionWarn function_warn_default;
			static FunctionLog function_log;

			explicit timer(const std::string& name, std::chrono::microseconds max_delay = std::chrono::microseconds(0), int flags = 0, const FunctionWarn& = function_warn_default);
			~timer();

			void start();
			void stop();
			std::string name() const { return this->_name; }
			std::chrono::microseconds max_delay() const { return this->_max_delay; }
		private:
			std::string _name;
			std::chrono::high_resolution_clock::time_point creation;
			std::chrono::microseconds _max_delay;
			FunctionWarn function_warn;
			int flags;
	};
}