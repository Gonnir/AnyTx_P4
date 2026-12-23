#pragma once
void psram_code_begin();             // the program copied into PSRAM and running on from there (to be called before starting the tasks)
const char* psram_code_status();     // one line for the log
