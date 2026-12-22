/* Nordstjernen — shell-side install, removal and switching of browser plug-ins. */

#ifndef NS_PLUGINS_H
#define NS_PLUGINS_H

#include <gtk/gtk.h>

#include "procview.h"

G_BEGIN_DECLS

void ns_plugins_ensure_root(void);
gboolean ns_plugins_any_enabled(void);
void ns_plugins_handle_request(GtkWindow *parent, NsProcView *view,
                               const char *request);

G_END_DECLS

#endif
