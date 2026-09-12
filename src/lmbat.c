/*
 * GTK 4 port of lm_batmon 0.98.
 * Original program and graphics by Rero2 (K. Kunikane), ふみふみキック.
 * Distributed under the GNU General Public License, version 2.
 */

#include <errno.h>
#include <gtk/gtk.h>

#include "../assets/battery/girl-ac.xpm"
#include "../assets/battery/girl-battery.xpm"
#include "../assets/battery/girl-unknown.xpm"
#include "../assets/battery/girl-bar.xpm"
#include "../assets/battery/penguin-ac.xpm"
#include "../assets/battery/penguin-battery.xpm"
#include "../assets/battery/penguin-unknown.xpm"
#include "../assets/battery/penguin-bar.xpm"
#include "xpm-util.h"

static constexpr unsigned MASCOT_COUNT = 2;
static constexpr unsigned FACE_COUNT = 3;
static constexpr int BAR_HEIGHT = 52;

typedef enum : unsigned char {
    MASCOT_GIRL,
    MASCOT_PENGUIN
} Mascot;

typedef enum : unsigned char {
    POWER_AC,
    POWER_BATTERY,
    POWER_UNKNOWN
} PowerState;

typedef struct {
    PowerState state;
    int percent;
    unsigned batteries;
    char description[32];
} PowerInfo;

typedef struct {
    GtkApplication *application;
    GtkWidget *area;
    GtkWidget *popover;
    cairo_surface_t *faces[MASCOT_COUNT][FACE_COUNT];
    cairo_surface_t *bars[MASCOT_COUNT];
    PowerInfo power;
    Mascot mascot;
    guint refresh_id;
} LmBat;

static constexpr int mascot_widths[MASCOT_COUNT] = { 75, 79 };
static constexpr int bar_y[MASCOT_COUNT] = { 43, 44 };

static char *
read_attribute(const char *directory, const char *name)
{
    char *path = g_build_filename(directory, name, (const char *)nullptr);
    char *contents = nullptr;

    if (!g_file_get_contents(path, &contents, nullptr, nullptr))
        contents = nullptr;
    g_free(path);
    if (contents != nullptr)
        g_strstrip(contents);
    return contents;
}

static bool
read_uint64_attribute(const char *directory, const char *name, guint64 *value)
{
    char *contents = read_attribute(directory, name);
    char *end = nullptr;
    guint64 parsed;

    if (contents == nullptr || *contents == '\0') {
        g_free(contents);
        return false;
    }
    if (*contents == '-') {
        g_free(contents);
        return false;
    }

    errno = 0;
    parsed = g_ascii_strtoull(contents, &end, 10);
    if (errno != 0 || end == contents || *end != '\0') {
        g_free(contents);
        return false;
    }

    *value = parsed;
    g_free(contents);
    return true;
}

static bool
status_is(const char *status, const char *expected)
{
    return status != nullptr && g_ascii_strcasecmp(status, expected) == 0;
}

static PowerInfo
query_power(void)
{
    const char *root = g_getenv("LMBAT_POWER_SUPPLY_PATH");
    PowerInfo info = { POWER_UNKNOWN, -1, 0, "unavailable" };
    bool external_known = false;
    bool external_online = false;
    bool discharging = false;
    bool charging = false;
    bool full = false;
    guint64 energy_now = 0, energy_full = 0;
    guint64 charge_now = 0, charge_full = 0;
    unsigned energy_count = 0, charge_count = 0;
    unsigned percent_count = 0;
    guint percent_sum = 0;
    GError *error = nullptr;
    GDir *entries;
    const char *entry;

    if (root == nullptr || *root == '\0')
        root = "/sys/class/power_supply";

    entries = g_dir_open(root, 0, &error);
    if (entries == nullptr) {
        g_clear_error(&error);
        return info;
    }

    while ((entry = g_dir_read_name(entries)) != nullptr) {
        char *directory = g_build_filename(root, entry,
                                           (const char *)nullptr);
        char *type = read_attribute(directory, "type");

        if (type == nullptr) {
            g_free(directory);
            continue;
        }

        if (g_ascii_strcasecmp(type, "Battery") == 0) {
            guint64 present = 1;
            guint64 capacity;
            guint64 battery_energy_now = 0;
            guint64 battery_energy_full = 0;
            guint64 battery_charge_now = 0;
            guint64 battery_charge_full = 0;
            bool have_energy;
            bool have_charge;
            char *status;

            if (read_uint64_attribute(directory, "present", &present) &&
                present == 0) {
                g_free(type);
                g_free(directory);
                continue;
            }

            ++info.batteries;
            status = read_attribute(directory, "status");
            discharging |= status_is(status, "Discharging");
            charging |= status_is(status, "Charging");
            full |= status_is(status, "Full");
            g_free(status);

            have_energy = read_uint64_attribute(directory, "energy_now",
                                                &battery_energy_now) &&
                          read_uint64_attribute(directory, "energy_full",
                                                &battery_energy_full) &&
                          battery_energy_full > 0;
            if (have_energy) {
                energy_now += battery_energy_now;
                energy_full += battery_energy_full;
                ++energy_count;
            }

            have_charge = read_uint64_attribute(directory, "charge_now",
                                                &battery_charge_now) &&
                          read_uint64_attribute(directory, "charge_full",
                                                &battery_charge_full) &&
                          battery_charge_full > 0;
            if (have_charge) {
                charge_now += battery_charge_now;
                charge_full += battery_charge_full;
                ++charge_count;
            }

            if (read_uint64_attribute(directory, "capacity", &capacity)) {
                percent_sum += (guint)MIN(capacity, (guint64)100);
                ++percent_count;
            } else if (have_energy) {
                percent_sum += (guint)MIN(battery_energy_now * 100 /
                                          battery_energy_full, (guint64)100);
                ++percent_count;
            } else if (have_charge) {
                percent_sum += (guint)MIN(battery_charge_now * 100 /
                                          battery_charge_full, (guint64)100);
                ++percent_count;
            }
        } else {
            guint64 online;

            if (read_uint64_attribute(directory, "online", &online)) {
                external_known = true;
                external_online |= online != 0;
            }
        }

        g_free(type);
        g_free(directory);
    }
    g_dir_close(entries);

    if (info.batteries == 0)
        return info;

    if (energy_count == info.batteries && energy_full > 0)
        info.percent = (int)MIN(energy_now * 100 / energy_full, (guint64)100);
    else if (charge_count == info.batteries && charge_full > 0)
        info.percent = (int)MIN(charge_now * 100 / charge_full, (guint64)100);
    else if (percent_count > 0)
        info.percent = (int)(percent_sum / percent_count);

    if (info.percent < 0) {
        g_strlcpy(info.description, "capacity unavailable",
                  sizeof(info.description));
        return info;
    }

    if (external_online || (!external_known && (charging || full))) {
        info.state = POWER_AC;
        g_strlcpy(info.description, charging ? "charging" :
                  (full ? "full" : "on AC"), sizeof(info.description));
    } else {
        info.state = POWER_BATTERY;
        g_strlcpy(info.description, discharging ? "discharging" : "on battery",
                  sizeof(info.description));
    }

    return info;
}

static void
draw_monitor(GtkDrawingArea *area, cairo_t *cr, int width, int height,
             gpointer user_data)
{
    LmBat *monitor = user_data;
    const unsigned face = monitor->power.state;

    (void)area;
    (void)width;
    (void)height;
    cairo_set_source_surface(cr, monitor->faces[monitor->mascot][face], 0.0, 0.0);
    cairo_paint(cr);

    if (monitor->power.state != POWER_UNKNOWN && monitor->power.percent >= 0) {
        const int fill = monitor->power.percent * BAR_HEIGHT / 100;
        const int y = bar_y[monitor->mascot] + BAR_HEIGHT - fill;

        cairo_save(cr);
        cairo_rectangle(cr, 4.0, y, 31.0, fill);
        cairo_clip(cr);
        cairo_set_source_surface(cr, monitor->bars[monitor->mascot], 4.0, y);
        cairo_paint(cr);
        cairo_restore(cr);
    }
}

static gboolean
refresh_monitor(gpointer user_data)
{
    LmBat *monitor = user_data;
    char tooltip[128];

    monitor->power = query_power();
    if (monitor->power.state == POWER_UNKNOWN) {
        if (monitor->power.batteries == 0)
            g_snprintf(tooltip, sizeof(tooltip),
                       "No battery detected\nRight-click to choose a mascot");
        else
            g_snprintf(tooltip, sizeof(tooltip),
                       "Battery capacity unavailable\nRight-click to choose a mascot");
    } else {
        g_snprintf(tooltip, sizeof(tooltip), "%u %s: %d%% (%s)\n"
                   "Right-click to choose a mascot",
                   monitor->power.batteries,
                   monitor->power.batteries == 1 ? "battery" : "batteries",
                   monitor->power.percent, monitor->power.description);
    }
    gtk_widget_set_tooltip_text(monitor->area, tooltip);
    gtk_widget_queue_draw(monitor->area);
    return G_SOURCE_CONTINUE;
}

static void
select_mascot(GtkButton *button, gpointer user_data)
{
    LmBat *monitor = user_data;

    monitor->mascot = (Mascot)GPOINTER_TO_UINT(
        g_object_get_data(G_OBJECT(button), "mascot"));
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(monitor->area),
                                       mascot_widths[monitor->mascot]);
    gtk_popover_popdown(GTK_POPOVER(monitor->popover));
    gtk_widget_queue_resize(monitor->area);
    gtk_widget_queue_draw(monitor->area);
}

static void
quit_monitor(GtkButton *button, gpointer user_data)
{
    LmBat *monitor = user_data;

    (void)button;
    g_application_quit(G_APPLICATION(monitor->application));
}

static GtkWidget *
make_menu(LmBat *monitor)
{
    static const char *const labels[MASCOT_COUNT] = {
        "Girl mascot", "Penguin mascot"
    };
    GtkWidget *popover = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);

    gtk_widget_set_margin_top(box, 6);
    gtk_widget_set_margin_bottom(box, 6);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);

    for (unsigned i = 0; i < MASCOT_COUNT; ++i) {
        GtkWidget *button = gtk_button_new_with_label(labels[i]);
        gtk_widget_add_css_class(button, "flat");
        g_object_set_data(G_OBJECT(button), "mascot", GUINT_TO_POINTER(i));
        g_signal_connect(button, "clicked", G_CALLBACK(select_mascot), monitor);
        gtk_box_append(GTK_BOX(box), button);
    }

    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    GtkWidget *quit = gtk_button_new_with_label("Quit");
    gtk_widget_add_css_class(quit, "flat");
    g_signal_connect(quit, "clicked", G_CALLBACK(quit_monitor), monitor);
    gtk_box_append(GTK_BOX(box), quit);

    gtk_popover_set_child(GTK_POPOVER(popover), box);
    gtk_popover_set_autohide(GTK_POPOVER(popover), true);
    return popover;
}

static void
show_menu(GtkGestureClick *gesture, int presses, double x, double y,
          gpointer user_data)
{
    LmBat *monitor = user_data;
    GdkRectangle point = { (int)x, (int)y, 1, 1 };

    (void)gesture;
    (void)presses;
    gtk_popover_set_pointing_to(GTK_POPOVER(monitor->popover), &point);
    gtk_popover_popup(GTK_POPOVER(monitor->popover));
}

static void
begin_window_move(GtkGestureClick *gesture, int presses, double x, double y,
                  gpointer user_data)
{
    LmBat *monitor = user_data;
    GtkNative *native = gtk_widget_get_native(monitor->area);
    GdkSurface *surface = native == nullptr ? nullptr :
                          gtk_native_get_surface(native);
    GtkEventController *controller = GTK_EVENT_CONTROLLER(gesture);
    GdkDevice *device = gtk_event_controller_get_current_event_device(controller);

    (void)presses;
    if (surface != nullptr && GDK_IS_TOPLEVEL(surface) && device != nullptr) {
        gdk_toplevel_begin_move(GDK_TOPLEVEL(surface), device, GDK_BUTTON_PRIMARY,
                                x, y,
                                gtk_event_controller_get_current_event_time(controller));
    }
}

static gboolean
key_pressed(GtkEventControllerKey *controller, guint keyval, guint keycode,
            GdkModifierType state, gpointer user_data)
{
    LmBat *monitor = user_data;

    (void)controller;
    (void)keycode;
    (void)state;
    if (keyval == GDK_KEY_Escape || gdk_keyval_to_lower(keyval) == GDK_KEY_q) {
        g_application_quit(G_APPLICATION(monitor->application));
        return true;
    }
    return false;
}

static void
free_monitor(gpointer data)
{
    LmBat *monitor = data;

    if (monitor->refresh_id != 0)
        g_source_remove(monitor->refresh_id);
    for (unsigned mascot = 0; mascot < MASCOT_COUNT; ++mascot) {
        for (unsigned face = 0; face < FACE_COUNT; ++face)
            cairo_surface_destroy(monitor->faces[mascot][face]);
        cairo_surface_destroy(monitor->bars[mascot]);
    }
    g_free(monitor);
}

static void
install_transparent_style(void)
{
    GtkCssProvider *provider = gtk_css_provider_new();
    const char *css = "window.lmbat { background-color: transparent; }";

#if GTK_CHECK_VERSION(4, 12, 0)
    gtk_css_provider_load_from_string(provider, css);
#else
    gtk_css_provider_load_from_data(provider, css, -1);
#endif
    gtk_style_context_add_provider_for_display(gdk_display_get_default(),
        GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static void
activate(GtkApplication *application, gpointer user_data)
{
    static const char **const pictures[MASCOT_COUNT][FACE_COUNT] = {
        {
            (const char **)apm_0_xpm,
            (const char **)apm_1_xpm,
            (const char **)apm_2_xpm
        },
        {
            (const char **)apmpen_0,
            (const char **)apmpen_1,
            (const char **)apmpen_2
        }
    };
    static const char **const bar_pictures[MASCOT_COUNT] = {
        (const char **)apm_3_xpm, (const char **)apmpen_3
    };
    LmBat *monitor = g_new0(LmBat, 1);
    GtkWidget *window = gtk_application_window_new(application);
    GtkGesture *right_click;
    GtkGesture *left_drag;
    GtkEventController *keys;

    (void)user_data;
    monitor->application = application;
    monitor->mascot = MASCOT_GIRL;
    for (unsigned mascot = 0; mascot < MASCOT_COUNT; ++mascot) {
        for (unsigned face = 0; face < FACE_COUNT; ++face)
            monitor->faces[mascot][face] =
                accone_cairo_surface_from_xpm(pictures[mascot][face]);
        monitor->bars[mascot] =
            accone_cairo_surface_from_xpm(bar_pictures[mascot]);
    }

    install_transparent_style();
    gtk_window_set_title(GTK_WINDOW(window), "LmBat");
    gtk_window_set_decorated(GTK_WINDOW(window), false);
    gtk_window_set_resizable(GTK_WINDOW(window), false);
    gtk_widget_add_css_class(window, "lmbat");

    monitor->area = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(monitor->area),
                                       mascot_widths[monitor->mascot]);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(monitor->area), 101);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(monitor->area), draw_monitor,
                                   monitor, nullptr);
    gtk_widget_set_focusable(monitor->area, true);
    gtk_window_set_child(GTK_WINDOW(window), monitor->area);

    monitor->popover = make_menu(monitor);
    gtk_widget_set_parent(monitor->popover, monitor->area);

    right_click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(right_click),
                                  GDK_BUTTON_SECONDARY);
    g_signal_connect(right_click, "pressed", G_CALLBACK(show_menu), monitor);
    gtk_widget_add_controller(monitor->area, GTK_EVENT_CONTROLLER(right_click));

    left_drag = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(left_drag),
                                  GDK_BUTTON_PRIMARY);
    g_signal_connect(left_drag, "pressed", G_CALLBACK(begin_window_move), monitor);
    gtk_widget_add_controller(monitor->area, GTK_EVENT_CONTROLLER(left_drag));

    keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(key_pressed), monitor);
    gtk_widget_add_controller(window, keys);

    refresh_monitor(monitor);
    monitor->refresh_id = g_timeout_add_seconds(3, refresh_monitor, monitor);
    g_object_set_data_full(G_OBJECT(window), "lmbat-state", monitor, free_monitor);
    gtk_window_present(GTK_WINDOW(window));
    gtk_widget_grab_focus(monitor->area);
}

static int
print_power(void)
{
    const PowerInfo power = query_power();

    if (power.state == POWER_UNKNOWN) {
        if (power.batteries == 0)
            g_print("unavailable\tno battery detected\n");
        else
            g_print("unavailable\t%u %s\n", power.batteries,
                    power.batteries == 1 ? "battery" : "batteries");
        return 1;
    }

    g_print("%d%%\t%s\t%u %s\n", power.percent, power.description,
            power.batteries, power.batteries == 1 ? "battery" : "batteries");
    return 0;
}

static void
print_help(const char *program)
{
    g_print("Usage:\n  %s [OPTION...]\n\n"
            "Options:\n"
            "  --print     Print the current capacity and power state, then exit\n"
            "  -h, --help  Show this help\n\n"
            "In the window, drag with the left mouse button, right-click to choose\n"
            "a mascot, and press q or Escape to quit.\n", program);
}

int
main(int argc, char **argv)
{
    GtkApplication *application;
    int status;

    for (int i = 1; i < argc; ++i) {
        if (g_strcmp0(argv[i], "--help") == 0 ||
            g_strcmp0(argv[i], "-h") == 0) {
            print_help(argv[0]);
            return 0;
        }
        if (g_strcmp0(argv[i], "--print") == 0)
            return print_power();
    }

    accone_configure_renderer();
    application = gtk_application_new("io.github.marwuint.LmBat",
                                      G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(application, "activate", G_CALLBACK(activate), nullptr);
    status = g_application_run(G_APPLICATION(application), argc, argv);
    g_object_unref(application);
    return status;
}
