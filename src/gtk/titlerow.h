/* Nordstjernen: title bar row: tabs or toolbar, browser name and window controls.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: LicenseRef-NSL-1.0 OR GPL-3.0-or-later
 */

#ifndef NORDSTJERNEN_GTK_TITLEROW_H
#define NORDSTJERNEN_GTK_TITLEROW_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

GtkWidget *ns_title_row_new(GtkWidget *content);

void ns_title_row_set_content(GtkWidget *row, GtkWidget *content);

G_END_DECLS

#endif
