#include <gtk/gtk.h>

#include "../assets/cuptimer/anim01.xpm"
#include "../assets/cuptimer/anim02.xpm"
#include "../assets/cuptimer/anim03.xpm"
#include "xpm-util.h"

typedef struct {
    GtkApplication *application;
    GtkWidget *picture;
    GtkWidget *progress;
    GtkWidget *status;
    GtkWidget *choices;
    GtkWidget *done;
    cairo_surface_t *frames[3];
    unsigned int frame;
    gint64 deadline;
    int duration;
    int last_second;
    guint tick_id;
} CupTimer;

static void
draw_face(GtkDrawingArea *area, cairo_t *cr, int width, int height,
          gpointer user_data)
{
    CupTimer *timer = user_data;
    (void)area;
    (void)width;
    (void)height;
    cairo_set_source_surface(cr, timer->frames[timer->frame], 0.0, 0.0);
    cairo_paint(cr);
}

static gboolean
update_timer(gpointer user_data)
{
    CupTimer *timer = user_data;
    const gint64 now = g_get_monotonic_time();
    const gint64 remaining_us = MAX((gint64)0, timer->deadline - now);
    const int seconds = (int)((remaining_us + G_USEC_PER_SEC - 1) /
                              G_USEC_PER_SEC);
    const double elapsed = (double)(timer->duration * G_USEC_PER_SEC -
                                    remaining_us);
    char label[64];

    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(timer->progress),
        CLAMP(elapsed / (timer->duration * (double)G_USEC_PER_SEC), 0.0, 1.0));

    if (remaining_us == 0) {
        timer->frame = 2;
        gtk_widget_queue_draw(timer->picture);
        gtk_label_set_text(GTK_LABEL(timer->status), "できたよ☆");
        gtk_widget_set_visible(timer->done, TRUE);
        timer->tick_id = 0;
        return G_SOURCE_REMOVE;
    }

    if (seconds != timer->last_second) {
        g_snprintf(label, sizeof(label), "あと %d秒だよ", seconds);
        gtk_label_set_text(GTK_LABEL(timer->status), label);
        timer->frame = (unsigned int)seconds & 1U;
        gtk_widget_queue_draw(timer->picture);
        timer->last_second = seconds;
    }
    return G_SOURCE_CONTINUE;
}

static void
start_timer(GtkButton *button, gpointer user_data)
{
    CupTimer *timer = user_data;
    const int seconds = GPOINTER_TO_INT(
        g_object_get_data(G_OBJECT(button), "seconds"));

    timer->duration = seconds;
    timer->deadline = g_get_monotonic_time() +
                      (gint64)seconds * G_USEC_PER_SEC;
    timer->last_second = -1;
    gtk_widget_set_visible(timer->choices, FALSE);
    gtk_widget_set_visible(timer->done, FALSE);
    update_timer(timer);
    timer->tick_id = g_timeout_add(250, update_timer, timer);
}

static void
quit_timer(GtkButton *button, gpointer user_data)
{
    CupTimer *timer = user_data;
    (void)button;
    g_application_quit(G_APPLICATION(timer->application));
}

static GtkWidget *
make_choice(CupTimer *timer, const char *label, int seconds)
{
    GtkWidget *button = gtk_button_new_with_label(label);
    g_object_set_data(G_OBJECT(button), "seconds", GINT_TO_POINTER(seconds));
    g_signal_connect(button, "clicked", G_CALLBACK(start_timer), timer);
    return button;
}

static void
free_timer(gpointer data)
{
    CupTimer *timer = data;

    if (timer->tick_id != 0)
        g_source_remove(timer->tick_id);
    for (unsigned int i = 0; i < G_N_ELEMENTS(timer->frames); ++i)
        cairo_surface_destroy(timer->frames[i]);
    g_free(timer);
}

static void
activate(GtkApplication *application, gpointer user_data)
{
    static const char **const pictures[3] = {
        (const char **)anim01, (const char **)anim02, (const char **)anim03
    };
    CupTimer *timer = g_new0(CupTimer, 1);
    GtkWidget *window = gtk_application_window_new(application);
    GtkWidget *outer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    GtkWidget *controls = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);

    (void)user_data;
    timer->application = application;
    for (unsigned int i = 0; i < G_N_ELEMENTS(timer->frames); ++i)
        timer->frames[i] = accone_cairo_surface_from_xpm(pictures[i]);

    gtk_window_set_title(GTK_WINDOW(window), "Instant Noodle Timer");
    gtk_window_set_resizable(GTK_WINDOW(window), FALSE);
    gtk_widget_set_margin_top(outer, 12);
    gtk_widget_set_margin_bottom(outer, 12);
    gtk_widget_set_margin_start(outer, 12);
    gtk_widget_set_margin_end(outer, 12);

    timer->picture = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(timer->picture), 81);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(timer->picture), 81);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(timer->picture), draw_face,
                                   timer, NULL);
    gtk_box_append(GTK_BOX(outer), timer->picture);

    gtk_widget_set_size_request(controls, 245, -1);
    timer->progress = gtk_progress_bar_new();
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(timer->progress), 0.0);
    gtk_widget_set_hexpand(timer->progress, TRUE);
    gtk_box_append(GTK_BOX(controls), timer->progress);

    timer->status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(timer->status), 1.0f);
    gtk_widget_set_vexpand(timer->status, TRUE);
    gtk_widget_set_valign(timer->status, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(controls), timer->status);

    timer->choices = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_halign(timer->choices, GTK_ALIGN_END);
    gtk_box_append(GTK_BOX(timer->choices), make_choice(timer, "5 min", 300));
    gtk_box_append(GTK_BOX(timer->choices), make_choice(timer, "4 min", 240));
    gtk_box_append(GTK_BOX(timer->choices), make_choice(timer, "3 min", 180));
    gtk_box_append(GTK_BOX(controls), timer->choices);

    timer->done = gtk_button_new_with_label("いただきます");
    gtk_widget_set_halign(timer->done, GTK_ALIGN_START);
    gtk_widget_set_visible(timer->done, FALSE);
    g_signal_connect(timer->done, "clicked", G_CALLBACK(quit_timer), timer);
    gtk_box_append(GTK_BOX(controls), timer->done);

    gtk_box_append(GTK_BOX(outer), controls);
    gtk_window_set_child(GTK_WINDOW(window), outer);
    g_object_set_data_full(G_OBJECT(window), "timer-state", timer, free_timer);
    gtk_window_present(GTK_WINDOW(window));
}

int
main(int argc, char **argv)
{
    accone_configure_renderer();
    GtkApplication *application = gtk_application_new(
        "io.github.marwuint.CupTimer", G_APPLICATION_DEFAULT_FLAGS);
    int status;

    g_signal_connect(application, "activate", G_CALLBACK(activate), NULL);
    status = g_application_run(G_APPLICATION(application), argc, argv);
    g_object_unref(application);
    return status;
}
