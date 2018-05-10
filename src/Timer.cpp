#include <iostream>
#include <sstream>
#include "../include/Timer.h"

using namespace std;
using namespace std::chrono;
using namespace threads;

timer::FunctionWarn timer::function_warn_default = [](const timer& timer, const high_resolution_clock::duration& duration) {
	string unit;
	int64_t count = 0;
	int64_t max_count = 0;
	if((count = duration_cast<seconds>(timer.max_delay()).count()) > 10) {
		unit = "seconds";
		max_count = duration_cast<seconds>(timer.max_delay()).count();
	} else if((count = duration_cast<milliseconds>(duration).count()) > 10) {
		unit = "milliseconds";
		max_count = duration_cast<milliseconds>(timer.max_delay()).count();
	} else if((count = duration_cast<microseconds>(duration).count()) > 10) {
		unit = "microseconds";
		max_count = duration_cast<microseconds>(timer.max_delay()).count();
	} else {
		unit = "nanoseconds";
		max_count = duration_cast<nanoseconds>(timer.max_delay()).count();
	}

	stringstream ss;
	ss << "Timer " << timer.name() << " needs more than " << count << " " << unit << ". Max allowed was " << max_count << " " << unit << "." << endl;
	timer::function_log(ss.str(), false);
};

timer::FunctionLog timer::function_log = [](const std::string& msg, bool debug) {
	cout << "[Timer] " << (debug ? "[Debug] " : "") << msg << endl;
};

timer::timer(const std::string &name, std::chrono::microseconds max_delay, int flags, const FunctionWarn& fn) : _name(name), flags(flags), _max_delay(max_delay), function_warn(fn) {
	if(!(flags & TIMER_START_MANUAL)) this->start();
}

timer::~timer() {
	if(!(flags & TIMER_STOP_MANUAL)) this->stop();
}

void timer::start() {
	this->creation = high_resolution_clock::now();
}

void timer::stop() {
	high_resolution_clock::duration duration = high_resolution_clock::now() - this->creation;

	if(duration > this->_max_delay && (flags & TIMER_WARN) != 0) this->function_warn(*this, duration);
}