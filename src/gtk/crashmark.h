/* Nordstjernen — tells whether the browser crashed the last time it ran. */
#ifndef NS_CRASHMARK_H
#define NS_CRASHMARK_H

#include <glib.h>

gboolean ns_crashmark_open(void);
void     ns_crashmark_close(void);

#endif
