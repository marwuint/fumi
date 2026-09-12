#include <gtk/gtk.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../assets/kanon-info/snow.xpm"
#include "xpm-util.h"

static constexpr int DEFAULT_WIDTH = 480;
static constexpr int DEFAULT_HEIGHT = 360;
static constexpr int FRAMES_PER_SECOND = 12;
static constexpr int MESSAGE_FRAMES = 80;
static constexpr int SPRITE_SIZE = 16;

typedef struct {
    int phase;
    int sprite;
    int period;
    double x;
    double y;
    double fall;
    double amplitude;
} Snowflake;

typedef struct {
    bool fullscreen;
    int width;
    int height;
} Options;

typedef struct {
    GtkWidget *window;
    GtkWidget *area;
    cairo_surface_t *snow;
    PangoFontDescription *font;
    GRand *random;
    Snowflake *flakes;
    guint tick_id;
    size_t flake_count;
    size_t background_count;
    int width;
    int height;
    int message_frame;
    int message_step;
    char message[256];
} KanonInfo;

static double
random_between(KanonInfo *info, double lower, double upper)
{
    return lower + (upper - lower) * g_rand_double(info->random);
}

static void
reset_snow(KanonInfo *info, int width, int height)
{
    const size_t count = (size_t)(4 * (width / 240 + 1) *
                                  (height / 180 + 1));

    g_free(info->flakes);
    info->flakes = g_new0(Snowflake, count);
    info->flake_count = count;
    info->background_count = count * 3 / 5;
    info->width = width;
    info->height = height;

    for (size_t i = 0; i < count; ++i) {
        Snowflake *flake = &info->flakes[i];

        flake->sprite = (int)(4 * i / count);
        flake->phase = g_rand_int_range(info->random, 0, 4096);
        flake->period = 32 + 16 * g_rand_int_range(info->random, 0, 4);
        flake->x = random_between(info, 0.0, width);
        flake->y = random_between(info, 0.0, height);
        flake->fall = (flake->sprite + 4) * 0.5;
        flake->amplitude = random_between(info, 1.0, 5.0);
    }
}

static void
advance_snowflake(KanonInfo *info, Snowflake *flake)
{
    if (flake->y > info->height + 8.0) {
        flake->y = -9.0;
        flake->x = random_between(info, 0.0, info->width);
    }

    ++flake->phase;
    flake->y += flake->fall;
}

static void
draw_snowflake(cairo_t *cr, const KanonInfo *info, const Snowflake *flake)
{
    const int phase = flake->phase % flake->period;
    const double sway = flake->amplitude *
        sin(2.0 * G_PI * phase / flake->period);
    const double x = floor(flake->x + sway) - 7.0;
    const double y = floor(flake->y) - 7.0;

    cairo_save(cr);
    cairo_rectangle(cr, x, y, SPRITE_SIZE, SPRITE_SIZE);
    cairo_clip(cr);
    cairo_set_source_surface(cr, info->snow,
                             x - flake->sprite * SPRITE_SIZE, y);
    cairo_paint(cr);
    cairo_restore(cr);
}

static void
set_current_time(char *buffer, size_t size)
{
    const time_t now = time(nullptr);
    struct tm local;

    if (localtime_r(&now, &local) == nullptr ||
        strftime(buffer, size, "%Y年%m月%d日 %H時%M分%S秒", &local) == 0)
        g_strlcpy(buffer, "現在時刻を取得できません", size);
}

static void
next_message(KanonInfo *info)
{
    switch (info->message_step) {
    case 0:
        info->message[0] = '\0';
        info->message_step = g_rand_boolean(info->random) ? 1 : 4;
        break;
    case 1:
        g_strlcpy(info->message, "あれからどれくらい経ったのだろう…",
                  sizeof(info->message));
        info->message_step = 2;
        break;
    case 2:
        g_strlcpy(info->message, "最後に時計を見たのはいつだったか",
                  sizeof(info->message));
        info->message_step = 3;
        break;
    case 3:
        set_current_time(info->message, sizeof(info->message));
        info->message_step = 0;
        break;
    case 4:
        g_strlcpy(info->message, "どうしてボクはここにいるんだろう…",
                  sizeof(info->message));
        info->message_step = 5;
        break;
    case 5:
        g_strlcpy(info->message, "雪の降りしきる中に",
                  sizeof(info->message));
        info->message_step = 6;
        break;
    case 6:
        g_strlcpy(info->message, "キミはだれ？ボクは、ボクは…",
                  sizeof(info->message));
        info->message_step = 7;
        break;
    case 7:
        g_snprintf(info->message, sizeof(info->message),
                   "Login user name : %s", g_get_user_name());
        info->message_step = 0;
        break;
    default:
        info->message_step = 0;
        next_message(info);
        break;
    }
}

static void
draw_message(cairo_t *cr, KanonInfo *info)
{
    PangoLayout *layout;
    int text_width;
    int text_height;
    const double progress = info->message_frame / (double)MESSAGE_FRAMES;
    double opacity = 1.0;
    double y;

    if (info->message[0] == '\0')
        return;

    if (progress < 0.25)
        opacity = progress * 4.0;
    else if (progress > 0.75)
        opacity = (1.0 - progress) * 4.0;

    layout = pango_cairo_create_layout(cr);
    pango_layout_set_font_description(layout, info->font);
    pango_layout_set_text(layout, info->message, -1);
    pango_layout_get_pixel_size(layout, &text_width, &text_height);
    y = info->height / 2.0 - info->height / 12.0 +
        info->height / 6.0 * progress - text_height / 2.0;

    cairo_move_to(cr, (info->width - text_width) / 2.0, y);
    cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, CLAMP(opacity, 0.0, 1.0));
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static void
draw_scene(GtkDrawingArea *area, cairo_t *cr, int width, int height,
           gpointer user_data)
{
    KanonInfo *info = user_data;

    (void)area;
    if (width != info->width || height != info->height)
        reset_snow(info, MAX(width, 1), MAX(height, 1));

    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);
    for (size_t i = 0; i < info->background_count; ++i)
        draw_snowflake(cr, info, &info->flakes[i]);
    draw_message(cr, info);
    for (size_t i = info->background_count; i < info->flake_count; ++i)
        draw_snowflake(cr, info, &info->flakes[i]);
}

static gboolean
tick_scene(gpointer user_data)
{
    KanonInfo *info = user_data;

    for (size_t i = 0; i < info->flake_count; ++i)
        advance_snowflake(info, &info->flakes[i]);

    if (++info->message_frame >= MESSAGE_FRAMES) {
        info->message_frame = 0;
        next_message(info);
    }
    gtk_widget_queue_draw(info->area);
    return G_SOURCE_CONTINUE;
}

static void
leave_fullscreen(KanonInfo *info)
{
    if (gtk_window_is_fullscreen(GTK_WINDOW(info->window)))
        gtk_window_unfullscreen(GTK_WINDOW(info->window));
}

static void
click_scene(GtkGestureClick *gesture, int presses, double x, double y,
            gpointer user_data)
{
    (void)gesture;
    (void)presses;
    (void)x;
    (void)y;
    leave_fullscreen(user_data);
}

static gboolean
key_scene(GtkEventControllerKey *controller, guint keyval, guint keycode,
          GdkModifierType state, gpointer user_data)
{
    KanonInfo *info = user_data;

    (void)controller;
    (void)keyval;
    (void)keycode;
    (void)state;
    if (!gtk_window_is_fullscreen(GTK_WINDOW(info->window)))
        return false;
    leave_fullscreen(info);
    return true;
}

static void
free_info(gpointer data)
{
    KanonInfo *info = data;

    if (info->tick_id != 0)
        g_source_remove(info->tick_id);
    cairo_surface_destroy(info->snow);
    pango_font_description_free(info->font);
    g_rand_free(info->random);
    g_free(info->flakes);
    g_free(info);
}

static void
activate(GtkApplication *application, gpointer user_data)
{
    const Options *options = user_data;
    KanonInfo *info = g_new0(KanonInfo, 1);
    GtkWidget *window = gtk_application_window_new(application);
    GtkGesture *click = gtk_gesture_click_new();
    GtkEventController *keys = gtk_event_controller_key_new();

    info->window = window;
    info->area = gtk_drawing_area_new();
    info->snow = accone_cairo_surface_from_xpm((const char **)snow_xpm);
    info->font = pango_font_description_from_string("Sans Bold 16");
    info->random = g_rand_new_with_seed((guint32)(g_get_real_time() ^
                                                  (gint64)getpid()));
    next_message(info);

    gtk_window_set_title(GTK_WINDOW(window), "Kanon Info");
    gtk_window_set_default_size(GTK_WINDOW(window), options->width,
                                options->height);
    gtk_window_set_resizable(GTK_WINDOW(window), true);
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(info->area),
                                       options->width);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(info->area),
                                        options->height);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(info->area), draw_scene,
                                   info, nullptr);
    gtk_window_set_child(GTK_WINDOW(window), info->area);

    g_signal_connect(click, "pressed", G_CALLBACK(click_scene), info);
    gtk_widget_add_controller(info->area, GTK_EVENT_CONTROLLER(click));
    g_signal_connect(keys, "key-pressed", G_CALLBACK(key_scene), info);
    gtk_widget_add_controller(window, keys);

    info->tick_id = g_timeout_add(1000 / FRAMES_PER_SECOND, tick_scene, info);
    g_object_set_data_full(G_OBJECT(window), "kanon-info-state", info,
                           free_info);
    if (options->fullscreen)
        gtk_window_fullscreen(GTK_WINDOW(window));
    gtk_window_present(GTK_WINDOW(window));
}

static bool
parse_geometry(const char *geometry, int *width, int *height)
{
    char *end;
    const long parsed_width = strtol(geometry, &end, 10);
    long parsed_height;

    if (end == geometry)
        return geometry[0] == '+' || geometry[0] == '-';
    if (*end != 'x' && *end != 'X')
        return false;
    parsed_height = strtol(end + 1, &end, 10);
    if (parsed_width < 160 || parsed_width > 16384 ||
        parsed_height < 120 || parsed_height > 16384)
        return false;
    if (*end != '\0' && *end != '+' && *end != '-')
        return false;
    *width = (int)parsed_width;
    *height = (int)parsed_height;
    return true;
}

static void
print_help(const char *program)
{
    g_print("Usage: %s [OPTIONS]\n"
            "  -root, --fullscreen       start fullscreen\n"
            "  -geometry GEOMETRY        set window size (for example 640x480)\n"
            "  --geometry=GEOMETRY       set window size\n"
            "  -h, --help                show this help\n", program);
}

int
main(int argc, char **argv)
{
    Options options = { false, DEFAULT_WIDTH, DEFAULT_HEIGHT };
    GtkApplication *application;
    char *application_argv[] = { argv[0], nullptr };
    int status;

    for (int i = 1; i < argc; ++i) {
        const char *geometry = nullptr;

        if (strcmp(argv[i], "-root") == 0 ||
            strcmp(argv[i], "--fullscreen") == 0) {
            options.fullscreen = true;
        } else if (strcmp(argv[i], "-h") == 0 ||
                   strcmp(argv[i], "--help") == 0) {
            print_help(argv[0]);
            return EXIT_SUCCESS;
        } else if ((strcmp(argv[i], "-geometry") == 0 ||
                    strcmp(argv[i], "--geometry") == 0) && i + 1 < argc) {
            geometry = argv[++i];
        } else if (g_str_has_prefix(argv[i], "--geometry=")) {
            geometry = argv[i] + strlen("--geometry=");
        } else {
            g_printerr("%s: unknown option: %s\n", argv[0], argv[i]);
            return EXIT_FAILURE;
        }

        if (geometry != nullptr &&
            !parse_geometry(geometry, &options.width, &options.height)) {
            g_printerr("%s: invalid geometry: %s\n", argv[0], geometry);
            return EXIT_FAILURE;
        }
    }

    accone_configure_renderer();
    application = gtk_application_new("io.github.marwuint.KanonInfo",
                                       G_APPLICATION_NON_UNIQUE);
    g_signal_connect(application, "activate", G_CALLBACK(activate), &options);
    status = g_application_run(G_APPLICATION(application), 1,
                               application_argv);
    g_object_unref(application);
    return status;
}
