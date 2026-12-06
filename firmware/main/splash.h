#pragma once

/** Draw the splash frame (title bar + version) and start its timer. */
void splash_start(const char *version);

/** Update the single status row; includes a short readability delay. */
void splash_status(const char *message);

/** Hold the splash until the minimum duration has elapsed. */
void splash_finish(void);
