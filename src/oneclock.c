#include <gtk/gtk.h>
#include <time.h>

#include "../assets/oneclock/char01.xpm"
#include "../assets/oneclock/char02.xpm"
#include "../assets/oneclock/char03.xpm"
#include "../assets/oneclock/char04.xpm"
#include "../assets/oneclock/char05.xpm"
#include "../assets/oneclock/char06.xpm"
#include "xpm-util.h"

static constexpr unsigned FACE_COUNT = 6;

typedef struct {
    GtkApplication *application;
    GtkWidget *area;
    GtkWidget *popover;
    cairo_surface_t *faces[FACE_COUNT];
    guint tick_id;
    unsigned face;
} Clock;

static const char *const character_names[FACE_COUNT] = {
    "長森 瑞佳", "七瀬 留美", "椎名 繭",
    "上月 澪", "里村 茜", "川名 みさき"
};

static void
draw_text(cairo_t *cr, const char *text, double x, double y)
{
    cairo_text_extents_t extents;

    cairo_text_extents(cr, text, &extents);
    cairo_move_to(cr, x - 1.0, y);
    cairo_text_path(cr, text);
    cairo_move_to(cr, x + 1.0, y);
    cairo_text_path(cr, text);
    cairo_move_to(cr, x, y - 1.0);
    cairo_text_path(cr, text);
    cairo_move_to(cr, x, y + 1.0);
    cairo_text_path(cr, text);
    cairo_set_source_rgb(cr, 0.03, 0.03, 0.05);
    cairo_fill(cr);

    cairo_move_to(cr, x, y);
    cairo_set_source_rgb(cr, 0.88, 0.88, 0.97);
    cairo_show_text(cr, text);
    (void)extents;
}

static void
draw_clock(GtkDrawingArea *area, cairo_t *cr, int width, int height,
           gpointer user_data)
{
    Clock *clock = user_data;
    char date_text[32];
    char time_text[32];
    time_t now = time(nullptr);
    struct tm local;

    (void)area;
    (void)width;
    (void)height;

    localtime_r(&now, &local);
    strftime(date_text, sizeof(date_text), "%b.%d.%Y", &local);
    strftime(time_text, sizeof(time_text), "%H:%M:%S", &local);

    cairo_set_source_surface(cr, clock->faces[clock->face], 0.0, 0.0);
    cairo_paint(cr);

    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                           CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, 24.0);
    draw_text(cr, date_text, 10.0, 174.0);
    draw_text(cr, time_text, 88.0, 205.0);
}

static gboolean
queue_clock_redraw(gpointer user_data)
{
    Clock *clock = user_data;
    gtk_widget_queue_draw(clock->area);
    return G_SOURCE_CONTINUE;
}

static void
select_face(GtkButton *button, gpointer user_data)
{
    Clock *clock = user_data;
    clock->face = GPOINTER_TO_UINT(
        g_object_get_data(G_OBJECT(button), "face-index"));
    gtk_popover_popdown(GTK_POPOVER(clock->popover));
    gtk_widget_queue_draw(clock->area);
}

static void
quit_clock(GtkButton *button, gpointer user_data)
{
    Clock *clock = user_data;
    (void)button;
    g_application_quit(G_APPLICATION(clock->application));
}

static void
show_character_menu(GtkGestureClick *gesture, int presses, double x,
                    double y, gpointer user_data)
{
    Clock *clock = user_data;
    GdkRectangle point = { (int)x, (int)y, 1, 1 };

    (void)gesture;
    (void)presses;
    gtk_popover_set_pointing_to(GTK_POPOVER(clock->popover), &point);
    gtk_popover_popup(GTK_POPOVER(clock->popover));
}

static GtkWidget *
make_character_menu(Clock *clock)
{
    GtkWidget *popover = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);

    gtk_widget_add_css_class(box, "menu");
    gtk_widget_set_margin_top(box, 6);
    gtk_widget_set_margin_bottom(box, 6);
    gtk_widget_set_margin_start(box, 6);
    gtk_widget_set_margin_end(box, 6);

    for (unsigned i = 0; i < FACE_COUNT; ++i) {
        GtkWidget *button = gtk_button_new_with_label(character_names[i]);
        gtk_widget_add_css_class(button, "flat");
        g_object_set_data(G_OBJECT(button), "face-index", GUINT_TO_POINTER(i));
        g_signal_connect(button, "clicked", G_CALLBACK(select_face), clock);
        gtk_box_append(GTK_BOX(box), button);
    }

    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    GtkWidget *quit = gtk_button_new_with_label("終了");
    gtk_widget_add_css_class(quit, "flat");
    g_signal_connect(quit, "clicked", G_CALLBACK(quit_clock), clock);
    gtk_box_append(GTK_BOX(box), quit);

    gtk_popover_set_child(GTK_POPOVER(popover), box);
    gtk_popover_set_autohide(GTK_POPOVER(popover), true);
    return popover;
}

static void
free_clock(gpointer data)
{
    Clock *clock = data;

    if (clock->tick_id != 0)
        g_source_remove(clock->tick_id);
    for (unsigned i = 0; i < FACE_COUNT; ++i)
        cairo_surface_destroy(clock->faces[i]);
    g_free(clock);
}

static void
activate(GtkApplication *application, gpointer user_data)
{
    static const char **const pictures[FACE_COUNT] = {
        (const char **)char01_xpm, (const char **)char02_xpm,
        (const char **)char03_xpm, (const char **)char04_xpm,
        (const char **)char05_xpm, (const char **)char06_xpm
    };
    Clock *clock = g_new0(Clock, 1);
    GtkWidget *window = gtk_application_window_new(application);
    GtkGesture *click;

    (void)user_data;
    clock->application = application;
    for (unsigned i = 0; i < FACE_COUNT; ++i)
        clock->faces[i] = accone_cairo_surface_from_xpm(pictures[i]);

    gtk_window_set_title(GTK_WINDOW(window), "One Clock");
    gtk_window_set_resizable(GTK_WINDOW(window), false);

    clock->area = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(clock->area), 200);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(clock->area), 221);
    gtk_widget_set_tooltip_text(clock->area,
                                "Right-click to choose a character");
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(clock->area), draw_clock,
                                   clock, nullptr);
    gtk_window_set_child(GTK_WINDOW(window), clock->area);

    clock->popover = make_character_menu(clock);
    gtk_widget_set_parent(clock->popover, clock->area);

    click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click),
                                  GDK_BUTTON_SECONDARY);
    g_signal_connect(click, "pressed", G_CALLBACK(show_character_menu), clock);
    gtk_widget_add_controller(clock->area, GTK_EVENT_CONTROLLER(click));

    clock->tick_id = g_timeout_add_seconds(1, queue_clock_redraw, clock);
    g_object_set_data_full(G_OBJECT(window), "clock-state", clock, free_clock);
    gtk_window_present(GTK_WINDOW(window));
}

int
main(int argc, char **argv)
{
    accone_configure_renderer();
    GtkApplication *application = gtk_application_new(
        "io.github.marwuint.OneClock", G_APPLICATION_DEFAULT_FLAGS);
    int status;

    g_signal_connect(application, "activate", G_CALLBACK(activate), nullptr);
    status = g_application_run(G_APPLICATION(application), argc, argv);
    g_object_unref(application);
    return status;
}
