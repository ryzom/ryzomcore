// NeL - MMORPG Framework <http://dev.ryzom.com/projects/nel/>
// Copyright (C) 2026  Winch Gate Property Limited
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include <gtest/gtest.h>

#include <atomic>
#include <string>
#include <thread>

#include <nel/misc/displayer.h>
#include <nel/misc/hierarchical_timer.h>
#include <nel/misc/log.h>

using NLMISC::CHTimer;

namespace {

class CCollectDisplayer : public NLMISC::IDisplayer
{
public:
	std::string Text;

protected:
	virtual void doDisplay(const NLMISC::CLog::TDisplayInfo &args, const char *message) { nlunreferenced(args); Text += message; }
};

CHTimer BenchThreadTimer("ut_bench_thread_timer");
CHTimer OtherThreadTimer("ut_other_thread_timer");

}

// The sound thread runs H_AUTO timers while the game benches its main thread: the node tree has no lock, so only the
// thread that started the bench may touch it
TEST(CHTimer, MeasuresOnlyTheThreadThatStartedTheBench)
{
	std::atomic<bool> stop(false);
	std::atomic<int> otherRuns(0);
	CHTimer::startBench();
	std::thread other([&]() {
		while (!stop)
		{
			OtherThreadTimer.before();
			OtherThreadTimer.after();
			++otherRuns;
		}
	});
	for (int i = 0; i < 100000; ++i)
	{
		BenchThreadTimer.before();
		BenchThreadTimer.after();
	}
	while (otherRuns < 1000)
		std::this_thread::yield();
	stop = true;
	other.join();
	CHTimer::endBench();

	CCollectDisplayer displayer;
	NLMISC::CLog log;
	log.addDisplayer(&displayer);
	CHTimer::display(&log);
	log.removeDisplayer(&displayer);
	EXPECT_NE(displayer.Text.find("ut_bench_thread_timer"), std::string::npos);
	EXPECT_EQ(displayer.Text.find("ut_other_thread_timer"), std::string::npos);
	CHTimer::clear();
}

namespace {

CHTimer EqualVisitsTimers[4] = {
	CHTimer("ut_equal_visits_timer_0"),
	CHTimer("ut_equal_visits_timer_1"),
	CHTimer("ut_equal_visits_timer_2"),
	CHTimer("ut_equal_visits_timer_3")
};

}

// The statistics are sorted with a strict order: timers of the same number of visits are neither before the other
TEST(CHTimer, DisplaySortsTimersOfEqualStatistics)
{
	CHTimer::startBench();
	for (int i = 0; i < 4; ++i)
	{
		EqualVisitsTimers[i].before();
		EqualVisitsTimers[i].after();
	}
	CHTimer::endBench();

	CCollectDisplayer displayer;
	NLMISC::CLog log;
	log.addDisplayer(&displayer);
	CHTimer::display(&log, CHTimer::NumVisits);
	CHTimer::display(&log, CHTimer::TotalTime);
	CHTimer::displayByExecutionPath(&log, CHTimer::NumVisits);
	log.removeDisplayer(&displayer);
	for (int i = 0; i < 4; ++i)
		EXPECT_NE(displayer.Text.find(EqualVisitsTimers[i].getName()), std::string::npos) << i;
	CHTimer::clear();
}
