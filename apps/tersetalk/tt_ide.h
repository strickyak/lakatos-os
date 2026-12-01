#pragma once

#include "tt_wm.h"

namespace tt {

int openWorkspaceWindow(WindowManager& wm);
int openBrowserWindow(WindowManager& wm);
int openBrowserForClass(WindowManager& wm, const char* className);
int openTranscriptWindow(WindowManager& wm);

}  // namespace tt
