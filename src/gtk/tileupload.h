/* Nordstjernen: uploads page tiles straight into GL textures when GTK draws with GL. */

#ifndef NS_TILEUPLOAD_H
#define NS_TILEUPLOAD_H

#include <gtk/gtk.h>

G_BEGIN_DECLS

void ns_tile_upload_init(GtkWidget *widget);
gboolean ns_tile_upload_available(void);
gboolean ns_tile_upload_begin(void);
GdkTexture *ns_tile_upload_texture(const unsigned char *pixels, int width,
                                   int height);
void ns_tile_upload_end(void);

G_END_DECLS

#endif
