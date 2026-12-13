// Copyright 2026 btop_service contributors
// SPDX-License-Identifier: Apache-2.0

#include "btop_shared.hpp"
#include "btop_tools.hpp"

namespace Fx {
	string reset = "\x1b[0m";
}

namespace Global {
	const vector<array<string, 2>> Banner_src = {};
	const string Version = "1.4.12";
	atomic<bool> quitting { false };
	string exit_error_msg;
	atomic<bool> thread_exception { false };
	string banner;
	atomic<bool> resized { false };
	string overlay;
	string clock;
	uid_t real_uid = getuid();
	uid_t set_uid = geteuid();
	atomic<bool> init_conf { false };
}

namespace Runner {
	Tools::atomic_waiting_lock active;
	atomic<bool> reading { false };
	atomic<bool> stopping { false };
	atomic<bool> redraw { false };
	atomic<bool> coreNum_reset { false };
	bool pause_output = false;
	string debug_bg;

	void run(const string&, bool, bool) {}
	void stop() { stopping = true; }
}

void term_resize(bool) {}
void banner_gen() {}
void clean_quit(int) {
	Global::quitting = true;
	Runner::stopping = true;
}

namespace Cpu {
	string box;
	int x = 0, y = 0, width = 80, height = 0, min_width = 60, min_height = 8;
	bool shown = true, redraw = false;
}

namespace Mem {
	string box;
	int x = 0, y = 0, width = 80, height = 0, min_width = 45, min_height = 6;
	bool shown = true, redraw = false;
}

namespace Net {
	string box;
	int x = 0, y = 0, width = 80, height = 0, min_width = 45, min_height = 6;
	bool shown = true, redraw = false;
}

namespace Proc {
	string box;
	int x = 0, y = 0, width = 80, height = 0, min_width = 55, min_height = 10;
	bool shown = true, redraw = false;
	int select_max = 0;
	atomic<int> detailed_pid { 0 };
	int selected_pid = 0, start = 0, selected = 0, selected_depth = 0;
	int scroll_pos = 0;
	string selected_name;
	atomic<bool> resized { false };
}

#if defined(GPU_SUPPORT)
namespace Gpu {
	vector<string> box;
	int width = 80, total_height = 0, min_width = 60, min_height = 6;
	vector<int> x_vec, y_vec;
	vector<bool> redraw;
	int shown = 1;
	int count = 0;
	vector<int> shown_panels;
}
#endif
