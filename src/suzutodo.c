/*
 * Suzutodo -- a GTK 4 port of "Suzu no Bibouroku".
 *
 * Original Kylix/Delphi program and artwork:
 *   Copyright (C) 2001 rero2@yuumu.org (Fumi Fumi Kick)
 * GTK 4 port:
 *   Copyright (C) 2026 the fumi contributors
 *
 * Program code is distributed under the GNU GPL version 2.  Suzu and
 * related character rights belong to Tactics; see assets/suzutodo/README.
 */

#include <gtk/gtk.h>
#include <glib/gstdio.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../assets/suzutodo/background.xpm"
#include "../assets/suzutodo/suzu-smile.xpm"
#include "xpm-util.h"

typedef struct {
    char *memo;
    bool done;
    guint priority;
    GDate target_date;
    GDate end_date;
} Task;

typedef enum : unsigned char {
    SORT_DATE,
    SORT_PRIORITY,
    SORT_MEMO
} SortMode;

typedef struct {
    GtkWidget *window;
    GtkListBox *list;
    GtkDropDown *view_picker;
    GtkLabel *talk;
    GtkLabel *clock;
    GtkDrawingArea *scene;
    GtkWidget *edit_button;
    GtkWidget *done_button;
    GtkWidget *delete_button;
    GPtrArray *tasks;
    char *data_path;
    SortMode sort_mode;
    bool smiling;
    guint talk_timer;
    guint clock_timer;
    cairo_surface_t *background;
    cairo_surface_t *smile;
} SuzuTodo;

typedef struct {
    SuzuTodo *app;
    Task *task;
    GtkTextView *memo;
    GtkDropDown *priority;
    GtkCalendar *target;
    GtkCalendar *ended;
    GtkCheckButton *done;
    GtkWidget *ended_box;
    GtkLabel *error;
} Editor;

static const char *const priority_names[] = { "高い", "普通", "低い" };

static void refresh_list(SuzuTodo *app);
static bool save_tasks(SuzuTodo *app);
static void open_editor(SuzuTodo *app, Task *task);

static void
task_free(gpointer data)
{
    Task *task = data;

    g_free(task->memo);
    g_free(task);
}

static void
date_today(GDate *date)
{
    GDateTime *now = g_date_time_new_now_local();

    g_date_clear(date, 1);
    g_date_set_dmy(date, (GDateDay)g_date_time_get_day_of_month(now),
                   (GDateMonth)g_date_time_get_month(now),
                   (GDateYear)g_date_time_get_year(now));
    g_date_time_unref(now);
}

static char *
date_string(const GDate *date)
{
    return g_strdup_printf("%04u-%02u-%02u", g_date_get_year(date),
                           g_date_get_month(date), g_date_get_day(date));
}

static bool
parse_date(const char *text, GDate *date)
{
    unsigned year, month, day;

    if (text == nullptr ||
        (sscanf(text, "%u-%u-%u", &year, &month, &day) != 3 &&
         sscanf(text, "%u/%u/%u", &year, &month, &day) != 3))
        return false;
    if (year < 1 || year > 9999)
        return false;
    g_date_clear(date, 1);
    if (!g_date_valid_dmy((GDateDay)day, (GDateMonth)month,
                          (GDateYear)year))
        return false;
    g_date_set_dmy(date, (GDateDay)day, (GDateMonth)month,
                   (GDateYear)year);
    return true;
}

static void
calendar_set_date(GtkCalendar *calendar, const GDate *date)
{
    GDateTime *value = g_date_time_new_local(g_date_get_year(date),
                                             g_date_get_month(date),
                                             g_date_get_day(date), 12, 0, 0);

    gtk_calendar_set_date(calendar, value);
    g_date_time_unref(value);
}

static void
calendar_get_date(GtkCalendar *calendar, GDate *date)
{
    GDateTime *value = gtk_calendar_get_date(calendar);

    g_date_clear(date, 1);
    g_date_set_dmy(date, (GDateDay)g_date_time_get_day_of_month(value),
                   (GDateMonth)g_date_time_get_month(value),
                   (GDateYear)g_date_time_get_year(value));
    g_date_time_unref(value);
}

static bool
is_overdue(const Task *task)
{
    GDate today;

    if (task->done)
        return false;
    date_today(&today);
    return g_date_compare(&task->target_date, &today) < 0;
}

static Task *
selected_task(SuzuTodo *app)
{
    GtkListBoxRow *row = gtk_list_box_get_selected_row(app->list);

    return row == nullptr ? nullptr :
           g_object_get_data(G_OBJECT(row), "task");
}

static void
update_action_buttons(SuzuTodo *app)
{
    Task *task = selected_task(app);
    const bool selected = task != nullptr;

    gtk_widget_set_sensitive(app->edit_button, selected);
    gtk_widget_set_sensitive(app->done_button, selected);
    gtk_widget_set_sensitive(app->delete_button, selected);
    gtk_button_set_label(GTK_BUTTON(app->done_button),
                         selected && task->done ? "もどすの" : "おわったの");
}

static int
compare_tasks(gconstpointer left, gconstpointer right, gpointer user_data)
{
    const Task *a = *(Task *const *)left;
    const Task *b = *(Task *const *)right;
    const SuzuTodo *app = user_data;
    int result;

    if (app->sort_mode == SORT_PRIORITY) {
        result = (a->priority > b->priority) - (a->priority < b->priority);
    } else if (app->sort_mode == SORT_MEMO) {
        result = g_utf8_collate(a->memo, b->memo);
    } else if (a->done && b->done) {
        result = g_date_compare(&b->end_date, &a->end_date);
    } else {
        result = g_date_compare(&a->target_date, &b->target_date);
    }
    if (result == 0)
        result = g_utf8_collate(a->memo, b->memo);
    return result;
}

static GtkWidget *
column_label(const char *text, int width, float alignment)
{
    GtkWidget *label = gtk_label_new(text);

    gtk_label_set_xalign(GTK_LABEL(label), alignment);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    if (width > 0)
        gtk_widget_set_size_request(label, width, -1);
    else
        gtk_widget_set_hexpand(label, true);
    return label;
}

static GtkWidget *
make_task_row(Task *task)
{
    GtkWidget *row = gtk_list_box_row_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *priority;
    GtkWidget *date;
    GtkWidget *memo;
    char *date_text;

    if (task->done)
        date_text = date_string(&task->end_date);
    else
        date_text = date_string(&task->target_date);
    priority = column_label(priority_names[MIN(task->priority, 2)], 72, 0.5f);
    date = column_label(date_text, 104, 0.5f);
    memo = column_label(task->memo, -1, 0.0f);
    gtk_label_set_wrap(GTK_LABEL(memo), false);
    gtk_box_append(GTK_BOX(box), priority);
    gtk_box_append(GTK_BOX(box), date);
    gtk_box_append(GTK_BOX(box), memo);
    gtk_widget_set_margin_start(box, 8);
    gtk_widget_set_margin_end(box, 8);
    gtk_widget_set_margin_top(box, 6);
    gtk_widget_set_margin_bottom(box, 6);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    g_object_set_data(G_OBJECT(row), "task", task);
    if (is_overdue(task)) {
        gtk_widget_add_css_class(row, "overdue");
        gtk_widget_set_tooltip_text(row, "This task is overdue");
    } else if (task->done) {
        gtk_widget_set_opacity(row, 0.65);
    }
    g_free(date_text);
    return row;
}

static bool
task_is_visible(SuzuTodo *app, const Task *task)
{
    guint view = gtk_drop_down_get_selected(app->view_picker);

    return view == 2 || (view == 0 && !task->done) ||
           (view == 1 && task->done);
}

static void
refresh_list(SuzuTodo *app)
{
    GtkWidget *child;
    GPtrArray *visible = g_ptr_array_new();

    while ((child = gtk_widget_get_first_child(GTK_WIDGET(app->list))) !=
           nullptr)
        gtk_list_box_remove(app->list, child);

    for (guint i = 0; i < app->tasks->len; ++i) {
        Task *task = g_ptr_array_index(app->tasks, i);
        if (task_is_visible(app, task))
            g_ptr_array_add(visible, task);
    }
    g_ptr_array_sort_with_data(visible, compare_tasks, app);
    for (guint i = 0; i < visible->len; ++i)
        gtk_list_box_append(app->list,
                            make_task_row(g_ptr_array_index(visible, i)));
    g_ptr_array_free(visible, true);
    update_action_buttons(app);
}

static gboolean
restore_clock(gpointer user_data)
{
    SuzuTodo *app = user_data;

    app->talk_timer = 0;
    app->smiling = false;
    gtk_widget_set_visible(GTK_WIDGET(app->talk), false);
    gtk_widget_set_visible(GTK_WIDGET(app->clock), true);
    gtk_widget_queue_draw(GTK_WIDGET(app->scene));
    return G_SOURCE_REMOVE;
}

static void
suzu_says(SuzuTodo *app, const char *message)
{
    if (app->talk_timer != 0)
        g_source_remove(app->talk_timer);
    app->smiling = true;
    gtk_label_set_text(app->talk, message);
    gtk_widget_set_visible(GTK_WIDGET(app->clock), false);
    gtk_widget_set_visible(GTK_WIDGET(app->talk), true);
    gtk_widget_queue_draw(GTK_WIDGET(app->scene));
    app->talk_timer = g_timeout_add_seconds(4, restore_clock, app);
}

static gboolean
update_clock(gpointer user_data)
{
    SuzuTodo *app = user_data;
    GDateTime *now = g_date_time_new_now_local();
    char *text = g_date_time_format(now, "%b %-d %Y  %-H:%M");

    gtk_label_set_text(app->clock, text);
    g_free(text);
    g_date_time_unref(now);
    return G_SOURCE_CONTINUE;
}

static void
draw_scene(GtkDrawingArea *area, cairo_t *cr, int width, int height,
           gpointer user_data)
{
    SuzuTodo *app = user_data;
    double scale = MIN((double)width / 496.0, (double)height / 260.0);
    double x = ((double)width - 496.0 * scale) / 2.0;
    double y = ((double)height - 260.0 * scale) / 2.0;

    (void)area;
    cairo_set_source_rgb(cr, 0.81, 0.97, 0.97);
    cairo_paint(cr);
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, scale, scale);
    cairo_set_source_surface(cr, app->background, 0.0, 0.0);
    cairo_paint(cr);
    if (app->smiling) {
        cairo_set_source_surface(cr, app->smile, 346.0, 43.0);
        cairo_paint(cr);
    }
    cairo_restore(cr);
}

static bool
atomic_write(const char *path, const char *data, gsize length, GError **error)
{
    char *temporary = g_strconcat(path, ".XXXXXX", (const char *)nullptr);
    int descriptor = g_mkstemp_full(temporary, O_RDWR, 0o600);
    gsize written = 0;
    bool ok = true;

    if (descriptor < 0) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "Cannot create %s: %s", temporary, g_strerror(errno));
        g_free(temporary);
        return false;
    }
    while (written < length) {
        ssize_t amount = write(descriptor, data + written, length - written);
        if (amount < 0 && errno == EINTR)
            continue;
        if (amount <= 0) {
            g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                        "Cannot write %s: %s", temporary, g_strerror(errno));
            ok = false;
            break;
        }
        written += (gsize)amount;
    }
    if (ok && fsync(descriptor) != 0) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "Cannot sync %s: %s", temporary, g_strerror(errno));
        ok = false;
    }
    if (close(descriptor) != 0 && ok) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "Cannot close %s: %s", temporary, g_strerror(errno));
        ok = false;
    }
    if (ok && g_rename(temporary, path) != 0) {
        g_set_error(error, G_FILE_ERROR, g_file_error_from_errno(errno),
                    "Cannot replace %s: %s", path, g_strerror(errno));
        ok = false;
    }
    if (!ok)
        g_unlink(temporary);
    g_free(temporary);
    return ok;
}

static bool
save_tasks(SuzuTodo *app)
{
    GKeyFile *key = g_key_file_new();
    char *contents;
    gsize length;
    GError *error = nullptr;
    bool ok;

    g_key_file_set_integer(key, "Suzutodo", "format", 1);
    g_key_file_set_integer(key, "Suzutodo", "tasks", (int)app->tasks->len);
    for (guint i = 0; i < app->tasks->len; ++i) {
        Task *task = g_ptr_array_index(app->tasks, i);
        char *group = g_strdup_printf("Task %u", i);
        char *target = date_string(&task->target_date);
        char *ended = date_string(&task->end_date);

        g_key_file_set_string(key, group, "memo", task->memo);
        g_key_file_set_boolean(key, group, "done", task->done);
        g_key_file_set_integer(key, group, "priority", (int)task->priority);
        g_key_file_set_string(key, group, "target-date", target);
        g_key_file_set_string(key, group, "end-date", ended);
        g_free(target);
        g_free(ended);
        g_free(group);
    }
    contents = g_key_file_to_data(key, &length, nullptr);
    ok = atomic_write(app->data_path, contents, length, &error);
    if (!ok) {
        char *message = g_strdup_printf("I couldn't save the list: %s",
                                        error->message);
        suzu_says(app, message);
        g_free(message);
        g_clear_error(&error);
    }
    g_free(contents);
    g_key_file_unref(key);
    return ok;
}

static void
load_tasks(SuzuTodo *app)
{
    GKeyFile *key = g_key_file_new();
    GError *error = nullptr;

    if (!g_key_file_load_from_file(key, app->data_path, G_KEY_FILE_NONE,
                                   &error)) {
        if (!g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT))
            g_warning("Could not load %s: %s", app->data_path, error->message);
        g_clear_error(&error);
        g_key_file_unref(key);
        return;
    }
    int count = g_key_file_get_integer(key, "Suzutodo", "tasks", &error);
    if (error != nullptr || count < 0 || count > 100000) {
        g_warning("Ignoring invalid Suzutodo task count");
        g_clear_error(&error);
        g_key_file_unref(key);
        return;
    }
    for (int i = 0; i < count; ++i) {
        char *group = g_strdup_printf("Task %d", i);
        Task *task = g_new0(Task, 1);
        char *target;
        char *ended;

        task->memo = g_key_file_get_string(key, group, "memo", nullptr);
        task->done = g_key_file_get_boolean(key, group, "done", nullptr);
        task->priority = (guint)CLAMP(
            g_key_file_get_integer(key, group, "priority", nullptr), 0, 2);
        target = g_key_file_get_string(key, group, "target-date", nullptr);
        ended = g_key_file_get_string(key, group, "end-date", nullptr);
        if (task->memo == nullptr || !parse_date(target, &task->target_date) ||
            !parse_date(ended, &task->end_date)) {
            task_free(task);
        } else {
            g_ptr_array_add(app->tasks, task);
        }
        g_free(target);
        g_free(ended);
        g_free(group);
    }
    g_key_file_unref(key);
}

static char *
between(const char *body, const char *opening, const char *closing)
{
    const char *start = strstr(body, opening);
    const char *end;

    if (start == nullptr)
        return nullptr;
    start += strlen(opening);
    end = strstr(start, closing);
    return end == nullptr ? nullptr : g_strndup(start, (gsize)(end - start));
}

static bool
import_legacy(SuzuTodo *app)
{
    const char *legacy_path = "SUZUTODO.DAT";
    char *raw = nullptr;
    char *utf8 = nullptr;
    gsize length;
    const char *position;

    if (g_file_test(app->data_path, G_FILE_TEST_EXISTS) ||
        !g_file_get_contents(legacy_path, &raw, &length, nullptr))
        return false;
    if (g_utf8_validate(raw, (gssize)length, nullptr))
        utf8 = g_strdup(raw);
    else
        utf8 = g_convert(raw, (gssize)length, "UTF-8", "EUC-JP", nullptr,
                         nullptr, nullptr);
    if (utf8 == nullptr)
        utf8 = g_convert(raw, (gssize)length, "UTF-8", "SHIFT_JIS", nullptr,
                         nullptr, nullptr);
    g_free(raw);
    if (utf8 == nullptr)
        return false;

    position = utf8;
    while ((position = strstr(position, "<job>")) != nullptr) {
        const char *end = strstr(position, "</job>");
        char *job;
        char *memo;
        char *term;
        char *ended;
        Task *task;

        if (end == nullptr)
            break;
        job = g_strndup(position + 5, (gsize)(end - position - 5));
        memo = between(job, "<memo>", "</memo>");
        term = between(job, "<term ", ">");
        ended = between(job, "<end ", ">");
        if (memo != nullptr && term != nullptr && ended != nullptr) {
            task = g_new0(Task, 1);
            task->memo = g_strdup(g_strstrip(memo));
            task->done = strstr(job, "<done>") != nullptr;
            task->priority = strstr(job, "<hurry>") != nullptr ? 0 :
                             strstr(job, "<quite>") != nullptr ? 2 : 1;
            if (parse_date(g_strstrip(term), &task->target_date) &&
                parse_date(g_strstrip(ended), &task->end_date))
                g_ptr_array_add(app->tasks, task);
            else
                task_free(task);
        }
        g_free(memo);
        g_free(term);
        g_free(ended);
        g_free(job);
        position = end + 6;
    }
    g_free(utf8);
    if (app->tasks->len == 0)
        return false;
    save_tasks(app);
    return true;
}

static void
editor_done_toggled(GtkCheckButton *button, gpointer user_data)
{
    Editor *editor = user_data;

    gtk_widget_set_sensitive(editor->ended_box,
                             gtk_check_button_get_active(button));
}

static GtkWidget *
calendar_frame(const char *title, GtkCalendar **calendar)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    GtkWidget *label = gtk_label_new(title);

    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    *calendar = GTK_CALENDAR(gtk_calendar_new());
    gtk_box_append(GTK_BOX(box), label);
    gtk_box_append(GTK_BOX(box), GTK_WIDGET(*calendar));
    return box;
}

static void
editor_cancel_clicked(GtkButton *button, gpointer user_data)
{
    (void)button;
    gtk_window_destroy(GTK_WINDOW(user_data));
}

static void
editor_save_clicked(GtkButton *button, gpointer user_data)
{
    Editor *editor = user_data;

    (void)button;
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(editor->memo);
    GtkTextIter start, end;
    char *memo;
    Task *task = editor->task;

    gtk_text_buffer_get_bounds(buffer, &start, &end);
    memo = gtk_text_buffer_get_text(buffer, &start, &end, false);
    g_strstrip(memo);
    if (*memo == '\0') {
        gtk_label_set_text(editor->error, "Please enter something to do.");
        g_free(memo);
        return;
    }
    if (task == nullptr) {
        task = g_new0(Task, 1);
        g_ptr_array_add(editor->app->tasks, task);
    } else {
        g_free(task->memo);
    }
    task->memo = memo;
    task->priority = gtk_drop_down_get_selected(editor->priority);
    calendar_get_date(editor->target, &task->target_date);
    task->done = gtk_check_button_get_active(editor->done);
    calendar_get_date(editor->ended, &task->end_date);
    save_tasks(editor->app);
    refresh_list(editor->app);
    suzu_says(editor->app, editor->task == nullptr ?
              "Added to the list. Let's do our best!" :
              "All fixed up for you.");
    gtk_window_destroy(GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(button))));
}

static void
open_editor(SuzuTodo *app, Task *task)
{
    static const char *const priorities[] = {
        "高い", "普通", "低い", nullptr
    };
    Editor *editor = g_new0(Editor, 1);
    GtkWidget *dialog = gtk_window_new();
    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *grid = gtk_grid_new();
    GtkWidget *label = gtk_label_new("やること (What needs doing?)");
    GtkWidget *memo_scroll = gtk_scrolled_window_new();
    GtkWidget *dates = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 18);
    GtkWidget *actions = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *cancel = gtk_button_new_with_label("Cancel");
    GtkWidget *save = gtk_button_new_with_label("Save");
    GDate today;

    editor->app = app;
    editor->task = task;
    editor->memo = GTK_TEXT_VIEW(gtk_text_view_new());
    editor->priority = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(priorities));
    editor->done = GTK_CHECK_BUTTON(
        gtk_check_button_new_with_label("おわった (Completed)"));
    editor->error = GTK_LABEL(gtk_label_new(""));
    editor->ended_box = calendar_frame("おわったひ (Completion date)",
                                       &editor->ended);
    GtkWidget *target_box = calendar_frame("きじつ (Target date)",
                                           &editor->target);

    gtk_window_set_title(GTK_WINDOW(dialog),
                         task == nullptr ? "A new thing" : "Edit task");
    gtk_window_set_transient_for(GTK_WINDOW(dialog), GTK_WINDOW(app->window));
    gtk_window_set_modal(GTK_WINDOW(dialog), true);
    gtk_window_set_destroy_with_parent(GTK_WINDOW(dialog), true);
    gtk_window_set_default_size(GTK_WINDOW(dialog), 560, 470);
    gtk_widget_set_margin_start(grid, 18);
    gtk_widget_set_margin_end(grid, 18);
    gtk_widget_set_margin_top(grid, 12);
    gtk_widget_set_margin_bottom(grid, 12);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 10);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
    gtk_text_view_set_wrap_mode(editor->memo, GTK_WRAP_WORD_CHAR);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(memo_scroll),
                                  GTK_WIDGET(editor->memo));
    gtk_widget_set_size_request(memo_scroll, -1, 85);
    gtk_box_append(GTK_BOX(dates), target_box);
    gtk_box_append(GTK_BOX(dates), editor->ended_box);
    gtk_grid_attach(GTK_GRID(grid), label, 0, 0, 2, 1);
    gtk_grid_attach(GTK_GRID(grid), memo_scroll, 0, 1, 2, 1);
    gtk_grid_attach(GTK_GRID(grid), gtk_label_new("ゆうせん (Priority)"),
                    0, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), GTK_WIDGET(editor->priority), 1, 2, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), dates, 0, 3, 2, 1);
    gtk_grid_attach(GTK_GRID(grid), GTK_WIDGET(editor->done), 0, 4, 2, 1);
    gtk_grid_attach(GTK_GRID(grid), GTK_WIDGET(editor->error), 0, 5, 2, 1);
    gtk_widget_add_css_class(GTK_WIDGET(editor->error), "error");
    gtk_widget_set_margin_start(content, 18);
    gtk_widget_set_margin_end(content, 18);
    gtk_widget_set_margin_top(content, 12);
    gtk_widget_set_margin_bottom(content, 12);
    gtk_box_append(GTK_BOX(content), grid);
    gtk_widget_set_halign(actions, GTK_ALIGN_END);
    gtk_box_append(GTK_BOX(actions), cancel);
    gtk_box_append(GTK_BOX(actions), save);
    gtk_box_append(GTK_BOX(content), actions);
    gtk_window_set_child(GTK_WINDOW(dialog), content);

    date_today(&today);
    if (task == nullptr) {
        calendar_set_date(editor->target, &today);
        calendar_set_date(editor->ended, &today);
        gtk_drop_down_set_selected(editor->priority, 1);
    } else {
        GtkTextBuffer *buffer = gtk_text_view_get_buffer(editor->memo);
        gtk_text_buffer_set_text(buffer, task->memo, -1);
        calendar_set_date(editor->target, &task->target_date);
        calendar_set_date(editor->ended, &task->end_date);
        gtk_drop_down_set_selected(editor->priority, task->priority);
        gtk_check_button_set_active(editor->done, task->done);
    }
    editor_done_toggled(editor->done, editor);
    g_signal_connect(editor->done, "toggled",
                     G_CALLBACK(editor_done_toggled), editor);
    g_object_set_data_full(G_OBJECT(dialog), "editor", editor, g_free);
    g_signal_connect(cancel, "clicked", G_CALLBACK(editor_cancel_clicked), dialog);
    g_signal_connect(save, "clicked", G_CALLBACK(editor_save_clicked), editor);
    gtk_window_present(GTK_WINDOW(dialog));
}

static void
add_clicked(GtkButton *button, gpointer user_data)
{
    (void)button;
    open_editor(user_data, nullptr);
}

static void
edit_clicked(GtkButton *button, gpointer user_data)
{
    SuzuTodo *app = user_data;

    (void)button;
    Task *task = selected_task(app);
    if (task != nullptr)
        open_editor(app, task);
}

static void
row_activated(GtkListBox *box, GtkListBoxRow *row, gpointer user_data)
{
    (void)box;
    open_editor(user_data, g_object_get_data(G_OBJECT(row), "task"));
}

static void
complete_clicked(GtkButton *button, gpointer user_data)
{
    SuzuTodo *app = user_data;
    Task *task = selected_task(app);

    (void)button;
    if (task == nullptr)
        return;
    task->done = !task->done;
    if (task->done)
        date_today(&task->end_date);
    save_tasks(app);
    refresh_list(app);
    suzu_says(app, task->done ? "Nice work. One more thing finished!" :
                               "Reopened. I'll keep it safe.");
}

typedef struct {
    SuzuTodo *app;
    Task *task;
    GtkWidget *owner;
} DeleteRequest;

static void
delete_chosen(GObject *source, GAsyncResult *result, gpointer user_data)
{
    DeleteRequest *request = user_data;
    GError *error = nullptr;
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source),
                                                 result, &error);

    if (error == nullptr && choice == 1 &&
        g_ptr_array_remove(request->app->tasks, request->task)) {
        save_tasks(request->app);
        refresh_list(request->app);
        suzu_says(request->app, "Deleted. Poof!");
    }
    g_clear_error(&error);
    g_object_unref(request->owner);
    g_free(request);
}

static void
delete_clicked(GtkButton *button, gpointer user_data)
{
    SuzuTodo *app = user_data;
    Task *task = selected_task(app);
    GtkAlertDialog *dialog;
    DeleteRequest *request;
    static const char *const buttons[] = { "Cancel", "Delete", nullptr };

    (void)button;
    if (task == nullptr)
        return;
    request = g_new(DeleteRequest, 1);
    request->app = app;
    request->task = task;
    request->owner = g_object_ref(app->window);
    dialog = gtk_alert_dialog_new("Delete task?");
    gtk_alert_dialog_set_detail(dialog,
                                "This task will be permanently removed.");
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_choose(dialog, GTK_WINDOW(app->window), nullptr,
                            delete_chosen, request);
    g_object_unref(dialog);
}

static void
clear_chosen(GObject *source, GAsyncResult *result, gpointer user_data)
{
    GtkWidget *owner = user_data;
    SuzuTodo *app = g_object_get_data(G_OBJECT(owner), "suzutodo-state");
    GError *error = nullptr;
    int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source),
                                                 result, &error);

    if (error == nullptr && choice == 1) {
        for (guint i = app->tasks->len; i > 0; --i) {
            Task *task = g_ptr_array_index(app->tasks, i - 1);
            if (task->done)
                g_ptr_array_remove_index(app->tasks, i - 1);
        }
        save_tasks(app);
        refresh_list(app);
        suzu_says(app, "The finished list is tidy again.");
    }
    g_clear_error(&error);
    g_object_unref(owner);
}

static void
clear_clicked(GtkButton *button, gpointer user_data)
{
    SuzuTodo *app = user_data;
    GtkAlertDialog *dialog;
    static const char *const buttons[] = { "Cancel", "Clear", nullptr };

    (void)button;
    dialog = gtk_alert_dialog_new("Clear completed tasks?");
    gtk_alert_dialog_set_detail(
        dialog, "Every completed task will be permanently removed.");
    gtk_alert_dialog_set_buttons(dialog, buttons);
    gtk_alert_dialog_set_cancel_button(dialog, 0);
    gtk_alert_dialog_set_default_button(dialog, 0);
    gtk_alert_dialog_choose(dialog, GTK_WINDOW(app->window), nullptr,
                            clear_chosen, g_object_ref(app->window));
    g_object_unref(dialog);
}

static void
selection_changed(GtkListBox *box, GtkListBoxRow *row, gpointer user_data)
{
    (void)box;
    (void)row;
    update_action_buttons(user_data);
}

static void
view_changed(GtkDropDown *picker, GParamSpec *property, gpointer user_data)
{
    (void)picker;
    (void)property;
    refresh_list(user_data);
}

static void
sort_clicked(GtkButton *button, gpointer user_data)
{
    SuzuTodo *app = user_data;

    app->sort_mode = GPOINTER_TO_INT(
        g_object_get_data(G_OBJECT(button), "sort-mode"));
    refresh_list(app);
}

static GtkWidget *
sort_button(SuzuTodo *app, const char *label, SortMode mode, int width,
            bool expand)
{
    GtkWidget *button = gtk_button_new_with_label(label);

    if (width > 0)
        gtk_widget_set_size_request(button, width, -1);
    gtk_widget_set_hexpand(button, expand);
    g_object_set_data(G_OBJECT(button), "sort-mode", GINT_TO_POINTER(mode));
    g_signal_connect(button, "clicked", G_CALLBACK(sort_clicked), app);
    return button;
}

static gboolean
window_close_requested(GtkWindow *window, gpointer user_data)
{
    (void)window;
    save_tasks(user_data);
    return false;
}

static void
app_state_free(gpointer data)
{
    SuzuTodo *app = data;

    if (app->talk_timer != 0)
        g_source_remove(app->talk_timer);
    if (app->clock_timer != 0)
        g_source_remove(app->clock_timer);
    cairo_surface_destroy(app->background);
    cairo_surface_destroy(app->smile);
    g_ptr_array_free(app->tasks, true);
    g_free(app->data_path);
    g_free(app);
}

static void
install_style(void)
{
    GtkCssProvider *provider = gtk_css_provider_new();
    const char *css =
        ".overdue { background-color: alpha(@error_color, 0.20); }"
        ".scene-text { color: #261d28; font-size: 24px; font-weight: 500; }"
        ".suzu-title { color: #683626; font-weight: bold; }";

#if GTK_CHECK_VERSION(4, 12, 0)
    gtk_css_provider_load_from_string(provider, css);
#else
    gtk_css_provider_load_from_data(provider, css, -1);
#endif
    gtk_style_context_add_provider_for_display(
        gdk_display_get_default(), GTK_STYLE_PROVIDER(provider),
        GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(provider);
}

static GtkWidget *
make_scene(SuzuTodo *app)
{
    GtkWidget *overlay = gtk_overlay_new();
    GtkWidget *text_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    app->scene = GTK_DRAWING_AREA(gtk_drawing_area_new());
    gtk_drawing_area_set_content_width(app->scene, 496);
    gtk_drawing_area_set_content_height(app->scene, 260);
    gtk_drawing_area_set_draw_func(app->scene, draw_scene, app, nullptr);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), GTK_WIDGET(app->scene));

    app->talk = GTK_LABEL(gtk_label_new(""));
    app->clock = GTK_LABEL(gtk_label_new(""));
    gtk_label_set_wrap(app->talk, true);
    gtk_label_set_xalign(app->talk, 0.5f);
    gtk_label_set_xalign(app->clock, 0.5f);
    gtk_widget_add_css_class(GTK_WIDGET(app->talk), "scene-text");
    gtk_widget_add_css_class(GTK_WIDGET(app->clock), "scene-text");
    gtk_widget_set_size_request(text_box, 320, 66);
    gtk_widget_set_halign(text_box, GTK_ALIGN_START);
    gtk_widget_set_valign(text_box, GTK_ALIGN_END);
    gtk_widget_set_margin_start(text_box, 20);
    gtk_widget_set_margin_bottom(text_box, 16);
    gtk_box_append(GTK_BOX(text_box), GTK_WIDGET(app->clock));
    gtk_box_append(GTK_BOX(text_box), GTK_WIDGET(app->talk));
    gtk_widget_set_visible(GTK_WIDGET(app->talk), false);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), text_box);
    return overlay;
}

static void
activate(GtkApplication *application, gpointer user_data)
{
    static const char *const views[] = {
        "おわってないさぎょう", "おわったさぎょう", "ぜんぶ", nullptr
    };
    SuzuTodo *app = g_new0(SuzuTodo, 1);
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *title = gtk_label_new("すずのびぼーろくなんだよ");
    GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *add = gtk_button_new_with_label("あたらしいの");
    GtkWidget *clear = gtk_button_new_with_label("おわったのをけす");
    GtkWidget *heading = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget *scroll = gtk_scrolled_window_new();
    GtkWidget *scene;
    char *data_dir = g_build_filename(g_get_user_data_dir(), "suzutodo",
                                      (const char *)nullptr);
    bool imported;

    (void)user_data;
    app->tasks = g_ptr_array_new_with_free_func(task_free);
    app->background = accone_cairo_surface_from_xpm((const char **)background);
    app->smile = accone_cairo_surface_from_xpm((const char **)suzu_smile);
    app->sort_mode = SORT_DATE;
    if (g_mkdir_with_parents(data_dir, 0o700) != 0)
        g_warning("Could not create %s: %s", data_dir, g_strerror(errno));
    app->data_path = g_build_filename(data_dir, "tasks.ini",
                                      (const char *)nullptr);
    g_free(data_dir);

    app->window = gtk_application_window_new(application);
    gtk_window_set_title(GTK_WINDOW(app->window), "Suzu's To-do List");
    gtk_window_set_default_size(GTK_WINDOW(app->window), 650, 720);
    gtk_widget_set_margin_start(root, 10);
    gtk_widget_set_margin_end(root, 10);
    gtk_widget_set_margin_top(root, 10);
    gtk_widget_set_margin_bottom(root, 10);
    gtk_widget_add_css_class(title, "suzu-title");
    gtk_widget_set_margin_bottom(title, 2);
    gtk_box_append(GTK_BOX(root), title);

    app->view_picker = GTK_DROP_DOWN(gtk_drop_down_new_from_strings(views));
    app->edit_button = gtk_button_new_with_label("なおすの");
    app->done_button = gtk_button_new_with_label("おわったの");
    app->delete_button = gtk_button_new_with_label("けしちゃうの");
    gtk_widget_set_hexpand(GTK_WIDGET(app->view_picker), true);
    gtk_box_append(GTK_BOX(toolbar), GTK_WIDGET(app->view_picker));
    gtk_box_append(GTK_BOX(toolbar), add);
    gtk_box_append(GTK_BOX(toolbar), app->edit_button);
    gtk_box_append(GTK_BOX(toolbar), app->done_button);
    gtk_box_append(GTK_BOX(toolbar), app->delete_button);
    gtk_box_append(GTK_BOX(toolbar), clear);
    gtk_widget_set_tooltip_text(add, "New task");
    gtk_widget_set_tooltip_text(app->edit_button, "Edit selected task");
    gtk_widget_set_tooltip_text(app->done_button,
                                "Complete or reopen selected task");
    gtk_widget_set_tooltip_text(app->delete_button, "Delete selected task");
    gtk_widget_set_tooltip_text(clear, "Delete every completed task");
    gtk_box_append(GTK_BOX(root), toolbar);

    gtk_box_append(GTK_BOX(heading),
                   sort_button(app, "ゆうせん", SORT_PRIORITY, 78, false));
    gtk_box_append(GTK_BOX(heading),
                   sort_button(app, "きじつ", SORT_DATE, 110, false));
    gtk_box_append(GTK_BOX(heading),
                   sort_button(app, "やること", SORT_MEMO, -1, true));
    gtk_box_append(GTK_BOX(root), heading);

    app->list = GTK_LIST_BOX(gtk_list_box_new());
    gtk_list_box_set_selection_mode(app->list, GTK_SELECTION_SINGLE);
    gtk_widget_set_vexpand(scroll, true);
    gtk_widget_set_size_request(scroll, -1, 185);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll),
                                  GTK_WIDGET(app->list));
    gtk_box_append(GTK_BOX(root), scroll);
    scene = make_scene(app);
    gtk_box_append(GTK_BOX(root), scene);
    gtk_window_set_child(GTK_WINDOW(app->window), root);

    install_style();
    load_tasks(app);
    imported = import_legacy(app);
    refresh_list(app);
    update_clock(app);
    app->clock_timer = g_timeout_add_seconds(30, update_clock, app);

    g_signal_connect(add, "clicked", G_CALLBACK(add_clicked), app);
    g_signal_connect(app->edit_button, "clicked", G_CALLBACK(edit_clicked), app);
    g_signal_connect(app->done_button, "clicked",
                     G_CALLBACK(complete_clicked), app);
    g_signal_connect(app->delete_button, "clicked",
                     G_CALLBACK(delete_clicked), app);
    g_signal_connect(clear, "clicked", G_CALLBACK(clear_clicked), app);
    g_signal_connect(app->list, "row-selected",
                     G_CALLBACK(selection_changed), app);
    g_signal_connect(app->list, "row-activated",
                     G_CALLBACK(row_activated), app);
    g_signal_connect(app->view_picker, "notify::selected",
                     G_CALLBACK(view_changed), app);
    g_signal_connect(app->window, "close-request",
                     G_CALLBACK(window_close_requested), app);
    g_object_set_data_full(G_OBJECT(app->window), "suzutodo-state", app,
                           app_state_free);
    gtk_window_present(GTK_WINDOW(app->window));

    guint overdue = 0;
    for (guint i = 0; i < app->tasks->len; ++i)
        overdue += is_overdue(g_ptr_array_index(app->tasks, i));
    if (imported)
        suzu_says(app, "I imported your old SUZUTODO.DAT safely.");
    else if (overdue > 0) {
        char *message = g_strdup_printf(
            overdue == 1 ? "One task is overdue. Shall we get to it?" :
                           "%u tasks are overdue. Shall we get to them?",
            overdue);
        suzu_says(app, message);
        g_free(message);
    }
}

int
main(int argc, char **argv)
{
    GtkApplication *application;
    int status;

    accone_configure_renderer();
    application = gtk_application_new("io.github.marwuint.SuzuTodo",
                                      G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(application, "activate", G_CALLBACK(activate), nullptr);
    status = g_application_run(G_APPLICATION(application), argc, argv);
    g_object_unref(application);
    return status;
}
