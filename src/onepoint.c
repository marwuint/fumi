#include <gtk/gtk.h>
#include <pango/pangocairo.h>
#include <time.h>

#include "../assets/onepoint/misaki.xpm"
#include "xpm-util.h"

typedef struct {
    const char *word;
    int points;
} Phrase;

typedef struct {
    cairo_surface_t *misaki;
    char *lines[4];
} PointCheck;

static const char *const accept_labels[] = {
    "そうですか", "はいはい", "なんと", "わかりました",
    "次いこ次", "そうですね", "おっけー", "おわる",
    "閉じる", "納得", "了承", "押して"
};

static const Phrase who[] = {
    { "長森が", 8 }, { "七瀬が", 3 }, { "繭が", 4 },
    { "澪が", 5 }, { "茜が", 7 }, { "みさき先輩が", 8 },
    { "詩子が", 3 }, { "髭が", -3 }, { "あいつが", -8 },
    { "住井が", -5 }
};

static const Phrase where[] = {
    { "学校で", 3 }, { "遠くの公園で", 2 },
    { "賑やかな商店街で", 3 }, { "甘いワッフル屋の前で", 3 },
    { "永遠の世界で", -7 }, { "夕闇せまる公園で", 3 },
    { "おばさんのいない家で", 2 }, { "夜のひそかな学校で", -3 },
    { "高速道路の真ん中で", -4 }, { "幻のタイヤキ屋で", 5 },
    { "彼女の家で", 3 }, { "早朝のごみ捨て場で", -3 },
    { "近道の裏山で", -1 }, { "高速移動中に", -4 },
    { "自動販売機の前で", 2 }, { "薄暗い路地の真ん中で", -2 },
    { "ハンバーガーショップで", -2 }, { "巨大ロボにのって", -4 },
    { "横断歩道の真ん中で", 1 },
    { "雨の降りしきるなか商店街で", 2 },
    { "夜の静かな体育館で", 3 }, { "雨の日の空き地で", 7 },
    { "さむい学校の屋上で", 2 }, { "キムチラーメンを前にして", -3 },
    { "クリスマスの夜に", 3 }, { "息の白い日に", 2 },
    { "ファンシーショップで", -1 }
};

static const Phrase what[] = {
    { "追試験", -4 }, { "運命の告白", 3 }, { "腹一杯食べた", 2 },
    { "大笑い", 2 }, { "人目を忍んでその場を去った", -3 },
    { "大爆発", -7 }, { "ファッションショー", -2 },
    { "ダンスを踊った", 3 }, { "空を見上げた", 2 },
    { "友人と再会", 1 }, { "思わず耳を疑った", 2 },
    { "自棄食いをした", -1 }, { "ひろい食い", -2 },
    { "呼び止められた", 3 }, { "じゃんけんをした", 2 },
    { "大人の秘め事", 5 }, { "傘をさして佇んでいた", 5 },
    { "涙ぐんでいた", 3 }, { "全速力で走っていた", 1 },
    { "アルバイト", -2 }, { "ただいま調査中", 1 },
    { "もれなくプレゼント", -3 }, { "すっころんだ", 3 },
    { "痴話げんか", 1 }, { "どつき漫才", 3 },
    { "んーデリーシャス！", 2 }, { "仲良くあやとり", 3 },
    { "おままごと", -2 }, { "見つからなかった", 2 },
    { "わんわん泣いた", 3 }, { "もうがまんできない", -5 },
    { "ぼこぼこにされた", -2 }, { "スカートめくり", -3 },
    { "愛をたしかめあった", 5 }, { "消失した", -5 },
    { "倒立前転をした", -4 }, { "こむらがえり", -1 }
};

static void
draw_line(cairo_t *cr, const char *text, int x, int y)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    PangoFontDescription *font = pango_font_description_from_string("Sans 16");

    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, text, -1);
    cairo_move_to(cr, x, y);
    cairo_set_source_rgb(cr, 0.05, 0.03, 0.04);
    pango_cairo_show_layout(cr, layout);
    pango_font_description_free(font);
    g_object_unref(layout);
}

static void
draw_point_check(GtkDrawingArea *area, cairo_t *cr, int width, int height,
                 gpointer user_data)
{
    PointCheck *check = user_data;

    (void)area;
    cairo_set_source_rgb(cr, 0.94, 0.81, 0.81);
    cairo_rectangle(cr, 0.0, 0.0, width, height);
    cairo_fill(cr);
    cairo_set_source_surface(cr, check->misaki, 16.0, 24.0);
    cairo_paint(cr);

    draw_line(cr, check->lines[0], 140, 18);
    draw_line(cr, check->lines[1], 150, 45);
    draw_line(cr, check->lines[2], 160, 72);
    draw_line(cr, check->lines[3], 160, 105);
}

static void
free_point_check(gpointer data)
{
    PointCheck *check = data;
    cairo_surface_destroy(check->misaki);
    for (unsigned i = 0; i < G_N_ELEMENTS(check->lines); ++i)
        g_free(check->lines[i]);
    g_free(check);
}

static void
close_window(GtkButton *button, gpointer user_data)
{
    (void)button;
    gtk_window_close(GTK_WINDOW(user_data));
}

static void
activate(GtkApplication *application, gpointer user_data)
{
    const time_t seed = time(nullptr);
    const size_t who_index = (size_t)seed % G_N_ELEMENTS(who);
    const size_t where_index = (size_t)seed % G_N_ELEMENTS(where);
    const size_t what_index = (size_t)seed % G_N_ELEMENTS(what);
    int score = who[who_index].points + where[where_index].points +
                what[what_index].points;
    PointCheck *check = g_new0(PointCheck, 1);
    GtkWidget *window = gtk_application_window_new(application);
    GtkWidget *overlay = gtk_overlay_new();
    GtkWidget *area = gtk_drawing_area_new();
    GtkWidget *button;

    (void)user_data;
    check->misaki = accone_cairo_surface_from_xpm((const char **)misaki);
    if ((seed % 7) < 3)
        check->lines[0] = g_strconcat("俺と", who[who_index].word,
                                      (const char *)nullptr);
    else
        check->lines[0] = g_strdup(who[who_index].word);
    check->lines[1] = g_strdup(where[where_index].word);
    check->lines[2] = g_strdup(what[what_index].word);
    score = CLAMP(score, -10, 10);
    check->lines[3] = g_strdup_printf("%d  点だよ", score);

    gtk_window_set_title(GTK_WINDOW(window), "Misaki’s Point Check");
    gtk_window_set_resizable(GTK_WINDOW(window), false);
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(area), 400);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(area), 152);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), draw_point_check,
                                   check, nullptr);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), area);

    button = gtk_button_new_with_label(
        accept_labels[(size_t)seed % G_N_ELEMENTS(accept_labels)]);
    gtk_widget_set_halign(button, GTK_ALIGN_END);
    gtk_widget_set_valign(button, GTK_ALIGN_END);
    gtk_widget_set_size_request(button, 112, 32);
    gtk_widget_set_margin_end(button, 16);
    gtk_widget_set_margin_bottom(button, 16);
    g_signal_connect(button, "clicked", G_CALLBACK(close_window), window);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), button);

    gtk_window_set_child(GTK_WINDOW(window), overlay);
    g_object_set_data_full(G_OBJECT(window), "point-check", check,
                           free_point_check);
    gtk_window_present(GTK_WINDOW(window));
}

int
main(int argc, char **argv)
{
    accone_configure_renderer();
    GtkApplication *application = gtk_application_new(
        "io.github.marwuint.OnePoint", G_APPLICATION_DEFAULT_FLAGS);
    int status;

    g_signal_connect(application, "activate", G_CALLBACK(activate), nullptr);
    status = g_application_run(G_APPLICATION(application), argc, argv);
    g_object_unref(application);
    return status;
}
