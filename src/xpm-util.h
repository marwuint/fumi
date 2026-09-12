#ifndef ACCONE_XPM_UTIL_H
#define ACCONE_XPM_UTIL_H

#include <gtk/gtk.h>
#include <stdint.h>

static void
accone_configure_renderer(void)
{
    if (g_getenv("GSK_RENDERER") == nullptr)
        g_setenv("GSK_RENDERER", "cairo", false);
    if (g_getenv("GDK_DISABLE") == nullptr)
        g_setenv("GDK_DISABLE", "gl", false);
}

static cairo_surface_t *
accone_cairo_surface_from_xpm(const char **xpm)
{
    GdkPixbuf *pixbuf = gdk_pixbuf_new_from_xpm_data(xpm);
    const int width = gdk_pixbuf_get_width(pixbuf);
    const int height = gdk_pixbuf_get_height(pixbuf);
    const int source_stride = gdk_pixbuf_get_rowstride(pixbuf);
    const int channels = gdk_pixbuf_get_n_channels(pixbuf);
    const guchar *source = gdk_pixbuf_read_pixels(pixbuf);
    cairo_surface_t *surface = cairo_image_surface_create(
        CAIRO_FORMAT_ARGB32, width, height);
    const int target_stride = cairo_image_surface_get_stride(surface);
    unsigned char *target = cairo_image_surface_get_data(surface);

    for (int y = 0; y < height; ++y) {
        const guchar *source_row = source + y * source_stride;
        uint32_t *target_row = (uint32_t *)(target + y * target_stride);
        for (int x = 0; x < width; ++x) {
            const guchar *pixel = source_row + x * channels;
            const uint32_t alpha = channels == 4 ? pixel[3] : 255;
            const uint32_t red = pixel[0] * alpha / 255;
            const uint32_t green = pixel[1] * alpha / 255;
            const uint32_t blue = pixel[2] * alpha / 255;
            target_row[x] = alpha << 24 | red << 16 | green << 8 | blue;
        }
    }

    cairo_surface_mark_dirty(surface);
    g_object_unref(pixbuf);
    return surface;
}

#endif
